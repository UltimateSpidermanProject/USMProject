#pragma once

// N23: the free roam of the retail game. One script manager runs the
// persistent city script (CITY_ARENA) and, beside it, the one mission script
// the mission manager selected; both share the script_gv / script_sv blocks.
//
// Provenance (USM.exe; VERIFIED unless marked):
//  * mission_manager::frame_advance 0x5E16B0 ([0x968518]): fades, the clocks
//    real_world_timer / game_clock_timer (+1 per second, +0x74 = 1, wrapping
//    at 86400 with game_days and game_day_of_the_week), the pending unload
//    (0x5DBD00), then a finished load (+0x3C -> +0x40, 0x5DEFA0), then, with
//    no mission loading or active, the manager unlocked (+0xCC) and the game
//    not paused, the choice of the next one (0x5E13D0).
//  * 0x5E13D0: the city table, plus ONE resident district table per frame
//    (round robin, [0x96A550]). The lowest priority (condition +0x20) wins;
//    equal ones are drawn at random (rand * n / 32768), up to six draws
//    avoiding the scripts of the last ten random picks (+0x44 list).
//  * 0x5DDD80, a condition: hero bit (+0x28 bit 15 Spider-Man, 14 Venom, 16
//    Peter Parker), bits 9..11 the time of day (0x5C5BD0: day is hours 8..18
//    of the game clock), the variable tests (0x5BBA00), an instance (0x5DD780).
//  * 0x5DD780, the instance: marker points in resident regions (0x5BB670), its
//    own tests (0x5C5C40), then the horizontal distance of the hero from its
//    transform within [min, max]; bit 3 the first, bit 4 a random one, bit 1
//    the nearest, bit 2 the farthest. An instance with no place at all skips
//    the distance.
//    Not modelled (UNKNOWN use in free roam): bit 8 the on-screen test
//    (0x5BB960), bit 6 the sight line (0x5C5C90), entity and string places.
//  * bits 12/13: the script lives in the pack "pk_<script>" (0x5DEE40), else
//    it is resident (0x5DEFA0 at once).
//  * token_def_list (world +0x188): spawn 0x550CB0 / 0x54BE20 (a token whose
//    gv_token_collected is 0, in a resident region, of an enabled type, as an
//    entity "tokens" with a trigger of radius 1.75), advance 0x555B50.

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "core/chuck_vm.h"
#include "format/pc_mission_table.h"
#include "format/token_def.h"
#include "world/mission_world.h"
#include "world/npc_interactions.h"
#include "world/race_natives.h"
#include "world/script_actors.h"

namespace openusm::world {

inline constexpr float kTokenTriggerRadius = 1.75f;  // 0x54BE6A
// 0x921BB4: the sea, and the lid of WATER_TRIGGER (0x54A430), which spans the
// whole city from y -80. Whoever enters it runs entity_sinks(entity) (0x54A2E0).
inline constexpr float kSeaLevel = -3.0f;
inline constexpr std::uint32_t kGvTokenTally = 4200, kGvTokenCollected = 4236;

// What the mission manager started: one instance of one condition.
struct OpenCityMission {
    std::string script;       // condition script
    std::string pack;         // "PK_<SCRIPT>", or "" for a resident script
    std::string table;        // the table's pack (a district), "" = CITY_ARENA
    const format::PcMissionCondition* condition = nullptr;
    const format::PcMissionInstance* instance = nullptr;
    std::vector<std::string> strings;                // the instance's (+0x24)
    std::optional<std::array<float, 16>> key;        // set_mission_key_pos_facing
};

class OpenCity final : public CityScriptHost {
public:
    using Bytes = std::vector<std::uint8_t>;
    // What only the game can answer. `resource` is required.
    struct Game {
        // Payload of (name hash, key type) in a pack, by upper-case pack name.
        std::function<std::optional<Bytes>(const std::string& pack, std::uint32_t name_hash, std::uint32_t type)> resource;
        std::function<bool(const std::array<float, 3>&)> point_resident;  // 0x538570; all when unset
        std::function<bool(const std::string& district)> district_resident;  // a district pack's table
        std::function<void(const std::optional<ScriptInstanceInfo>&)> set_instance_info;
        std::function<void(const std::string& pack, bool loaded)> pack_changed;
        std::function<bool(const ScriptVector3&, const ScriptVector3&)> line_of_sight;
        std::function<bool(ScriptLine&)> trace_line;  // no hit when unset
        std::function<std::optional<float>(const ScriptVector3&)> walk_cell;  // 0x479DA0; the ground when unset
        std::function<bool(const ScriptVector3&)> under_water;  // 0x52FFE0; below kSeaLevel when unset
        // The hero leaves the water at the nearest WATER_EXIT_MARKER.
        std::function<void()> exit_water;
        std::function<std::uint32_t(int)> district_by_id;
        std::function<bool()> streamer_idle;
        std::function<bool()> darkening;  // fade state 1 holds the activation (0x5E1A87)
        // Scripts the game can host; all when unset. A script it refuses is
        // passed over as if its condition were false (NATIVE).
        std::function<bool(const std::string& script)> supports;
        std::function<void()> open_unlockables;
        std::function<void(float level)> spidey_sense;
        std::function<ScriptTraffic::CameraAxes()> camera_axes;  // the axes of the world when unset
        std::function<void(const ScriptVector3& at, float radius)> clear_traffic;
        std::function<bool(EntityHandle, const ScriptCar&)> car_blocked;
        std::function<std::optional<Bytes>(const std::string& vehicle)> vehicle_rig;  // CarFights::Sources::rig
        std::function<std::optional<float>(const std::string& vehicle)> vehicle_height;  // ::height
        // A type 58 resource by name, from the packs the script pushed.
        std::function<std::shared_ptr<const format::AiInteractionData>(const std::string& name)> interaction_data;
    };

    // Loads the global variables, the library table, the city script, the
    // mission tables of CITY_ARENA and `districts`, and the token list.
    // Throws std::runtime_error naming the missing resource.
    OpenCity(MissionWorld& world, Game game, const std::vector<std::string>& districts);
    ~OpenCity() override;
    OpenCity(const OpenCity&) = delete;
    OpenCity& operator=(const OpenCity&) = delete;

    // Starts the city script. Call after setting the game variables a save
    // holds (gv_num_current_story and the rest).
    void start();
    // One frame. `paused` is the game's own pause (+0x16C).
    void step(float seconds, bool paused);

    // ---- game -> scripts
    void set_hero(ScriptHero hero) noexcept { hero_ = hero; }
    // SQUARE_PRESSED and the other script_controller signals on CONTROLLER_1.
    void press(const std::string& signal);
    // The pause menu's "switch hero": toggle_hero().
    bool toggle_hero() { return call_city("toggle_hero()", {}); }
    // Starts a function of the city script's global object by signature
    // (0x64E4F0 -> 0x64E520), as engine code does. False when absent.
    bool call_city(const std::string& signature, const std::vector<std::uint32_t>& cells);
    // The hero is in the water: raised by step() when he crosses kSeaLevel.
    [[nodiscard]] bool hero_in_water() const noexcept { return in_water_; }
    // N22: between play_credits() (0x62DF80) and stop_credits() (0x615A30) of
    // the mission "credits". finish_credits: 0x633617, the end of the text or
    // one of the skip buttons.
    [[nodiscard]] bool credits() const noexcept { return credits_; }
    void finish_credits() { if (credits_) world_.raise("CREDITS_FINISHED", 0); }
    // The accept button of the medal box.
    void set_accept(bool down) noexcept { accept_ = down; }

    // ---- variables by retail name; element for arrays
    [[nodiscard]] float gv(const std::string& name, std::size_t element = 0) const;
    [[nodiscard]] float sv(const std::string& name, std::size_t element = 0) const;
    void set_gv(const std::string& name, float value, std::size_t element = 0);
    void set_sv(const std::string& name, float value, std::size_t element = 0);
    // The whole script_gv block, for the save game.
    [[nodiscard]] Bytes game_variables() const;
    bool set_game_variables(const Bytes& block);

    // ---- scripts -> game
    [[nodiscard]] const std::optional<OpenCityMission>& mission() const noexcept { return active_; }
    // The one whose pack the streamer brings in; it starts when streamer_idle.
    [[nodiscard]] const OpenCityMission* loading() const noexcept { return loading_ ? &*loading_ : nullptr; }
    void leave_mission() { unload_script(); }  // handle_respawn asks for it when the hero falls
    [[nodiscard]] bool locked() const noexcept { return locked_; }
    [[nodiscard]] CityScriptState& state() noexcept { return state_; }
    [[nodiscard]] const CityScriptState& state() const noexcept { return state_; }
    // The characters flying or walking for a script (the Human Torch).
    [[nodiscard]] const ScriptActors& actors() const noexcept { return actors_; }
    [[nodiscard]] ScriptActors& actors() noexcept { return actors_; }
    [[nodiscard]] bool lookaround() const noexcept { return lookaround_; }
    // The hero pack of swap_hero_costume(str) (0x676C50) since the last call:
    // the game loads it and says so with set_hero().
    [[nodiscard]] std::optional<std::string> take_hero_swap();
    // A car started prop physics: the city's CAR_PROP_PHYSICS_FX object
    // (ENX_MASTER_OBJECT(entity)) raises these two signals first of all.
    void car_exploded();
    // clear_controls() since the last call.
    [[nodiscard]] bool take_clear_controls() noexcept { return std::exchange(clear_controls_, false); }
    // set_dialog_box_lockout_time for the box that opens next.
    [[nodiscard]] float take_dialog_lockout() noexcept { return std::exchange(lockout_, 0.0f); }
    // The announcer and the medal box hold the game (0x54FBE0).
    [[nodiscard]] bool pauses_game() const noexcept {
        return state_.hud.announcer.running() || state_.hud.medal.pauses_game();
    }
    [[nodiscard]] chuck::Vm& vm() noexcept { return vm_; }

    struct LiveToken {
        std::size_t index = 0;  // into tokens()
        bool armed = true;      // +0xC
        EntityHandle entity = 0;
    };
    [[nodiscard]] const std::vector<format::TokenDef>& tokens() const noexcept { return tokens_; }
    [[nodiscard]] const std::vector<LiveToken>& live_tokens() const noexcept { return live_; }
    [[nodiscard]] bool token_type_enabled(int type) const noexcept {
        return type >= 0 && type < 9 && token_types_[static_cast<std::size_t>(type)];
    }
    [[nodiscard]] bool token_available(int id) const;  // !0x50D580
    // Pickups taken since start(): the caller saves the profile on a change.
    [[nodiscard]] std::size_t pickups() const noexcept { return pickups_; }
    // The spin every token shares (0x555B8F: one turn per second).
    [[nodiscard]] float token_angle() const noexcept { return token_angle_; }

    // The cars the scripts drive (call traffic().set_graph with the city's).
    [[nodiscard]] ScriptTraffic& traffic() noexcept override { return cars_; }
    // The hero's fight on one of them: call each frame after step().
    [[nodiscard]] CarFights& car_fights() noexcept override { return fights_; }
    const std::vector<format::PlacedEntity>& placed_entities() override;
    [[nodiscard]] interaction::Interface& interface_of(EntityHandle owner) override { return interfaces_[owner]; }
    std::shared_ptr<const format::AiInteractionData> interaction_data(const std::string& file) override {
        return game_.interaction_data ? game_.interaction_data(file) : nullptr;
    }
    [[nodiscard]] std::map<EntityHandle, interaction::Interface>& interfaces() noexcept { return interfaces_; }
    [[nodiscard]] NpcInteractions& npc_interactions() noexcept { return npc_; }
    // The animations the last step started for interactions between characters.
    [[nodiscard]] const std::vector<NpcInteractions::Play>& interaction_plays() const noexcept { return plays_; }
    CarFights::Frame step_car_fight(float seconds, const CarFights::Hero& hero) {
        return fights_.step(seconds, hero, world_, cars_);
    }
    void damage_car(EntityHandle car, float amount) {
        if (cars_.damage(car, amount)) world_.raise("entity::TRAFFIC_CAR_KILLED", car);
    }

    // Where the mission tables can start a script (tests and probes).
    [[nodiscard]] std::vector<ScriptVector3> places(const std::string& script) const;
    // The mission manager's choice for the current state, without starting it.
    [[nodiscard]] std::optional<OpenCityMission> choose();

private:
    struct Table {
        std::string pack;
        format::PcMissionTable data;
    };
    // ---- CityScriptHost
    ScriptHero hero_kind() override;
    std::array<float, 16> mission_key_po() override;
    bool mission_active() override { return active_.has_value(); }
    bool mission_loading() override { return loading_.has_value(); }
    bool streamer_idle() override { return !game_.streamer_idle || game_.streamer_idle(); }
    void unload_script() override;
    void lock_mission_manager(bool on) override { locked_ = on; }
    void enable_tokens_of_type(int type, bool on) override;
    int token_index_from_id(int type, int number) override;
    void enable_lookaround(bool on) override { lookaround_ = on; }
    void clear_controls() override { clear_controls_ = true; }
    void open_unlockables() override;
    void dialog_lockout(float seconds) override { lockout_ = seconds; }
    std::uint32_t district_by_id(int id) override;
    bool line_of_sight(const ScriptVector3& from, const ScriptVector3& to) override;
    bool trace_line(ScriptLine& line) override;
    std::optional<float> walk_cell(const ScriptVector3& point) override {
        return game_.walk_cell ? game_.walk_cell(point) : CityScriptHost::walk_cell(point);
    }
    void set_mission_key_po(const std::array<float, 16>& po) override {
        if (active_) active_->key = po;
    }
    std::string mission_string(int index) override;
    void spidey_sense(float level) override {
        if (game_.spidey_sense) game_.spidey_sense(level);
    }
    ScriptTraffic::CameraAxes camera_axes() override {
        return game_.camera_axes ? game_.camera_axes() : ScriptTraffic::CameraAxes{};
    }
    void clear_traffic(const ScriptVector3& at, float radius) override {
        if (game_.clear_traffic) game_.clear_traffic(at, radius);
    }
    bool under_water(const ScriptVector3& point) override;
    void exit_water(EntityHandle entity) override;

    void add_table(const std::string& pack);
    void evaluate(const Table& table, std::vector<OpenCityMission>& best, int& priority);
    const format::PcMissionInstance* choose_instance(const format::PcMissionTable& table,
                                                     const format::PcMissionCondition& condition);
    [[nodiscard]] bool tests_pass(const std::vector<format::PcMissionStateTest>& tests) const;
    void activate();
    void finish_unload();
    void advance_clock(float seconds);
    // A getaway car whose SD_NUM_2 is not 0 (Hummer, SUV: 0x5AC1 of the chases
    // leaves it alone) offers the fight itself: CAR_COMBAT_HUMMER of its pack,
    // ENX_MASTER_OBJECT(entity).
    void start_own_scripts();
    chuck::Executable* car_script_ = nullptr;
    std::set<EntityHandle> own_scripts_;
    void advance_tokens(float seconds);
    void advance_cars(float seconds);
    [[nodiscard]] std::optional<float> read(bool game, std::uint32_t offset) const;
    void write(bool game, std::uint32_t offset, float value);
    [[nodiscard]] std::optional<std::uint32_t> offset_of(bool game, const std::string& name) const;

    MissionWorld& world_;
    Game game_;
    CityScriptState state_;
    chuck::Vm vm_;
    ScriptActors actors_;
    ScriptTraffic cars_;
    std::set<EntityHandle> sunk_cars_;  // in the water now
    CarFights fights_;
    std::map<EntityHandle, interaction::Interface> interfaces_;
    NpcInteractions npc_;
    std::map<std::string, std::vector<format::PlacedEntity>> placed_;  // by district pack
    std::vector<NpcInteractions::Play> plays_;
    chuck::Executable* city_ = nullptr;
    chuck::Executable* mission_ = nullptr;
    std::vector<std::pair<std::string, std::uint32_t>> gv_names_, sv_names_;
    std::vector<std::unique_ptr<Table>> tables_;
    std::size_t next_table_ = 1;
    std::optional<OpenCityMission> loading_, active_;
    std::vector<std::string> recent_, failed_;
    bool locked_ = false, unload_requested_ = false, loading_level_ = false;
    int unload_state_ = 0;
    ScriptHero hero_ = ScriptHero::SpiderMan;
    double clock_fraction_ = 0, real_fraction_ = 0;
    std::array<bool, 9> token_types_{{true, true, true, true, true, true, true, false, true}};  // 0x936C60
    std::vector<format::TokenDef> tokens_;
    std::vector<LiveToken> live_;
    float token_angle_ = 0;
    std::size_t pickups_ = 0;
    bool lookaround_ = true, clear_controls_ = false, accept_ = false, in_water_ = false, below_sea_ = false, credits_ = false;
    float lockout_ = 0;
    std::string costume_seen_, costume_taken_;
    bool hero_dressed_ = false;  // the costume of the loaded game was met
};

}  // namespace openusm::world

#pragma once

// N01: the engine state a campaign mission script drives.
//
// The retail missions are played by their CHUCK scripts (chuck::Vm plus the
// natives in world/mission_natives). This module is the world those natives
// act on: the entities a script creates and moves, the triggers it places,
// the event callbacks it registers and the signals that fire them, the HUD
// requests (mission text, dialog boxes, POI trackers, health widgets) and the
// mission's end. A game feeds the hero's state in and reads the requests out;
// the script decides what happens and when. Nothing here is a stage table.
//
// Evidence labels. Retail addresses are provenance only.
//
// Event engine (VERIFIED unless marked):
//   * ECB/ESB/ECO/SCO reach the engine through [0x965F10] = 0x64EA70 ->
//     0x4EE8B0: the event_type of the signal (0x4E19F0), the recipient entry
//     of the signal source handle (0x4EE620), then 0x4D62E0 appends a
//     script callback (0x4C02A0, 0x18 bytes) to that recipient. The callback
//     keeps the instance (+0x10), the function (+0x14), the parameter block
//     (+0x4) and `once` (+0xD) = the opcode flag (ECO/SCO true).
//   * raise_event 0x4EE9F0 -> 0x4EE6C0: the callbacks of (signal, handle).
//     A global RAISE_EVENT (type 15) passes handle 0, so it fires the
//     callbacks whose signal source was 0. UNKNOWN: event_type +0x1C, a
//     second list 0x4EE6C0 also dispatches when +0x24 is set.
//   * Dispatch 0x4D4090 walks the list in order, skips callbacks marked dead
//     (+0xC), fires vfunc+4 (0x4C0390), and removes a fired `once` callback.
//   * 0x4C0390: `once` -> 0x5AAD00 (add_thread in the instance, copy the
//     function's argument bytes from the parameter block to the new stack,
//     sp += bytes). Not once -> +0xC = 1 and 0x5AAD50, whose thread clears
//     +0xC when it ends (0x4C0270), so a persistent callback does not fire
//     again while its previous thread is still running.
//   * INFERENCE: the parameter block is copied when the callback is created
//     (0x58F890 hands the engine a pointer into the registering thread's
//     stack, which that thread reuses at once).
//   * INFERENCE (0x4D63A0 drops recipient entries whose handle no longer
//     resolves): callbacks listening to a destroyed entity are dropped.

#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "core/chuck_vm.h"
#include "format/map_triggers.h"
#include "world/gab_manager.h"
#include "world/mission_natives.h"
#include "world/chase_meter.h"
#include "world/city_settings.h"
#include "world/glass_house.h"
#include "world/pedestrians.h"
#include "world/polytube.h"
#include "world/tether.h"
#include "world/timer_widget.h"

namespace openusm::world {

struct WorldEntity {
    enum class Kind : std::uint8_t { Hero, Created, Trigger, Member };
    EntityHandle handle = 0;
    Kind kind = Kind::Created;
    std::string type_name;    // create_entity(str[,str]) first argument
    std::string name;         // create_entity second argument, or ""
    std::uint32_t name_hash = 0;
    // create_entity 0x67BC10 / 0x67BD40 places the new entity at
    // (-999,-999,-999). VERIFIED (mission_natives.h).
    ScriptVector3 position{-999.0f, -999.0f, -999.0f};
    ScriptVector3 facing{0.0f, 0.0f, 1.0f};
    bool visible = true;
    bool solid = true;  // disable_collisions / enable_collisions
    bool crawlable = true;  // set_crawlable(num) 0x666AF0
    Tether tether;      // setup_tether / cancel_tether
    // How often set_visible(1) ran: a particle entity starts over each time,
    // shown or not (0x4DE010). VERIFIED.
    unsigned shown = 0;
    ScriptVector3 render_color{1.0f, 1.0f, 1.0f};
    float render_alpha = 1.0f;
    ScriptVector3 render_scale{1.0f, 1.0f, 1.0f};  // set_render_scale(vector3d)
    float distance_clip = 0.0f;                    // set_distance_clip(num); 0 = the default
    float pre_roll = 0.0f;                         // seconds its particles were told to run ahead, in all
    float time_dilation = 1.0f;                    // set_time_dilation(num)
    // set_path_graph(str) 0x67CD00, set_path_graph_start_node(num) 0x67CE50
    // (params PATH_GRAPH, PATH_GRAPH_START_NODE), and the pushed base machines.
    std::string path_graph;
    std::int32_t path_start = -1;
    std::vector<std::string> base_machines;
    unsigned machine_changes = 0;  // pushes, changes and pops so far
    std::map<std::string, float> inode_float;  // set_inode_param_float, "inode/param"
    bool suspended = false, invulnerable = false, immobile = false;
    // set_ignore_limbo(num) 0x66EB00, entity +4 bit 3: whoever has it goes on
    // where no district is loaded (0x48AE56, 0x4D1AAE, 0x4F2930, 0x6B48EB).
    // Beetle in S05. VERIFIED.
    bool ignores_limbo = false;
    bool biped_physics = false;  // his ragdoll runs (the host says so)
    bool stop_ragdoll = false;   // physical_ifc_stop_biped_physics: the host ends it
    bool halt = false;           // physical_ifc_cancel_all_velocity: whoever moves him stops him
    // ai::team of the entity's data (world/ai_team Team index), -1 when the
    // host found none. Set by the host that reads the entity resources.
    int team = -1;
    std::map<std::uint32_t, ScriptVector3> ifc_vec;  // set_ifc_vec / get_ifc_vec
    std::optional<ScriptVector3> map_up;  // a piece of the map that stands crooked
    // ai_voice_box_set_team_respect(string_hash,num) 0x66D0F0: one bit per ai::team.
    std::uint32_t respects = 0;
    EntityHandle parent = 0;   // set_parent(entity)
    // Its place in the parent's frame, once the script gave it one while it had
    // a parent: it goes where the parent goes (pn12 moves the ambulance after
    // hanging its spots on it).
    std::optional<ScriptVector3> parent_offset;
    std::optional<ScriptVector3> up;  // when it is not the world's
    // Its axes in the parent's frame: the matrix it had when it was attached
    // (0x4E0E50 keeps it as the relative one), and what wait_rotate adds.
    std::optional<std::array<ScriptVector3, 3>> parent_turn;
    // How far over `position` its root is: the host keeps a fighter by his feet,
    // the scripts place children and test triggers with the root (S04's point
    // three metres ahead of Rhino, in a zone that starts 5 cm over the street).
    float root_height = 0.0f;
    // physical_ifc_set_pendulum(entity,num) 0x66CD90 / (vector3d,num) 0x66CC50.
    struct Pendulum {
        EntityHandle anchor = 0;
        ScriptVector3 at{};  // without an anchor
        float length = 0;
    };
    std::optional<Pendulum> pendulum;
    ScriptVector3 body_velocity{};  // of a body whose GRAVITY_VECTOR the script set
    int ifl_frame = -1;        // ifl_lock(num), -1 = plays
    int damage_level = -1;     // ifl_damage_lock(num), -1 = never asked
    std::string from_pack;     // the pushed pack its resource is in: it goes with it (the host says so)
    std::string member;        // Kind::Member: the get_member(str) bone name
    std::optional<ScriptVector3> member_place;       // and where a map piece has it
    std::map<std::uint32_t, ScriptVector3> members;  // of a map piece, by name
    // Kind::Trigger: create_trigger(vector3d,num) / (entity,num) /
    // (str,vector3d,num). A trigger that follows an entity reads its
    // position each step. INFERENCE: a sphere of `trigger_radius`.
    float trigger_radius = 0.0f;
    std::shared_ptr<const format::MapTrigger> volume;  // one the map has (format/map_triggers), instead of a sphere
    EntityHandle trigger_follows = 0;
    bool active = true;  // trigger::set_active(num) 0x671560
    bool throwable = false;   // set_throwable(num) 0x666960
    bool prop_physics = false;                   // physical_ifc_is_prop_physics_running()
    std::optional<ScriptVector3> prop_launch;    // physical_ifc_start_prop_physics, until world/prop_throw takes it
    bool selectable = false;  // hero().add_selectable_target(entity): his throws may go to it
    // set_scripted_target(entity): +0x30 of his COMBAT_TARGET node, 0 = none.
    // His throws go to it (0x463210) and the combat camera keeps it in view
    // (0x4B81A6). His blows do not read it (0x6896B0, 0x689630).
    EntityHandle scripted_target = 0;
    bool hero_inside = false;
    // trigger::set_use_any_char(num): characters other than the hero enter it
    // too. `inside` holds them, `entered_last` answers get_triggered_ent().
    bool any_character = false;
    bool one_by_one = false;  // set_multiple_entrance(num): an ENTER and a LEAVE for each
    bool occupied = false;    // flag 0x1000: somebody was inside at the last update
    std::set<EntityHandle> inside;
    EntityHandle entered_last = 0;
    std::string owner;  // the executable that created it (0x5A34B0 list)
    std::map<std::uint32_t, float> ifc;          // get_ifc_num / set_ifc_num, key = string hash
    std::map<std::uint32_t, std::int32_t> ai_int;  // set_ai_param_int, key = string hash
    std::map<std::string, float> ai_float;         // set_ai_param_float
    std::uint32_t variant = 0;                    // set_variant(string_hash) hash
    std::set<EntityHandle> passes_through;        // add_collision_ignorance 0x67C210, the list at +0x78
    EntityHandle last_attacker = 0;  // get_last_attacker(); set by damage() and subdue()
    EntityHandle carries = 0;        // get_carry_slave()
    bool special_target = false, not_a_target = false, kill_on_destroy = false;
    std::set<std::string> inhibited;  // inhibit_universal_soldier_ability
    bool path_placement = false;  // consume the explicit S07 placement before the chase can step
};

struct WorldTracker {  // create_entity_tracker(entity)
    std::uint32_t id = 0;
    EntityHandle entity = 0;
    // 0x640F10: a new tracker owns a minimap dot of type 2 that is enabled
    // (dot +0x24 = 1), and its POI (the guidance arrow) is off (+0x8 = 0).
    float poi_icon = 2.0f;
    bool poi_active = false, mini_map_active = true;
    bool health_widget = false;  // holds a slot of HEALTHBAR_THUG (0x618E60)
};

struct WorldThreatMeter {  // create_threat_assessment_meter() (0x619A50)
    EntityHandle entity = 0;   // +0x18
    ScriptVector3 position{};  // +0x0C, the entity's while it has one
    float state = 1.0f;        // +0x08, the part of the time that is left
};

struct WorldDialog {  // bring_up_dialog_box_title(num,num,num,...)
    std::vector<float> args;  // title text id, ..., in script order
    float flavor = 0.0f;      // set_dialog_box_flavor(num) at the time
};

struct WorldSound {  // a play() of a create_sound_inst(str), or a voice file
    std::string name;
    EntityHandle speaker = 0;
    bool voice = false;
    bool stop = false;  // ai_shut_up(): stop `speaker`'s voice
    // N34: a sound_inst. `instance` is its handle (0 for a voice); `music`
    // came from create_stompable_music_sound_inst and takes the music slot.
    std::uint32_t instance = 0;
    bool music = false;
    float pitch = 1.0f;
    float fade_out = 0;                 // seconds; > 0 is fade_out(num)
    std::optional<ScriptVector3> position{};  // play_3d, or the set_entity owner's place
};

struct WorldForce {  // physical_ifc_apply_force(vector3d,num): direction * strength
    EntityHandle entity = 0;
    ScriptVector3 force;
};

struct WorldRumble {  // vibrate_controller(num,num), or stop_vibration()
    float magnitude = 0, seconds = 0;
    bool stop = false;
};

// create_decal(str,vector3d,num,vector3d) 0x664340 -> 0x4EB470, for the host's
// pool (world/terrain_decal). -1 seconds: it stays.
struct WorldDecal {
    std::string name;
    ScriptVector3 position{}, direction{};
    float seconds = 0;
};

struct ScriptCallback {
    std::uint32_t id = 0;
    std::uint32_t signal = 0;
    EntityHandle source = 0;            // 0 = global signal
    chuck::Address instance = 0;        // script_instance the thread runs in
    chuck::FunctionRef function;
    std::vector<std::uint8_t> parameters;
    bool once = false;                  // ECO / SCO
    std::uint32_t running_thread = 0;   // non-once: the thread fired last
};

// The resource a script's path names, 0x4200D0: what follows the last '\\' or
// '/', without its extension, 30 letters at most and in lower case. The folders
// say nothing, so those the scripts misspell are as good. VERIFIED.
[[nodiscard]] std::string resource_name(const std::string& path);

class MissionWorld : public MissionHost {
public:
    // INFERENCE: the hero's my_handle. Any non-zero handle works for the
    // scripts, which only pass it back.
    static constexpr EntityHandle kHero = 1;

    MissionWorld();
    void attach(chuck::Vm& vm) noexcept { vm_ = &vm; }

    // ---- game -> world (call before the script frame) ----------------------
    // The marker list of the running mission's MSN instance (+0x44, 0x5BB170).
    void set_mission_markers(std::vector<std::array<float, 3>> markers) { mission_markers_ = std::move(markers); }
    void set_hero_position(const ScriptVector3& position);
    void set_hero_facing(const ScriptVector3& facing);
    // The hero's HIT_POINTS / MAX_HIT_POINTS as the script reads them.
    void set_hero_hit_points(float hit_points, float max_hit_points);
    // turn_on_hero_health(num,entity) 0x680040: the bar it asks for, 0..3
    // Spider-Man's by health level, 4 Venom's, 5 Peter's (0x57189C..0x571946).
    // spiderman_camera_set_follow(entity) 0x6796A0: whom the chase camera follows,
    // 0 = the hero (also once that entity is gone: 0x4B616A).
    void follow_with_camera(EntityHandle who) noexcept { camera_follows_ = who; }
    [[nodiscard]] EntityHandle camera_follows() const { return entity(camera_follows_) ? camera_follows_ : 0; }
    [[nodiscard]] std::optional<int> take_hero_health_type() { return std::exchange(hero_health_type_, std::nullopt); }
    // spiderman_is_on_ground(): the host reports the hero's locomotion.
    void set_hero_on_ground(bool on_ground) noexcept { hero_on_ground_ = on_ground; }
    // spiderman_is_on_wall() 0x6791B0, spiderman_is_running() 0x6792A0,
    // spiderman_is_jumping() 0x6792F0, spiderman_is_swinging() 0x679250: the
    // hero's locomotion controller
    // (hero +0x8C) vfuncs +0x3C, +0x20, +0x38, +0x44, each pushed as 0.0/1.0.
    struct Locomotion {
        bool on_wall = false, running = false, jumping = false, swinging = false;
    };
    void set_hero_locomotion(const Locomotion& state) noexcept { locomotion_ = state; }
    [[nodiscard]] const Locomotion& hero_locomotion() const noexcept { return locomotion_; }
    // apply_directed_damage_cat, apply_explosive_damage and the hero's
    // apply_damage since the last call: the host takes the hit points and shows
    // the reaction, none when `category` is empty.
    struct Blow {
        EntityHandle target = 0;
        float amount = 0;
        ScriptVector3 direction;  // the way he is thrown
        std::string category;     // "Wounded_Upper", "Enter_Prop_Physics", ...
    };
    [[nodiscard]] std::vector<Blow> take_blows() { return std::exchange(blows_, {}); }
    // What the scripts tell the pedestrians: where to flee, look or cheer.
    [[nodiscard]] const peds::Zones& civilian_zones() const noexcept { return civilian_zones_; }
    [[nodiscard]] const std::map<std::pair<EntityHandle, std::string>, ScriptVector3>& inode_vectors() const noexcept {
        return inode_vectors_;
    }
    // (entity, "inode/param") -> value written by set_inode_param_hash.
    [[nodiscard]] const std::map<std::pair<EntityHandle, std::string>, std::string>& inode_hashes() const noexcept {
        return inode_hashes_;
    }
    // The same for set_inode_param_entity.
    [[nodiscard]] EntityHandle inode_entity(EntityHandle entity, const std::string& name) const {
        const auto found = inode_entities_.find({entity, name});
        return found == inode_entities_.end() ? 0 : found->second;
    }
    // An actor that took an order clears it, so the same one can be sent again.
    void clear_inode_hash(EntityHandle entity, const std::string& name) { inode_hashes_.erase({entity, name}); }
    // A character the game simulates took damage or was knocked out. Raises
    // entity::DAMAGED / entity::SUBDUED on it (INFERENCE: the retail damage
    // path raises these from the entity's damage interface).
    void damage(EntityHandle entity, float amount, EntityHandle attacker = 0);
    void subdue(EntityHandle entity, EntityHandle attacker = 0);
    // U20: what a script's apply_damage takes from an entity of the map, whose
    // damage_interface the game holds (V10's floor panels, 1000 each).
    void damage_object(EntityHandle entity, float amount);
    std::vector<std::pair<std::uint32_t, float>> take_object_damage() { return std::exchange(object_damage_, {}); }
    // The entity's voice box: a voice file 0x6CD6C0, a line of a group of its
    // sounds 0x6CD7A0 or a gab 0x6CD880. The box decides whose turn it is; the
    // host finds a group's or gab's line, plays it over the speaker's last one
    // and answers how long it lasts (0: there is none).
    void say(EntityHandle speaker, GabKind kind, const std::string& name, int mode, int priority);
    void say_gab(EntityHandle speaker, const std::string& name, int mode, int priority) {
        say(speaker, GabKind::gab, name, mode, priority);
    }
    void hush(EntityHandle speaker);  // 0x6CD960
    using LineSpeaker = std::function<float(EntityHandle, const GabRequest&)>;
    void set_line_speaker(LineSpeaker speak) { line_speaker_ = std::move(speak); }
    [[nodiscard]] bool talking(EntityHandle speaker) const;  // 0x6B9070
    // 0x6BD150: frees the slot and answers it, -1 when it was free.
    int remove_civilian_slot(int slot);
    void set_ifc(EntityHandle entity, const std::string& name, float value);
    // Closes the open dialog box with `choice` (2 for a box without a
    // choice, 0x60DC20).
    void close_dialog(int choice = 2);
    // When set, every dialog box closes on its first poll (tests and hosts
    // with no dialog UI).
    void set_auto_close_dialogs(bool on) noexcept { auto_close_dialogs_ = on; }
    // Advances triggers (ENTER / LEAVE) and the timed natives.
    // The part of step() a cut scene needs: the tubes and what hangs from another entity.
    void step_shapes(float seconds);
    void step(float seconds);

    // ---- world -> game -------------------------------------------------------
    [[nodiscard]] const std::map<EntityHandle, WorldEntity>& entities() const noexcept { return entities_; }
    [[nodiscard]] const WorldEntity* entity(EntityHandle handle) const;
    [[nodiscard]] WorldEntity* entity(EntityHandle handle);
    [[nodiscard]] const ScriptVector3& hero_position() const noexcept { return entities_.at(kHero).position; }
    // malor(vector3d,num) and teleport_to_point on the hero, consumed once.
    std::optional<ScriptVector3> take_hero_teleport();
    // set_xz_facing / set_abs_xz_facing / set_po_facing on the hero: the way the
    // script turned him (an interior's arrival, 0x67B150), consumed once.
    std::optional<ScriptVector3> take_hero_turn() { return std::exchange(hero_turn_, std::nullopt); }
    // entity::set_velocity(vector3d) 0x665E60 on the hero, in world axes.
    std::optional<ScriptVector3> take_hero_velocity() { return std::exchange(hero_velocity_, std::nullopt); }
    [[nodiscard]] const std::map<std::uint32_t, WorldTracker>& trackers() const noexcept { return trackers_; }
    [[nodiscard]] const std::map<std::uint32_t, WorldThreatMeter>& threat_meters() const noexcept { return threat_meters_; }
    [[nodiscard]] const std::optional<WorldDialog>& dialog() const noexcept { return dialog_; }
    // set_mission_text(num,...): the text id, nullopt after turn_off_mission_text.
    [[nodiscard]] std::optional<int> mission_text() const noexcept { return mission_text_; }
    [[nodiscard]] float mission_text_flavor() const noexcept { return mission_text_flavor_; }
    std::vector<WorldSound> take_sounds();
    // Where a bone of an actor is now: what get_member(str) answers with.
    struct Bone {
        ScriptVector3 at{};
        std::optional<std::array<ScriptVector3, 3>> axes;  // x, y, z of the hand's prop node, when its clip has one
    };
    using BonePlace = std::function<std::optional<Bone>(EntityHandle, const std::string&)>;
    void set_bone_place(BonePlace place) { bone_place_ = std::move(place); }
    // A node of an entity's skeleton, where the host knows it.
    [[nodiscard]] std::optional<Bone> bone_of(EntityHandle handle, const std::string& name) const {
        return bone_place_ ? bone_place_(handle, name) : std::nullopt;
    }
    // An actor a cut spawns has its name while the cut runs: V02's and S02's
    // scripts find WOLVERINE and SHOCKER by it to hang things from their hands.
    EntityHandle add_cut_actor(const std::string& name);
    void remove_cut_actor(EntityHandle handle);
    // The entity's own origin, which for an actor is his root and not his feet.
    [[nodiscard]] ScriptVector3 root_of(EntityHandle handle) const;
    // Seconds a voice line lasts, 0 when no bank holds it.
    void set_voice_length(std::function<float(const std::string&)> length) { voice_length_ = std::move(length); }
    std::vector<WorldRumble> take_rumbles();
    // reset_ai() 0x669B30 -> 0x6B5D30: the machine's running states end and its
    // first ones start again. Every script asks it of the hero. True once.
    bool take_hero_ai_reset() noexcept { return std::exchange(hero_ai_reset_, false); }
    void add_decal(WorldDecal decal) { decals_.push_back(std::move(decal)); }
    std::vector<WorldDecal> take_decals() { return std::exchange(decals_, {}); }
    // Starts a thread of `name()` in the instance its script runs in: a node of
    // a path_graph names one. The program `executable` is asked first.
    bool run_script_function(const std::string& name, const std::string& executable);
    // Pushes the scripts gave to bodies; the host applies them (the hero's).
    void push_force(EntityHandle entity, const ScriptVector3& force) { forces_.push_back({entity, force}); }
    std::vector<WorldForce> take_forces() { return std::exchange(forces_, {}); }
    [[nodiscard]] bool sound_known(std::uint32_t instance) const { return sound_names_.count(instance) != 0; }
    [[nodiscard]] const glass_house::Lists& glass_houses() const noexcept { return glass_houses_; }
    [[nodiscard]] const std::set<std::string>& pushed_packs() const noexcept { return packs_; }
    // The polytubes (script class 23) by entity, and the points of one.
    [[nodiscard]] const std::map<EntityHandle, polytube::Look>& polytubes() const noexcept { return polytubes_; }
    [[nodiscard]] const std::vector<polytube::Point>* polytube_control(EntityHandle handle) const {
        return vm_ ? polytube_points(*vm_, handle) : nullptr;
    }
    // chase_cam() 0x67BBD0: the camera as an entity, where the host puts it.
    void set_chase_camera(const ScriptVector3& position, const ScriptVector3& facing);
    [[nodiscard]] EntityHandle chase_camera();
    [[nodiscard]] EntityHandle boss_health_entity() const noexcept { return boss_; }
    [[nodiscard]] int boss_health_icon() const noexcept { return boss_icon_; }
    // The third health bar: turn_on_third_party_health(num,entity) 0x680090 and
    // turn_off_third_party_health() 0x672B40. `third_party_icon` is its panel in
    // kThirdPartyPanels (0x57195D..0x571A27).
    static constexpr std::array<const char*, 3> kThirdPartyPanels{"HG_TP_SPIDERMAN", "HG_TP_SABLE", "HG_TP_WOLVERINE"};
    [[nodiscard]] EntityHandle third_party_entity() const noexcept { return third_; }
    [[nodiscard]] int third_party_icon() const noexcept { return third_icon_; }
    void turn_off_third_party() noexcept { third_ = 0; }
    [[nodiscard]] const std::string& hero_costume() const noexcept { return costume_; }
    void set_hero_costume(std::string name) { costume_ = std::move(name); }
    [[nodiscard]] const CitySettings& city_settings() const noexcept { return settings_; }
    [[nodiscard]] bool traffic_enabled() const noexcept { return traffic_; }
    [[nodiscard]] bool hero_frozen() const noexcept { return hero_frozen_; }
    [[nodiscard]] bool mini_map_enabled() const noexcept { return mini_map_; }
    [[nodiscard]] const MissionFade& screen() const noexcept { return screen_; }
    [[nodiscard]] MissionFade& screen() noexcept { return screen_; }
    // The hero's set_ai_param_int value (loco_allow_* flags), if the script set it.
    [[nodiscard]] std::optional<std::int32_t> hero_ai_int(const std::string& name) const;

    // Mission end. INFERENCE: retail mission scripts finish with
    // RAISE_EVENT MISSION_END (success) or MISSION_END_FAIL; the listener is
    // another script (the string is not in USM.exe) that USMProject does not
    // run, so the world records the raise itself.
    enum class End : std::uint8_t { None, Success, Failure };
    [[nodiscard]] End mission_end() const noexcept { return end_; }
    // Every signal raised so far (global and entity), in order, for traces.
    [[nodiscard]] const std::vector<std::pair<std::uint32_t, EntityHandle>>& raised() const noexcept { return raised_; }
    [[nodiscard]] const std::vector<ScriptCallback>& callbacks() const noexcept { return callbacks_; }
    [[nodiscard]] std::size_t cut_scenes_started() const noexcept { return cuts_started_; }
    [[nodiscard]] const std::vector<std::string>& cut_scene_names() const noexcept { return cut_names_; }
    // Library calls the world does not model, by signature (first caller).
    [[nodiscard]] const std::map<std::string, std::size_t>& unmodelled() const noexcept { return unmodelled_; }

    // A member (bone / node) entity of `parent` named `name`, created on the
    // first request; hosts that resolve members themselves use it so member
    // handles and entity handles share one numbering.
    EntityHandle member_of(EntityHandle parent, const std::string& name);

    // Raises `signal` (a full name such as "entity::SUBDUED") on `source`
    // (0 = global) from outside the script, as an engine system would.
    void raise(const std::string& signal, EntityHandle source);
    // Animation tracks already store the signal hash used by script callbacks.
    void raise_signal(std::uint32_t signal, EntityHandle source);

    // An unloaded executable takes its allocated list with it (0x5AF780 walks
    // executable+0x4C): the entities and triggers it created, their trackers,
    // and the callbacks of its instances. Call after Vm::unload.
    void release_executable(const std::string& name);
    // The C string at a cell (%z format arguments, format_time_string).
    [[nodiscard]] std::optional<std::string> read_string(std::uint32_t address) const {
        return vm_ ? vm_->memory().read_string(address) : std::nullopt;
    }
    void clear_mission_end() noexcept { end_ = End::None; }
    void play_sound(const std::string& name) { sounds_.push_back({name}); }
    void add_glass_house(const std::string& name, int list);  // `name`: any path, as the script wrote it

    // ---- MissionHost --------------------------------------------------------
    EntityHandle hero() override { return kHero; }
    bool initialize_encounter_objects(const NativeCaller& caller) override;
    void encounter_initialization_failed() override {}
    std::optional<ScriptInstanceInfo> encounter_instance_info(const NativeCaller&) override { return instance_info_; }
    void set_instance_info(std::optional<ScriptInstanceInfo> info) { instance_info_ = std::move(info); }
    void timer_widget_set_time(float seconds) override { timer_.set_time(seconds); }
    [[nodiscard]] const TimerWidget& timer() const noexcept { return timer_; }
    // The owner loads and drops its panels with the packs that hold them.
    [[nodiscard]] ChaseMeter& chase_meter() noexcept { return chase_meter_; }
    void blackscreen_on(float seconds) override { screen_.on(seconds); }
    void blackscreen_off(float seconds) override { screen_.off(seconds); }
    std::uint32_t district(std::uint32_t name_hash) override { return name_hash; }
    void set_time_of_day(std::int32_t index) override {
        if (index >= 0 && index <= 3) time_of_day_ = index;  // 0x6640E0 accepts 0..3
    }
    void freeze_hero(bool frozen) override { hero_frozen_ = frozen; }
    EntityHandle create_entity(const NativeCaller& caller, const std::string& type_name,
                               const std::optional<std::string>& entity_name) override;
    std::uint32_t create_entity_list(const NativeCaller&) override { return next_list_++; }
    void entity_set_rel_position(const NativeCaller& caller, EntityHandle entity,
                                 const ScriptVector3& position) override;
    void destroy_entity(const NativeCaller& caller, EntityHandle entity) override;
    std::uint32_t create_cut_scene(const NativeCaller& caller, const std::string& script_name,
                                   std::uint32_t resource_name_hash) override;
    void play_cut_scene(std::uint32_t cut_scene, const std::optional<std::uint32_t>& entity_list) override;
    bool cut_scene_playing() override { return cut_playing_; }
    void end_cut_scenes() override { cut_playing_ = false; }
    void play_prerender(const std::string& movie_name) override { cut_names_.push_back(movie_name); }
    std::int32_t time_of_day() override { return time_of_day_; }
    std::int32_t crt_rand() override;
    void enable_mini_map(bool enabled) override { mini_map_ = enabled; }
    EntityHandle find_entity_by_name(std::uint32_t name_hash) override;
    // 0x65F560: two objects of their own, never "no source" (0): a script's
    // CONTROLLER_1.clear_callbacks() only drops what waits on the controller.
    std::uint32_t script_controller(int index) override { return index == 1 || index == 2 ? 0xFFFF0000u + static_cast<std::uint32_t>(index) : 0u; }
    void create_event_callback(const chuck::EventCallbackRequest& request) override;
    void raise_event(chuck::Thread& thread, std::uint32_t signal, chuck::ArgType type, chuck::Address target) override;
    void raise_all_event(chuck::Thread& thread, std::uint32_t signal) override;
    bool library_call(const NativeCaller& caller, const LibraryCall& call, std::vector<std::uint32_t>& results) override;

    // A host with a cut-scene player reports the scene finished.
    void finish_cut_scene() noexcept { cut_playing_ = false; }

private:
    void dispatch(std::uint32_t signal, EntityHandle source);
    bool thread_alive(chuck::Address instance, std::uint32_t thread) const;
    EntityHandle new_entity(WorldEntity::Kind kind);
public:
    // What an entity_list of the attached VM holds (a cut's LIST_n actors).
    [[nodiscard]] std::vector<EntityHandle> listed(std::uint32_t list) const { return vm_ ? entity_list_items(*vm_, list) : std::vector<EntityHandle>{}; }
    // V09 names the pack too: "v09_chase_pack:characters\\GMU_sable_merc\\...".
    [[nodiscard]] static std::string without_pack(const std::string& type_name) {
        const auto colon = type_name.find(':');
        return colon == std::string::npos ? type_name : type_name.substr(colon + 1);
    }
    // One of the entities the map itself places (format/placed_entities.h): the
    // same handle each time it is asked for.
    EntityHandle map_entity(std::uint32_t name_hash, const ScriptVector3& position, const ScriptVector3& facing);
    // How find_entity(str) finds what the map places: nothing, or its pose.
    struct MapPlace {
        ScriptVector3 position, facing;
        bool visible = true;
        float hit_points = 0;  // U20: of its damage_interface, 0 without one
        std::optional<ScriptVector3> up{};  // it stands crooked (S03's car in the pit)
        std::map<std::uint32_t, ScriptVector3> members{};  // a composite's, in the world
    };
    std::function<std::optional<MapPlace>(const std::string& name)> map_place;
    // 0x52FFE0, the host's: below the sea and in no dry place. Unset: only the level.
    std::function<bool(const ScriptVector3&)> under_water;
    EntityHandle find_named(const std::string& name);
    // The volumes find_trigger(str) and find_entity(str) find by name.
    void set_map_triggers(const std::vector<format::MapTrigger>& triggers);
    // Whether a trigger holds the point.
    [[nodiscard]] bool trigger_holds(EntityHandle trigger, const ScriptVector3& point) const;
private:
    ScriptVector3 position_of(EntityHandle handle) const;
    void place_child(WorldEntity& e);
    void rotate_entity(WorldEntity& e, const ScriptVector3& axis, float angle);
    void carry_children(EntityHandle parent, int depth = 0);

    chuck::Vm* vm_ = nullptr;
    std::map<std::uint32_t, std::shared_ptr<const format::MapTrigger>> map_triggers_;
    std::map<EntityHandle, WorldEntity> entities_;
    std::map<std::uint32_t, WorldTracker> trackers_;
    std::map<std::uint32_t, WorldThreatMeter> threat_meters_;
    BonePlace bone_place_;
    std::vector<std::array<float, 3>> mission_markers_;
    void step_bodies(float seconds);
    std::map<EntityHandle, polytube::Look> polytubes_;
    EntityHandle chase_camera_ = 0;
    std::vector<ScriptCallback> callbacks_;
    std::vector<std::pair<std::uint32_t, EntityHandle>> raised_;
    std::map<std::pair<std::uint32_t, EntityHandle>, float> waits_;  // timed natives: (address, this) -> elapsed
    std::optional<ScriptInstanceInfo> instance_info_;
    std::optional<ScriptVector3> hero_teleport_, hero_turn_, hero_velocity_;
    std::optional<WorldDialog> dialog_;
    std::optional<int> dialog_choice_;
    int dialog_answered_ = 2;  // 0x60DC20: a box without a choice answers 2
    std::optional<int> mission_text_;
    std::vector<WorldSound> sounds_;
    std::function<float(const std::string&)> voice_length_;
    LineSpeaker line_speaker_;
    double clock_ = 0;
    void run_voice(EntityHandle speaker, VoiceBox& box);
    [[nodiscard]] bool holds_his_tongue(EntityHandle speaker) const;  // 0x6CFD90
    EntityHandle camera_follows_ = 0;
    std::map<EntityHandle, VoiceBox> voices_;
    std::vector<WorldRumble> rumbles_;
    std::vector<WorldDecal> decals_;
    std::vector<WorldForce> forces_;
    std::map<std::uint32_t, std::string> sound_names_;  // sound_inst handle -> name
    std::set<std::uint32_t> music_sounds_;
    std::map<std::uint32_t, EntityHandle> sound_owners_;  // sound_inst::set_entity
    glass_house::Lists glass_houses_;
    std::set<std::string> packs_;
    std::map<std::string, std::size_t> unmodelled_;
    std::vector<std::string> cut_names_;
    std::map<std::uint32_t, std::string> cut_by_value_;
    MissionFade screen_;
    std::string costume_;
    CitySettings settings_;     // world/city_settings
    EntityHandle next_handle_ = 0x100, boss_ = 0, third_ = 0;
    int boss_icon_ = -1, third_icon_ = 0;
    std::optional<int> hero_health_type_;
    bool hero_on_ground_ = true;
    std::uint32_t next_list_ = 1, next_tracker_ = 1, next_callback_ = 1, next_sound_ = 1, rand_seed_ = 1;
    std::int32_t time_of_day_ = 0;
    TimerWidget timer_;
    ChaseMeter chase_meter_;
    float dialog_flavor_ = 0.0f, mission_text_flavor_ = 0.0f;
    std::size_t cuts_started_ = 0;
    bool hero_ai_reset_ = false;
    bool cut_playing_ = false, hero_frozen_ = false, mini_map_ = true, traffic_ = true;
    bool auto_close_dialogs_ = false;
    Locomotion locomotion_;
    std::map<std::pair<EntityHandle, std::string>, std::string> inode_hashes_;
    std::map<std::pair<EntityHandle, std::string>, ScriptVector3> inode_vectors_;
    std::map<std::pair<EntityHandle, std::string>, EntityHandle> inode_entities_;
    peds::Zones civilian_zones_;  // 0x96CA1C
    std::vector<Blow> blows_;
    std::vector<std::pair<std::uint32_t, float>> object_damage_;  // name, amount
    End end_ = End::None;
    friend void bind_mission_world_natives(chuck::Vm& vm, MissionWorld& world);
};

// Binds the natives the mission world answers that are not in
// engine_natives() (each only when the slot is still unbound, so a later
// port in world/mission_natives wins):
//   0:95  destroy_entity_tracker(entity_tracker) 0x677720: pop 1; the
//         tracker is unregistered from the executable (0x5A0790) and
//         destroyed (IGO+0x54, 0x63A270). Completes, pushes nothing.
//   7:13  ai_shut_up() 0x66D740: pop this; the entity's voice box stops
//         (vfunc+0x48 -> 0x6A3390 -> 0x6CD960). Completes, pushes nothing.
//         Slot: strcmp rank after ai_say_file (7:10) and
//         ai_say_sound_group (7:12), registered in that order at 0x653927..
//         0x6539BA.
//   7:214 set_inode_param_hash(str,str,str) 0x66A880: pop this + 3 strings
//         (16 bytes); writes a hash parameter on the entity's AI inode
//         (vfunc+0x48 -> 0x6A3390 -> +0x10, 0x6D6AC0). No push. Recorded in
//         inode_hashes() (no AI brain is modelled).
//   7:217 set_inode_param_vector3d(str,str,vector3d) 0x66A970: pop this +
//         2 strings + vector (0x18 bytes); same path as 7:214 ending in
//         0x6D6BE0. No push. Recorded in inode_vectors().
//   7:242 set_variant(string_hash) 0x66F320: pop this + hash (8 bytes);
//         the entity's variant set by hash (vfunc+0x2A0 -> 0x4E0920). No
//         push. Stored in WorldEntity::variant.
//   0:283 remove_civilian_info_entity(entity,num) 0x681240: pop entity +
//         num; with a valid entity, 0x6C4840 frees the civilian-info slot
//         (of 0x4B at 0x96CA1C) whose +0x1C is the entity and +0xC is
//         ftol(num) and pushes the slot index as a float (-1.0 when none);
//         an invalid entity pushes -1.0 (0xBF800000).
//   0:370 spiderman_is_jumping() 0x6792F0, 0:373 spiderman_is_on_wall()
//         0x6791B0, 0:374 spiderman_is_running() 0x6792A0, 0:377
//         spiderman_is_swinging() 0x679250: no pops; push
//         1.0 / 0.0 from the hero's locomotion state (0.0 without a hero).
// (class, slot) from the SLF_LIST class-0 ranks of their signature strings.
void bind_mission_world_natives(chuck::Vm& vm, MissionWorld& world);

}  // namespace openusm::world

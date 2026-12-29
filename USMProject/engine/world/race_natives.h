#pragma once

// N23: the script natives that the open-city script (CITY_ARENA) and the race,
// combat-tour and pursuit scripts call and that no other module binds. Only
// slots still unbound are filled, so a port elsewhere wins.
//
// Contracts VERIFIED in USM.exe (the operator() address is beside each binding
// in the .cpp). Engine effects go through CityScriptHost.

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "core/chuck_vm.h"
#include "format/placed_entities.h"
#include "world/car_fights.h"
#include "world/interaction.h"
#include "world/script_traffic.h"
#include "world/mission_world.h"
#include "world/race_widgets.h"

namespace openusm::world {

// hero locomotion controller +0x420, as 0x668AA0 / 0x668AF0 / 0x668B40 and the
// mission manager (0x5DC060, 0x5DDD80) compare it.
enum class ScriptHero : int { None = 0, SpiderMan = 1, Venom = 2, PeterParker = 3 };

// One line_info (0x5C bytes, constructor 0x48DA80): a segment and, after
// check_collision, where it hit. clear() 0x48C9D0 leaves the normal (0, 0, 1);
// a miss leaves hit_pos at the segment's end (0x52EEB4).
struct ScriptLine {
    ScriptVector3 start, end, hit_pos, hit_normal{0, 0, 1};
};

class CityScriptHost {
public:
    virtual ~CityScriptHost() = default;
    virtual ScriptHero hero_kind() = 0;
    // mission_manager::get_mission_key_po 0x5BB0D0.
    virtual std::array<float, 16> mission_key_po() = 0;
    virtual bool mission_active() = 0;    // 0x5BAF30: +0x40 != 0
    virtual bool mission_loading() = 0;   // 0x5BAF40: +0x3C != 0
    virtual bool streamer_idle() = 0;     // !0x5BB640
    virtual void unload_script() = 0;     // 0x5BB3F0
    virtual void lock_mission_manager(bool locked) = 0;  // +0xCC
    virtual void enable_tokens_of_type(int type, bool on) = 0;      // 0x50D550
    virtual int token_index_from_id(int type, int number) = 0;      // 0x51EAE0
    // spiderman_camera_enable_lookaround 0x4B3210 and enable_controls's
    // companion clear_controls 0x4735C0.
    virtual void enable_lookaround(bool on) = 0;
    virtual void clear_controls() = 0;
    virtual void open_unlockables() = 0;  // 0x54FBE0, 0x60E7C0
    virtual void dialog_lockout(float seconds) = 0;  // 0x60DBD0
    // terrain region by id (0x524030): the value scripts hold for a district.
    virtual std::uint32_t district_by_id(int id) = 0;
    // los_check 0x6813E0: false when something blocks the segment.
    virtual bool line_of_sight(const ScriptVector3& from, const ScriptVector3& to) = 0;
    // line_info::check_collision 0x52EE20: true and the hit in `line`.
    virtual bool trace_line(ScriptLine& line) = 0;
    // 0x479DA0(point, 2, 0): the height of the navigation cell of its region the
    // point is over. NATIVE: without the cells, the ground below it.
    virtual std::optional<float> walk_cell(const ScriptVector3& point) {
        ScriptLine line;
        line.start = {point.x, point.y + 2.0f, point.z};
        line.end = {point.x, point.y - 60.0f, point.z};
        return trace_line(line) ? std::optional<float>(line.hit_pos.y) : std::nullopt;
    }
    virtual bool under_water(const ScriptVector3& point) = 0;  // 0x52FFE0
    virtual void exit_water(EntityHandle) {}  // 0x682390
    // ---- city events (event_natives.h)
    virtual void set_mission_key_po(const std::array<float, 16>& po) = 0;  // 0x5BB0F0
    // The named empty entities the running event's district places on the map.
    virtual const std::vector<format::PlacedEntity>& placed_entities() = 0;
    virtual std::string mission_string(int index) = 0;  // the instance's strings (0x5BB150)
    virtual void spidey_sense(float level) = 0;         // 0x4EAD00
    // The cars of the scripts, and the camera their arrivals are placed by.
    virtual ScriptTraffic& traffic() = 0;
    virtual CarFights& car_fights() = 0;
    // The other interactions (free a cop, take a civilian in his arms): each
    // entity's interface, and a type 58 resource by its file's name.
    virtual interaction::Interface& interface_of(EntityHandle owner) = 0;
    virtual std::shared_ptr<const format::AiInteractionData> interaction_data(const std::string& file) = 0;
    virtual ScriptTraffic::CameraAxes camera_axes() = 0;
    // clear_traffic_within_radius 0x6778F0: the ambient cars there go away.
    virtual void clear_traffic(const ScriptVector3& at, float radius) = 0;
};

struct CityScriptState {
    RaceHud hud;
    std::map<std::string, float> game_info;  // game_data_meat by name (0x573AE0 / 0x575930)
    std::map<std::uint32_t, std::vector<float>> num_lists;
    std::map<std::uint32_t, ScriptLine> lines;  // create_line_info, by handle
    std::uint32_t next_line = 1;
    std::uint32_t next_list = 1;
    // set_ai_param_str values per entity (0x66A000), "NAME" -> text.
    std::map<EntityHandle, std::map<std::string, std::string>> ai_strings;
    struct Spin {  // apply_continuous_rotation 0x67B3A0
        ScriptVector3 axis;
        float speed = 0;
        bool world = false;
    };
    std::map<EntityHandle, Spin> spins;
    std::map<EntityHandle, float> expiries;  // create_time_limited_entity: seconds left
    // Ages the time-limited entities and drops state of dead ones.
    void step(MissionWorld& world, float seconds);
};

// Replaces the mission-manager slots MissionWorld answers from its own single
// script (is_mission_active, is_mission_loading, unload_script) and fills the
// unbound ones. `world`, `host` and `state` must outlive the bindings.
void bind_race_natives(chuck::Vm& vm, MissionWorld& world, CityScriptHost& host, CityScriptState& state);

// format_time_string 0x6736A0: "%d:%0.2d.%0.2d" minutes, seconds, hundredths.
[[nodiscard]] std::string format_time_string(float seconds);
// greater_than_or_equal_rounded 0x673750: whole hundredths, truncated.
[[nodiscard]] bool greater_or_equal_rounded(float a, float b) noexcept;

}  // namespace openusm::world

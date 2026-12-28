// ---------------------------------------------------------------------------
// openusm - who flies round his target: S.H.I.E.L.D.'s helicopters and
// jetpacks (state graphs chopper_follow and jetpack_follow)
//
// VERIFIED, graph (V09_CHASE123_PACK, HOT_PURSUIT_SABLE_PACK, type 55):
//   acquire_target -> choose_best_position (1 s, then goes on) ->
//   goto_position (3 s at most) -> acquire_target.
// VERIFIED, USM.exe:
//   0x6F3880: the lowest height is the larger of chopper_min_height and the
//     target's y + min_y; the highest is max_y - min_y over it.
//   0x713AC0: the side he likes is drawn again every upd_arnd_target_min *
//     (0.75 + rand / 2) seconds.
//   0x713E50: at min + (max - min) * (0.25 + rand / 2) metres on the plan he
//     tries three places 120 degrees apart, turned up to 30 degrees from that
//     side (0x713C70), round where the target will be in predict_time seconds;
//     the nearest to his side with a clear line to the target wins, and one
//     nearer than 30 m must be in his own sight too (0x714149).
//   0x7142D0 -> 0x48C560: the speed goes from speed_min at goto_radius to
//     speed at brake_radius.
//   0x714830: out of the camera's sight he comes back behind it, at half
//     chopper_teleport_xz_dist.
//   The parameters are those of the BASE_AI resources in the packs.
//   0x7144D0: he may shoot chopper_min_time_between_attack after the last
//     time, from chopper_min_dist_xz_attack to _max_ on the plan and with his
//     height over the target between chopper_min_dist_y_attack and _max_.
//   Graph: goto_position --to_state_on_ranged--> that test -> prepare_ranged_
//     fly_attack -> a state with 0.3 s to succeed -> use_weapon_fly (0x10E,
//     one chain of his combo table) -> acquire_target.
//   The chain is one move whose clip (sblcptr_shoot*) has one ATTACK at frame
//     4 of 30 per second: one shot of his weapon (copter_minigun).
// INFERENCE: he teleports after teleport_time_min seconds beyond that distance
// on the plan (0x726D13, 0x726D8D); he faces his target.
// VERIFIED: he gathers speed, brakes, turns and sinks as the movement of his
// fly_state does (class 0x1EF, world/flight_motion), with the numbers of each
// one's ALS (PCPACK_DIRECTORY); the moves of his guns keep the class's own.
// INFERENCE: those states succeed once he looks at his target with nothing of
// the map between them.
// ---------------------------------------------------------------------------
#pragma once

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "world/combo_system.h"
#include "world/enemy_ai.h"
#include "world/flight_motion.h"
#include "world/mission_world.h"

namespace openusm::world {

struct ChopperProfile {
    float speed, speed_min, brake_radius, goto_radius, predict_time, around_time, min_height;
    float min_y, max_y, min_xz, max_xz, teleport_xz, teleport_time;
    float attack_every, attack_min_xz, attack_max_xz, attack_min_y, attack_max_y;
    flight::Params weight;  // of fly_state
    float turn_rate;
};
// By the kind of entity: the Sable helicopter, her airlift, the jetpack agent.
[[nodiscard]] const ChopperProfile* chopper_profile(const std::string& type_name) noexcept;
// get_ai_param_float(str) 0x669BC0: what the script wrote, else the resource's.
[[nodiscard]] std::optional<float> chopper_param(const WorldEntity& entity, const std::string& name) noexcept;
// 0x7144D0. `since`: seconds since he last shot; `over`: his height over him.
[[nodiscard]] bool chopper_may_attack(const ChopperProfile& profile, float since, float plan, float over) noexcept;
// His combo table, team and weapon: enough to fire it (no animation machine).
[[nodiscard]] std::optional<ai::EnemyProfile> load_flight_weapon(const std::uint8_t* pack, std::size_t size,
                                                                 const format::PcPackDirectory& directory, std::uint32_t entity);
[[nodiscard]] float chopper_speed_at(const ChopperProfile& profile, float distance) noexcept;

class ChopperPilots {
public:
    // The camera's place and direction; without it he returns behind the hero.
    struct View {
        ScriptVector3 position, forward;
    };
    // Whether nothing of the map stands between two points; open when unset.
    using Clear = std::function<bool(const ScriptVector3& from, const ScriptVector3& to)>;
    void step(MissionWorld& world, float seconds, const Clear& clear, const std::optional<View>& view, combo::RetailRand& rand);
    [[nodiscard]] static bool flies(const WorldEntity& entity) noexcept;
    [[nodiscard]] std::optional<ScriptVector3> goal_of(EntityHandle entity) const;
    // His attack's clip is playing.
    [[nodiscard]] bool attacks(EntityHandle entity) const {
        const auto found = pilots_.find(entity);
        return found != pilots_.end() && found->second.shooting >= 0;
    }
    // Who fired his weapon since the last call.
    [[nodiscard]] std::vector<EntityHandle> take_shots() { return std::exchange(shots_, {}); }
    // Whether the move that fires it still runs: his minigun shoots until its end.
    [[nodiscard]] bool firing(EntityHandle entity) const;

private:
    struct Pilot {
        ScriptVector3 side{0, 0, 1};
        std::optional<flight::Motion> flight;
        std::optional<ScriptVector3> goal;
        float side_time = 0, goal_time = 0, away = 0;
        float since_shot = 1e9f, shooting = -1;  // seconds; the clip's time, -1 when he does not
    };
    std::vector<EntityHandle> shots_;
    std::map<EntityHandle, Pilot> pilots_;
    std::optional<ScriptVector3> last_target_;
    ScriptVector3 target_velocity_{};
};

}  // namespace openusm::world

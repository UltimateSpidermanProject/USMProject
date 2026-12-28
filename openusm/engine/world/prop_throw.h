#pragma once

// State 0xB9, THROW_PROPS: Rhino's police cars (S03), the Beetle's bombs and
// devices (S05). What to throw stands in the action of a path_graph node.
//
// VERIFIED (activate 0x6AA5E0, frame 0x6B2890, one throw 0x6AA790):
//  * the node is the one he is heading for when that has an action, else the
//    last one; num_to_throw (1 when absent) and stop_to_throw come from its
//    first parameter block, Als_Category ("Throw_Prop" when absent) too;
//  * each ATTACK or ANIM_ACTION of the clip throws once for every block:
//    prop_name, or prop_name2 once something has been thrown (prop_name again
//    where the block has no second one). The state ends when the machine has
//    left the category and num_to_throw props are gone;
//  * use_prop_physics 1: gravity factor 2.5 (physical_interface +0xD0). With
//    Throw_at_ent it lands beside that entity, up to Throw_max_radius (5 m)
//    away, over an apex at the higher of both ends (0x4BDCB0); else it leaves
//    at `velocity` (10) m/s along
//      (right sin xz + forward cos xz) (1 - sin y) + up sin y;
//  * use_prop_physics 0: from his own place to Throw_target_loc1 / _loc2 (or
//    the entity) in 0.5 s, the "Grenade_Throw" action;
//  * snap_prop_to_actor of the state (1 when absent) puts a prop with physics
//    in his place first: Rhino's graph says 0, the cars fly from where they are.
// INFERENCE: the 0.5 s flight is a parabola under plain gravity; and a prop
// rests where it meets the floor (retail: rigid bodies that go on tumbling).

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "format/path_graph.h"
#include "world/combo_system.h"
#include "world/mission_world.h"

namespace openusm::world {

inline constexpr float kThrownPropGravity = 2.5f;  // times 9.8
inline constexpr float kPlacedThrowTime = 0.5f;    // 0x3F000000 at 0x6AAAB0

struct PropThrow {
    std::string prop, second;  // prop_name, prop_name2
    std::string at_entity;     // Throw_at_ent
    std::string at_rest;       // Thrown_ent_at_rest_script
    std::array<std::optional<std::array<float, 3>>, 2> place;  // Throw_target_loc1, _loc2
    bool physics = false;
    float radius = 5.0f, xz_angle = 0.0f, y_angle = 0.0f, velocity = 10.0f;
    // The prop of the throw number `thrown` (from 0).
    [[nodiscard]] const std::string& name(int thrown) const noexcept { return thrown < 1 || second.empty() ? prop : second; }
};
struct ThrowPlan {
    std::uint32_t category = 0;  // of the thrower's machine
    int count = 1;
    bool stops = false;
    std::vector<PropThrow> throws;  // one per parameter block
};
// nullopt when the node has no action that names a prop.
[[nodiscard]] std::optional<ThrowPlan> read_throw_plan(const format::PathGraph::Node& node);

// The velocity of a throw without a target.
[[nodiscard]] ScriptVector3 free_throw_velocity(const PropThrow& data, const ScriptVector3& forward) noexcept;

// The props in the air. They are entities of the mission's world.
class ThrownProps {
public:
    // One throw of `data`, the number `thrown` of its state. False when the
    // world has no such prop.
    bool start(MissionWorld& world, const PropThrow& data, int thrown, bool snap, const ScriptVector3& self,
               const ScriptVector3& forward, combo::RetailRand& rand);
    // Moves them; `floor(at)` answers the height under a point, if any.
    void step(MissionWorld& world, float seconds, const std::function<std::optional<float>(const ScriptVector3&)>& floor);
    [[nodiscard]] std::size_t flying() const noexcept { return props_.size(); }
    [[nodiscard]] bool flies(EntityHandle entity) const { return props_.count(entity) != 0; }

private:
    struct Prop {
        ScriptVector3 velocity{};
        float gravity = 9.8f;
        std::optional<float> time;  // left, of a placed throw
        ScriptVector3 end{};
        std::string at_rest, owner;
        float age = 0.0f;
    };
    std::map<EntityHandle, Prop> props_;
};

}  // namespace openusm::world

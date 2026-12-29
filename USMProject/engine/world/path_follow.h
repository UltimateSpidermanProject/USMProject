#pragma once

// A character that follows a path_graph: Johnny Storm's races, and the bosses
// who run or fly from the hero in V07, S03, S05, S06, S07, S11 and V10.
//
// Provenance (USM.exe; VERIFIED unless marked):
//  * PATH_GRAPH inode 0x6CEC10: without a current node, the node numbered by
//    PATH_GRAPH_START_NODE (0x5C7890), else the nearest one (0x5D9010). Then,
//    each time one is reached, a random edge of the current node that does not
//    lead back to the previous one (0x5DAFC0); none left ends the path.
//  * state fly_path 0x6CF160 hands the node to the "flight_layer" goto with
//    the obstacle search off (+0x67 = 0): a straight line (0x6A8E0B). It
//    arrives inside default_goto_radius (0x68B9A0) of the node.
//  * 0x6A7E90 gives the flight animation the unit direction and
//    default_goto_speed; a set_inode_param_float replaces the actor's value.
//  * The two defaults of johnny_storm's own data (resource type 56) are 35 m/s
//    and 5 m.
//  * going_to_patrol_node (0x18B, Rhino's 0xD0, Venom's 0x1B1) takes the speed
//    and the radius of the arrival from goto_speed / goto_radius of the node,
//    then of the state, then of the actor (0x6D0D70, 0x6D0E90); without any,
//    default_goto_speed / _radius or 4 m/s and 1.5 m (0x937D44, 0x937D48).
//  * a node's action is a state he enters on arrival. wait_for_player and
//    wait_for_tam (0x35, frame 0x71F330) hold him until every parameter of the
//    node equals his AI parameter of that name (player_here, tam_completed);
//    the script writes those.
//  * a node can name a function of the mission's script (its closing string):
//    V07 stop_me and turn_on_win, the races' create_fire and race0_finish. All
//    110 of the game exist, without arguments. INFERENCE: it starts on arrival.
//  * who flies with `weight` gathers speed, brakes and comes round as the
//    movement of his Fly clip does (world/flight_motion). INFERENCE: the others
//    go straight from node to node, at exactly that speed, turned at once.

#include <array>
#include <cstddef>
#include <functional>
#include <optional>

#include "format/path_graph.h"
#include "world/flight_motion.h"
#include "world/mission_natives.h"

namespace openusm::world {

inline constexpr float kFlightGotoSpeed = 35.0f, kFlightGotoRadius = 5.0f;

class PathFollower {
public:
    // `random(n)` answers 0..n-1; the first edge when unset.
    PathFollower(format::PathGraph graph, int start_node, std::function<std::size_t(std::size_t)> random = {});

    float speed = kFlightGotoSpeed, radius = kFlightGotoRadius;
    std::optional<flight::Params> weight;  // of his Fly category

    // What the action of the node he is at says: go on, stay, or leave the
    // machine (the state EMPTY, which has no way out). Every node lets him
    // pass when unset.
    enum class Verdict { Go, Stay, Leave };
    std::function<Verdict(const format::PathGraph::Node&)> at_node;
    // Once on each arrival, before at_node.
    std::function<void(const format::PathGraph::Node&)> on_arrival;
    // A leap towards the node he is heading for, or nullopt to run on.
    struct Leap {
        ScriptVector3 velocity{};
        float gravity = 9.8f, time = 0.0f;  // m/s2; until he lands
    };
    std::function<std::optional<Leap>(const ScriptVector3& from, const std::array<float, 3>& node)> leap;

    // Moves `position` along the path; the unit direction moved (zero while
    // he waits), or nullopt once the path is over or he left the machine.
    std::optional<ScriptVector3> step(ScriptVector3& position, float seconds);
    [[nodiscard]] bool done() const noexcept { return done_; }
    [[nodiscard]] bool left() const noexcept { return left_; }
    [[nodiscard]] bool waiting() const noexcept { return waiting_; }
    [[nodiscard]] bool leaping() const noexcept { return air_.has_value(); }
    // The machine runs again: past the node where he left it (0x70C756).
    // A script can explicitly change the start of the same graph before
    // re-entering the machine (V10 @358c, @362e).
    void resume(int requested_start = -1);
    // cancel_all_velocity (0x4CEDA0): a flight starts again from rest.
    void halt() noexcept { flying_ = false; }
    [[nodiscard]] std::optional<std::size_t> node() const noexcept { return node_; }
    // Where that node is; nullopt without one.
    [[nodiscard]] std::optional<std::array<float, 3>> place() const {
        return node_ ? std::optional(graph_.nodes[*node_].position) : std::nullopt;
    }
    // request at the last step, before the 0x1FE motion filters it.
    struct FlightRequest { flight::Vec3 direction; float speed; };
    [[nodiscard]] const std::optional<FlightRequest>& flight_request() const noexcept { return request_; }
    // The action that counts (0x6AA6A1): of the node he is heading for when it
    // has one, else of the last one. Null without either.
    [[nodiscard]] const format::PathGraph::Node* action_node() const noexcept;
    // Where this leg started, null on the way to the first node; asked by a
    // `leap`, which is called once a frame: true on its first one.
    [[nodiscard]] const format::PathGraph::Node* left_node() const noexcept {
        return previous_ ? &graph_.nodes[*previous_] : nullptr;
    }
    [[nodiscard]] bool fresh_leg() const noexcept { return fresh_leg_; }

private:
    void next();
    format::PathGraph graph_;
    std::function<std::size_t(std::size_t)> random_;
    int start_ = -1;
    std::optional<std::size_t> node_, previous_;
    bool done_ = false, left_ = false, waiting_ = false, arrived_ = false, fresh_leg_ = false;
    std::optional<Leap> air_;
    ScriptVector3 fly(ScriptVector3& position, const std::optional<flight::Vec3>& way, float pace, float seconds);
    flight::Motion flight_;
    std::optional<FlightRequest> request_;  // read-only by the animation controller
    bool flying_ = false;
};

}  // namespace openusm::world

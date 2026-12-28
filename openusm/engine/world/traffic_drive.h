// Ambient traffic lane following, ported from the retail traffic AI.
//
// Retail (USM.exe) drives a traffic car as a GOTO to one point at a time:
//   * on a lane the target is lane node[i] (state machine 0x6D2A00, state 3
//     advances i and calls 0x6DA3B0, which only stores the target at +0x14C);
//   * at the lane end the junction turn is chosen (0x6D21E0 -> 0x5D65F0) and
//     the target becomes node[0] of the chosen lane (state 10, 0x6D2AA2);
//   * on arrival the car switches lane and targets node[1] (0x6C7400).
// So the authored path is the lane polylines joined by straight connectors
// from a lane's last node to the next lane's first node. Nothing else
// (no curve, no look-ahead lane search) exists in that state machine.
//
// What is ported here is that path, the junction turn choice and the desired
// speed rule of 0x6D4C40. traffic_motion.h handles the ambient
// throttle, braking and steering calculations. The follower below still
// keeps the car on the authored path.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>

#include "format/pc_scene.h"

namespace openusm::world {

// Reference point = position + 2 * forward (0x6D4CB0: the matrix forward row
// is doubled and added to the position row). VERIFIED.
inline constexpr float kTrafficNoseOffset = 2.0f;
// Desired speed = speed scale * 20 (0x6D4DFC, constant 0x889854). The scale
// (+0x1B8) is 1.0 for a fresh car (0x6D662B). VERIFIED; m/s is INFERENCE.
inline constexpr float kTrafficCruisePerScale = 20.0f;
inline constexpr float kTrafficDefaultSpeedScale = 1.0f;
// Crossing a junction on a turn (state 10, turn != straight): scale * 15
// (0x6D4EAB, 0x8A5A68). VERIFIED.
inline constexpr float kTrafficTurnPerScale = 15.0f;
// Lane flag 0x800 multiplies the desired speed by 0.65 (0x6D4EEF, 0x8899B4). VERIFIED.
inline constexpr std::uint16_t kTrafficLaneFlagSlow = 0x0800;
inline constexpr float kTrafficSlowLaneFactor = 0.65f;
// Near the target (radius max(10, 2 * speed): 0x6D4F44, 0x871D34 * 0x871BD4 * 10):
// a middle node gives 0.5 on 0x800 lanes else 0.75 (0x6D4FE7); the last node gives
// 0.22 for a red signal (0x6D5012, 0x8A5D50), else 0.75 straight / 0.5 turn
// (0x6D50DA, 0x87EA34 / 0x870D44). VERIFIED. The 0.25 / 0.33 branches behind
// 0x6BCCA0 / 0x6BCCF0 are UNKNOWN predicates and are never taken here.
inline constexpr float kTrafficSlowRadiusMin = 10.0f;
inline constexpr float kTrafficSlowRadiusPerSpeed = 2.0f;
inline constexpr float kTrafficMiddleNodeFactor = 0.75f;
inline constexpr float kTrafficMiddleNodeSlowLaneFactor = 0.5f;
inline constexpr float kTrafficRedSignalFactor = 0.22f;
inline constexpr float kTrafficStraightApproachFactor = 0.75f;
inline constexpr float kTrafficTurnApproachFactor = 0.5f;

// Junction turn codes returned by 0x5D65F0: the chosen road is the current road
// index plus this offset, modulo 4 (0x5D5F6F). Which side is left is UNKNOWN.
enum class TrafficTurn : int { none = 0, minus_one = -1, plus_one = 1, plus_two = 2 };

// Who waits for whom to enter a junction (0x5C9710, asked by 0x6C7DB0 with the
// counters of byte +0x15): turn +1 needs it empty, -1 and +2 only wait for a
// +1 and for a place among the seven of their own turn (three bits each,
// 0x5C9755 / 0x5C9733). NATIVE: a car without a turn waits as a +1.
inline constexpr int kTrafficTurnPlaces = 7;
struct TrafficJunctionUse {
    int minus_one = 0, plus_one = 0, plus_two = 0;
    constexpr void enter(TrafficTurn turn) noexcept {
        ++(turn == TrafficTurn::minus_one ? minus_one : turn == TrafficTurn::plus_two ? plus_two : plus_one);
    }
};
[[nodiscard]] constexpr bool traffic_turn_waits(TrafficTurn mine, const TrafficJunctionUse& inside) noexcept {
    if (inside.plus_one) return true;
    if (mine == TrafficTurn::minus_one) return inside.minus_one >= kTrafficTurnPlaces;
    if (mine == TrafficTurn::plus_two) return inside.plus_two >= kTrafficTurnPlaces;
    return inside.minus_one || inside.plus_two;
}
// It does not enter either while the last car of the lane it goes to is this
// near to its first node (0x5D5EE0 -> 0x5D3790: 1.0 * 10.0).
inline constexpr float kTrafficLaneRoom = 10.0f;

struct TrafficTurnWeights {
    float minus_one = 0, plus_two = 0, plus_one = 0;
};

// Junction weights of 0x5D65F0 for an ambient car (force argument 0, pushed
// at 0x6D2342). VERIFIED structure:
//   * base weights 0.1 for -1 and +1, 0.2 doubled for +2 (0x5D6725 / 0x5D6766
//     + fadd st,st / 0x5D67A2);
//   * lane flag bit 6 forbids +1, bit 7 forbids -1, bit 8 forbids +2;
//   * a road scores 0 unless its flag byte +0x16 has bit 3 (vehicle lanes leave
//     by it, 0x5D62B1; equals "has a vehicle leaving lane" on all 1716 records);
//   * case 1 (the road's combined lane list starts with a vehicle lane,
//     0x5D6680): +1 and +2 compete and -1 is only a fallback when both are 0;
//     case 2: -1 and +2 compete and +1 is the fallback (0x5D67C7..0x5D68AC).
// These are the base weights; `traffic_random_weights` gives the ones drawn.
[[nodiscard]] TrafficTurnWeights traffic_junction_weights(
    const format::PcTrafficGraph& graph, std::size_t lane) noexcept;

// The per-road call 0x5D5F40, branch 0x5D627D (its flag is 1 for every car
// that follows nobody). VERIFIED: an open road weighs (base + rand01) * k, k =
// 0.1 (0x5D642A) for a +1 or -1 road whose lane goes against or across the
// incoming one (dot of the two lanes' first-to-last vectors < 0.2, 0x5D6407)
// and starts more than 20 m away (400, 0x5D641D), else 1; +2 is then doubled.
inline constexpr float kTrafficWideTurnDot = 0.2f;
inline constexpr float kTrafficWideTurnDistance2 = 400.0f;
inline constexpr float kTrafficWideTurnFactor = 0.1f;
[[nodiscard]] TrafficTurnWeights traffic_random_weights(
    const format::PcTrafficGraph& graph, std::size_t lane, const std::function<int()>& rand15);

// The same call in mode 4, for a car a script drives (0x6D22C6): an open road
// weighs (cos(first segment of its first car lane, way to the goal) + 1) / 2
// (0x5D657E), * 0.01 when `busy` says its entry is taken (0x5D5EE0), * 1.5 when
// the road that lane ends on has more than one lane leaving it (0x5D65CD). The
// lane's no-turn bits are not read (sixth argument 1).
inline constexpr float kTrafficBusyLaneFactor = 0.01f;
inline constexpr float kTrafficWideRoadFactor = 1.5f;
[[nodiscard]] TrafficTurnWeights traffic_goal_weights(
    const format::PcTrafficGraph& graph, std::size_t lane, const format::PcWorldPoint& goal,
    const std::function<bool(std::size_t)>& busy = {});

// Weighted draw of 0x5D6997: r = rand * 0x38000100 * sum; r <= +2 picks +2,
// r <= +2 + -1 picks -1, otherwise +1; an all-zero sum is none. VERIFIED.
[[nodiscard]] TrafficTurn choose_traffic_turn(const TrafficTurnWeights& weights, int rand15) noexcept;

// Lane taken in the chosen road: its leaving list entry at the incoming lane's
// slot, clamped to the list (0x5C0190 slot -> 0x5C1420). INFERENCE: the slot
// arithmetic inside 0x5C1420 is not decoded. Returns nullopt when the road has
// no vehicle lane leaving it.
[[nodiscard]] std::optional<std::size_t> traffic_next_lane(
    const format::PcTrafficGraph& graph, std::size_t lane, TrafficTurn turn) noexcept;

// Full junction decision: weights (one rand per open road), draw (only when
// the sum is positive: the rand call at 0x5D69B8 sits after the sum test),
// lane pick.
struct TrafficJunctionChoice {
    TrafficTurn turn = TrafficTurn::none;
    std::optional<std::size_t> lane;
};
[[nodiscard]] TrafficJunctionChoice choose_traffic_junction(
    const format::PcTrafficGraph& graph, std::size_t lane, const std::function<int()>& rand15);

// The point a car heads for in the middle of a turn (0x6D2789, state 10; the
// next lane's node[0] is state 11, 0x6D2AA2). VERIFIED: none for a +2 turn
// (0x6D276E) nor when that node is within 10 m (0x6D2868); else where the
// lines of the two lanes meet, if that is within 50 m of the lane end
// (0x6D28EE), at 1 / (wheelbase^2 * 25/128) of the way there (0x6D2924), so a
// long car turns in earlier. 0x6BC560 leaves the meeting point 0.5 m off along
// each axis (it still rounds like the integer routine it comes from).
// INFERENCE: never past the meeting point; a wheelbase under 2.26 m would go.
inline constexpr float kTrafficNearTurn = 10.0f;
inline constexpr float kTrafficCornerReach = 50.0f;
inline constexpr float kTrafficCornerPerWheelbase2 = 0.1953125f;
[[nodiscard]] std::optional<format::PcWorldPoint> traffic_turn_corner(
    const format::PcTrafficGraph& graph, std::size_t lane, TrafficTurn turn, std::size_t next, float wheelbase) noexcept;

struct TrafficSpeedInput {
    float speed_scale = kTrafficDefaultSpeedScale;
    std::uint16_t lane_flags = 0;
    bool crossing = false;           // state 10: heading for the next lane's node[0]
    TrafficTurn turn = TrafficTurn::none;
    bool target_is_last_node = false;
    float target_distance = 0;       // nose to target, horizontal
    float current_speed = 0;
    // 0x6D5009 asks 0x5C18F0, which is `xor al,al; ret 4` in the retail PC
    // binary (all six callers are direct calls). VERIFIED always false; the
    // 0.22 branch is kept only to document it.
    bool red_signal = false;
    // N28: [car +0x1C4] == 0 (ambient driving; the ctor writes 0 at 0x6CCF16,
    // INFERENCE for "ambient"). Only then are the two signal predicates read.
    bool ambient = true;
    bool signal_not_green = false;   // 0x6BCCA0 for the car's road group
    bool signal_yellow = false;      // 0x6BCCF0 (after a false 0x6BCCA0: only in state 0)
    bool waiting = false;            // state 8 or 9: desired speed 0 (0x6D5144)
};
[[nodiscard]] float traffic_desired_speed(const TrafficSpeedInput& input) noexcept;

// N28 approach to a signal (0x6D501E..0x6D50D8), last lane node inside the
// slow radius: not green -> speed * 0.25 (0x87E6F0); brake limit -0.66
// (0xBF28F5C3) when 0.5 * radius > distance and -1.0 when also 0.25 * radius
// > distance with current speed > 10 (0x871D34). Yellow -> speed * 0.33
// (0x891380), -0.66 under 0.5 * radius. The brake limit starts at -0.33
// (0x6D4C65: 0xBEA8F5C3) for an ambient car. VERIFIED; the limit is the
// lower bound in traffic_pedal (0x6D51F5 scales it by the speed scale)
// when PC uses the nearby branch (0x6D540F).
inline constexpr float kTrafficSignalSlowFactor = 0.25f;
inline constexpr float kTrafficSignalYellowFactor = 0.33f;
inline constexpr float kTrafficDefaultBrakeLimit = -0.33f;
inline constexpr float kTrafficSignalBrake = -0.66f;
inline constexpr float kTrafficSignalHardBrake = -1.0f;
inline constexpr float kTrafficSignalHardBrakeSpeed = 10.0f;
struct TrafficSpeedCommand {
    float desired = 0;
    float brake_limit = kTrafficDefaultBrakeLimit;
};
[[nodiscard]] TrafficSpeedCommand traffic_speed_command(const TrafficSpeedInput& input) noexcept;

// A car bound to the authored path. `lane`/`node` is the GOTO target of the
// retail state machine; `crossing` is state 10 (target = next lane node[0]).
struct TrafficFollower {
    std::size_t lane = 0;
    std::size_t node = 1;
    bool crossing = false;
    std::optional<std::size_t> next_lane;
    TrafficTurn turn = TrafficTurn::none;
    bool decided = false;
    // State 9 (0x6D2A70): no turn is allowed at this lane end, so the car waits
    // on its last node and retries the choice every update (0x6D24A0 ->
    // 0x6D21E0). It is never removed by this code.
    bool stopped = false;
    // N28: set by the caller every update: the car's road group is not green
    // (0x6BCCA0) and the car is ambient. At the lane end with a chosen turn
    // the retail junction entry 0x6D24A0 then releases its occupancy and
    // enters state 8 (0x6D2647..0x6D26A1); state 8/9 retry 0x6D24A0 every
    // update (0x6D2A86), so the car waits on its last node until green.
    bool hold_at_signal = false;
    bool waiting_signal = false;     // currently held on the lane end by a signal
    float progress = 0;              // metres from the current segment start
    float wheelbase = 0;             // for traffic_turn_corner; 0 cuts straight across
    std::optional<format::PcWorldPoint> corner;  // of this crossing
};

[[nodiscard]] format::PcWorldPoint traffic_segment_start(
    const format::PcTrafficGraph& graph, const TrafficFollower& car) noexcept;
[[nodiscard]] format::PcWorldPoint traffic_segment_end(
    const format::PcTrafficGraph& graph, const TrafficFollower& car) noexcept;
[[nodiscard]] format::PcWorldPoint traffic_position(
    const format::PcTrafficGraph& graph, const TrafficFollower& car) noexcept;
// Point `ahead` metres further along the path (used to aim the body like the
// retail nose point; INFERENCE for a kinematic car).
[[nodiscard]] format::PcWorldPoint traffic_point_ahead(
    const format::PcTrafficGraph& graph, const TrafficFollower& car, float ahead) noexcept;

// Start on `lane` at its first segment.
[[nodiscard]] TrafficFollower start_traffic_follower(std::size_t lane, float progress = 0) noexcept;

// Advance `distance` metres along the path. `next_rand` supplies the retail
// 15-bit rand for each junction decision. Returns false once the car has
// stopped at a dead end or is waiting at a signal (waiting_signal).
template <typename Rand>
bool advance_traffic_follower(const format::PcTrafficGraph& graph, TrafficFollower& car,
                              float distance, Rand&& next_rand);

// Implementation detail shared by the template.
[[nodiscard]] bool traffic_has_turn(const format::PcTrafficGraph& graph, std::size_t lane) noexcept;
void traffic_decide_if_needed(const format::PcTrafficGraph& graph, TrafficFollower& car,
                              const std::function<int()>& rand15);
void traffic_begin_crossing(const format::PcTrafficGraph& graph, TrafficFollower& car) noexcept;
bool traffic_step_segment(const format::PcTrafficGraph& graph, TrafficFollower& car) noexcept;
float traffic_segment_length(const format::PcTrafficGraph& graph, const TrafficFollower& car) noexcept;

template <typename Rand>
bool advance_traffic_follower(const format::PcTrafficGraph& graph, TrafficFollower& car,
                              float distance, Rand&& next_rand) {
    if (car.waiting_signal) {
        if (car.hold_at_signal) return false;
        car.waiting_signal = false;
        traffic_begin_crossing(graph, car);
    }
    if (car.stopped) {
        car.decided = false;
        traffic_decide_if_needed(graph, car, next_rand);
        if (!car.next_lane) return false;
        car.stopped = false;
        if (car.hold_at_signal) {        // the retry 0x6D24A0 reaches 0x6D2647 too
            car.waiting_signal = true;
            return false;
        }
        traffic_begin_crossing(graph, car);
    }
    // Retail decides the junction turn while still on the lane, as soon as no
    // decision is pending (0x6D4F95 -> 0x6D21E0 whenever +0x17C == 0).
    if (!car.decided && !car.crossing) {
        traffic_decide_if_needed(graph, car, next_rand);
    }
    car.progress += distance;
    for (int guard = 0; guard < 64; ++guard) {
        const float length = traffic_segment_length(graph, car);
        if (car.progress < length) return true;
        car.progress -= length;
        if (!traffic_step_segment(graph, car)) {
            car.progress = traffic_segment_length(graph, car);
            return false;
        }
        if (!car.decided && !car.crossing) {
            traffic_decide_if_needed(graph, car, next_rand);
        }
    }
    return true;
}

} // namespace openusm::world

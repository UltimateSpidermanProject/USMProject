#include "world/traffic_drive.h"

#include <algorithm>
#include <cmath>

namespace openusm::world {

namespace {

using format::PcTrafficGraph;
using format::PcWorldPoint;

float distance3(const PcWorldPoint& a, const PcWorldPoint& b) noexcept {
    const float x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
    return std::sqrt(x * x + y * y + z * z);
}

PcWorldPoint lerp(const PcWorldPoint& a, const PcWorldPoint& b, float t) noexcept {
    return {a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t};
}

std::size_t road_offset(std::size_t road, TrafficTurn turn) noexcept {
    // 0x5D5F6F: index >= 4 wraps with & 3, a negative index becomes 3.
    return (road + 4u + static_cast<std::size_t>(static_cast<int>(turn) + 4)) & 3u;
}

} // namespace

namespace {

// The case logic of 0x5D65F0 over any per-road weight. `ignore_bans` = its
// sixth argument.
template <typename Road>
TrafficTurnWeights weigh_roads(const PcTrafficGraph& graph, std::size_t lane, bool ignore_bans, Road&& road) {
    TrafficTurnWeights weights;
    if (lane >= graph.lanes.size()) return weights;
    const auto& from = graph.lanes[lane];
    if (!from.end_intersection || *from.end_intersection >= graph.junctions.size()) return weights;
    const auto& junction = graph.junctions[*from.end_intersection];
    // 0x5D5FA0 / 0x5D62AE: weight 0 unless the road flag byte +0x16 has the bit
    // of the lane's type: bit 2 for a car lane (lane flag 2), bit 3 for a sidewalk.
    const auto open = [&](TrafficTurn turn) {
        return (junction.road_flags[road_offset(from.end_road, turn)] & 0x04u) != 0;
    };
    const auto weigh = [&](TrafficTurn turn, unsigned ban, float base) {
        return (ignore_bans || !(from.flags & ban)) && open(turn) ? road(turn, base) : 0.0f;
    };
    const auto minus = [&] { return weigh(TrafficTurn::minus_one, 0x0080u, 0.1f); };
    const auto plus = [&] { return weigh(TrafficTurn::plus_one, 0x0040u, 0.1f); };
    if (junction.vehicle_first[from.end_road]) {
        // Case 1 (0x5D68B1): +1 and +2; -1 only if max(+2, +1) <= 0 (0x5D694E).
        weights.plus_one = plus();
        weights.plus_two = 2.0f * weigh(TrafficTurn::plus_two, 0x0100u, 0.2f);
        if (!(std::max(weights.plus_two, weights.plus_one) > 0.0f)) weights.minus_one = minus();
    } else {
        // Case 2 (0x5D67C7): -1 and +2; +1 only if max(+2, -1) <= 0 (0x5D685B).
        weights.minus_one = minus();
        weights.plus_two = 2.0f * weigh(TrafficTurn::plus_two, 0x0100u, 0.2f);
        if (!(std::max(weights.plus_two, weights.minus_one) > 0.0f)) weights.plus_one = plus();
    }
    return weights;
}

PcWorldPoint minus3(const PcWorldPoint& a, const PcWorldPoint& b) noexcept {
    return {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
}
float dot3(const PcWorldPoint& a, const PcWorldPoint& b) noexcept {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

} // namespace

TrafficTurnWeights traffic_junction_weights(const PcTrafficGraph& graph, std::size_t lane) noexcept {
    return weigh_roads(graph, lane, false, [](TrafficTurn, float base) { return base; });
}

TrafficTurnWeights traffic_random_weights(const PcTrafficGraph& graph, std::size_t lane,
                                          const std::function<int()>& rand15) {
    return weigh_roads(graph, lane, false, [&](TrafficTurn turn, float base) {
        float factor = 1.0f;
        const auto next = turn == TrafficTurn::plus_two ? std::nullopt : traffic_next_lane(graph, lane, turn);
        if (next && !graph.lanes[*next].nodes.empty() && !graph.lanes[lane].nodes.empty()) {
            const auto& in = graph.lanes[lane].nodes;
            const auto& out = graph.lanes[*next].nodes;
            const auto gap = minus3(in.back(), out.front());
            if (dot3(minus3(in.back(), in.front()), minus3(out.back(), out.front())) < kTrafficWideTurnDot &&
                dot3(gap, gap) > kTrafficWideTurnDistance2)
                factor = kTrafficWideTurnFactor;
        }
        return (static_cast<float>(rand15()) * 3.0518509447574615e-05f + base) * factor;  // 0x5D6443
    });
}

TrafficTurnWeights traffic_goal_weights(const PcTrafficGraph& graph, std::size_t lane, const PcWorldPoint& goal,
                                        const std::function<bool(std::size_t)>& busy) {
    return weigh_roads(graph, lane, true, [&](TrafficTurn turn, float) {
        const auto& from = graph.lanes[lane];
        const auto& leaving = graph.junctions[*from.end_intersection].leaving[road_offset(from.end_road, turn)];
        if (leaving.empty()) return 0.0f;
        const auto first = leaving.front();
        const auto& to = graph.lanes[first];
        if (to.nodes.size() < 2) return 0.0f;
        const auto way = minus3(to.nodes[1], to.nodes[0]), want = minus3(goal, to.nodes[0]);
        const float size = std::sqrt(dot3(way, way) * dot3(want, want));
        float weight = ((size > 0 ? dot3(way, want) / size : 0.0f) + 1.0f) * 0.5f;
        if (busy && busy(first)) weight *= kTrafficBusyLaneFactor;
        if (to.end_intersection && *to.end_intersection < graph.junctions.size() &&
            graph.junctions[*to.end_intersection].leaving[to.end_road].size() > 1)
            weight *= kTrafficWideRoadFactor;
        return weight;
    });
}

bool traffic_has_turn(const PcTrafficGraph& graph, std::size_t lane) noexcept {
    const auto w = traffic_junction_weights(graph, lane);
    return w.minus_one + w.plus_two + w.plus_one > 0.0f;
}

TrafficTurn choose_traffic_turn(const TrafficTurnWeights& weights, int rand15) noexcept {
    const float sum = weights.plus_two + weights.plus_one + weights.minus_one;
    if (!(sum > 0.0f)) return TrafficTurn::none;                  // 0x5D69B2
    // 0x5D69C6: fild rand ; fmul 0x87E690 (3.0518509e-05) ; fmul sum.
    const float r = static_cast<float>(rand15) * 3.0518509447574615e-05f * sum;
    if (r <= weights.plus_two) return TrafficTurn::plus_two;      // 0x5D69D9
    if (r <= weights.plus_two + weights.minus_one) return TrafficTurn::minus_one;  // 0x5D6A07
    return TrafficTurn::plus_one;
}

std::optional<std::size_t> traffic_next_lane(const PcTrafficGraph& graph, std::size_t lane,
                                             TrafficTurn turn) noexcept {
    if (lane >= graph.lanes.size() || turn == TrafficTurn::none) return std::nullopt;
    const auto& from = graph.lanes[lane];
    if (!from.end_intersection || *from.end_intersection >= graph.junctions.size()) return std::nullopt;
    const auto& junction = graph.junctions[*from.end_intersection];
    const auto& leaving = junction.leaving[road_offset(from.end_road, turn)];
    if (leaving.empty()) return std::nullopt;
    return leaving[std::min<std::size_t>(from.end_slot, leaving.size() - 1)];
}

TrafficJunctionChoice choose_traffic_junction(const PcTrafficGraph& graph, std::size_t lane,
                                              const std::function<int()>& rand15) {
    TrafficJunctionChoice choice;
    if (lane >= graph.lanes.size()) return choice;
    const auto weights = traffic_random_weights(graph, lane, rand15);
    if (!(weights.plus_two + weights.plus_one + weights.minus_one > 0.0f)) return choice;
    choice.turn = choose_traffic_turn(weights, rand15());
    choice.lane = traffic_next_lane(graph, lane, choice.turn);
    return choice;
}

std::optional<PcWorldPoint> traffic_turn_corner(const PcTrafficGraph& graph, std::size_t lane, TrafficTurn turn,
                                                std::size_t next, float wheelbase) noexcept {
    if (turn == TrafficTurn::plus_two || lane >= graph.lanes.size() || next >= graph.lanes.size()) return std::nullopt;
    const auto &from = graph.lanes[lane].nodes, &to = graph.lanes[next].nodes;
    if (from.size() < 2 || to.size() < 2 || wheelbase <= 0.0f) return std::nullopt;
    const auto &a = from[from.size() - 2], &b = from.back(), &c = to[0], &d = to[1];
    if (std::hypot(b[0] - c[0], b[2] - c[2]) < kTrafficNearTurn) return std::nullopt;
    const float abx = b[0] - a[0], abz = b[2] - a[2], cdx = d[0] - c[0], cdz = d[2] - c[2];
    const float cross = abx * cdz - abz * cdx;
    if (std::abs(cross) < 1e-4f) return std::nullopt;
    const float along = ((a[2] - c[2]) * cdx - (a[0] - c[0]) * cdz) / cross;
    const auto rounded = [](float part) { return part + (part >= 0.0f ? 0.5f : -0.5f); };
    const float dx = a[0] + rounded(along * abx) - b[0], dz = a[2] + rounded(along * abz) - b[2];
    if (dx * dx + dz * dz >= kTrafficCornerReach * kTrafficCornerReach) return std::nullopt;
    const float part = std::min(1.0f, 1.0f / (wheelbase * wheelbase * kTrafficCornerPerWheelbase2));
    return PcWorldPoint{b[0] + dx * part, b[1] + (a[1] - b[1]) * part, b[2] + dz * part};
}

TrafficSpeedCommand traffic_speed_command(const TrafficSpeedInput& in) noexcept {
    TrafficSpeedCommand out;
    float speed = in.speed_scale * kTrafficCruisePerScale;               // 0x6D4DFC
    if (in.crossing && in.turn != TrafficTurn::plus_two)
        speed = in.speed_scale * kTrafficTurnPerScale;                   // 0x6D4EAB
    if (in.lane_flags & kTrafficLaneFlagSlow) speed *= kTrafficSlowLaneFactor;  // 0x6D4EEF
    const float radius = std::max(kTrafficSlowRadiusMin, kTrafficSlowRadiusPerSpeed * in.current_speed);
    // 0x6D4FB1: fcomp / test ah,5 / jp -> taken only for distance < radius.
    if (!in.crossing && in.target_distance < radius) {
        if (!in.target_is_last_node) {
            speed *= (in.lane_flags & kTrafficLaneFlagSlow) ? kTrafficMiddleNodeSlowLaneFactor
                                                             : kTrafficMiddleNodeFactor;
        } else if (in.red_signal) {
            speed *= kTrafficRedSignalFactor;                            // 0x6D5016
            if (radius * 0.5f > in.target_distance) out.brake_limit = kTrafficSignalBrake;
            if (radius * 0.25f > in.target_distance && in.current_speed > kTrafficSignalHardBrakeSpeed)
                out.brake_limit = kTrafficSignalHardBrake;               // shares 0x6D5041..0x6D508E
        } else if (in.ambient && in.signal_not_green) {
            speed *= kTrafficSignalSlowFactor;                           // 0x6D503B
            if (radius * 0.5f > in.target_distance) out.brake_limit = kTrafficSignalBrake;  // 0x6D505A
            if (radius * 0.25f > in.target_distance && in.current_speed > kTrafficSignalHardBrakeSpeed)
                out.brake_limit = kTrafficSignalHardBrake;               // 0x6D508E
        } else if (in.ambient && in.signal_yellow) {
            speed *= kTrafficSignalYellowFactor;                         // 0x6D50B1
            if (radius * 0.5f > in.target_distance) out.brake_limit = kTrafficSignalBrake;  // 0x6D50D0
        } else {
            speed *= in.turn == TrafficTurn::plus_two ? kTrafficStraightApproachFactor
                                                      : kTrafficTurnApproachFactor;
        }
    }
    if (in.waiting) speed = 0;                                           // 0x6D5144..0x6D5154
    out.desired = speed;
    return out;
}

float traffic_desired_speed(const TrafficSpeedInput& in) noexcept {
    return traffic_speed_command(in).desired;
}

TrafficFollower start_traffic_follower(std::size_t lane, float progress) noexcept {
    TrafficFollower car;
    car.lane = lane;
    car.node = 1;
    car.progress = progress;
    return car;
}

PcWorldPoint traffic_segment_start(const PcTrafficGraph& graph, const TrafficFollower& car) noexcept {
    const auto& nodes = graph.lanes[car.lane].nodes;
    if (car.crossing) return nodes.back();
    return nodes[std::min(car.node, nodes.size()) - (car.node == 0 ? 0 : 1)];
}

PcWorldPoint traffic_segment_end(const PcTrafficGraph& graph, const TrafficFollower& car) noexcept {
    const auto& nodes = graph.lanes[car.lane].nodes;
    if (car.crossing) return graph.lanes[*car.next_lane].nodes.front();
    return nodes[std::min(car.node, nodes.size() - 1)];
}

float traffic_segment_length(const PcTrafficGraph& graph, const TrafficFollower& car) noexcept {
    const auto a = traffic_segment_start(graph, car), b = traffic_segment_end(graph, car);
    return car.crossing && car.corner ? distance3(a, *car.corner) + distance3(*car.corner, b) : distance3(a, b);
}

PcWorldPoint traffic_position(const PcTrafficGraph& graph, const TrafficFollower& car) noexcept {
    auto a = traffic_segment_start(graph, car), b = traffic_segment_end(graph, car);
    float progress = car.progress;
    if (car.crossing && car.corner) {
        const float first = distance3(a, *car.corner);
        if (progress < first) b = *car.corner;
        else a = *car.corner, progress -= first;
    }
    const float length = distance3(a, b);
    return length > 0 ? lerp(a, b, std::clamp(progress / length, 0.0f, 1.0f)) : a;
}

void traffic_decide_if_needed(const PcTrafficGraph& graph, TrafficFollower& car,
                              const std::function<int()>& rand15) {
    if (car.decided || car.crossing) return;
    const auto choice = choose_traffic_junction(graph, car.lane, rand15);
    car.turn = choice.turn;
    car.next_lane = choice.lane;
    car.decided = true;
}

void traffic_begin_crossing(const PcTrafficGraph& graph, TrafficFollower& car) noexcept {
    car.crossing = true;
    car.progress = 0;
    car.corner = traffic_turn_corner(graph, car.lane, car.turn, *car.next_lane, car.wheelbase);
}

bool traffic_step_segment(const PcTrafficGraph& graph, TrafficFollower& car) noexcept {
    if (car.crossing) {
        // 0x6C7400: switch lane, target node[1] (0x6C75D4).
        car.lane = *car.next_lane;
        car.node = 1;
        car.crossing = false;
        car.next_lane.reset();
        car.corner.reset();
        car.turn = TrafficTurn::none;
        car.decided = false;
        return true;
    }
    if (car.node + 1 < graph.lanes[car.lane].nodes.size()) {
        ++car.node;                                   // state 3: ++(+0x168)
        return true;
    }
    if (car.next_lane) {
        if (car.hold_at_signal) {                     // N28: 0x6D2647 -> state 8
            car.waiting_signal = true;
            return false;
        }
        traffic_begin_crossing(graph, car);
        return true;
    }
    car.stopped = true;
    return false;
}

PcWorldPoint traffic_point_ahead(const PcTrafficGraph& graph, const TrafficFollower& car,
                                 float ahead) noexcept {
    TrafficFollower probe = car;
    float remaining = ahead + probe.progress;
    for (int guard = 0; guard < 64; ++guard) {
        const float length = traffic_segment_length(graph, probe);
        if (remaining <= length) break;
        const bool needs_decision = !probe.decided && !probe.crossing;
        const bool at_lane_end = !probe.crossing && probe.node + 1 >= graph.lanes[probe.lane].nodes.size();
        if (needs_decision && at_lane_end) { remaining = length; break; }
        TrafficFollower next = probe;
        if (!traffic_step_segment(graph, next)) { remaining = length; break; }
        remaining -= length;
        probe = next;
        if (!probe.crossing && !probe.decided) {
            // Beyond the decided junction: stop at the next lane's first segment.
            remaining = std::min(remaining, traffic_segment_length(graph, probe));
            probe.progress = remaining;
            return traffic_position(graph, probe);
        }
    }
    probe.progress = remaining;
    return traffic_position(graph, probe);
}

} // namespace openusm::world

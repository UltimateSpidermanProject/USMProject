#include "world/script_traffic.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <queue>
#include <utility>

namespace openusm::world {

namespace {

using format::PcTrafficGraph;
using format::PcWorldPoint;

ScriptVector3 vec(const PcWorldPoint& p) noexcept { return {p[0], p[1], p[2]}; }

float flat2(const ScriptVector3& a, const ScriptVector3& b) noexcept {
    return (a.x - b.x) * (a.x - b.x) + (a.z - b.z) * (a.z - b.z);
}

float length_of(const format::PcTrafficLane& lane) noexcept {
    float total = 0;
    for (std::size_t i = 1; i < lane.nodes.size(); ++i)
        total += std::sqrt(flat2(vec(lane.nodes[i - 1]), vec(lane.nodes[i])));
    return total;
}

constexpr std::array kTurns{TrafficTurn::minus_one, TrafficTurn::plus_one, TrafficTurn::plus_two};

}  // namespace

float script_car_speed(float speed_scale, std::uint16_t lane_flags, bool crossing, TrafficTurn turn,
                       bool near_end) noexcept {
    const bool turning = turn != TrafficTurn::plus_two;
    float desired = speed_scale * (crossing && turning ? kTrafficTurnPerScale : kTrafficCruisePerScale);
    if (lane_flags & kTrafficLaneFlagSlow) desired *= kTrafficSlowLaneFactor;
    if (!crossing && near_end && turning) desired *= kScriptCarTurnFactor;  // 0x6D50F0
    return desired * kScriptCarSpeedFactor;
}

std::vector<std::size_t> traffic_route(const PcTrafficGraph& graph, std::size_t from, std::size_t to) {
    const auto count = graph.lanes.size();
    if (from >= count || to >= count) return {};
    constexpr float kFar = std::numeric_limits<float>::max();
    std::vector<float> cost(count, kFar);
    std::vector<std::size_t> back(count, count);
    using Item = std::pair<float, std::size_t>;
    std::priority_queue<Item, std::vector<Item>, std::greater<>> open;
    cost[from] = 0;
    open.push({0.0f, from});
    while (!open.empty()) {
        const auto [spent, lane] = open.top();
        open.pop();
        if (spent > cost[lane]) continue;
        if (lane == to) break;
        for (const auto turn : kTurns) {
            const auto next = traffic_next_lane(graph, lane, turn);
            if (!next) continue;
            const float total = spent + length_of(graph.lanes[*next]);
            if (total >= cost[*next]) continue;
            cost[*next] = total;
            back[*next] = lane;
            open.push({total, *next});
        }
    }
    if (cost[to] == kFar) return {};
    std::vector<std::size_t> route{to};
    while (route.back() != from) route.push_back(back[route.back()]);
    std::reverse(route.begin(), route.end());
    return route;
}

void ScriptTraffic::set_graph(const PcTrafficGraph* graph) {
    graph_ = graph;
    for (auto& [handle, car] : cars_) {
        const bool on_lane = car.path.has_value();
        car.path.reset();
        car.route.clear();
        if (!on_lane) continue;
        if (const auto at = closest_lane(car.position)) {
            car.path = start_traffic_follower(at->lane, at->progress);
            car.path->node = at->node;
            if (car.goal) plan_route(car, *car.goal);
        }
    }
}

ScriptCar* ScriptTraffic::car(EntityHandle handle) {
    const auto it = cars_.find(handle);
    return it == cars_.end() ? nullptr : &it->second;
}

void ScriptTraffic::add(EntityHandle handle, const ScriptVector3& position, const ScriptVector3& facing) {
    auto [it, fresh] = cars_.try_emplace(handle);
    auto& car = it->second;
    if (fresh) {
        car.position = position;
        car.facing = facing;
    }
    car.recycled = car.stealable = false;  // 0x6C8653, 0x6C8661
}

void ScriptTraffic::remove(EntityHandle handle) {
    auto* car = this->car(handle);
    if (!car) return;
    car->stopped = true;
    car->speed = 0;
    car->recycled = false;
}

void ScriptTraffic::set_value(EntityHandle handle, int what, float value) {
    auto* car = this->car(handle);
    if (!car) return;
    const bool on = value > kScriptCarFlag;
    const int whole = static_cast<int>(value);
    switch (what) {
    case 0: car->hit_points = car->whole = static_cast<float>(whole); break;
    case 1: car->speed_scale = value; break;
    // 0x6BCE20 leaves either state for the saved one.
    case 2:
        car->stopped = on;
        if (!on) car->disabled = false;
        break;
    case 3:
        if (on) {
            // 0x6BCD40: state 12, with a random side in [-1, 1].
            if (!car->disabled) car->swerve_side = static_cast<float>(std::rand() & 0x7FFF) / 16384.0f - 1.0f;
            car->disabled = true;
        } else {
            car->disabled = car->stopped = false;
        }
        break;
    case 4: car->type = whole; break;
    case 5: car->stealable = on; break;
    case 6: car->flag_3d = on; break;
    case 7:
        if (car->swerve == 0 && !car->stopped && !car->disabled && car->path && !car->path->crossing) {
            car->swerve = static_cast<int>(value * 8.0f);
            car->swerve_side = -car->swerve_side;
        }
        break;
    case 8: car->stop_flags = whole & 0xFF; break;
    case 9: car->recycled = on; break;
    case 10: car->front = whole; break;
    case 11: car->rear = whole; break;
    case 12: car->body = whole; break;
    default: break;
    }
}

bool ScriptTraffic::damage(EntityHandle handle, float amount, std::optional<int> node_side) {
    auto* car = this->car(handle);
    if (!car || !(car->hit_points > 0.0f)) return false;
    car->hit_points = std::max(0.0f, car->hit_points - amount);
    if (node_side) {
        ++car->node_blows;
        car->node_side = *node_side;
    }
    if (car->hit_points > 0.0f) return false;
    car->disabled = true;
    return true;
}

float ScriptTraffic::value(EntityHandle handle, int what) const {
    const auto it = cars_.find(handle);
    if (it == cars_.end()) return 0.0f;
    const auto& car = it->second;
    const auto flag = [](bool on) { return on ? 1.0f : 0.0f; };
    switch (what) {
    case 0: return static_cast<float>(static_cast<int>(car.hit_points));
    case 1: return car.speed_scale;
    case 2: return flag(car.stopped);
    case 3: return flag(car.disabled && !car.stopped);
    case 4: return static_cast<float>(car.type);
    case 5: return flag(car.stealable);
    case 6: return flag(car.flag_3d);
    case 7: return static_cast<float>(car.swerve);
    case 8: return static_cast<float>(car.stop_flags);
    case 9: return flag(car.recycled);
    case 10: return static_cast<float>(car.front);
    case 11: return static_cast<float>(car.rear);
    default: return 0.0f;
    }
}

std::optional<ScriptTraffic::LanePoint> ScriptTraffic::closest_lane(const ScriptVector3& to) const {
    if (!graph_) return std::nullopt;
    std::optional<LanePoint> best;
    float nearest = std::numeric_limits<float>::max();
    for (std::size_t lane = 0; lane < graph_->lanes.size(); ++lane) {
        const auto& nodes = graph_->lanes[lane].nodes;
        for (std::size_t i = 1; i < nodes.size(); ++i) {
            const auto a = vec(nodes[i - 1]), b = vec(nodes[i]);
            const float dx = b.x - a.x, dy = b.y - a.y, dz = b.z - a.z;
            const float squared = dx * dx + dz * dz;
            if (squared < 1e-6f) continue;
            const float t = std::clamp(((to.x - a.x) * dx + (to.z - a.z) * dz) / squared, 0.0f, 1.0f);
            const ScriptVector3 at{a.x + dx * t, a.y + dy * t, a.z + dz * t};
            const float away = flat2(at, to);
            if (away >= nearest) continue;
            nearest = away;
            const float length = std::sqrt(squared + dy * dy);
            best = LanePoint{lane, i, t * length, at, {dx / length, dy / length, dz / length}};
        }
    }
    return best;
}

void ScriptTraffic::put_on_lane(ScriptCar& car, const LanePoint& at) {
    car.position = at.position;
    car.facing = at.facing;
    car.path = start_traffic_follower(at.lane, at.progress);
    car.path->node = at.node;
    car.route.clear();
}

void ScriptTraffic::plan_route(ScriptCar& car, const ScriptVector3& to) {
    car.route.clear();
    if (!graph_ || !car.path) return;
    const auto end = closest_lane(to);
    if (!end) return;
    // The lane the car is on, or the one it is crossing to.
    const auto from = car.path->crossing && car.path->next_lane ? *car.path->next_lane : car.path->lane;
    car.route = traffic_route(*graph_, from, end->lane);
    if (!car.route.empty()) car.route.erase(car.route.begin());
    if (!car.path->crossing) {
        car.path->decided = false;  // +0x17C = 0: chosen again
        car.path->next_lane.reset();
        car.path->turn = TrafficTurn::none;
    }
}

void ScriptTraffic::come_on_camera(EntityHandle handle, const ScriptVector3& from, const ScriptVector3& to,
                                   float radius) {
    auto* car = this->car(handle);
    const auto start = closest_lane(from);
    if (!car || !start) return;  // 0x6C8425: without a region it does nothing
    car->recycled = false;
    put_on_lane(*car, *start);
    car->goal = to;
    car->goal_radius2 = radius * radius;
    car->follows = 0;
    plan_route(*car, to);
}

void ScriptTraffic::spawn_near(EntityHandle handle, const ScriptVector3& at) {
    const auto lane = closest_lane(at);
    const auto point = lane ? lane->position : at;
    come_on_camera(handle, point, point, kScriptCarComeRadius);
}

void ScriptTraffic::spawn_away_from(EntityHandle handle, const ScriptVector3& from, float distance,
                                    const CameraAxes& camera) {
    const auto shifted = [&](const ScriptVector3& axis, float sign) {
        return ScriptVector3{from.x + axis.x * distance * sign, from.y + axis.y * distance * sign,
                             from.z + axis.z * distance * sign};
    };
    std::optional<LanePoint> chosen;
    for (const auto& [axis, sign] : {std::pair{camera.z, -1.0f}, {camera.x, -1.0f}, {camera.x, 1.0f}, {camera.z, 1.0f}}) {
        const auto lane = closest_lane(shifted(axis, sign));
        if (!lane) return;
        const float away = std::sqrt(flat2(lane->position, from));
        if (away < distance * 0.5f || away > distance * 2.0f) continue;
        chosen = lane;
        break;
    }
    if (!chosen) chosen = closest_lane(shifted(camera.z, -1.0f));  // 0x6D32CB: the last one, unchecked
    if (chosen) come_on_camera(handle, chosen->position, chosen->position, kScriptCarComeRadius);
}

void ScriptTraffic::go_to(EntityHandle handle, const ScriptVector3& to, float radius) {
    auto* car = this->car(handle);
    if (!car) return;
    car->goal = to;
    car->goal_radius2 = radius * radius;
    if (!car->path)
        if (const auto at = closest_lane(car->position)) put_on_lane(*car, *at);
    plan_route(*car, to);
}

void ScriptTraffic::follow(EntityHandle handle, EntityHandle target, float distance) {
    auto* car = this->car(handle);
    if (!car) return;
    car->follows = target;
    car->goal_radius2 = distance * distance;
    car->route.clear();
}

std::vector<EntityHandle> ScriptTraffic::advance(float seconds, const World& world) {
    std::vector<EntityHandle> finished;
    if (!graph_) return finished;
    const auto rand15 = [&world] { return world.rand15 ? world.rand15() : std::rand() & 0x7FFF; };
    for (auto& [handle, car] : cars_) {
        if (!car.path) continue;
        auto& path = *car.path;
        if (car.follows && world.place) {
            const auto place = world.place(car.follows);
            if (!place) car.follows = 0;
            else if (car.route.empty()) {
                // 0x6D22BC: the choice follows the target at each junction.
                if (!path.crossing && !path.decided) plan_route(car, *place);
            }
        }
        if (path.stopped) path.decided = false;  // state 9 asks again every update
        // The junction: the route's next lane, else the ambient draw.
        if (!path.crossing && !path.decided && !car.route.empty()) {
            for (const auto turn : kTurns) {
                if (traffic_next_lane(*graph_, path.lane, turn) != car.route.front()) continue;
                path.next_lane = car.route.front();
                path.turn = turn;
                path.decided = true;
                car.route.erase(car.route.begin());
                break;
            }
            if (!path.decided) car.route.clear();
        }
        if (!path.crossing && !path.decided && car.type != static_cast<int>(ScriptCarType::Parked)) {
            const auto goal = car.goal.value_or(ScriptVector3{kScriptCarNowhere, kScriptCarNowhere, kScriptCarNowhere});
            const auto weights = traffic_goal_weights(*graph_, path.lane, {goal.x, goal.y, goal.z});
            const bool any = weights.minus_one + weights.plus_one + weights.plus_two > 0.0f;
            path.turn = any ? choose_traffic_turn(weights, rand15()) : TrafficTurn::none;
            path.next_lane = traffic_next_lane(*graph_, path.lane, path.turn);
            path.decided = true;
        }
        if (path.stopped && path.next_lane) {
            path.stopped = false;
            path.crossing = true;
            path.progress = 0;
        }
        const auto& lane = graph_->lanes[path.lane];
        const auto here = traffic_position(*graph_, path);
        const auto nose = traffic_point_ahead(*graph_, path, kTrafficNoseOffset);
        const auto end = traffic_segment_end(*graph_, path);
        float desired = 0;
        const bool held = car.stopped || car.type == static_cast<int>(ScriptCarType::Parked);
        if (!held && !car.disabled && !(world.blocked && world.blocked(handle, car))) {
            const float slow = std::max(kTrafficSlowRadiusMin, kTrafficSlowRadiusPerSpeed * car.speed);
            const bool near_end = path.node + 1 >= lane.nodes.size() && flat2(vec(end), vec(nose)) < slow * slow;
            if (car.type == static_cast<int>(ScriptCarType::Ambient)) {
                TrafficSpeedInput input;
                input.speed_scale = car.speed_scale;
                input.lane_flags = lane.flags;
                input.crossing = path.crossing;
                input.turn = path.turn;
                input.target_is_last_node = path.node + 1 >= lane.nodes.size();
                input.target_distance = std::sqrt(flat2(vec(end), vec(nose)));
                input.current_speed = car.speed;
                desired = traffic_desired_speed(input);
            } else {
                desired = script_car_speed(car.speed_scale, lane.flags, path.crossing, path.turn, near_end);
            }
        }
        // UNKNOWN: the physics that reach it; the ambient cars' native rate,
        // scaled for a getaway by its throttle limit (0.5 against 0.33).
        const float rate = 3.5f * (car.type == static_cast<int>(ScriptCarType::Getaway) ? 0.5f / 0.33f : 1.0f);
        const float brake = car.stopped || car.disabled ? rate * 2.0f : rate;
        car.speed = desired > car.speed ? std::min(desired, car.speed + rate * seconds)
                                        : std::max(desired, car.speed - brake * seconds);
        const float travel = car.speed * seconds;
        if (travel > 0) {
            const auto lane_before = path.lane;
            if (!path.stopped && !advance_traffic_follower(*graph_, path, travel, rand15)) car.speed = 0;
            if (path.lane != lane_before && !path.crossing) {
                // The follower drew an ambient turn for the new lane; the
                // orders choose it here next frame.
                path.decided = false;
                path.next_lane.reset();
                path.turn = TrafficTurn::none;
            }
            car.wheel_travel += travel;
        }
        const auto at = travel > 0 ? traffic_position(*graph_, path) : here;
        const auto ahead = traffic_point_ahead(*graph_, path, kTrafficNoseOffset);
        car.position = vec(at);
        const float dx = ahead[0] - at[0], dy = ahead[1] - at[1], dz = ahead[2] - at[2];
        const float size = std::sqrt(dx * dx + dy * dy + dz * dz);
        if (size > 0.05f) car.facing = {dx / size, dy / size, dz / size};
        if (car.swerve > 0) --car.swerve;
        // 0x6D4F0E: not while crossing.
        if (car.goal && !path.crossing && flat2(vec(ahead), *car.goal) < car.goal_radius2) {
            car.goal.reset();
            car.route.clear();
            if (car.stop_flags & 1) finished.push_back(handle);
            if (car.stop_flags & 8) car.disabled = true;
            else if (car.stop_flags & 2) car.stopped = true;
        }
    }
    return finished;
}

void drive_script_cars(MissionWorld& world, ScriptTraffic& cars, float seconds,
                       const std::function<bool(EntityHandle, const ScriptCar&)>& blocked) {
    std::vector<EntityHandle> gone;
    for (const auto& [handle, car] : cars.cars())
        if (!world.entity(handle)) gone.push_back(handle);
    for (const auto handle : gone) cars.erase(handle);
    ScriptTraffic::World around;
    around.blocked = blocked;
    around.place = [&world](EntityHandle handle) -> std::optional<ScriptVector3> {
        const auto* e = world.entity(handle);
        return e ? std::optional(e->position) : std::nullopt;
    };
    const auto finished = cars.advance(seconds, around);
    for (const auto& [handle, car] : cars.cars()) {
        auto* e = world.entity(handle);
        if (!e || !car.path) continue;  // a parked one stays where the script put it
        e->position = car.position;
        e->facing = car.facing;
    }
    for (const auto handle : finished) world.raise("entity::FINISHED_TRAFFIC_GOTO", handle);
}

}  // namespace openusm::world

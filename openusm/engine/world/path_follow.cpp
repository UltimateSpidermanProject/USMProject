#include "world/path_follow.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

#include "core/retail_string_hash.h"

namespace openusm::world {
namespace {
float distance_squared(const std::array<float, 3>& n, const ScriptVector3& p) {
    const float x = n[0] - p.x, y = n[1] - p.y, z = n[2] - p.z;
    return x * x + y * y + z * z;
}
}  // namespace

PathFollower::PathFollower(format::PathGraph graph, int start_node, std::function<std::size_t(std::size_t)> random)
    : graph_(std::move(graph)), random_(std::move(random)), start_(start_node), done_(graph_.nodes.empty()) {}

void PathFollower::next() {
    std::vector<std::size_t> ways;
    for (const auto index : graph_.nodes[*node_].edges) {
        const auto& edge = graph_.edges[index];
        const auto a = static_cast<std::size_t>(edge.a), b = static_cast<std::size_t>(edge.b);
        const auto other = a == *node_ ? b : a;
        if (edge.closed == (a == *node_ ? 0 : 1)) continue;  // one-way: 0x5D8D54
        if (!previous_ || other != *previous_) ways.push_back(other);
    }
    if (ways.empty()) {
        done_ = true;
        return;
    }
    previous_ = node_;
    arrived_ = false;
    fresh_leg_ = true;
    // 0x5DB0E3: the first way goes in, each later one with the chance of one in
    // those already in, and 0x5DB155 draws among them evenly. Of two the first
    // is taken three times in four. (A node_weight would replace that chance,
    // 0x5DB0BD; no graph of the packs has one.)
    std::vector<std::size_t> drawn;
    for (const auto way : ways)
        if (drawn.empty() || !random_ || static_cast<float>(random_(32768)) * 3.05185094e-05f <= 1.0f / static_cast<float>(drawn.size() + 1))
            drawn.push_back(way);
    node_ = drawn[drawn.size() > 1 && random_ ? random_(drawn.size()) % drawn.size() : 0];
}

const format::PathGraph::Node* PathFollower::action_node() const noexcept {
    if (node_ && graph_.nodes[*node_].action) return &graph_.nodes[*node_];
    return previous_ && graph_.nodes[*previous_].action ? &graph_.nodes[*previous_] : nullptr;
}

void PathFollower::resume(int requested_start) {
    // V10 stage2_check_attack and move_on_my_own choose the next index
    // explicitly, even if the flying actor coasted outside the wait radius.
    // Keep the flight speed and direction: no cancel_all_velocity was issued.
    if (requested_start >= 0 && static_cast<std::size_t>(requested_start) < graph_.nodes.size()) {
        node_ = static_cast<std::size_t>(requested_start);
        previous_.reset();
        air_.reset();
        arrived_ = waiting_ = left_ = done_ = false;
        fresh_leg_ = true;
        return;
    }
    // The machine starts again at the choice of a node (0x6CEC18 keeps the one
    // he is at): V10's Beetle leaves the wait_for_player he attacked from.
    const bool stood = std::exchange(waiting_, false);
    if ((!std::exchange(left_, false) && !stood) || !node_ || done_) return;
    next();
}

ScriptVector3 PathFollower::fly(ScriptVector3& position, const std::optional<flight::Vec3>& way, float pace, float seconds) {
    if (!std::exchange(flying_, true)) flight_.start(way.value_or(flight::Vec3{0.0f, 0.0f, 1.0f}));
    request_ = FlightRequest{way.value_or(flight::Vec3{}), pace};  // presentation only
    flight_.step(*weight, way, pace, way, seconds);
    const auto v = flight_.velocity();
    position = {position.x + v[0] * seconds, position.y + v[1] * seconds, position.z + v[2] * seconds};
    const auto& look = flight_.facing();
    return {look[0], look[1], look[2]};
}

std::optional<ScriptVector3> PathFollower::step(ScriptVector3& position, float seconds) {
    request_.reset();  // no previous demand on a completed route or an unweighted leg
    if (done_ || left_) return std::nullopt;
    if (air_) {
        const float dt = std::min(seconds, air_->time);
        auto& v = air_->velocity;
        position = {position.x + v.x * dt, position.y + v.y * dt - 0.5f * air_->gravity * dt * dt, position.z + v.z * dt};
        v.y -= air_->gravity * dt;
        air_->time -= dt;
        const float flat = std::sqrt(v.x * v.x + v.z * v.z);
        const ScriptVector3 unit = flat > 1e-4f ? ScriptVector3{v.x / flat, 0.0f, v.z / flat} : ScriptVector3{};
        if (air_->time <= 0.0f) air_.reset();
        return unit;
    }
    if (!node_) {
        if (start_ >= 0 && static_cast<std::size_t>(start_) < graph_.nodes.size()) {
            node_ = static_cast<std::size_t>(start_);
        } else {
            node_ = 0;
            for (std::size_t i = 1; i < graph_.nodes.size(); ++i)
                if (distance_squared(graph_.nodes[i].position, position) <
                    distance_squared(graph_.nodes[*node_].position, position))
                    node_ = i;
        }
    }
    static const std::uint32_t kSpeed = retail_hash("goto_speed"), kRadius = retail_hash("goto_radius");
    const auto of_node = [this](std::uint32_t name, float otherwise) {
        const auto* param = graph_.nodes[*node_].find(name);
        return param && param->type == 0 && param->number() > 0.0f ? param->number() : otherwise;
    };
    const float reach = of_node(kRadius, radius);
    waiting_ = false;
    // 0x71F330: wait_for_player / wait_for_tam are states entered on
    // arrival. Inertia can carry an actor outside the radius while braking.
    // Keep polling the node action until it lets him leave or resume() runs.
    if (arrived_ || distance_squared(graph_.nodes[*node_].position, position) < reach * reach) {
        const auto& here = graph_.nodes[*node_];
        if (!std::exchange(arrived_, true) && on_arrival) on_arrival(here);
        const auto verdict = here.action && at_node ? at_node(here) : Verdict::Go;
        if (verdict == Verdict::Stay) {
            waiting_ = true;
            return weight ? fly(position, std::nullopt, 0.0f, seconds) : ScriptVector3{};
        }
        if (verdict == Verdict::Leave) {
            left_ = true;
            return std::nullopt;
        }
        next();
        if (done_) return std::nullopt;
    }
    const auto& to = graph_.nodes[*node_].position;
    if (leap) {
        air_ = leap(position, to);
        fresh_leg_ = false;
        if (air_ && air_->time > 0.0f) return step(position, seconds);
    }
    air_.reset();
    const ScriptVector3 d{to[0] - position.x, to[1] - position.y, to[2] - position.z};
    const float length = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
    if (length <= 0.0f) return ScriptVector3{};
    const ScriptVector3 unit{d.x / length, d.y / length, d.z / length};
    if (weight) return fly(position, flight::Vec3{unit.x, unit.y, unit.z}, of_node(kSpeed, speed), seconds);
    const float move = std::min(length, of_node(kSpeed, speed) * seconds);
    position = {position.x + unit.x * move, position.y + unit.y * move, position.z + unit.z * move};
    return unit;
}

}  // namespace openusm::world

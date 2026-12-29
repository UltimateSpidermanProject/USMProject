#include "world/boss_jump.h"

#include <algorithm>
#include <cmath>

#include "core/retail_string_hash.h"

namespace openusm::world::ai {

namespace {
float flat(const JumpPoint& a, const JumpPoint& b) noexcept { return std::hypot(a[0] - b[0], a[2] - b[2]); }
float reach(const JumpPoint& a, const JumpPoint& b) noexcept {
    return std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
}
JumpArc over(const JumpPoint& from, const JumpPoint& to, float vertical, float gravity, float time) noexcept {
    const float t = std::max(time, 1e-3f);
    return {{(to[0] - from[0]) / t, vertical, (to[2] - from[2]) / t}, gravity, t};
}
}  // namespace

float jump_ramp(float x0, float y0, float x1, float y1, float x) noexcept {
    return y0 + (y1 - y0) * std::clamp((x - x0) / (x1 - x0), 0.0f, 1.0f);
}

JumpArc arc_by_time(const JumpPoint& from, const JumpPoint& to, float height, float time) noexcept {
    const float vertical = 2.0f * height / (time * 0.5f);              // 0x4BDB50 over half the time
    const float gravity = 2.0f * vertical / time * (1.0f / kJumpGravity);  // 0x4BDB80, 0x8A795C
    return over(from, to, vertical, gravity, time);
}

JumpArc arc_by_apex(const JumpPoint& from, const JumpPoint& to, float apex, float gravity) noexcept {
    const float g = kJumpGravity * gravity;
    const float vertical = std::sqrt(std::max(0.0f, 2.0f * g * (apex - from[1])));
    const float time = std::sqrt(std::max(0.0f, (apex - to[1]) / (0.5f * g))) + vertical / g;
    return over(from, to, vertical, gravity, time);
}

JumpArc arc_by_height(const JumpPoint& from, const JumpPoint& to, float height, float gravity) noexcept {
    const float g = kJumpGravity * gravity;
    const float vertical = std::sqrt(std::max(0.0f, 2.0f * g * height));
    const float under = vertical * vertical - 2.0f * g * (to[1] - from[1]);
    return over(from, to, vertical, gravity, under < 0.0f ? vertical / g : (vertical + std::sqrt(under)) / g);
}

float time_to_ground(float altitude, float vertical_speed, float gravity) noexcept {
    if (!(altitude > 0.0f)) return 0.0f;
    const float g = kJumpGravity * gravity;
    if (g == 0.0f) return -1.0f;
    const float under = vertical_speed * vertical_speed + 2.0f * g * altitude;
    if (under < 0.0f) return -1.0f;
    const float root = std::sqrt(under), a = (vertical_speed - root) / g, b = (vertical_speed + root) / g;
    const float first = std::min(a, b), last = std::max(a, b);
    return first >= 0.0f ? first : last;
}

JumpPlan carnage_jump(const JumpPoint& self, const JumpPoint& aim) noexcept {
    const float height = jump_ramp(4.0f, 4.0f, 30.0f, 10.0f, flat(self, aim)) + std::max(0.0f, aim[1] - self[1]);
    return {arc_by_height(self, aim, height, 1.0f), aim, {true, 1.0f, 10.0f, 0}};
}

JumpPlan venom_jump(const JumpPoint& self, const JumpPoint& target) noexcept {
    const float d = reach(self, target);
    return {arc_by_time(self, target, jump_ramp(5.0f, 4.0f, 60.0f, 8.0f, d), jump_ramp(10.0f, 0.5f, 60.0f, 1.5f, d)),
            target, {true, 1.0f, 10.0f, 0}};
}

JumpPlan venom_high_jump(const JumpPoint& self, const JumpPoint& target) noexcept {
    // 0x71E6C0: at least 8 m over the higher of the two.
    const float apex = std::max(self[1], target[1]) + std::max(8.0f, 0.3f * std::abs(self[1] - target[1]));
    return {arc_by_apex(self, target, apex, 3.0f), target, {true, 1.0f, 10.0f, 0}};
}

JumpPlan wolverine_jump(const JumpPoint& self, const JumpPoint& dest, const WolverineJumpParams& p) noexcept {
    const float height = p.range_max <= 0.0f ? (p.height_min + p.height_max) * 0.5f
                                             : jump_ramp(p.range_min, p.height_min, p.range_max, p.height_max, flat(self, dest));
    JumpPoint to = dest;
    if (to[1] + height < self[1]) to[1] = self[1] - height + 0.1f;  // no arc from under his own feet
    return {arc_by_apex(self, to, to[1] + height, p.gravity), dest, {true, 1.0f, 10.0f, 0}};
}

JumpPoint dodge_jump_point(const JumpPoint& self, const JumpPoint& target, float offset, float start_min) noexcept {
    const float d = std::max(flat(self, target), 1e-3f);
    const float x = (self[0] - target[0]) / d, z = (self[2] - target[2]) / d;
    const float along = std::max(d - offset, start_min);  // from himself towards the target
    return {self[0] - x * along, std::max(self[1], target[1]), self[2] - z * along};
}

JumpPoint flip_over_point(const JumpPoint& self, const JumpPoint& target, const JumpPoint& forward, float offset) noexcept {
    return {target[0] + forward[0] * offset, self[1], target[2] + forward[2] * offset};
}

JumpPoint goblin_aim(const JumpPoint& target, const JumpPoint& velocity, float lead) noexcept {
    const float speed = std::hypot(velocity[0], velocity[1], velocity[2]);
    const float k = 1.5f * lead * (speed > 10.0f ? 10.0f / speed : 1.0f);  // 0x6EAF00: 10 m/s at most
    return {target[0] + velocity[0] * k, target[1] + 0.5f + 0.7f, target[2] + velocity[2] * k};
}

JumpPlan goblin_jump(const JumpPoint& self, const JumpPoint& target, const JumpPoint& velocity) noexcept {
    constexpr float kReach = 30.0f;  // gg +0x30
    const float gap = std::min(kReach, flat(self, target));
    const float height = jump_ramp(5.0f, 5.5f, 15.0f, 6.5f, gap);  // 0x70D0E0
    constexpr float kTime = 0.6f;                                  // 0x70D110: the same at both ends
    auto aim = goblin_aim(target, velocity, kTime);
    const float d = flat(self, aim);
    const float share = d > kReach ? kReach / d : 1.0f;
    const JumpPoint to{self[0] + (aim[0] - self[0]) * share, aim[1], self[2] + (aim[2] - self[2]) * share};
    return {arc_by_time(self, to, height, kTime), aim, {true, 1.5f, 10.0f, retail_hash("Wounded_Fireball_GG")}};
}

namespace {
JumpPlan goblin_plan(const JumpPoint& self, const JumpPoint& aim, float height, float time) noexcept {
    constexpr float kReach = 30.0f;  // gg +0x30
    const float d = flat(self, aim);
    const float share = d > kReach ? kReach / d : 1.0f;
    const JumpPoint to{self[0] + (aim[0] - self[0]) * share, aim[1], self[2] + (aim[2] - self[2]) * share};
    return {arc_by_time(self, to, height, time), aim, {true, 1.5f, 10.0f, retail_hash("Wounded_Fireball_GG")}};
}
}  // namespace

JumpPlan goblin_fire_jump(const JumpPoint& self, const JumpPoint& target, const JumpPoint& velocity,
                          const GoblinFireJump& p) noexcept {
    const float gap = std::min(30.0f, flat(self, target));
    const float height = jump_ramp(p.near_distance, p.height_near, p.far_distance, p.height_far, gap);
    const float time = jump_ramp(p.near_distance, p.time_near, p.far_distance, p.time_far, gap);
    if (!p.super) return goblin_plan(self, goblin_aim(target, velocity, time), height, time);
    // 0x70D2E0: where the hero stands as it starts, kept inside the hall.
    return goblin_plan(self, {std::clamp(target[0], -270.0f, -260.0f), 1.0f, std::clamp(target[2], 150.0f, 190.0f)}, height, time);
}

JumpPlan goblin_hall_jump(const JumpPoint& self) noexcept {
    const JumpPoint a{-265.0f, 0.0f, 155.0f}, b{-265.0f, 0.0f, 190.0f};
    const auto& to = flat(self, b) > flat(self, a) ? b : a;
    return goblin_plan(self, to, jump_ramp(5.0f, 5.5f, 15.0f, 6.5f, std::min(30.0f, flat(self, to))), 0.6f);
}

JumpPlan goblin_street_jump(const JumpPoint& self, const JumpPoint& target, bool clear) noexcept {
    auto to = target;
    if (!clear) {
        float best = 1e8f;
        for (const float x : {-215.0f, -180.0f, -144.0f}) {
            const JumpPoint spot{x, 0.0f, -13.0f};
            const float d = std::hypot(target[0] - spot[0], target[1] - spot[1], target[2] - spot[2]);
            if (d < best) {
                best = d;
                to = spot;
            }
        }
    }
    return goblin_plan(self, to, jump_ramp(5.0f, 5.5f, 15.0f, 6.5f, std::min(30.0f, flat(self, to))), 0.6f);
}

JumpPoint sable_kick_aim(const JumpPoint& self, float floor, const JumpPoint& target, const JumpPoint& velocity, float speed) noexcept {
    const float ahead = std::min(1.0f, reach(self, target) / speed);  // 0x712430
    return {target[0] + velocity[0] * ahead, std::min(target[1] + 0.5f, floor), target[2] + velocity[2] * ahead};
}

JumpPlan sable_kick(const JumpPoint& self, const JumpPoint& target, const JumpPoint& velocity, float speed, float gravity) noexcept {
    const auto to = sable_kick_aim(self, self[1], target, velocity, speed);
    const float time = std::max(1e-3f, flat(self, to) / speed);
    const float vertical = (to[1] - self[1] + 0.5f * kJumpGravity * gravity * time * time) / time;  // 0x4BDB20
    return {over(self, to, vertical, gravity, time), to, {true, 0.7f, 5.0f, 0}};
}

void JumpRun::start(const JumpPlan& plan) noexcept {
    plan_ = plan;
    phase_ = Phase::kWindUp;
    phase_time_ = 0.0f;
    window_ = hit_ = false;
}

std::optional<JumpArc> JumpRun::action(bool flying_state) noexcept {
    if (flying_state) return std::nullopt;
    if (phase_ == Phase::kWindUp) {
        phase_ = Phase::kFlight;
        phase_time_ = 0.0f;
        return plan_.arc;
    }
    if (phase_ == Phase::kFlight) {
        phase_ = Phase::kLanded;
        phase_time_ = 0.0f;
    }
    return std::nullopt;
}

std::optional<JumpHit> JumpRun::contact(float distance) noexcept {
    if (!active() || !plan_.hit.attack || !window_ || hit_ || distance > plan_.hit.radius) return std::nullopt;
    hit_ = true;
    return plan_.hit;
}

}  // namespace openusm::world::ai

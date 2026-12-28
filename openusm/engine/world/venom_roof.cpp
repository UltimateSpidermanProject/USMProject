#include "world/venom_roof.h"

#include <cmath>
#include <utility>

namespace openusm::world::ai {
namespace {
float squared(const RoofSenses::Vec3& a, const RoofSenses::Vec3& b) noexcept {
    const float x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
    return x * x + y * y + z * z;
}
// 0x6FB9B0: on the side of the helicopter Venom claws at.
bool on_his_side(const RoofSenses& in) noexcept {
    float along = 0.0f;
    for (std::size_t i = 0; i < 3; ++i) along += (in.hero[i] - in.copter[i] - 0.2f * in.copter_side[i]) * in.copter_side[i];
    return along >= 0.0f;
}
}  // namespace

void VenomRoof::reset() noexcept {
    engage_time_ = engage_delay;
    prop_time_ = prop_delay;
    copter_time_ = health_mark_ = hero_mark_ = grab_mark_ = patience_ = 0.0f;
    urged_ = false;
}

void VenomRoof::tick(const RoofSenses& in, const Vec3& self, float dt) noexcept {
    prop_time_ -= dt;
    copter_time_ -= dt;
    if (squared(self, in.hero) > 625.0f) engage_time_ -= dt;
}

void VenomRoof::idle_enter(const RoofSenses& in) noexcept {
    if (const float mark = std::exchange(grab_mark_, 0.0f); mark > 0.0f && in.hero_health != mark) urged_ = true;
}

bool VenomRoof::wants_copter(const RoofSenses& in, const Vec3& self, int phase) const noexcept {
    if (in.hero_on_platform || phase >= 3) return true;
    const float d = squared(self, in.hero);
    if (phase == 1) {
        if (engage_time_ <= 0.0f && (!in.hero_in_arena || d > 400.0f)) return true;
        return hero_mark_ - dealt >= in.hero_health;
    }
    return urged_ || (copter_time_ <= 0.0f && (!in.hero_in_arena || d > 900.0f));
}

bool VenomRoof::wants_prop(const RoofSenses& in, const Vec3& self, int phase) noexcept {
    if (phase == 1) {  // once
        if (prop_time_ < 0.0f) return false;
        prop_time_ = -1.0f;
        return true;
    }
    if (prop_time_ > 0.0f || squared(self, in.hero) <= (phase == 2 ? 100.0f : 225.0f)) return false;
    prop_time_ = prop_delay;
    return true;
}

bool VenomRoof::wants_leap(const RoofSenses& in, const Vec3& self, float next_height, int phase, int attacks) const noexcept {
    if (phase == 1 && in.hero_reachable) return false;
    if (!in.hero_in_arena) return false;
    if (phase >= 2) {
        const float d = squared(self, in.hero);
        if (!(attacks >= 2 ? d > 100.0f : engage_time_ <= 0.0f && d > 225.0f)) return false;
    }
    return std::abs(in.hero[1] - self[1]) <= 2.0f && std::abs(next_height) <= 2.0f;
}

void VenomRoof::leave_for_copter(const RoofSenses& in) noexcept {
    health_mark_ = in.health;
    urged_ = false;
}

VenomRoof::Vec3 VenomRoof::copter_place(const RoofSenses& in, const Vec3& self) noexcept {
    return {in.copter[0] + 2.5f * in.copter_side[0] - 6.5f * in.copter_front[0], self[1],
            in.copter[2] + 2.5f * in.copter_side[2] - 6.5f * in.copter_front[2]};
}

bool VenomRoof::driven_off(const RoofSenses& in, int phase) const noexcept {
    return phase == 1 ? in.health <= health_mark_ - received : in.health != health_mark_;
}

bool VenomRoof::platform_walks(const RoofSenses& in, const Vec3& self, float dt) noexcept {
    if (in.hero_on_platform && squared(self, in.hero) > 4.0f && on_his_side(in)) return true;
    patience_ -= dt;
    return false;
}

VenomRoof::Platform VenomRoof::platform_check(const RoofSenses& in, const Vec3& self, int phase, bool ready) noexcept {
    if (phase != 3 && !in.hero_on_platform) {
        health_mark_ = in.health;
        return Platform::kBack;
    }
    if (!in.hero_on_platform || patience_ < 0.0f) {
        health_mark_ = in.health;
        return Platform::kCopter;
    }
    if (!in.self_on_platform) return Platform::kIdle;
    if (!ready || !on_his_side(in)) return Platform::kStay;
    const float d = squared(self, in.hero);
    return d < (phase == 3 ? (pair_last_ ? 4.0f : 900.0f) : 25.0f) ? Platform::kAttack : Platform::kStay;
}

const char* VenomRoof::platform_chain(int phase) noexcept {
    if (phase == 3) return std::exchange(pair_last_, 1 - pair_last_) ? "P2_Combo" : "R_Combo";
    return std::exchange(pair_, 1 - pair_) ? "P2T_Combo" : "PP_Combo";
}

void VenomRoof::safety_exit(const RoofSenses& in) noexcept {
    copter_time_ = copter_delay;
    hero_mark_ = in.hero_health;
    engage_time_ = engage_delay;
    urged_ = false;
}

std::optional<VenomRoof::Vec3> VenomRoof::leap_point(const RoofSenses& in, const Vec3& self, float ground) const {
    // 1.75 m short of him, on the floor.
    const float d = std::sqrt(squared(self, in.hero));
    Vec3 at = in.hero;
    if (d > 1e-5f)
        for (std::size_t i = 0; i < 3; ++i) at[i] += (self[i] - in.hero[i]) / d * 1.75f;
    at[1] = ground;
    if (in.open && !in.open(at)) return std::nullopt;
    return at;
}

JumpPlan venom_copter_jump(const JumpPoint& self, const JumpPoint& to) noexcept {
    const float d = std::sqrt(squared(self, to));
    return {arc_by_time(self, to, jump_ramp(5.0f, 4.0f, 60.0f, 8.0f, d), jump_ramp(1.0f, 0.25f, 30.0f, 0.75f, d)), to, {true, 1.0f, 10.0f, 0}};
}

JumpPlan venom_roof_jump(const JumpPoint& self, const JumpPoint& landing) noexcept {
    auto plan = venom_jump(self, landing);
    plan.hit.attack = false;  // 0x729641
    return plan;
}

}  // namespace openusm::world::ai

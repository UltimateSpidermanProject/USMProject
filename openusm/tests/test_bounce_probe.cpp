#include "test_harness.h"
#include "world/bounce_probe.h"
#include "world/combat_motion.h"

#include <cmath>

using namespace openusm::world;

namespace {
// A wall facing -z at z = 5, `half` metres to each side of x = 0.
bounce::Cast wall_at_five(float half) {
    return [half](const bounce::Vec3& a, const bounce::Vec3& b) -> std::optional<bounce::Hit> {
        if (!(a[2] < 5.0f && b[2] >= 5.0f)) return std::nullopt;
        const float t = (5.0f - a[2]) / (b[2] - a[2]);
        const bounce::Vec3 at{a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, 5.0f};
        if (std::fabs(at[0]) > half) return std::nullopt;
        return bounce::Hit{at, {0.0f, 0.0f, -1.0f}};
    };
}
}  // namespace

OPENUSM_TEST(BounceProbe, wall_ahead_that_the_target_sees) {
    const auto hit = bounce::find_wall({0, 1, 0}, {0, 0, 1}, 1.8f, {3, 1, 0}, wall_at_five(20));
    CHECK_TRUE(hit.has_value());
    CHECK_TRUE(std::fabs(hit->point[0]) < 1e-5f && std::fabs(hit->point[2] - 5.0f) < 1e-5f);
    CHECK_TRUE(hit->normal[2] < 0);
}

OPENUSM_TEST(BounceProbe, needs_the_stick_a_near_target_and_his_view) {
    const bounce::Vec3 actor{0, 1, 0};
    CHECK_TRUE(!bounce::find_wall(actor, {0, 0, 0}, 1.8f, {3, 1, 0}, wall_at_five(20)));
    CHECK_TRUE(!bounce::find_wall(actor, {0, 0, -1}, 1.8f, {3, 1, 0}, wall_at_five(20)));
    CHECK_TRUE(!bounce::find_wall(actor, {0, 0, 1}, 1.8f, {30, 1, 0}, wall_at_five(20)));  // over 12 m
    CHECK_TRUE(!bounce::find_wall(actor, {0, 0, 1}, 1.8f, {3, 1, 9}, wall_at_five(20)));   // behind it
}

OPENUSM_TEST(BounceProbe, side_rays_reach_beyond_a_gap) {
    // Nothing straight ahead; the ray that ends `height` to the side meets the
    // wall at 1.8 * 5 / 12 m.
    const auto wall = wall_at_five(20);
    const auto gap = [&](const bounce::Vec3& a, const bounce::Vec3& b) {
        auto hit = wall(a, b);
        if (hit && std::fabs(hit->point[0]) < 0.5f) hit.reset();
        return hit;
    };
    const auto hit = bounce::find_wall({0, 1, 0}, {0, 0, 1}, 1.8f, {0, 1, 0}, gap);
    CHECK_TRUE(hit.has_value());
    CHECK_TRUE(std::fabs(std::fabs(hit->point[0]) - 0.75f) < 1e-4f);
}

OPENUSM_TEST(BounceProbe, activate_goes_to_the_wall_then_kind6_tracks_the_target) {
    combat::CombatTargetInput in;
    in.move_kind = 6;
    in.standoff_horizontal = 1.1f;
    in.has_target = true;
    in.target_position = {3, 0, 0};
    in.anim_action_eta = 0.2f;
    auto state = combat::bounce_activate({0, 0, 1}, {0, 1, 5}, {0, 0, -1});
    const auto out = combat::update_combat_target(state, in);
    CHECK_TRUE(out.target_param[2] == 5.0f && out.facing_param[2] == -1.0f);
    in.anim_action_eta = -1.0f;
    in.actor_position = {0, 0, 5};
    const auto after = combat::update_combat_target(state, in);
    CHECK_TRUE(after.destination.has_value());
}

OPENUSM_TEST(BounceProbe, kind9_facing_follows_the_stick) {
    combat::CombatTargetInput in;
    in.move_kind = 9;
    in.stick = {1, 0, 0};
    in.dt = 0.1f;
    auto state = combat::combat_state_activate({0, 0, 0}, {0, 0, 1});
    const auto out = combat::update_combat_target(state, in);
    // (0.3, 0, 1) normalised.
    CHECK_TRUE(std::fabs(out.facing_param[0] / out.facing_param[2] - 0.3f) < 1e-5f);
    CHECK_TRUE(!out.destination);
}

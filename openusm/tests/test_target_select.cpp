// Tests for engine/world/target_select (0x6896B0 / 0x697EF0 / 0x698590).

#include <cmath>

#include "test_harness.h"
#include "world/target_select.h"

using namespace openusm::world::targeting;

namespace {
const Vec3 kActor{0, 0, 0}, kForward{0, 0, 1};
Candidate at(std::uint32_t id, float x, float z, bool dead = false, bool subdued = false) {
    return {id, {x, 0, z}, dead, subdued};
}
}  // namespace

OPENUSM_TEST(TargetSelect, the_ellipse_ahead_wins_over_a_nearer_one_to_the_side) {
    const std::vector<Candidate> all{at(1, 2.5f, 0.0f), at(2, 0.0f, 5.0f)};
    const auto pick = find_target({}, kActor, kForward, all, false, {});
    CHECK_TRUE(pick.has_value());
    CHECK_EQ(pick->id, 2u);
    CHECK_EQ(pick->rank, 0);
}

OPENUSM_TEST(TargetSelect, behind_the_hero_is_no_target_unless_he_touches_it) {
    CHECK_TRUE(!find_target({}, kActor, kForward, {at(1, 0.0f, -4.0f)}, false, {}).has_value());
    const auto known = find_target({}, kActor, kForward, {at(1, 0.0f, -4.0f)}, false, {}, 5);
    CHECK_TRUE(known.has_value());
    CHECK_EQ(known->rank, 4);
    const auto touched = find_target({}, kActor, kForward, {at(1, 0.0f, -1.2f)}, false, {});
    CHECK_TRUE(touched.has_value());
    CHECK_EQ(touched->rank, 3);
}

OPENUSM_TEST(TargetSelect, the_cone_reaches_twenty_metres_from_one_behind) {
    const auto far_one = find_target({}, kActor, kForward, {at(1, 0.0f, 18.5f)}, false, {});
    CHECK_TRUE(far_one.has_value());
    CHECK_EQ(far_one->rank, 2);
    CHECK_TRUE(!find_target({}, kActor, kForward, {at(1, 0.0f, 19.5f)}, false, {}).has_value());
}

OPENUSM_TEST(TargetSelect, only_a_held_web_button_reaches_the_downed) {
    const std::vector<Candidate> all{at(1, 0.0f, 3.0f, true), at(2, 0.0f, 2.0f, true, true)};
    CHECK_TRUE(!find_target({}, kActor, kForward, all, false, {}).has_value());
    const auto pick = find_target({}, kActor, kForward, all, true, {});
    CHECK_TRUE(pick.has_value());
    CHECK_EQ(pick->id, 1u);  // 2 is tied already
}

OPENUSM_TEST(TargetSelect, a_wall_between_rejects) {
    const std::vector<Candidate> all{at(1, 0.0f, 3.0f), at(2, 1.0f, 6.0f)};
    const auto pick = find_target({}, kActor, kForward, all, false,
                                  [](const Candidate& c) { return c.id != 1; });
    CHECK_TRUE(pick.has_value());
    CHECK_EQ(pick->id, 2u);
}

OPENUSM_TEST(TargetSelect, the_aim_follows_the_stick_and_dips_in_the_air) {
    const Vec3 up{0, 1, 0};
    CHECK_EQ(quick_aim(true, {1, 0, 0}, kForward, up)[0], 1.0f);
    CHECK_EQ(quick_aim(true, {0, 0, 0}, kForward, up)[2], 1.0f);
    const auto air = quick_aim(false, {1, 0, 0}, kForward, up);
    CHECK_TRUE(std::fabs(air[0] - (0.70710678f)) < 1e-5f);
    CHECK_TRUE(std::fabs(air[1] - (-0.70710678f)) < 1e-5f);
    const auto rest = quick_aim(false, {0, 0, 0}, kForward, up);
    CHECK_TRUE(std::fabs(rest[1] / rest[2] - (-2.0f)) < 1e-5f);
}

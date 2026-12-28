// Carnage in the laboratory of V12 (world/carnage_arena).
#include <cmath>

#include "test_harness.h"
#include "world/carnage_arena.h"

using openusm::world::ai::CarnageArena;
using Vec3 = CarnageArena::Vec3;

namespace {
float apart(const Vec3& a, const Vec3& b) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); }
}  // namespace

OPENUSM_TEST(CarnageArena, rings_and_platforms) {
    CHECK_EQ(CarnageArena::platform_under({30.5f, -78.0f, 3180.0f}), 0);
    CHECK_EQ(CarnageArena::platform_under({30.5f, -100.0f, 3180.0f}), -1);  // the floor under it
    CHECK_EQ(CarnageArena::platform_under({4.8f, -88.0f, 3173.5f}), 1);
    CHECK_EQ(CarnageArena::nearest_ring({0, -100, 3192}, 3.0f), 0);
    CHECK_EQ(CarnageArena::nearest_ring({0, -100, 3150}, 3.0f), 1);
    CHECK_EQ(CarnageArena::nearest_ring({80, -100, 3300}, 3.0f), -1);
    CHECK_TRUE(CarnageArena::nearest_ring({80, -100, 3300}, 10000.0f) >= 0);
    CHECK_TRUE(CarnageArena::ring_excess(0, {0, -100, 3192}) < 0.0f);
    // The end of the hall away from the hero.
    CHECK_TRUE(CarnageArena::safe_point({14.0f, -100.0f, 3193.0f})[2] < 3160.0f || CarnageArena::safe_point({14.0f, -100.0f, 3193.0f})[1] > -99.0f);
}

OPENUSM_TEST(CarnageArena, a_whip_then_across_the_ring) {
    CarnageArena arena;
    const Vec3 hero{0, -100, 3192};
    Vec3 self{0, -100, 3180};
    arena.circle_start(self, 1.0f);
    arena.ring = 0;
    arena.follow(hero);
    const auto whip = arena.choose(self, hero);
    CHECK_TRUE(whip && whip->code == 0x1B);
    CHECK_EQ(arena.whips, 1);
    const auto away = arena.choose(self, hero);
    CHECK_TRUE(away && (away->code == 0xC || away->code == 6));
    CHECK_EQ(arena.sequences, 1);
    CHECK_EQ(arena.whips, 0);
    CHECK_TRUE(apart(away->to, self) > 15.0f && apart(away->to, hero) >= 7.5f && apart(away->to, hero) <= 20.0f);
    // On a platform he is leapt at; beside him there he is struck.
    const auto leap = arena.choose(self, {4.8f, -88.0f, 3173.5f});
    CHECK_TRUE(leap && leap->code == 7);
    const auto blow = arena.choose({5.8f, -88.0f, 3173.5f}, {4.8f, -88.0f, 3173.5f});
    CHECK_TRUE(blow && blow->code == 0x10);
    // Off his ring and into another.
    const auto other = arena.choose(self, {0, -100, 3157});
    CHECK_TRUE(other && other->code == 5);
    CHECK_EQ(arena.ring, 1);
}

OPENUSM_TEST(CarnageArena, when_it_is_over) {
    CarnageArena arena;
    arena.circle_start({0, -100, 3180}, 0.8f);
    CHECK_EQ(arena.circle_over(0.8f, 20, 60.0f, 0.2f), 0);
    CHECK_EQ(arena.circle_over(0.55f, 20, 60.0f, 0.2f), 2);
    arena.circling = 61.0f;
    CHECK_EQ(arena.circle_over(0.8f, 20, 60.0f, 0.2f), 1);
    CHECK_EQ(arena.circle_over(0.8f, 20, -1.0f, 0.2f), 0);
    arena.sequences = 20;
    CHECK_EQ(arena.circle_over(0.8f, 20, -1.0f, 0.2f), 1);
}

OPENUSM_TEST(CarnageArena, the_way_to_a_point) {
    CarnageArena arena;
    arena.goal = {0, -100, 3192};
    arena.leg_start({0, -100, 3180});
    CHECK_TRUE(!arena.by_platform);
    CHECK_EQ(arena.leg_check({0, -100, 3180}, 0.0f, false), 0);     // walks
    CHECK_EQ(arena.leg_check({0, -100, 3174}, 0.0f, false), 0xC);   // zips
    CHECK_EQ(arena.leg_check({0, -100, 3160}, 0.0f, false), 6);     // leaps
    CHECK_EQ(arena.leg_check({0, -100, 3180}, 1.0f, true), 2);
    // Straight under a platform the way goes over it.
    arena.goal = {4.8f, -100, 3160};
    arena.leg_start({4.8f, -100, 3192});
    CHECK_TRUE(arena.by_platform);
    CHECK_EQ(arena.leg_check({4.8f, -100, 3192}, 0.0f, false), 6);
    CHECK_EQ(arena.leg_check({4.8f, -88, 3173}, 0.0f, false), 5);
    arena.done = true;
    CHECK_EQ(arena.leg_check({4.8f, -88, 3173}, 0.0f, false), 1);
}

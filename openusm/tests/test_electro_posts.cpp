// Electro's lamp posts (engine/world/electro_posts).
#include "test_harness.h"
#include "world/electro_posts.h"

using namespace openusm::world;
using ai::ElectroPost;
using ai::ElectroPosts;

OPENUSM_TEST(ElectroPosts, takes_the_posts_only_when_shorter) {
    const std::vector<ElectroPost> posts{{{2, 5, 0}, true}, {{58, 5, 0}, true}, {{30, 5, 40}, true}};
    CHECK_EQ(ElectroPosts::way_by_posts(posts, {0, 5, 0}, {60, 5, 0}), 1);
    CHECK_EQ(ElectroPosts::way_by_posts(posts, {0, 5, 0}, {5, 5, 0}), -1);  // the same post serves both ends
    auto dark = posts;
    dark[0].clear = false;
    CHECK_EQ(ElectroPosts::way_by_posts(dark, {0, 5, 0}, {60, 5, 0}), -1);
}

OPENUSM_TEST(ElectroPosts, a_suit_flies_straight) {
    const std::vector<ElectroPost> posts{{{2, 5, 0}, true}, {{58, 5, 0}, true}};
    ElectroPosts way;
    way.to_target({60, -5, 0});
    way.leg_start(posts, {0, 5, 0}, true);
    CHECK_EQ(static_cast<int>(way.leg), 1);
    way.leg_end();
    way.leg_start(posts, {0, 5, 0}, false);
    CHECK_EQ(static_cast<int>(way.leg), 2);
    CHECK_EQ(way.leg_goal(posts)[0], 2.0f);
    way.leg_end();  // out of the other post: straight on from there
    way.leg_start(posts, {58, 5, 0}, false);
    CHECK_EQ(static_cast<int>(way.leg), 1);
    CHECK_EQ(way.leg_goal(posts)[1], 5.0f);
    CHECK_EQ(way.leg_speed(0.0f), 5.0f);
    CHECK_EQ(way.leg_speed(100.0f), 30.0f);
}

OPENUSM_TEST(ElectroPosts, comes_out_beside_the_target) {
    // Around a target at the origin, he is east: the post at 75 degrees wins over the ones in front and behind.
    const std::vector<ElectroPost> posts{{{20, 0, 0}, true}, {{-20, 0, 0}, true}, {{5.18f, 0, 19.3f}, true}, {{5.18f, 0, -19.3f}, false}};
    combo::RetailRand rand;
    CHECK_EQ(ElectroPosts::pick_exit(posts, {30, 0, 0}, {0, 0, 0}, 0, 20.0f, rand), 2);
}

OPENUSM_TEST(ElectroPosts, is_worth_it_between_its_distances) {
    const std::vector<ElectroPost> posts{{{2, 5, 0}, true}, {{58, 5, 0}, true}};
    CHECK_TRUE(ElectroPosts::worth_it(posts, {0, 5, 0}, {60, 0, 0}, 20.0f, 80.0f));
    CHECK_TRUE(!ElectroPosts::worth_it(posts, {0, 5, 0}, {60, 0, 0}, 70.0f, 80.0f));
    CHECK_TRUE(!ElectroPosts::worth_it(posts, {0, 9, 0}, {60, 0, 0}, 20.0f, 80.0f));  // 4 m over the post
}

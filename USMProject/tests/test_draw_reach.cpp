#include "test_harness.h"
#include "render/frame.h"
#include "world/draw_reach.h"

using namespace openusm::world::draw_reach;

OPENUSM_TEST(DrawReach, sizes_give_the_distances_of_the_exe) {
    CHECK_EQ(int(size_class(0.1f)), 1);
    CHECK_EQ(int(size_class(1.2f)), 4);
    CHECK_EQ(int(size_class(30.0f)), 14);
    CHECK_EQ(int(size_class(41.0f)), 15);
    CHECK_TRUE(kDistance[size_class(1.2f)] == 40.0f);
    // 0x51A200: a vehicle's 90 m, and what a script asks for.
    CHECK_EQ(int(nearest_class(kVehicleDistance)), 9);
    CHECK_EQ(int(nearest_class(0.0f)), 0);
    CHECK_EQ(int(nearest_class(170.0f)), 11);
    CHECK_EQ(int(nearest_class(1.0e6f)), 15);
}

OPENUSM_TEST(DrawReach, terrain_fades_over_ten_metres) {
    const auto building = terrain({0, 0, 0}, 20);
    CHECK_TRUE(terrain_opacity(building, {0, 0, 170}) == 1.0f);
    CHECK_TRUE(std::abs(terrain_opacity(building, {0, 0, 182}) - 0.5f) < 0.001f);
    CHECK_TRUE(terrain_opacity(building, {0, 0, 188}) == 0.0f);
    // Only the height over 250 m + radius counts.
    CHECK_TRUE(terrain_opacity(building, {0, 270, 0}) == 1.0f);
    CHECK_TRUE(terrain_opacity(building, {0, 440, 0}) == 0.0f);
    CHECK_TRUE(terrain_opacity(terrain({0, 0, 0}, 1.2f), {0, 0, 60}) == 0.0f);
}

OPENUSM_TEST(DrawReach, props_and_entities_measure_differently) {
    using Kind = Reach::Kind;
    CHECK_TRUE(within(sized(Kind::Prop, {0, 0, 0}, 5, 4), {0, 45, 0}));
    CHECK_TRUE(!within(sized(Kind::Entity, {0, 0, 0}, 5, 4), {0, 45, 0}));
    CHECK_TRUE(within(sized(Kind::Cluster, {0, 0, 0}, 5, 4), {0, 400, 39}));
    CHECK_TRUE(!within(sized(Kind::Cluster, {0, 0, 0}, 5, 4), {0, 0, 41}));
    CHECK_TRUE(sized(Kind::Entity, {0, 0, 0}, 5, kFarEntity).kind == Kind::Far);
}

OPENUSM_TEST(DrawReach, the_option_only_stretches_the_distances) {
    using Kind = Reach::Kind;
    const auto building = terrain({0, 0, 0}, 20), pole = terrain({0, 0, 0}, 1.2f);
    const auto prop = sized(Kind::Prop, {0, 0, 0}, 1, 4);
    // Level 0 is retail.
    CHECK_TRUE(kDrawFar[0].scale == 1.0f);
    CHECK_TRUE(kDrawFar[0].detail == kTerrainLimit);
    CHECK_EQ(kDrawFar[0].megabytes, std::size_t{0});
    for (const float at : {100.0f, 176.0f, 182.0f, 188.0f, 500.0f})
        CHECK_TRUE(terrain_opacity(building, {0, 0, at}, 1) == terrain_opacity(building, {0, 0, at}));
    // Every level sees at least as far as the one before.
    for (std::size_t i = 1; i < kDrawFar.size(); ++i) {
        CHECK_TRUE(kDrawFar[i].detail > kDrawFar[i - 1].detail);
        CHECK_TRUE(kDrawFar[i].scale > kDrawFar[i - 1].scale);
        CHECK_TRUE(kDrawFar[i].boxes > kDrawFar[i - 1].boxes);
        CHECK_TRUE(kDrawFar[i].megabytes > kDrawFar[i - 1].megabytes);
    }
    CHECK_TRUE(terrain_opacity(building, {0, 0, 500}, 3) == 1.0f);
    CHECK_TRUE(kDrawFarDefault < kDrawFar.size());
    CHECK_TRUE(terrain_opacity(pole, {0, 0, 110}, 3) == 1.0f);
    CHECK_TRUE(terrain_opacity(pole, {0, 0, 140}, 3) == 0.0f);
    CHECK_TRUE(!within(prop, {0, 0, 41}));
    CHECK_TRUE(within(prop, {0, 0, 119}, 3));
    CHECK_TRUE(!within(prop, {0, 0, 121}, 3));
}

OPENUSM_TEST(DrawReach, structural_sections_survive_distant_district_promotion) {
    using Kind = Reach::Kind;
    const auto facade = terrain({}, 8), tower = terrain({}, 50);
    const auto shore = sized(Kind::Building, {}, 8, 10);
    CHECK_TRUE(district_structure(facade) && district_structure(shore));
    CHECK_EQ(scenery_limit(facade), scenery_limit(tower));
    CHECK_EQ(scenery_limit(shore), kDistance.back());
    for (const auto& level : kDrawFar)
        CHECK_TRUE(scenery_limit(facade) * level.scale >= level.detail);
    CHECK_TRUE(!district_structure(terrain({}, 7)));
    CHECK_EQ(scenery_limit(terrain({}, 7)), 100.0f);
    CHECK_EQ(scenery_limit(sized(Kind::Prop, {}, 8, 10)), 100.0f);
    CHECK_EQ(terrain_opacity(facade, {0, 0, 200}), 0.0f);
}

OPENUSM_TEST(DrawReach, the_two_halves_of_a_change_share_their_pixels) {
    using openusm::render::distance_dither;
    CHECK_EQ(distance_dither(0, false), 0u);
    CHECK_EQ(distance_dither(1, false), 127u << 24);
    CHECK_EQ(distance_dither(0.5f, true), distance_dither(0.5f, false) | 0x80000000u);
    CHECK_EQ(distance_dither(-3, false), 0u);
}

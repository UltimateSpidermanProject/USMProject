#include "test_harness.h"
#include "world/far_building.h"

#include <cmath>

#include "world/draw_reach.h"

using namespace openusm::world::far_building;

namespace {

bool same(const Vertex& v, float x, float y, float z, float u, float w) {
    const auto near = [](float a, float b) { return std::abs(a - b) < 0.001f; };
    return near(v.position[0], x) && near(v.position[1], y) && near(v.position[2], z) && near(v.uv[0], u) && near(v.uv[1], w);
}

}  // namespace

// Expected values: what 0x408A70 itself writes for these rows.
OPENUSM_TEST(FarBuilding, a_plain_box_has_four_walls_and_a_roof) {
    const auto b = build({3, 4, 5}, 0);
    CHECK_EQ(b.parts.size(), std::size_t{5});
    CHECK_EQ(b.vertices.size(), std::size_t{30});
    for (std::size_t i = 0; i < 4; ++i) CHECK_TRUE(b.parts[i].material == kWindowed && b.parts[i].windows && b.parts[i].lit);
    CHECK_TRUE(same(b.vertices[0], 7.5f, -12.5f, -10, 0, 5));
    CHECK_TRUE(same(b.vertices[5], 7.5f, 12.5f, 10, 4, 0));
    // The second wall is three cells wide and still runs over the depth's four.
    CHECK_TRUE(same(b.vertices[6], 7.5f, -12.5f, 10, 4, 5));
    CHECK_TRUE(same(b.vertices[7], -7.5f, -12.5f, 10, 0, 5));
    CHECK_TRUE(b.parts[4].material == kRoof && !b.parts[4].lit);
    CHECK_TRUE(same(b.vertices[29], -7.5f, 12.5f, 10, 4, 3));
}

OPENUSM_TEST(FarBuilding, each_side_can_be_blank) {
    const auto b = build({3, 4, 5}, kBlankPlusZ | kBlankPlusX);
    CHECK_TRUE(b.parts[0].material == kBlank && !b.parts[0].windows);
    CHECK_TRUE(b.parts[1].material == kBlank);
    CHECK_TRUE(b.parts[2].material == kWindowed && b.parts[3].material == kWindowed);
}

OPENUSM_TEST(FarBuilding, trims_and_parapet_follow_the_flags) {
    const auto trims = build({3, 4, 5}, kTrims | kTop);
    CHECK_EQ(trims.parts.size(), std::size_t{7});
    CHECK_TRUE(trims.parts[4].material == kTrim && trims.parts[4].count == 48 && trims.parts[4].depth_bias == 1);
    CHECK_TRUE(trims.parts[5].material == kParapetTop && trims.parts[5].depth_bias == 1);
    CHECK_TRUE(same(trims.vertices[0], 7.5f, -12.5f, -10, -0.2f, 5));
    const auto parapet = build({3, 4, 5}, kParapet | kTop);
    CHECK_EQ(parapet.parts.size(), std::size_t{8});
    CHECK_TRUE(parapet.parts[4].material == kOutside && parapet.parts[5].material == kInside);
    CHECK_TRUE(same(parapet.vertices[parapet.parts[4].first], 7.5f, 12.5f, -10, 16, 1));
    CHECK_TRUE(same(parapet.vertices[parapet.parts[5].first], 7.2f, 12.5f, 9.7f, 16, 0));
    CHECK_TRUE(same(parapet.vertices[parapet.parts[6].first + 2], 7.2f, 13.5f, -9.7f, 0.06f, 1));
    CHECK_TRUE(parapet.parts[6].depth_bias == 0);
}

OPENUSM_TEST(FarBuilding, the_height_counts_an_eighth) {
    namespace reach = openusm::world::draw_reach;
    const auto far = reach::sized(reach::Reach::Kind::Building, {0, 20, 0}, 20, 4);  // 40 m
    CHECK_TRUE(reach::within(far, {39, 30, 0}));
    CHECK_TRUE(reach::within(far, {0, 300, 0}));
    CHECK_TRUE(!reach::within(far, {0, 400, 0}));
}

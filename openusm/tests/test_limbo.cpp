// Entity limbo next to unloaded districts (world/limbo.h). Three districts in
// a row along X, 100 m wide, each the neighbour of the next.
#include <vector>

#include "test_harness.h"
#include "world/limbo.h"

using namespace openusm::world::limbo;
using openusm::format::PcDistrict;

namespace {

std::vector<PcDistrict> row() {
    std::vector<PcDistrict> d(3);
    for (std::size_t i = 0; i < 3; ++i) {
        d[i].name = "D" + std::to_string(i);
        d[i].center = {static_cast<float>(i) * 100.0f, 0.0f, 0.0f};
        d[i].half_axes = {{{50.0f, 0.0f, 0.0f}, {0.0f, 50.0f, 0.0f}, {0.0f, 0.0f, 50.0f}}};
    }
    d[0].neighbors = {1};
    d[1].neighbors = {0, 2};
    d[2].neighbors = {1};
    return d;
}

}  // namespace

OPENUSM_TEST(Limbo, unsafe_area_is_the_unloaded_neighbour_widened_by_20m) {
    const auto d = row();
    const auto areas = unsafe_areas(d, {true, true, false}, {false, false, false});
    CHECK_EQ(areas.size(), std::size_t{1});
    CHECK_TRUE(areas[0].min_x == 150.0f - kUnsafeMargin);
    CHECK_TRUE(areas[0].max_x == 250.0f + kUnsafeMargin);
    CHECK_TRUE(areas[0].min_z == -50.0f - kUnsafeMargin);
}

OPENUSM_TEST(Limbo, each_region_is_listed_once_and_interiors_are_skipped) {
    auto d = row();
    d[0].neighbors = {1, 2};  // two loaded regions share the unloaded one
    CHECK_EQ(unsafe_areas(d, {true, true, false}, {false, false, false}).size(), std::size_t{1});
    CHECK_EQ(unsafe_areas(d, {true, true, false}, {false, false, true}).size(), std::size_t{0});
    CHECK_EQ(unsafe_areas(d, {true, true, false}, {true, true, false}).size(), std::size_t{0});
    CHECK_EQ(unsafe_areas(d, {true, true, true}, {false, false, false}).size(), std::size_t{0});
}

OPENUSM_TEST(Limbo, an_actor_within_20m_of_an_unloaded_district_enters_limbo) {
    const auto d = row();
    const std::vector<bool> loaded{true, true, false}, interior(3, false);
    const auto areas = unsafe_areas(d, loaded, interior);
    CHECK_TRUE(!in_limbo(d, loaded, interior, areas, {50.0f, 0.0f, 0.0f}, 1.0f));
    CHECK_TRUE(!in_limbo(d, loaded, interior, areas, {128.0f, 0.0f, 0.0f}, 1.0f));  // 129 < 130
    CHECK_TRUE(in_limbo(d, loaded, interior, areas, {129.5f, 0.0f, 0.0f}, 1.0f));
    CHECK_TRUE(in_limbo(d, loaded, interior, areas, {145.0f, 0.0f, 0.0f}, 1.0f));
}

OPENUSM_TEST(Limbo, no_loaded_region_means_limbo_and_an_interior_region_never_does) {
    const auto d = row();
    const std::vector<bool> interior(3, false);
    const std::vector<bool> loaded{true, true, false};
    const auto areas = unsafe_areas(d, loaded, interior);
    // Fell below the regions' boxes: no primary region (0x5303A6).
    CHECK_TRUE(in_limbo(d, loaded, interior, areas, {50.0f, -500.0f, 0.0f}, 1.0f));
    // Inside the unloaded district itself: never linked to it (0x4F52C0).
    CHECK_TRUE(in_limbo(d, loaded, interior, areas, {200.0f, 0.0f, 0.0f}, 1.0f));
    // A region flagged interior keeps its actors out of limbo (0x530389).
    CHECK_TRUE(!in_limbo(d, loaded, {false, true, false}, areas, {145.0f, 0.0f, 0.0f}, 1.0f));
    // Pressed against the wall of a room: half a metre out of its box.
    CHECK_TRUE(!in_limbo(d, loaded, {false, true, false}, areas, {150.5f, 0.0f, 0.0f}, 1.0f));
    CHECK_TRUE(in_limbo(d, loaded, {false, true, false}, areas, {152.0f, 0.0f, 0.0f}, 1.0f));
    CHECK_TRUE(in_limbo(d, loaded, interior, areas, {150.5f, 0.0f, 0.0f}, 1.0f));
}

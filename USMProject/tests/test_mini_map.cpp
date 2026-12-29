// The minimap dots (engine/world/mini_map): the rules of USM.exe 0x62A410,
// 0x63AEC0 and the ring table 0x893060.

#include <cmath>

#include "test_harness.h"
#include "world/mini_map.h"

namespace mm = openusm::world::mini_map;

#define CHECK_NEAR(actual, expected, tolerance) CHECK_TRUE(std::abs((actual) - (expected)) <= (tolerance))

namespace {
constexpr mm::Rect kArea{460, 340, 560, 420};
mm::View straight_down(const mm::Vec3& hero = {0, 0, 0}) {
    return mm::View::make(kArea, {510, 380}, hero, 0.0f, 1.570796327f);
}
}  // namespace

OPENUSM_TEST(MiniMap, distant_destinations_stay_visible_at_any_height) {
    const auto view = mm::View::make(kArea,{510,380},{0,0,0},0.0f,0.7853981634f);
    for (float y : {-300.0f,0.0f,300.0f}) {
        const auto ahead = mm::place_destination(view,{0,y,-1000});
        CHECK_TRUE(ahead.on_border);
        CHECK_NEAR(ahead.icon[0],510.0f,0.01f);
        CHECK_NEAR(ahead.icon[1],348.0f,0.01f);
        const auto side = mm::place_destination(view,{1000,y,0});
        CHECK_NEAR(side.icon[0],468.0f,0.01f);
        CHECK_NEAR(side.icon[1],380.0f,0.01f);
    }
    const mm::Vec3 close{5,12,-4};
    CHECK_TRUE(mm::place_destination(view,close).icon == mm::place(view,close).icon);
}

OPENUSM_TEST(MiniMap, near_dots_keep_their_place_and_far_ones_sit_on_the_border) {
    const auto view = straight_down();
    // Yaw 0 looks along -z: -z is up, and +x is to the left (retail's mirrored x).
    const auto ahead = mm::place(view, {0, 0, -20});
    CHECK_NEAR(ahead.ground[0], 510.0f, 1e-3f);
    CHECK_TRUE(ahead.ground[1] < 380.0f && !ahead.on_border);
    // 50 degrees at 200 m: the border is 93.3 m ahead.
    CHECK_NEAR(mm::place(view, {0, 0, -93.26f}).ground[1], 340.0f, 0.05f);
    const auto far_ahead = mm::place(view, {0, 0, -1000});
    CHECK_NEAR(far_ahead.ground[1], 340.0f, 1e-3f);
    CHECK_TRUE(far_ahead.on_border);
    // The dot slides along the line to the centre.
    const auto near_corner = mm::place(view, {-10, 0, -20}).ground, corner = mm::place(view, {-300, 0, -600}).ground;
    CHECK_NEAR(corner[1], 340.0f, 1e-3f);
    CHECK_NEAR((corner[0] - 510) / (corner[1] - 380), (near_corner[0] - 510) / (near_corner[1] - 380), 1e-3f);
}

OPENUSM_TEST(MiniMap, a_dot_behind_the_view_lands_on_the_near_border) {
    const auto view = mm::View::make(kArea, {510, 380}, {0, 0, 0}, 0.0f, 0.0f);  // tilt clamps to 45 degrees
    const auto behind = mm::place(view, {0, 0, 2000});
    CHECK_NEAR(behind.ground[1], 420.0f, 1e-3f);
    CHECK_NEAR(behind.ground[0], 510.0f, 1e-3f);
}

OPENUSM_TEST(MiniMap, height_raises_the_icon) {
    const auto flat = mm::place(straight_down(), {0, 50, 0});
    CHECK_NEAR(flat.ground[1] - flat.icon[1], 1.0f, 1e-3f);  // cos 90 = 0: the 1-unit minimum
    const auto view = mm::View::make(kArea, {510, 380}, {0, 0, 0}, 0.0f, 0.7853981634f);
    const auto high = mm::place(view, {0, 30, 0});
    CHECK_NEAR(high.ground[1] - high.icon[1], 30.0f * std::sqrt(0.5f) * 0.609f, 1e-3f);
}

OPENUSM_TEST(MiniMap, eleven_nearest_dots_always_show) {
    std::vector<mm::Dot> dots;
    for (int i = 0; i < 14; ++i) dots.push_back({2, {static_cast<float>(1000 - 10 * i), 0, 0}, true});
    dots[13].enabled = false;
    const auto shown = mm::visible(dots, {0, 0, 0});
    CHECK_EQ(shown.size(), std::size_t{11});
    CHECK_EQ(shown.front(), std::size_t{12});  // nearest enabled
    for (auto& dot : dots) dot.position[0] -= 860;  // 10..140 m: all within 200 m
    CHECK_EQ(mm::visible(dots, {0, 0, 0}).size(), std::size_t{13});
}

OPENUSM_TEST(MiniMap, ring_shrinks_three_times) {
    CHECK_FALSE(mm::ring(0).has_value());
    CHECK_EQ(mm::ring(12)->scale, 1.5f);
    CHECK_EQ(mm::ring(12)->alpha, 0);
    CHECK_EQ(mm::ring(9)->scale, 0.5f);
    CHECK_EQ(mm::ring(9)->alpha, 255);
    CHECK_EQ(mm::ring(8)->scale, 1.5f);
    CHECK_EQ(mm::ring(1)->alpha, 255);
}

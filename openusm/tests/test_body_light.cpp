// NATIVE: how a character goes from one light to the next, and its rim.

#include <algorithm>
#include <array>
#include <cmath>

#include "render/body_light.h"
#include "tests/test_harness.h"

using namespace openusm::render;

OPENUSM_TEST(BodyLight, a_new_lamp_comes_in_without_a_jump) {
    const BodyLight blue{{0, 1, 0}, {0.48f, 0.66f, 1.0f}, {1, 1, 1}, 1};
    const BodyLight amber{{1, 0, 0}, {1.0f, 0.79f, 0.22f}, {1, 1, 1}, 1};
    auto now = blue;
    float widest = 0;
    for (int frame = 0; frame < 120; ++frame) {
        const float before = now.color[2];
        ease_light(now, amber, 1.0f / 60);
        widest = std::max(widest, std::abs(now.color[2] - before));
    }
    CHECK_TRUE(widest < 0.07f);
    CHECK_TRUE(std::abs(now.color[2] - 0.22f) < 0.01f);
}

OPENUSM_TEST(BodyLight, the_frame_rate_does_not_matter) {
    const BodyLight target{{0, 1, 0}, {1, 0.5f, 0}, {0.5f, 0.5f, 0.5f}, 1};
    BodyLight slow, fast;
    for (int i = 0; i < 30; ++i) ease_light(slow, target, 1.0f / 30);
    for (int i = 0; i < 120; ++i) ease_light(fast, target, 1.0f / 120);
    CHECK_TRUE(std::abs(slow.color[0] - fast.color[0]) < 1e-3f);
    CHECK_TRUE(std::abs(slow.influence - fast.influence) < 1e-3f);
}

OPENUSM_TEST(BodyLight, a_lamp_keeps_its_brightness_when_calmed) {
    const auto calm = calm_color({1.0f, 0.79f, 0.22f}, 0.5f);
    const auto grey = [](const std::array<float, 3>& c) { return 0.30f * c[0] + 0.59f * c[1] + 0.11f * c[2]; };
    CHECK_TRUE(std::abs(grey(calm) - grey({1.0f, 0.79f, 0.22f})) < 1e-4f);
    CHECK_TRUE(calm[2] > 0.4f && calm[0] > calm[2]);
}

OPENUSM_TEST(BodyLight, night_is_violet_and_a_bright_room_blue_grey) {
    const auto night = place_rim(1, false), room = place_rim(1, true);
    CHECK_TRUE(night.color[2] > night.color[0] && night.color[0] > night.color[1]);
    CHECK_TRUE(room.color[2] - room.color[0] < 0.25f && room.keep < night.keep);
    CHECK_TRUE(std::abs(mix_rim(night, room, 0.5f).keep - 0.5f * (night.keep + room.keep)) < 1e-5f);
}

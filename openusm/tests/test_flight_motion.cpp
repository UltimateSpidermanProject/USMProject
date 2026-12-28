#include "test_harness.h"
#include "world/flight_motion.h"

#include <cmath>
#include <optional>

using namespace openusm::world::flight;

namespace {
bool near(float a, float b, float by = 1.0e-3f) { return std::fabs(a - b) < by; }
float size(const Vec3& v) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }
}  // namespace

OPENUSM_TEST(FlightMotion, FiveFlyingClasses) {
    const auto torch = class_params(0x1FE);
    CHECK_TRUE(torch.has_value());
    CHECK_TRUE(near(torch->acceleration, 8.0f) && near(torch->deceleration, 8.0f));
    CHECK_TRUE(near(torch->speed_max, 1000.0f) && near(torch->falling_speed, 0.0f));
    CHECK_TRUE(near(torch->move_turn, 0.15f) && near(torch->face_turn, 0.15f) && torch->strafe);
    CHECK_TRUE(class_params(0x1EC) && class_params(0x1EF) && class_params(0x1FA) && class_params(0x1FD));
    CHECK_TRUE(!class_params(0x20A) && !class_params(0x210) && !class_params(0));
    CHECK_TRUE(near(class_params(0x1EC)->falling_speed, 3.0f));
}

OPENUSM_TEST(FlightMotion, GathersSpeedAndBrakes) {
    // The Beetle's Fly category: 30 up, 20 down.
    const Params fly{30.0f, 20.0f, 50.0f, 0.1f, 0.1f, 0.0f, false};
    Motion m;
    m.start({0, 0, 1});
    CHECK_TRUE(near(m.speed(), 0.0f));
    for (int i = 0; i < 30; ++i) m.step(fly, Vec3{0, 0, 1}, 40.0f, std::nullopt, 1.0f / 60);
    CHECK_TRUE(near(m.speed(), 15.0f, 0.01f));  // half a second
    for (int i = 0; i < 120; ++i) m.step(fly, Vec3{0, 0, 1}, 40.0f, std::nullopt, 1.0f / 60);
    CHECK_TRUE(near(m.speed(), 40.0f));
    for (int i = 0; i < 60; ++i) m.step(fly, std::nullopt, 0.0f, std::nullopt, 1.0f / 60);
    CHECK_TRUE(near(m.speed(), 20.0f, 0.01f));
    CHECK_TRUE(near(m.velocity()[2], m.speed()));  // he keeps the way he had
}

OPENUSM_TEST(FlightMotion, NeverOverTheMaximumOfTheState) {
    const Params aiming{16.0f, 40.0f, 3.0f, 0.0f, 0.3f, 3.0f, true};
    Motion m;
    m.start({1, 0, 0});
    for (int i = 0; i < 300; ++i) m.step(aiming, Vec3{0, 0, 1}, 30.0f, std::nullopt, 1.0f / 60);
    CHECK_TRUE(near(m.speed(), 3.0f));
    CHECK_TRUE(near(m.direction()[0], 1.0f));  // move_turn_percent 0: he does not turn
}

OPENUSM_TEST(FlightMotion, TurnsByPartOfWhatIsLeft) {
    const auto one = follow({0, 0, 1}, {1, 0, 0}, 0.1f, 1.0f / 60);
    CHECK_TRUE(near(size(one), 1.0f) && one[0] > 0.04f && one[0] < 0.09f);
    const auto whole = follow({0, 0, 1}, {1, 0, 0}, 90.0f, 1.0f / 60);
    CHECK_TRUE(near(whole[0], 1.0f) && near(whole[2], 0.0f));
    const auto same = follow({0, 1, 0}, {0, 1, 0}, 0.3f, 1.0f / 60);
    CHECK_TRUE(near(same[1], 1.0f));
}

OPENUSM_TEST(FlightMotion, FacesHisTargetOnlyWhenHeMayStrafe) {
    Params p = *class_params(0x1FA);
    Motion free;
    free.start({0, 0, 1});
    for (int i = 0; i < 240; ++i) free.step(p, Vec3{1, 0, 0}, 10.0f, Vec3{-0.6f, 0, -0.8f}, 1.0f / 60);
    CHECK_TRUE(free.direction()[0] > 0.99f && free.facing()[2] < -0.79f && free.facing()[0] < -0.59f);
    p.strafe = false;
    Motion held;
    held.start({0, 0, 1});
    for (int i = 0; i < 240; ++i) held.step(p, Vec3{1, 0, 0}, 10.0f, Vec3{0, 0, -1}, 1.0f / 60);
    CHECK_TRUE(held.facing()[0] > 0.99f);
}

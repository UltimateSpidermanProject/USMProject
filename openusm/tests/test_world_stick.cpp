// Tests for engine/world/world_stick: the controller's world stick (0x457C20).

#include <cmath>

#include "test_harness.h"
#include "world/world_stick.h"

using openusm::world::Point;
using openusm::world::WorldStick;

namespace {
bool near(const Point& a, const Point& b, float e = 1e-3f) {
    return std::fabs(a[0]-b[0]) < e && std::fabs(a[1]-b[1]) < e && std::fabs(a[2]-b[2]) < e;
}
constexpr float kStep = 1.0f/60;
}  // namespace

OPENUSM_TEST(WorldStick, ground_and_wall) {
    WorldStick s;
    CHECK(near(s.update(0,1,{0,0,1},{0,1,0},false,kStep),{0,0,1}));
    CHECK(near(s.update(1,0,{0,0,1},{0,1,0},false,kStep),{1,0,0}));       // a flick is followed at once
    CHECK(near(s.update(0,0.5f,{0,0,1},{0,1,0},false,kStep),{0,0,0.5f}));  // the stick's own length
    CHECK(near(s.update(0,0,{0,0,1},{0,1,0},false,kStep),{0,0,0}));
    // On a face looking back at the camera forward is up and right stays right.
    CHECK(near(s.update(0,1,{0,0,1},{0,0,-1},true,kStep),{0,1,0}));
    CHECK(near(s.update(1,0,{0,0,1},{0,0,-1},true,kStep),{1,0,0}));
}

OPENUSM_TEST(WorldStick, camera_turn_is_followed_slowly) {
    WorldStick s;
    static_cast<void>(s.update(0,1,{0,0,1},{0,1,0},false,kStep));
    // The camera swings a quarter turn with the stick held: 0.025 a frame.
    const auto a = s.update(0,1,{1,0,0},{0,1,0},false,kStep);
    CHECK(a[2] > 0.99f && a[0] > 0.01f && a[0] < 0.03f);
    Point b = a;
    for (int i = 0; i < 120; ++i) b = s.update(0,1,{1,0,0},{0,1,0},false,kStep);
    CHECK(near(b,{1,0,0},0.02f));
}

OPENUSM_TEST(WorldStick, held_stick_goes_past_an_overhang) {
    // Up a wall that faces -z, then the ceiling over it: pushed all along, he
    // goes on away from the wall, although the camera would send him back.
    WorldStick s;
    const Point look{0,0,1}, wall{0,0,-1}, ceiling{0,-1,0};
    CHECK(near(s.update(0,1,look,wall,true,kStep),{0,1,0}));
    CHECK(near(s.update(0,1,look,ceiling,true,kStep),{0,0,-1}));
    for (int i = 0; i < 60; ++i) CHECK(near(s.update(0,1,look,ceiling,true,kStep),{0,0,-1}));
    // Let go and pushed again it is the camera's.
    static_cast<void>(s.update(0,0,look,ceiling,true,kStep));
    CHECK(near(s.update(0,1,look,ceiling,true,kStep),{0,0,1}));
}

OPENUSM_TEST(WorldStick, ledge_up_turns_round_the_edge) {
    openusm::world::WalkController::Ledge l;
    l.up = {0,0,-1};
    l.forward = {0,1,0};
    l.resume_normal = Point{0,-1,0};
    CHECK(near(openusm::world::ledge_up(l,0),l.up));
    CHECK(near(openusm::world::ledge_up(l,1),{0,-1,0}));
    l.resume_normal = Point{0,0,1};  // round a thin wall: over its edge
    CHECK(near(openusm::world::ledge_up(l,0.5f),{0,1,0}));
    CHECK(near(openusm::world::ledge_up(l,1),{0,0,1}));
    l = {};  // a flat top: the rows are squared already, the clip starts on the wall
    l.up = {0,1,0};
    l.forward = {0,0,1};
    CHECK(near(openusm::world::ledge_up(l,0),{0,0,-1}));
    CHECK(near(openusm::world::ledge_up(l,1),{0,1,0}));
    l.from_ground = true;
    l.resume_normal = Point{0,0,-1};
    CHECK(near(openusm::world::ledge_up(l,0),{0,1,0}));
    CHECK(near(openusm::world::ledge_up(l,1),{0,0,-1}));

    // Held up over the thin wall he comes down the other side.
    WorldStick s;
    l = {};
    l.up = {0,0,-1};
    l.forward = {0,1,0};
    l.resume_normal = Point{0,0,1};
    static_cast<void>(s.update(0,1,{0,0,1},l.up,true,kStep));
    Point d{};
    for (int i = 0; i <= 60; ++i)
        d = s.update(0,1,{0,0,1},openusm::world::ledge_up(l,static_cast<float>(i)/60),true,kStep);
    CHECK(d[1] < -0.99f);
}

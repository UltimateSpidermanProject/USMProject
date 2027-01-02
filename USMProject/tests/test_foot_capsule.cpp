// Tests for engine/world/foot_capsule: kerbs, low walls and steps on foot.

#include <algorithm>
#include <cmath>
#include <vector>

#include "test_harness.h"
#include "world/foot_capsule.h"
#include "world/jump_types.h"
#include "world/walk_controller.h"

using namespace openusm::world;

namespace {
constexpr float kStep = 1.0f/60, kOffset = 0.78f;

void slab(std::vector<Triangle>& s, float z0, float z1, float top) {
    append_box_surface(s,{0,top*0.5f,(z0+z1)*0.5f},{{{20,0,0},{0,top*0.5f,0},{0,0,(z1-z0)*0.5f}}});
}
std::vector<Triangle> floor_with(float height) {
    std::vector<Triangle> s;
    append_box_surface(s,{0,-0.5f,0},{{{20,0,0},{0,0.5f,0},{0,0,20}}});
    if (height > 0) slab(s,0,0.4f,height);
    return s;
}
// Where he ends after `seconds` running north from z = -2.
Point run(const std::vector<Triangle>& s, bool venom, float speed, float seconds, float* highest = nullptr) {
    Point at{0,0,-2};
    const auto body = foot_capsule(venom,kOffset);
    for (float t = 0; t < seconds; t += kStep) {
        CHECK(walk_foot_capsule(CollisionSurface(s),body,kOffset,at,{0,0,speed*kStep},kStep,nullptr));
        if (highest) *highest = std::max(*highest,at[1]);
    }
    return at;
}
}  // namespace

OPENUSM_TEST(FootCapsule, sizes) {
    const auto spidey = foot_capsule(false,kOffset), venom = foot_capsule(true,kOffset);
    CHECK(spidey.radius == 0.5f && venom.radius == 0.65f);
    CHECK(spidey.base-spidey.radius > 0.1f && spidey.base-spidey.radius < 0.25f);
}

OPENUSM_TEST(FootCapsule, a_kerb_is_walked_over_and_a_waist_high_wall_stops) {
    for (const float height : {0.15f,0.3f,0.45f}) {
        float top = 0;
        const auto s = floor_with(height);
        const auto at = run(s,false,8.3f,1.5f,&top);
        CHECK_MSG(at[2] > 5 && at[1] == 0 && top >= height-1e-3f, "running over a kerb");
    }
    for (const float height : {0.8f,1.2f}) {
        const auto s = floor_with(height);
        const auto at = run(s,false,8.3f,2);
        CHECK_MSG(std::fabs(at[2]+0.5f) < 0.01f, "stopped by the wall at his radius");
        CHECK(at[1] < 0.02f);
        CHECK(std::fabs(run(s,true,12.6f,2)[2]+0.65f) < 0.02f);
    }
    // A run carries him over what a walk does not.
    const auto s = floor_with(0.5f);
    CHECK(run(s,false,8.3f,2)[2] > 1);
    CHECK(run(s,false,2.6f,3)[2] < 0);
}

OPENUSM_TEST(FootCapsule, steep_ground) {
    // A plane through the origin that rises to the north.
    const auto slope = [](float normal_y) {
        const float rise = std::sqrt(1-normal_y*normal_y)/normal_y*10;
        return std::vector<Triangle>{{{{-10,-rise,-10},{-10,rise,10},{10,rise,10}}},{{{-10,-rise,-10},{10,rise,10},{10,-rise,-10}}}};
    };
    const auto ground = [&](float normal_y, float* found) {
        const auto s = slope(normal_y);
        return ground_height(CollisionSurface(s),{1,1,0},-1,found).has_value();
    };
    float found = 0;
    CHECK(ground(0.72f,&found) && std::fabs(found-0.72f) < 1e-3f);
    CHECK(!ground(0.69f,nullptr));  // 0x5444C1
    const auto thin = foot_capsule(false,kOffset,true), wide = foot_capsule(false,kOffset);
    CHECK(thin.radius == 0.3f && foot_capsule(true,kOffset,true).radius == 0.5f && thin.base < wide.base);
    // A pillar 0.4 from him: only the thin capsule passes it.
    auto s = slope(0.72f);
    append_box_surface(s,{0.9f,0,0},{{{0.5f,0,0},{0,9,0},{0,0,0.5f}}});
    const auto climb = [&](float normal_y) {
        WalkController body;
        body.position = {0,-1.5f*std::sqrt(1-0.72f*0.72f)/0.72f,-1.5f};
        body.grounded = true;
        body.ground_normal_y = normal_y;
        for (int i = 0; i < 90 && body.grounded; ++i) {
            const bool stood = walk_foot_capsule(CollisionSurface(s),foot_capsule(false,kOffset,body.ground_normal_y <= kFlatGround),
                                                 kOffset,body.position,{0,0,2*kStep},kStep,nullptr,&body.ground_normal_y);
            body.grounded = stood;
        }
        return body.position;
    };
    const auto end = climb(0.72f);
    CHECK_MSG(end[2] > 1 && std::fabs(end[0]) < 0.01f, "past the pillar without going round it");
}

OPENUSM_TEST(FootCapsule, steps_down_and_ledges) {
    std::vector<Triangle> s;
    slab(s,-20,0,3);                       // a platform and, below it, a step
    slab(s,0,1.5f,2.2f);
    append_box_surface(s,{0,-0.5f,0},{{{20,0,0},{0,0.5f,0},{0,0,20}}});
    const auto body = foot_capsule(false,kOffset);
    Point at{0,3,-2};
    bool stood = true;
    while (stood && at[2] < 5) stood = walk_foot_capsule(CollisionSurface(s),body,kOffset,at,{0,0,8.3f*kStep},kStep,nullptr);
    CHECK(!stood && at[2] > 1.4f && at[2] < 2);  // over the 0.8 step, not over the 2.2 one
}

// A shallow approach to a long facade still has to take away the inward
// component (0x6035D0), even when almost all the step is parallel to it.
OPENUSM_TEST(FootCapsule, shallow_contact_keeps_both_heroes_outside_the_wall) {
    auto s = floor_with(0);
    slab(s,1,2,4);
    for (const bool venom : {false,true}) {
        const auto body = foot_capsule(venom,venom ? 0.95f : kOffset);
        const Point from{4,0,1-body.radius-0.012f};
        const Point to{4.2f,0,from[2]+0.016f};
        Point velocity{12,0,0.96f};
        const auto at = sweep_foot_capsule(CollisionSurface(s),body,from,to,&velocity);
        CHECK(at[2] <= 1-body.radius && at[2] > from[2]);
        CHECK(std::fabs(at[0]-to[0]) < 1e-3f);
        CHECK(std::fabs(velocity[2]) < 1e-3f && std::fabs(velocity[0]-12) < 1e-3f);
    }
}

OPENUSM_TEST(FootCapsule, slides_along_a_wall_and_stops_in_a_corner) {
    std::vector<Triangle> s = floor_with(0);
    append_box_surface(s,{5,2,0},{{{1,0,0},{0,2,0},{0,0,20}}});
    append_box_surface(s,{0,2,6},{{{20,0,0},{0,2,0},{0,0,1}}});
    const auto body = foot_capsule(false,kOffset);
    Point at{3,0,0}, momentum{5,0,5};
    for (int i = 0; i < 30; ++i) CHECK(walk_foot_capsule(CollisionSurface(s),body,kOffset,at,{5*kStep,0,5*kStep},kStep,&momentum));
    CHECK(std::fabs(at[0]-3.5f) < 0.01f && at[2] > 2.4f && at[2] < 2.6f);
    CHECK(std::fabs(momentum[0]) < 1e-2f && std::fabs(momentum[2]-5) < 1e-2f);
    for (int i = 0; i < 90; ++i) CHECK(walk_foot_capsule(CollisionSurface(s),body,kOffset,at,{5*kStep,0,5*kStep},kStep,&momentum));
    CHECK(std::fabs(at[0]-3.5f) < 0.01f && std::fabs(at[2]-4.5f) < 0.01f && at[1] == 0);
}

namespace {
// One step in the air at `at`, holding the stick-to-walls button.
WalkController reach_for_a_wall(const std::vector<Triangle>& s, const Point& at, bool interruptable = true,
                                const Point& facing = {0,0,1}) {
    static const JumpProfile profile{};
    WalkController body;
    body.position = at;
    body.grounded = false;
    TraversalInput input;
    input.jump_profile = &profile;
    input.floor_offset = kOffset;
    input.climb = true;
    input.interruptable = interruptable;
    input.actor_forward = input.forward = facing;
    body.step_traversal(CollisionSurface(s),input,kStep);
    return body;
}
}  // namespace

// The ray that stands him on the surface must not start behind what he has at
// his back: a wall across an alley, or the floor under an awning.
OPENUSM_TEST(FootCapsule, a_wall_is_taken_from_his_side) {
    auto s = floor_with(0);
    append_box_surface(s,{0,10,2},{{{20,0,0},{0,10,0},{0,0,1}}});    // face at z = 1
    append_box_surface(s,{0,10,-2},{{{20,0,0},{0,10,0},{0,0,1}}});   // face at z = -1
    const auto alley = reach_for_a_wall(s,{0,6,0.2f});
    CHECK(alley.wall_normal.has_value());
    CHECK(alley.wall_normal && (*alley.wall_normal)[2] < -0.9f);
    CHECK(alley.position[2] > 0.7f && alley.position[2] < 1);
    CHECK_FALSE(reach_for_a_wall(s,{0,6,0.2f},false).wall_normal.has_value());
    // 0x6A5EFD: with his back to it he does not take it.
    CHECK_FALSE(reach_for_a_wall(s,{0,6,0.2f},true,{0,0,-1}).wall_normal.has_value());

    auto awning = floor_with(0);
    append_box_surface(awning,{0,3.1f,0},{{{4,0,0},{0,0.1f,0},{0,0,4}}});  // underside at y = 3
    const auto under = reach_for_a_wall(awning,{0,1,0});
    CHECK(under.wall_normal && (*under.wall_normal)[1] < -0.9f);
    CHECK(under.position[1] > 2 && under.position[1] < 3);
}

OPENUSM_TEST(FootCapsule, a_climber_stays_above_a_sloped_roof) {
    // y = 5 + z, with the walkable side facing up and back.
    const std::vector<Triangle> roof{
        {Point{-8,1,-4},Point{-8,9,4},Point{8,9,4}},
        {Point{-8,1,-4},Point{8,9,4},Point{8,1,-4}}};
    TraversalInput input;
    input.climb = true;
    input.forward = {0,0,1};
    for (const bool venom : {false,true}) {
        input.venom = venom;
        WalkController body;
        body.position = {0,4.7f,-0.35f};
        body.grounded = false;
        for (int i = 0; i < 5; ++i) {
            body.step_traversal(roof,input,kStep);
            CHECK(body.wall_normal && (*body.wall_normal)[1] > 0.6f);
            const auto actor = body.crawl_origin(venom);
            CHECK(actor[1]-5.0f-actor[2] > 0.4f);
        }
    }
}

// 0x47C0DB asks for a centimetre a frame; at 120 steps a second a slow crawl
// makes less than that in each and still has to see the edge.
OPENUSM_TEST(FootCapsule, a_slow_crawl_sees_the_top) {
    auto s = floor_with(0);
    append_box_surface(s,{0,4,3},{{{20,0,0},{0,4,0},{0,0,2}}});  // face at z = 1, top at y = 8
    static const JumpProfile profile{};
    WalkController body;
    body.position = {0,6,1-0.42f};
    body.grounded = false;
    body.wall_normal = Point{0,0,-1};
    TraversalInput input;
    input.jump_profile = &profile;
    input.floor_offset = kOffset;
    input.climb = input.interruptable = true;
    input.actor_forward = {0,1,0};
    input.root_motion = Point{0,0.006f,0};
    for (int i = 0; i < 600 && !body.ledge && body.wall_normal; ++i) body.step_traversal(CollisionSurface(s),input,1.0f/120);
    CHECK_MSG(body.ledge.has_value() && body.ledge->landing[1] > 7.9f, "takes the top as a transition");
}

// 0x68A9D0: a face nobody crawls on is no wall, from the ground, from the air
// or under a hero who already crawls.
OPENUSM_TEST(FootCapsule, a_face_marked_no_crawl_is_not_taken) {
    auto s = floor_with(0);
    append_box_surface(s,{0,10,2},{{{20,0,0},{0,10,0},{0,0,1}}});  // face at z = 1
    FaceMarks marks;
    for (const auto& t : s) if (t[0][1] > 0.5f || t[1][1] > 0.5f || t[2][1] > 0.5f) marks.no_crawl.insert(face_key(t));
    static const JumpProfile profile{};
    const auto step = [&](const FaceMarks* no_crawl, bool ground, bool crawling) {
        WalkController body;
        body.position = {0,ground ? 0.0f : 6.0f,0.45f};
        body.grounded = ground;
        if (crawling) {
            body.wall_normal = Point{0,0,-1};
            body.position[2] = 1-0.42f;
        }
        TraversalInput input;
        input.jump_profile = &profile;
        input.floor_offset = kOffset;
        input.climb = true;
        input.interruptable = true;
        input.actor_forward = input.forward = {0,0,1};
        input.movement = {0,0,1};
        input.action_done = false;
        input.root_motion = Point{};
        body.step_traversal(CollisionSurface(s,nullptr,nullptr,no_crawl),input,kStep);
        return body;
    };
    CHECK_MSG(step(nullptr,true,false).ledge.has_value(), "runs up a plain wall");
    CHECK_MSG(!step(&marks,true,false).ledge.has_value(), "not up a marked one");
    CHECK_MSG(step(nullptr,false,false).wall_normal.has_value(), "takes a plain wall in the air");
    CHECK_MSG(!step(&marks,false,false).wall_normal.has_value(), "not a marked one");
    CHECK_MSG(step(nullptr,false,true).wall_normal.has_value(), "stays on a plain wall");
    CHECK_MSG(!step(&marks,false,true).wall_normal.has_value(), "falls off a marked one");
}

// 0x469EF0 / 0x449D90: only the type of the jump he is in refuses a double jump.
OPENUSM_TEST(FootCapsule, a_swing_gives_the_double_jump_back) {
    const auto s = floor_with(0);
    static const JumpProfile profile{};
    const auto jumps = [&](jump::JumpType type) {
        WalkController body;
        body.position = {0,40,0};
        body.grounded = body.air_jump_available = false;  // spent before the swing
        body.profiled_jump = true;
        body.jump_type = static_cast<std::uint8_t>(type);
        body.time_in_jump = 0.5f;
        TraversalInput input;
        input.jump_profile = &profile;
        input.floor_offset = kOffset;
        input.forward = input.actor_forward = {0,0,1};
        input.jump = input.jump_held = true;
        body.step_traversal(CollisionSurface(s),input,kStep);
        return body.air_jump_fired;
    };
    CHECK_MSG(jumps(jump::JumpType::FastSwing), "out of a swing");
    CHECK_MSG(!jumps(jump::JumpType::Double), "not a third one");
    CHECK_MSG(!jumps(jump::JumpType::DoubleIdle), "nor from a standing one");
}

// A face 5 m or more away whose plane passes by him is not beside him.
OPENUSM_TEST(FootCapsule, a_far_face_in_the_same_plane_is_not_the_nearest) {
    static const JumpProfile profile{};
    const auto takes = [&](const std::vector<Triangle>& s, const FaceMarks* marks) {
        WalkController body;
        body.position = {0,6,0.45f};
        body.grounded = false;
        TraversalInput input;
        input.jump_profile = &profile;
        input.floor_offset = kOffset;
        input.climb = input.interruptable = true;
        input.actor_forward = input.forward = {0,0,1};
        input.action_done = false;
        input.root_motion = Point{};
        body.step_traversal(CollisionSurface(s,nullptr,nullptr,marks),input,kStep);
        return body.wall_normal.has_value();
    };
    auto wall = floor_with(0);
    append_box_surface(wall,{0,10,2},{{{20,0,0},{0,10,0},{0,0,1}}});  // face at z = 1
    CHECK(takes(wall,nullptr));
    // One 10 m to the side, its face 1 cm from him.
    append_box_surface(wall,{40,10,1.46f},{{{10,0,0},{0,10,0},{0,0,1}}});
    CHECK_MSG(takes(wall,nullptr), "still the wall in front of him");
    // And a wall nobody crawls on, in front of him, with that one free.
    auto barred = floor_with(0);
    append_box_surface(barred,{0,10,2},{{{20,0,0},{0,10,0},{0,0,1}}});
    FaceMarks marks;
    for (const auto& t : barred) if (t[0][1] > 0.5f || t[1][1] > 0.5f || t[2][1] > 0.5f) marks.no_crawl.insert(face_key(t));
    append_box_surface(barred,{40,10,1.46f},{{{10,0,0},{0,10,0},{0,0,1}}});
    CHECK_MSG(!takes(barred,&marks), "a far face does not make it one to take");
}

OPENUSM_TEST(FootCapsule, a_rise_under_an_overhang_stops) {
    auto s = floor_with(0);
    append_box_surface(s,{0,10,0},{{{20,0,0},{0,2,0},{0,0,20}}});  // its underside at y = 8
    static const JumpProfile profile{};
    // Out of a swing 0.5 under it, the head already inside; and well under it.
    for (const float under : {0.5f,1.5f}) {
        WalkController body;
        body.position = {0,8-under-kOffset,0};
        body.grounded = false;
        body.vertical_speed = 11;
        body.momentum = {-20,0,0};
        TraversalInput input;
        input.jump_profile = &profile;
        input.floor_offset = kOffset;
        input.forward = input.actor_forward = {-1,0,0};
        for (int i = 0; i < 12; ++i) {
            body.step_traversal(CollisionSurface(s),input,kStep);
            CHECK_MSG(body.position[1]+kOffset < 8, "the origin stays under it");
        }
        CHECK(body.position[0] < -1);
    }
}

OPENUSM_TEST(FootCapsule, player_jump_height_scales_the_apex) {
    const auto floor = floor_with(0);
    JumpProfile profile{};
    profile.run_height = 3;
    const auto peak = [&](const JumpProfile* active_profile, float scale, bool charged = false) {
        WalkController body;
        body.position = {0,0,0};
        body.grounded = true;
        TraversalInput input;
        input.jump_profile = active_profile;
        input.jump_height_scale = scale;
        input.floor_offset = kOffset;
        input.jump = input.jump_held = !charged;
        input.venom = input.ability = charged;
        if (charged) input.action_done = false;
        float top = body.position[1];
        for (int i = 0; i < 240; ++i) {
            body.step_traversal(CollisionSurface(floor),input,kStep);
            input.jump = false;
            if (charged && i == 1) input.action_done = true;
            top = std::max(top,body.position[1]);
        }
        return top;
    };
    const JumpProfile* authored = &profile;
    for (const auto* active_profile : {authored,static_cast<const JumpProfile*>(nullptr)}) {
        const float normal = peak(active_profile,1.0f);
        CHECK(normal > 0.5f);
        CHECK(peak(active_profile,2.0f) > 1.7f*normal);
        CHECK(peak(active_profile,0.5f) < 0.7f*normal);
    }
    profile.allow_super_jump = true;
    profile.type_height[static_cast<std::size_t>(jump::JumpType::SuperJumpRun)] = 8;
    const float charged = peak(&profile,1.0f,true);
    CHECK(charged > 2.0f);
    CHECK(peak(&profile,2.0f,true) > 1.7f*charged);
    CHECK(peak(&profile,0.5f,true) < 0.7f*charged);
}

// The corner of a roof with parapets of 1 m: their top beside him is no ceiling.
OPENUSM_TEST(FootCapsule, he_jumps_in_the_corner_of_a_parapet) {
    auto s = floor_with(0);
    append_box_surface(s,{-0.65f,0.5f,0},{{{0.15f,0,0},{0,0.5f,0},{0,0,20}}});  // x = -0.8 .. -0.5
    append_box_surface(s,{0,0.5f,-0.65f},{{{20,0,0},{0,0.5f,0},{0,0,0.15f}}});
    JumpProfile profile;
    profile.run_height = 3;
    WalkController body;
    body.position = {-0.3f,0,-0.3f};
    body.grounded = true;
    float top = 0;
    for (int i = 0; i < 60; ++i) {
        TraversalInput input;
        input.jump_profile = &profile;
        input.floor_offset = kOffset;
        input.forward = input.actor_forward = {-0.7f,0,-0.7f};
        input.jump = i == 0;
        input.jump_held = true;
        body.step_traversal(CollisionSurface(s),input,kStep);
        top = std::max(top,body.position[1]);
    }
    CHECK_MSG(top > 1, "he leaves the ground");
}

// "crawl_transition" goes to no other state (0x488680): a jump pressed during
// a corner is lost.
OPENUSM_TEST(FootCapsule, a_corner_is_not_cut_by_a_jump) {
    const auto s = floor_with(0);
    static const JumpProfile profile{};
    WalkController body;
    body.position = {0,6,0};
    body.grounded = false;
    body.wall_normal = Point{0,0,1};
    body.ledge.emplace();
    TraversalInput input;
    input.jump_profile = &profile;
    input.floor_offset = kOffset;
    input.jump = true;
    input.root_motion = Point{};
    body.step_traversal(CollisionSurface(s),input,kStep);
    CHECK(body.ledge.has_value());
    CHECK_FALSE(body.wind_up.has_value());
    CHECK_FALSE(body.profiled_jump);
    CHECK(body.position[1] == 6);
}

// Falling beside a low box with the feet already under its edge: he ends on
// it, not inside.
OPENUSM_TEST(FootCapsule, feet_under_an_edge_land_on_it) {
    auto s = floor_with(0);
    append_box_surface(s,{0,1,0},{{{2,0,0},{0,1,0},{0,0,2}}});  // top at y = 2
    static const JumpProfile profile{};
    WalkController body;
    body.position = {0,1.8f,0};
    body.grounded = false;
    body.vertical_speed = -5;
    TraversalInput input;
    input.jump_profile = &profile;
    input.floor_offset = kOffset;
    body.step_traversal(CollisionSurface(s),input,kStep);
    CHECK(body.grounded);
    CHECK(std::fabs(body.position[1]-2) < 1e-3f);
}

// On a car the surface has nothing near his feet: he stays on its roof.
OPENUSM_TEST(FootCapsule, he_stands_on_a_support_of_its_own) {
    const auto s = floor_with(0);
    static const JumpProfile profile{};
    WalkController body;
    body.position = {0,1.8f,0};
    body.grounded = true;
    TraversalInput input;
    input.jump_profile = &profile;
    input.floor_offset = kOffset;
    input.support = 1.8f;
    for (int i = 0; i < 30; ++i) body.step_traversal(CollisionSurface(s),input,kStep);
    CHECK(body.grounded);
    CHECK(body.position[1] == 1.8f);
    input.support.reset();
    body.step_traversal(CollisionSurface(s),input,kStep);
    CHECK_FALSE(body.grounded);
}

// Pushed into the wedge between a wall and the corner of a low box he comes
// to rest (it is where Venom shook, in the street at -345.6,-362).
OPENUSM_TEST(FootCapsule, a_wedge_does_not_shake_him) {
    auto s = floor_with(0);
    append_box_surface(s,{0.65f+1,5,0},{{{1,0,0},{0,5,0},{0,0,20}}});         // face at x = 0.65
    append_box_surface(s,{0.5f,0.35f,1.1f},{{{0.48f,0,-0.28f},{0,0.35f,0},{0.17f,0,0.3f}}});
    const auto body = foot_capsule(true,0.95f);
    Point at{0,0,0};
    for (int i = 0; i < 120; ++i) walk_foot_capsule(CollisionSurface(s),body,0.95f,at,{0.093f,0,0.038f},kStep,nullptr);
    float low = at[2], high = at[2];
    for (int i = 0; i < 60; ++i) {
        walk_foot_capsule(CollisionSurface(s),body,0.95f,at,{0.093f,0,0.038f},kStep,nullptr);
        low = std::min(low,at[2]);
        high = std::max(high,at[2]);
    }
    CHECK(high-low < 0.01f);
}

// Let go of the underside of a slab, he falls from under it; his feet are not
// put on top of it.
OPENUSM_TEST(FootCapsule, off_a_ceiling_he_stays_under_it) {
    const JumpProfile profile{};
    for (const bool venom : {false,true}) {
        auto s = floor_with(0);
        append_box_surface(s,{0,8.1f,0},{{{10,0,0},{0,0.1f,0},{0,0,10}}});
        WalkController hero;
        hero.wall_normal = Point{0,-1,0};
        hero.position = {0,7.8f,0};
        TraversalInput input;
        input.venom = venom;
        input.floor_offset = venom ? 0.948f : kOffset;
        input.jump_profile = &profile;
        input.jump = true;
        const auto from = hero.crawl_origin(venom);
        hero.step_traversal(s,input,kStep);
        CHECK_FALSE(hero.wall_normal.has_value());
        CHECK(std::fabs(hero.position[1]+input.floor_offset-from[1]) < 0.3f);
        input.jump = false;
        float highest = -100;
        for (int i = 0; i < 180; ++i) {
            hero.step_traversal(s,input,kStep);
            highest = std::max(highest,hero.position[1]+input.floor_offset);
        }
        CHECK(highest < 8);
        CHECK(hero.grounded && hero.position[1] < 0.1f);
    }
}

// Under a ceiling and against a pillar at once, crawling into the corner: he
// ends in it, not inside the pillar.
OPENUSM_TEST(FootCapsule, a_crawl_never_enters_a_pillar) {
    for (const bool venom : {false,true}) {
        std::vector<Triangle> s;
        append_box_surface(s,{0.5f,5,0},{{{0.5f,0,0},{0,5,0},{0,0,10}}});  // the wall, its face at x = 0
        append_box_surface(s,{-0.5f,3.25f,3.5f},{{{0.5f,0,0},{0,3.25f,0},{0,0,2.5f}}});  // a pillar on it, from z = 1
        append_box_surface(s,{-0.625f,6.625f,3.5f},{{{0.625f,0,0},{0,0.125f,0},{0,0,2.6f}}});  // and its cap
        WalkController hero;
        hero.wall_normal = Point{-1,0,0};
        hero.position = {-0.17f,5.08f,-0.16f};
        TraversalInput input;
        input.venom = venom;
        input.climb = true;
        input.floor_offset = venom ? 0.948f : kOffset;
        input.root_motion = Point{0,0.03f,0.05f};
        input.actor_forward = {0,0.51f,0.86f};
        for (int i = 0; i < 240; ++i) {
            hero.step_traversal(s,input,kStep);
            if (hero.ledge || !hero.wall_normal) break;  // a transition took the corner
            const auto at = hero.crawl_origin(venom);
            CHECK(at[2] < 1);
        }
    }
}

// A fall on a face too steep to stand on (the street at -268.8,12.6,-189.2)
// goes down it, not into what is behind.
OPENUSM_TEST(FootCapsule, a_fall_slides_down_a_steep_face) {
    auto s = floor_with(0);
    s.push_back({Point{0,20,-20},Point{0,20,20},Point{-4,0,20}});
    s.push_back({Point{0,20,-20},Point{-4,0,20},Point{-4,0,-20}});
    WalkController hero;
    hero.position = {-1,24,0};
    hero.grounded = false;
    hero.vertical_speed = -30;
    const JumpProfile profile{};
    TraversalInput input;
    input.jump_profile = &profile;
    input.floor_offset = kOffset;
    for (int i = 0; i < 240 && !hero.grounded; ++i) {
        hero.step_traversal(s,input,kStep);
        const auto at = hero.origin({0,1,0},kOffset);
        if (at[1] < 20) CHECK(at[0] < -4+at[1]*0.2f+0.01f);
    }
    CHECK_TRUE(hero.grounded);
}

// The room is asked for around the point he would touch (0x693B00): the edge of
// a sign beside him is not a reason to stick to the wall 8 m behind it.
OPENUSM_TEST(FootCapsule, the_edge_of_a_sign_is_no_wall) {
    auto s = floor_with(0);
    append_box_surface(s,{0,20,9},{{{20,0,0},{0,20,0},{0,0,1}}});         // a wall, its face at z = 8
    append_box_surface(s,{0,5,0.6f},{{{3,0,0},{0,0.4f,0},{0,0,0.1f}}});    // a sign under him
    CHECK_FALSE(reach_for_a_wall(s,{0,5.5f,0}).wall_normal.has_value());
}

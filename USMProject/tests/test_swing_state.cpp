// Tests for the retail web swing port (world/swing_state). The expected
// values are the PC_EXE rules quoted in swing_state.h/.cpp; the corpus case
// checks the per-hero BASE_AI rows the defaults were taken from.
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/ai_state_graph.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "test_harness.h"
#include "world/als_params.h"
#include "world/swing_state.h"
#include "world/walk_controller.h"

namespace {

using openusm::world::Point;
using openusm::world::SwingInput;
using openusm::world::SwingParams;
using openusm::world::SwingState;
using openusm::world::Triangle;

bool near(float a, float b, float tolerance = 1e-4f) { return std::abs(a-b) <= tolerance; }
float length(const Point& v) { return std::sqrt(v[0]*v[0]+v[1]*v[1]+v[2]*v[2]); }
Point minus(const Point& a, const Point& b) { return {a[0]-b[0],a[1]-b[1],a[2]-b[2]}; }

// A horizontal square at height y, two triangles.
std::vector<Triangle> slab(float y, float half = 50.0f) {
    return {Triangle{{{-half,y,-half},{half,y,-half},{half,y,half}}},
            Triangle{{{-half,y,-half},{half,y,half},{-half,y,half}}}};
}

// A swing hanging straight under an anchor 10 m up, already past the
// activation frame and the web firing.
SwingState hanging(Point& position, float target = 20.0f) {
    SwingState state;
    position = state.begin({0,0,0},{0,0,0},{0,10,0},{0,0,0},target);
    SwingInput input;
    input.move = {0,0,0};
    const SwingParams params;
    state.step(nullptr,position,{0,0,0},input,params,1.0f/30.0f);  // activation frame
    return state;
}

}  // namespace

OPENUSM_TEST(SwingState, ramp_matches_the_clamped_linear_map) {
    using openusm::world::swing_ramp;
    CHECK_TRUE(near(swing_ramp(0.5f,0,1,1.0f,1.5f),1.25f));
    CHECK_TRUE(near(swing_ramp(2.0f,0,1,1.0f,1.5f),1.5f));      // clamped above
    CHECK_TRUE(near(swing_ramp(-0.5f,0,-1,1.0f,0.5f),0.75f));   // reversed x range
    CHECK_TRUE(near(swing_ramp(30.0f,15,60,1.0f,3.5f),1.0f+2.5f/3.0f));
    CHECK_TRUE(near(swing_ramp(1.0f,0,2.0f,0.6f,0),0.3f));      // falling y range
    CHECK_TRUE(near(swing_ramp(5.0f,0,2.0f,0.6f,0),0));
    CHECK_TRUE(near(swing_ramp(7.0f,3,3,0.25f,9),0.25f));       // x0 == x1 -> y0
}

OPENUSM_TEST(SwingState, constraint_snaps_only_beyond_the_length) {
    using openusm::world::swing_constrain;
    const Point pivot{0,10,0};
    const Point inside{0,3,0};
    const auto kept = swing_constrain(inside,pivot,8.0f,0,1.0f/30);
    CHECK_TRUE(kept == inside);
    // Lenience 0: hard snap onto the sphere.
    const auto snapped = swing_constrain({0,0,0},pivot,8.0f,0,1.0f/30);
    CHECK_TRUE(near(snapped[1],2.0f));
    // lenience*dt = 0.5: half of the 2 m excess survives.
    const auto soft = swing_constrain({0,0,0},pivot,8.0f,15.0f,1.0f/30);
    CHECK_TRUE(near(soft[1],1.0f));
    // lenience*dt >= 1: unconstrained.
    const auto loose = swing_constrain({0,0,0},pivot,8.0f,60.0f,1.0f/30);
    CHECK_TRUE(near(loose[1],0.0f));
}

OPENUSM_TEST(SwingState, integration_uses_half_step_gravity_and_rederives_velocity) {
    using openusm::world::swing_integrate;
    const float dt = 0.1f;
    const Point gravity{0,-49.0f*dt,0};
    // Free: v' = v + g dt, x' = x + (v' - g dt / 2) dt.
    const auto free = swing_integrate({0,0,0},{1,0,0},{0,0,0},gravity,false,{},0,0,dt);
    CHECK_TRUE(near(free.velocity[1],-4.9f,1e-3f));
    CHECK_TRUE(near(free.position[1],-0.245f,1e-4f));
    CHECK_TRUE(near(free.position[0],0.1f));
    // Constrained: the velocity is re-derived from the constrained step plus
    // the half gravity step.
    const auto held = swing_integrate({0,0,0},{0,0,0},{0,0,0},gravity,true,{0,10,0},10.0f,0,dt);
    CHECK_TRUE(near(held.position[1],0.0f));
    CHECK_TRUE(near(held.velocity[1],-2.45f,1e-3f));
    // Below 1e-4 s the velocity is not re-derived.
    const auto tiny = swing_integrate({0,0,0},{2,0,0},{0,0,0},{0,0,0},true,{0,10,0},10.0f,0,5e-5f);
    CHECK_TRUE(near(tiny.velocity[0],2.0f));
}

OPENUSM_TEST(SwingState, max_anchor_distance_by_height) {
    using openusm::world::swing_max_anchor_distance;
    CHECK_TRUE(near(swing_max_anchor_distance(40.0f),72.0f));
    CHECK_TRUE(near(swing_max_anchor_distance(25.0f),72.0f));
    CHECK_TRUE(near(swing_max_anchor_distance(-3.0f),30.0f));
    CHECK_TRUE(near(swing_max_anchor_distance(0.0f),30.0f));
    CHECK_TRUE(near(swing_max_anchor_distance(12.5f),51.0f));
}

OPENUSM_TEST(SwingState, initial_length_eases_toward_the_target) {
    using openusm::world::swing_initial_length;
    CHECK_TRUE(near(swing_initial_length(10.0f,20.0f),10.0f));   // shorter than target: kept
    CHECK_TRUE(near(swing_initial_length(20.0f,10.0f),19.5f));   // max(17.5, 19.5)
    CHECK_TRUE(near(swing_initial_length(10.0f,9.0f),9.75f));    // max(9.75, 9.5)
}

OPENUSM_TEST(SwingState, sampling_window_averages_recent_velocity) {
    openusm::world::SwingSamplingWindow window;
    CHECK_TRUE(near(window.average(0.3f),0));  // reset window reads 0
    for (int i = 0; i < 30; ++i) window.push(1.0f/30,4.0f);
    CHECK_TRUE(near(window.average(0.3f),4.0f,1e-3f));
    // Half a second of 0 then a tenth of a second of 10: the last 0.3 s
    // hold one third at 10.
    for (int i = 0; i < 15; ++i) window.push(1.0f/30,0);
    for (int i = 0; i < 3; ++i) window.push(1.0f/30,10.0f);
    CHECK_TRUE(near(window.average(0.3f),10.0f/3,2e-2f));
    CHECK_TRUE(near(window.average(5.0f),window.average(1.0f)));  // duration clamped to 1 s
}

OPENUSM_TEST(SwingState, begin_rises_and_sets_up_the_web) {
    SwingState state;
    const auto position = state.begin({0,0,0},{3,0,0},{0,12,0},{0,0,0},20.0f);
    CHECK_TRUE(near(position[1],0.2f));
    CHECK_TRUE(state.attached);
    CHECK_TRUE(state.pendulum_active);
    CHECK_TRUE(near(state.constraint,12.0f));
    CHECK_TRUE(near(state.reel_target,-1.0f));
    CHECK_EQ(state.approach_mode,1);
    SwingState close;
    close.begin({0,0,0},{0,0,0},{0,2.5f,0},{0,0,0},20.0f);
    CHECK_FALSE(close.pendulum_active);  // shorter than 3 m
}

OPENUSM_TEST(SwingState, new_line_takes_up_initial_stretch_over_one_reference_frame) {
    // A 20 m reach shortened by 0.5 m at activation. Measure just the
    // initial pull, without gravity, ground avoidance or directional input.
    SwingParams params;
    params.gravity = 0;
    const auto pull = [&](int steps, float previous_lenience) {
        SwingState state;
        state.lenience = previous_lenience;
        auto p = state.begin({},{},{0,12,16},{},10);
        Point v{};
        float peak = 0;
        for (int i = 0; i < steps; ++i) {
            const auto next = state.step(nullptr,p,v,{},params,1.0f/static_cast<float>(30*steps));
            p = next.position;
            v = next.velocity;
            peak = std::max(peak,length(v));
        }
        CHECK_TRUE(near(length(minus(p,state.pivot)),19.5f,0.001f));
        return peak;
    };
    const float reference = pull(1,0);
    CHECK_TRUE(near(reference,(std::hypot(11.8f,16.0f)-19.5f)*30,0.001f));
    for (int steps : {2,4,8}) {
        CHECK_TRUE(near(pull(steps,0),reference,0.01f));
        CHECK_TRUE(near(pull(steps,15),reference,0.01f));
    }
}

OPENUSM_TEST(SwingState, web_fires_after_the_activation_frame_and_cancels_backwards_motion) {
    SwingState state;
    // Moving away from the anchor: the anchor angle is about 180 degrees.
    auto position = state.begin({0,0,0},{-8,0,0},{10,10,0},{0,0,0},20.0f,{0,1,0},{1,0,0});
    CHECK_TRUE(std::abs(state.anchor_angle_degrees) > 120.0f);
    const SwingParams params;
    SwingInput input;
    auto first = state.step(nullptr,position,{-8,0,0},input,params,1.0f/30);
    CHECK_FALSE(first.web_fired);
    auto second = state.step(nullptr,first.position,first.velocity,input,params,1.0f/30);
    CHECK_TRUE(second.web_fired);
    CHECK_TRUE(second.velocity_cancelled);
    CHECK_TRUE(std::abs(second.velocity[0]) < 1.0f);
    // Toward the anchor: no cancel.
    SwingState forward;
    position = forward.begin({0,0,0},{8,0,0},{10,10,0},{0,0,0},20.0f,{0,1,0},{1,0,0});
    CHECK_TRUE(std::abs(forward.anchor_angle_degrees) < 90.0f);
    first = forward.step(nullptr,position,{8,0,0},input,params,1.0f/30);
    second = forward.step(nullptr,first.position,first.velocity,input,params,1.0f/30);
    CHECK_TRUE(second.web_fired);
    CHECK_FALSE(second.velocity_cancelled);
}

OPENUSM_TEST(SwingState, the_actor_hangs_from_the_web_and_faces_its_travel) {
    using openusm::world::swing_reorient;
    const Point position{0,0,0}, visual{0,6,8}, velocity{0,-3,4};
    const Point up{0,1,0}, forward{1,0,0};
    // 0x44BFBE: swing_time^2 of the way in the first second, half after it.
    const auto still = swing_reorient(position,velocity,visual,up,forward,0.0f,1.0f/30);
    CHECK_TRUE(near(still.up[1],1) && near(still.forward[0],1));
    auto rows = swing_reorient(position,velocity,visual,up,forward,2.0f,1.0f/30);
    CHECK_TRUE(rows.up[1] < 1 && rows.up[2] > 0 && rows.forward[0] < 1 && rows.forward[2] > 0);
    // Four 1/120 s steps make the same turn as one 1/30 s frame (a fixed target).
    openusm::world::SwingRows fine{up,forward};
    for (int i = 0; i < 4; ++i) fine = swing_reorient(position,velocity,visual,fine.up,fine.forward,2.0f,1.0f/120);
    CHECK_TRUE(near(length(minus(fine.up,rows.up)),0,1e-3f) && near(length(minus(fine.forward,rows.forward)),0,1e-3f));
    for (int i = 0; i < 60; ++i) rows = swing_reorient(position,velocity,visual,rows.up,rows.forward,2.0f,1.0f/30);
    CHECK_TRUE(near(rows.up[1],0.6f,1e-3f) && near(rows.up[2],0.8f,1e-3f));  // toward the visual point
    CHECK_TRUE(near(rows.forward[1],-0.8f,1e-3f) && near(rows.forward[2],0.6f,1e-3f));  // velocity off the rope
    // Travel along the rope keeps the way the actor faces (0x44BF54).
    rows = swing_reorient(position,{0,6,8},visual,rows.up,rows.forward,2.0f,1.0f/30);
    CHECK_TRUE(near(rows.forward[1],-0.8f,1e-3f));
}

OPENUSM_TEST(SwingState, walls_bounce_or_hold_the_swinger) {
    using openusm::world::SwingRequest;
    using openusm::world::swing_contact_angle;
    CHECK_TRUE(near(swing_contact_angle({0,0,1},{0,1,0},{0,0,1}),0,1e-2f));
    CHECK_TRUE(near(swing_contact_angle({1,0,0},{0,1,0},{0,0,1}),90,1e-2f));
    CHECK_TRUE(near(swing_contact_angle({-1,0,0},{0,1,0},{0,0,1}),270,1e-2f));
    const SwingParams params;
    SwingInput input;
    constexpr float dt = 1.0f/30;
    const auto facing_z = [](Point& position) {
        SwingState state;
        position = state.begin({0,0,0},{0,0,0},{0,10,0},{0,0,0},20.0f,{0,1,0},{0,0,1});
        return state;
    };
    Point position{};
    // Fast along a wall on either side.
    for (const float side : {1.0f,-1.0f}) {
        auto state = facing_z(position);
        static_cast<void>(state.step(nullptr,position,{0,0,0},input,params,dt));
        state.contact = SwingState::Contact{{-side*0.3f,0,0},{side,0,0}};
        static_cast<void>(state.step(nullptr,position,{0,0,15},input,params,dt));
        CHECK_EQ(int(state.request),int(side > 0 ? SwingRequest::BounceRight : SwingRequest::BounceLeft));
        CHECK_EQ(state.contact_mode,2);
        CHECK_TRUE(state.since_collision < 1e-6f);
        CHECK_FALSE(state.contact.has_value());
    }
    // Slowly under the pivot: he holds on until the stick moves.
    auto state = facing_z(position);
    static_cast<void>(state.step(nullptr,position,{0,0,0},input,params,dt));
    state.contact = SwingState::Contact{{0.3f,position[1],0},{-1,0,0}};
    static_cast<void>(state.step(nullptr,position,{0,0,2},input,params,dt));
    CHECK_EQ(int(state.request),int(SwingRequest::StickyHangRight));  // (n x Y) . z = -1
    CHECK_EQ(state.contact_mode,1);
    const Point low{0,1,0}, high{0,2,0};
    CHECK_TRUE(state.grip(low,high) == high);
    CHECK_TRUE(state.grip(high,low) == high);
    auto held = state.step(nullptr,position,{0,0,2},input,params,dt);
    CHECK_TRUE(near(held.position[0],0.3f-0.58f) && near(length(held.velocity),0));
    CHECK_EQ(int(state.request),int(SwingRequest::None));
    CHECK_TRUE(near(std::abs(state.body_forward[2]),1) && near(state.body_up[1],1));
    input.move = {0,0,1};
    input.sticky_hang_state = true;
    held = state.step(nullptr,held.position,held.velocity,input,params,dt);
    CHECK_TRUE(state.request == SwingRequest::PushOffLeft || state.request == SwingRequest::PushOffRight);
    CHECK_EQ(state.contact_mode,0);
    CHECK_TRUE(state.grip(low,high) == low);  // ordinary right-hand swing
    CHECK_TRUE(held.velocity[2] > 3);  // 5 along the actor's z (0x91F758), less the drop
    // Outside the Swing category (the launch, a bounce) a contact is not read.
    auto launch = facing_z(position);
    input = {};
    input.swing_category = false;
    static_cast<void>(launch.step(nullptr,position,{0,0,0},input,params,dt));
    launch.contact = SwingState::Contact{{0.3f,0,0},{-1,0,0}};
    static_cast<void>(launch.step(nullptr,position,{0,0,15},input,params,dt));
    CHECK_EQ(int(launch.request),int(SwingRequest::None));
    CHECK_TRUE(launch.since_collision > 10);
}

OPENUSM_TEST(SwingState, reeling_up_asks_for_its_animation_and_back) {
    using openusm::world::SwingRequest;
    Point position{};
    auto state = hanging(position);
    const SwingParams params;
    SwingInput input;
    input.reel_up = true;
    static_cast<void>(state.step(nullptr,position,{0,0,0},input,params,1.0f/30));
    CHECK_EQ(int(state.request),int(SwingRequest::ReelUp));
    CHECK_EQ(std::string(openusm::world::swing_request_category(state.request)),std::string("Swing_Reel_Up"));
    static_cast<void>(state.step(nullptr,position,{0,0,0},input,params,1.0f/30));
    CHECK_EQ(int(state.request),int(SwingRequest::None));
    input.reel_up = false;
    static_cast<void>(state.step(nullptr,position,{0,0,0},input,params,1.0f/30));
    CHECK_EQ(int(state.request),int(SwingRequest::Swing));
    CHECK_EQ(state.contact_mode,0);
}

OPENUSM_TEST(SwingState, reel_buttons_change_the_length_at_the_retail_rates) {
    Point position;
    auto state = hanging(position);
    const SwingParams params;
    const float dt = 1.0f/30;
    SwingInput input;
    input.reel_out = true;
    const float before = state.constraint;
    state.step(nullptr,position,{0,0,0},input,params,dt);
    CHECK_TRUE(near(state.constraint-before,10.0f*dt*1.1f,1e-4f));
    // Inside reel_buttons_delay the rate is 11.
    SwingParams delayed;
    delayed.reel_buttons_delay = 0.5f;
    auto quick = hanging(position);
    const float start = quick.constraint;
    input.reel_out_held = 0.1f;
    quick.step(nullptr,position,{0,0,0},input,delayed,dt);
    CHECK_TRUE(near(quick.constraint-start,11.0f*dt*1.1f,1e-4f));
    // Reeling up shortens by 10 per second, without the 1.1 factor.
    auto up = hanging(position);
    const float top = up.constraint;
    SwingInput reel;
    reel.reel_up = true;
    up.step(nullptr,position,{0,0,0},reel,params,dt);
    CHECK_TRUE(near(top-up.constraint,10.0f*dt,1e-4f));
}

OPENUSM_TEST(SwingState, length_floor_is_five_metres) {
    SwingState state;
    auto position = state.begin({0,0,0},{0,0,0},{0,4,0},{0,0,0},20.0f);
    const SwingParams params;
    SwingInput input;
    auto step = state.step(nullptr,position,{0,0,0},input,params,1.0f/30);
    CHECK_FALSE(step.at_minimum_length);  // activation frame does no update
    step = state.step(nullptr,step.position,step.velocity,input,params,1.0f/30);
    CHECK_TRUE(step.at_minimum_length);
    CHECK_TRUE(near(state.constraint,5.0f));
    CHECK_TRUE(near(state.measured_length,5.0f));
}

OPENUSM_TEST(SwingState, boost_falls_off_with_the_swing_angle_and_cools_down) {
    Point position;
    auto state = hanging(position);
    state.swing_time = 3.0f;  // past the 2 s automatic thrust
    const SwingParams params;
    const float dt = 1.0f/30;
    SwingInput input;
    input.body_forward = {0,0,1};
    const Point velocity{10,0,0};
    // Fill the heading window with the same velocity in both copies.
    for (int i = 0; i < 30; ++i)
        for (auto& w : state.heading_window) w.push(dt,0);
    for (int i = 0; i < 30; ++i) {
        state.heading_window[0].push(dt,10);
        state.heading_window[1].push(dt,0);
        state.heading_window[2].push(dt,0);
    }
    auto boosted = state;
    input.boost = true;
    const auto with = boosted.step(nullptr,position,velocity,input,params,dt);
    input.boost = false;
    const auto without = state.step(nullptr,position,velocity,input,params,dt);
    // Hanging straight down: angle 0, t = (0 - -90) / 180 = 0.5, F = 50 * 0.75.
    // The pendulum is slack here (the actor sits at the length), so the
    // impulse reaches the velocity.
    CHECK_TRUE(near(with.velocity[0]-without.velocity[0],37.5f,0.05f));
    CHECK_TRUE(near(boosted.boost_cooldown_timer,1.0f));
    // A second press inside the cooldown does nothing extra.
    auto again = boosted;
    input.boost = true;
    const auto second = again.step(nullptr,with.position,with.velocity,input,params,dt);
    auto reference = boosted;
    input.boost = false;
    const auto plain = reference.step(nullptr,with.position,with.velocity,input,params,dt);
    CHECK_TRUE(near(second.velocity[0],plain.velocity[0]));
}

OPENUSM_TEST(SwingState, optional_limit_preserves_the_arc_and_caps_the_boost_and_displacement) {
    Point p;
    auto start = hanging(p);
    start.swing_time = 3.0f;  // past the automatic forward thrust
    const float dt = 1.0f/120;
    const auto run = [&](float limit) {
        auto state = start;
        SwingInput input;
        input.boost = true;
        input.horizontal_limit = limit;
        return state.step(nullptr,p,{6,-1,8},input,{},dt);
    };
    const auto normal = run(0);
    const auto slow = run(20);
    CHECK_TRUE(std::hypot(normal.velocity[0],normal.velocity[2]) > 40);
    CHECK_TRUE(near(slow.velocity[0],12) && near(slow.velocity[2],16));
    CHECK_TRUE(near(slow.position[0]-p[0],12*dt) && near(slow.position[2]-p[2],16*dt));
    CHECK_TRUE(normal.position[1] == slow.position[1] && normal.velocity[1] == slow.velocity[1]);
    CHECK_TRUE(run(60).velocity == normal.velocity && run(60).position == normal.position);
}

OPENUSM_TEST(SwingState, controller_limits_only_attached_horizontal_travel) {
    using namespace openusm::world;
    WalkController body;
    body.position = {0,20,0};
    body.grounded = false;
    body.momentum = {30,0,0};
    TraversalInput controls;
    controls.ability = true;
    controls.swing_speed_limit = 20;
    const auto floor = slab(0);
    const float dt = 1.0f/120;
    auto flying = body;
    flying.step_traversal(floor,controls,dt);
    CHECK_TRUE(flying.momentum[0] > 25);
    body.position = body.swing.begin(body.position,body.momentum,{0,40,0},body.position,20);
    body.step_traversal(floor,controls,dt);
    CHECK_TRUE(body.swing.attached);
    CHECK_TRUE(near(body.position[0],20*dt));
    CHECK_TRUE(body.momentum[0] <= 20 && body.momentum[0] > 19);
}

OPENUSM_TEST(SwingState, stick_thrust_prefers_the_swing_direction) {
    Point position;
    auto base = hanging(position,10.0f);  // target <= 15: no length scale
    base.swing_time = 3.0f;
    base.pendulum_active = false;  // measure the impulse alone
    const SwingParams params;
    const float dt = 1.0f/30;
    SwingInput input;
    input.body_up = {0.6f,0.8f,0};
    input.body_forward = {0,0,1};
    auto run = [&](const Point& move) {
        auto copy = base;
        input.move = move;
        return copy.step(nullptr,position,{0,0,0},input,params,dt).velocity;
    };
    const auto none = run({0,0,0});
    const auto ahead = minus(run({1,0,0}),none);
    const auto back = minus(run({-1,0,0}),none);
    // Lift 0.8 (speed under 15), thrust 16; forward scale 1.5, back 0.5;
    // both projected off the up row: |(1,0,0) - 0.6 up| = 0.8.
    CHECK_TRUE(near(length(ahead),16.0f*1.5f*dt*0.8f,1e-3f));
    CHECK_TRUE(near(length(back),16.0f*0.5f*dt*0.8f,1e-3f));
    CHECK_TRUE(near(ahead[0]*0.6f+ahead[1]*0.8f,0,1e-4f));  // perpendicular to up
}

OPENUSM_TEST(SwingState, release_waits_for_web_swing_timer) {
    Point position;
    auto state = hanging(position);
    const SwingParams params;
    SwingInput input;
    input.web_held = false;
    // hanging() ran one 1/30 s frame; 0.2 s is not reached yet.
    auto step = state.step(nullptr,position,{0,0,0},input,params,1.0f/30);
    CHECK_FALSE(step.can_release);
    for (int i = 0; i < 5; ++i) step = state.step(nullptr,step.position,step.velocity,input,params,1.0f/30);
    CHECK_TRUE(step.can_release);
    input.web_held = true;
    step = state.step(nullptr,step.position,step.velocity,input,params,1.0f/30);
    CHECK_FALSE(step.can_release);
    SwingParams parker;
    parker.allow_swing = false;
    step = state.step(nullptr,step.position,step.velocity,input,parker,1.0f/30);
    CHECK_TRUE(step.can_release);
}

OPENUSM_TEST(SwingState, clip_web_breaks_close_hits_and_wraps_far_ones) {
    const SwingParams params;
    SwingInput input;
    {
        Point position;
        auto state = hanging(position);
        const auto ceiling = slab(3.0f);  // 2.8 m above the actor
        const openusm::world::CollisionSurface surface{ceiling};
        state.step(&surface,position,{0,0,0},input,params,1.0f/30);
        CHECK_TRUE(state.web_broken);
    }
    {
        Point position;
        auto state = hanging(position);
        const auto ceiling = slab(7.0f);  // 6.8 m above the actor
        const openusm::world::CollisionSurface surface{ceiling};
        state.step(&surface,position,{0,0,0},input,params,1.0f/30);
        CHECK_FALSE(state.web_broken);
        CHECK_TRUE(near(state.pivot[1],7.0f));
    }
}

OPENUSM_TEST(SwingState, indexed_contacts_keep_the_same_pivot_and_motion) {
    using namespace openusm::world;
    auto scene = slab(7.0f);
    CollisionGrid grid;
    grid.rebuild(scene);
    const CollisionSurface plain{scene}, indexed{scene,&grid};
    Point position;
    auto a = hanging(position);
    auto b = a;
    const auto first = a.step(&plain,position,{0,0,0},{},{},1.0f/30);
    const auto second = b.step(&indexed,position,{0,0,0},{},{},1.0f/30);
    CHECK_TRUE(a.pivot == b.pivot && near(b.pivot[1],7.0f));
    CHECK_TRUE(first.position == second.position && first.velocity == second.velocity);
    CHECK_TRUE(a.constraint == b.constraint && a.web_broken == b.web_broken);
}

OPENUSM_TEST(SwingState, ground_avoidance_reels_in_near_the_floor) {
    const SwingParams params;
    SwingInput input;
    const float dt = 1.0f/30;
    auto make = [](Point& position) {
        SwingState state;
        position = state.begin({0,1,0},{0,0,0},{0,21,0},{0,1,0},8.0f);
        return state;
    };
    Point position;
    auto open = make(position);
    open.step(nullptr,position,{0,0,0},input,params,dt);  // activation frame
    const float free_before = open.constraint;
    open.step(nullptr,position,{0,0,0},input,params,dt);
    auto ground = make(position);
    const auto floor = slab(0.0f);
    const openusm::world::CollisionSurface surface{floor};
    ground.step(&surface,position,{0,0,0},input,params,dt);
    const float before = ground.constraint;
    ground.step(&surface,position,{0,0,0},input,params,dt);
    CHECK_TRUE(near(open.constraint,free_before));  // no floor within 15 m: no pull
    // Floor 1.2 m below, band 8: factor 1 - 1.2/8; reel target - target
    // clamped to 20 times 4.5 dt.
    const float reel = std::sqrt(19.8f*19.8f)-8.0f;
    const float expected = std::min(std::max(reel,0.1f),20.0f)*4.5f*dt*(1-1.2f/8.0f);
    CHECK_TRUE(near(before-ground.constraint,expected,2e-3f));
}

namespace {

constexpr double kRad = 3.14159265358979323846/180.0;

// A downward-facing quad (normal -Y by the (b-a)x(c-a) winding).
void ceiling(std::vector<Triangle>& s, float y, float x0, float x1, float z0, float z1) {
    s.push_back(Triangle{{{x0,y,z0},{x1,y,z0},{x1,y,z1}}});
    s.push_back(Triangle{{{x0,y,z0},{x1,y,z1},{x0,y,z1}}});
}

// The wall scene: actor in the air at (0,20,0) facing +z, a box whose near
// face is the plane z = 29 (x -20..20, y 0..80), the street at y = 0.
std::vector<Triangle> wall_scene() {
    std::vector<Triangle> s = slab(0.0f,200.0f);
    openusm::world::append_box_surface(s,{0,40,30},{{{20,0,0},{0,40,0},{0,0,1}}});
    return s;
}

}  // namespace

OPENUSM_TEST(SwingAnchor, sweet_spot_follows_stick_camera_and_floor) {
    using openusm::world::swing_sweet_spot;
    const float low = static_cast<float>(40.01*kRad), high = static_cast<float>(50.01*kRad);
    // Stick below 1e-4: the actor z row is the direction; looking along it
    // gives alpha 0 -> length 55, incline 40.01 deg.
    auto s = swing_sweet_spot({},{0,0,1},{0,0,1},{},100.0f);
    CHECK_FALSE(s.stick_neutral);
    CHECK_TRUE(near(s.length,55.0f) && near(s.angle,low));
    CHECK_TRUE(s.direction == (Point{0,0,1}));
    // Stick across the camera: alpha = pi/2 -> fully "up": 35 m, 50.01 deg.
    s = swing_sweet_spot({1,0,0},{0,0,1},{0,0,1},{},100.0f);
    CHECK_TRUE(near(s.length,35.0f) && near(s.angle,high));
    // Stick behind the camera folds back to alpha 0.
    s = swing_sweet_spot({0,0,-1},{0,0,1},{0,0,1},{},100.0f);
    CHECK_TRUE(near(s.length,55.0f) && near(s.angle,low));
    // 1e-4 <= |stick| <= 0.01: the no-stick branch, 30.01 m at 40.01 deg.
    s = swing_sweet_spot({0.005f,0,0},{0,0,1},{0,0,1},{},100.0f);
    CHECK_TRUE(s.stick_neutral);
    CHECK_TRUE(near(s.length,30.01f) && near(s.angle,low,1e-5f));
    // Near the street: sin(40.01)*55 + 2 - 55 < 1.5, the length clamps to
    // 35, still too low, so the incline is solved and clamped to 50.01.
    s = swing_sweet_spot({},{0,0,1},{0,0,1},{},0.0f);
    CHECK_TRUE(near(s.length,35.0f) && near(s.angle,high));
    // Height 20 clears the floor without changes.
    s = swing_sweet_spot({},{0,0,1},{0,0,1},{},20.0f);
    CHECK_TRUE(near(s.length,55.0f) && near(s.angle,low));
}

OPENUSM_TEST(SwingAnchor, sweet_cone_points_along_the_flat_direction) {
    using openusm::world::swing_cone_contains;
    using openusm::world::swing_sweet_cone;
    const float a = static_cast<float>(40.01*kRad);
    const auto cone = swing_sweet_cone(std::cos(a),std::sin(a),55.0f,{0,20,0},{0,0,1},{2,0,0});
    CHECK_TRUE(near(cone.sweet_spot[0],55*std::cos(a),1e-3f) && near(cone.sweet_spot[1],20+55*std::sin(a),1e-3f));
    CHECK_TRUE(near(cone.cos_limit,static_cast<float>(std::cos(30.01*kRad))));
    CHECK_TRUE(swing_cone_contains(cone,cone.sweet_spot));
    CHECK_FALSE(swing_cone_contains(cone,{0,20,50}));
    // A direction shorter than 0.2 horizontally falls back to the facing.
    const auto facing = swing_sweet_cone(std::cos(a),std::sin(a),10.0f,{},{0,0,1},{0.1f,5,0});
    CHECK_TRUE(near(facing.sweet_spot[0],0) && facing.sweet_spot[2] > 7);
}

OPENUSM_TEST(SwingAnchor, wall_anchor_is_five_metres_out_from_the_closest_face_point) {
    using openusm::world::find_swing_anchor;
    const auto scene = wall_scene();
    openusm::world::SwingAnchorQuery q;
    q.position = {0,20,0};
    q.forward = {0,0,1};
    const auto anchor = find_swing_anchor(scene,q);
    CHECK_TRUE(anchor.has_value());
    if (!anchor) return;
    const float sweet_y = 20+55*static_cast<float>(std::sin(40.01*kRad));
    // Closest point of the near face to the sweet spot, offset 5 m along
    // the face normal (|n.y| < 0.5).
    CHECK_TRUE(near(anchor->point[0],0,1e-3f) && near(anchor->point[1],sweet_y,1e-3f) &&
               near(anchor->point[2],24,1e-3f));
    CHECK_TRUE(near(anchor->visual_point[2],29,1e-3f) && near(anchor->visual_point[1],sweet_y,1e-3f));
    CHECK_TRUE(near(anchor->normal[2],-1));
    // No ground within 15 m: the reference is 20 - 15 + 1 = 6.
    CHECK_TRUE(near(anchor->height,sweet_y-6,1e-3f));
    const float reach = length(minus(anchor->point,q.position));
    CHECK_TRUE(near(anchor->target_length,std::min(reach,anchor->height-3),1e-3f));

    // The back face does not face the actor; seen from behind the wall the
    // only visible face is z = 31 and the anchor is out on that side.
    openusm::world::SwingAnchorQuery back = q;
    back.position = {0,20,60};
    back.forward = {0,0,-1};
    const auto behind = find_swing_anchor(scene,back);
    CHECK_TRUE(behind && near(behind->point[2],36,1e-3f) && near(behind->visual_point[2],31,1e-3f));

    // Nothing above the actor: no anchor.
    CHECK_FALSE(find_swing_anchor(slab(0.0f,200.0f),q).has_value());
    // Out of range: the same wall pushed beyond 75.01 m.
    std::vector<Triangle> far = slab(0.0f,400.0f);
    openusm::world::append_box_surface(far,{0,40,120},{{{20,0,0},{0,40,0},{0,0,1}}});
    CHECK_FALSE(find_swing_anchor(far,q).has_value());
}

OPENUSM_TEST(SwingAnchor, indexed_search_preserves_static_anchors_and_ignores_temporary_solids) {
    using namespace openusm::world;
    auto scene = wall_scene();
    // Extra buildings in unrelated bins. The central wall spans several bins.
    for (int i = 1; i <= 32; ++i)
        append_box_surface(scene,{100.0f*static_cast<float>(i),40,30},{{{20,0,0},{0,40,0},{0,0,1}}});
    CollisionGrid grid;
    grid.rebuild(scene);
    // A temporary ceiling closer than the real wall must never become an anchor.
    std::vector<Triangle> roof;
    ceiling(roof,50.0f,-10,10,20,28);
    SolidSet props;
    props.add(roof);
    const CollisionSurface indexed{scene,&grid,&roof,nullptr,&props};
    SwingAnchorQuery q;
    q.position = {0,20,0};
    q.forward = {0,0,1};
    const auto plain = find_swing_anchor(scene,q);
    const auto binned = find_swing_anchor(indexed,q);
    CHECK_TRUE(plain && binned);
    if (!plain || !binned) return;
    CHECK_TRUE(plain->point == binned->point && plain->visual_point == binned->visual_point);
    CHECK_TRUE(plain->normal == binned->normal && plain->target_length == binned->target_length);
    CHECK_TRUE(plain->height == binned->height && plain->best_distance == binned->best_distance);
    q.forward = {0,0,-1};
    CHECK_FALSE(find_swing_anchor(indexed,q).has_value());
}

OPENUSM_TEST(SwingAnchor, candidates_with_no_clear_drop_are_skipped) {
    using openusm::world::find_swing_anchor;
    auto scene = wall_scene();
    // A ceiling 5 m under the wall anchors: their 0.2 m-lifted drop rays hit
    // it within 9.01 m, so both wall candidates fail; the ceiling's own
    // closest point (no offset, |n.y| >= 0.5) is accepted instead.
    ceiling(scene,50.0f,-10,10,20,28);
    openusm::world::SwingAnchorQuery q;
    q.position = {0,20,0};
    q.forward = {0,0,1};
    const auto anchor = find_swing_anchor(scene,q);
    CHECK_TRUE(anchor.has_value());
    if (!anchor) return;
    CHECK_TRUE(near(anchor->point[1],50,1e-3f) && near(anchor->point[2],28,1e-3f));
    CHECK_TRUE(anchor->point == anchor->visual_point);
    CHECK_TRUE(near(anchor->height,44,1e-3f));
    CHECK_TRUE(near(anchor->target_length,41,1e-3f));  // min(|p - actor| = 41.04, 44 - 3)
}

OPENUSM_TEST(SwingAnchor, body_angle_is_the_wrapped_pitch_of_the_z_row) {
    using openusm::world::swing_body_angle;
    const float pi = 3.14159265f, r = 0.70710678f;
    CHECK_TRUE(near(swing_body_angle({0,0,1},{0,1,0}),pi/2));
    CHECK_TRUE(near(swing_body_angle({0,-r,r},{0,r,r}),pi/4));
    CHECK_TRUE(near(swing_body_angle({0,-r,r},{0,-r,r}),2*pi-pi/4,1e-3f));
    CHECK_TRUE(near(swing_body_angle({0,1,0},{0,0,-1}),pi,1e-3f));
    CHECK_TRUE(near(swing_body_angle({0,-1,0},{0,0,1}),0));
}

OPENUSM_TEST(SwingAnchor, als_params_follow_the_retail_write_order) {
    namespace als = openusm::world::als_params;
    SwingState state;
    state.begin({0,0,0},{10,0,0},{0,10,10},{0,0,0},20.0f,{0,1,0},{1,0,0});
    als::FrameOutput activate;
    openusm::world::swing_activate_als_params(state,activate);
    CHECK_EQ(activate.params.size(),std::size_t{1});
    CHECK_EQ(activate.params[0].id,als::kSwingParam13);
    CHECK_TRUE(near(activate.params[0].value,state.anchor_angle_degrees));
    CHECK_TRUE(near(std::abs(state.anchor_angle_degrees),90.0f,1e-2f));

    const SwingParams params;
    SwingInput input;
    Point position{0,0.2f,0};
    Point velocity{10,0,0};
    auto step = state.step(nullptr,position,velocity,input,params,1.0f/30);  // activation frame
    als::FrameOutput first;
    openusm::world::swing_frame_als_params(state,first);
    CHECK_TRUE(first.params.empty());
    const Point fed = step.velocity;
    step = state.step(nullptr,step.position,step.velocity,input,params,1.0f/30);
    als::FrameOutput frame;
    openusm::world::swing_frame_als_params(state,frame);
    CHECK_EQ(frame.params.size(),std::size_t{4});
    if (frame.params.size() != 4) return;
    CHECK_EQ(frame.params[0].id,als::kSwingButtonHold);
    CHECK_TRUE(near(frame.params[0].value,2.0f/30));
    CHECK_EQ(frame.params[1].id,als::kSwingExitAngleA);
    CHECK_TRUE(near(frame.params[1].value,state.swing_angle*57.2957763f));
    CHECK_TRUE(state.swing_angle >= 0 && state.swing_angle < 6.2831855f);
    CHECK_TRUE(near(state.previous_swing_angle,state.swing_angle));
    CHECK_EQ(frame.params[2].id,std::uint32_t{12});
    // Within the first 0.5 s the initial heading is the current heading with
    // y dropped, so the dot is |heading.xz|^2: just under 1 while falling.
    CHECK_TRUE(frame.params[2].value > 0.9f && frame.params[2].value <= 1.0001f);
    CHECK_EQ(frame.params[3].id,als::kSpeed);
    // Param 0 is |velocity| as update_pendulums sees it (before integration).
    CHECK_TRUE(near(frame.params[3].value,length(fed),1e-4f));
}

OPENUSM_TEST(SwingAnchor, web_line_extends_and_sags_at_the_retail_rates) {
    using openusm::world::web_line_extend;
    using openusm::world::web_line_sag;
    float t = 0;
    CHECK_TRUE(near(web_line_extend(t,20,0.1f),3.0f) && near(t,0.15f));
    float fast = 0;
    CHECK_TRUE(near(web_line_extend(fast,20,0.1f,true),12.0f));
    float done = 1.0f;
    CHECK_TRUE(web_line_extend(done,20,0.1f) == -1.0f && done == 1.0f);
    CHECK_TRUE(near(web_line_sag(20,15),2.25f+11.0f/9.0f));
    CHECK_TRUE(web_line_sag(9,9) == 0);
    CHECK_TRUE(openusm::world::WebLineStyle::tube_radius == 0.1f);
}

OPENUSM_TEST(SwingAnchor, the_line_sags_by_the_slack_at_the_hand) {
    openusm::world::SwingState swing;
    swing.constraint = 20;
    swing.visual_point = {0,0,4};
    // 0x47809A: the distance is the hand's, so a tight 20 m web keeps only the
    // part that grows with its length.
    CHECK_TRUE(near(openusm::world::swing_render_sag(swing,{0,-19.5f,0}),11.0f/9));
    CHECK_TRUE(near(openusm::world::swing_render_sag(swing,{0,-17.5f,0}),1+11.0f/9));
    swing.constraint = 9;
    CHECK_TRUE(openusm::world::swing_render_sag(swing,{0,-8.5f,0}) == 0);
}

OPENUSM_TEST(SwingState, step_grows_the_web_line_from_the_second_frame) {
    // setup_new_web zeroes swinger+0x08 (0x478614); update_mode_swinging adds
    // 1.5*dt per frame (0x477DDA) and does not run on the activation frame.
    SwingState state;
    auto position = state.begin({0,0,0},{0,0,0},{0,12,0},{0,0,0},20.0f);
    CHECK_TRUE(state.web_extension == 0);
    const SwingParams params;
    SwingInput input;
    const float dt = 1.0f/30;
    auto r = state.step(nullptr,position,{0,0,0},input,params,dt);
    CHECK_TRUE(state.web_extension == 0);  // activation frame
    for (int i = 0; i < 10; ++i) r = state.step(nullptr,r.position,r.velocity,input,params,dt);
    CHECK_TRUE(near(state.web_extension,10*1.5f*dt,1e-4f));
    for (int i = 0; i < 30; ++i) r = state.step(nullptr,r.position,r.velocity,input,params,dt);
    // Stops growing once it reaches 1 (whole tube): 0.05 per frame overshoots
    // once at most.
    CHECK_TRUE(state.web_extension >= 1.0f && state.web_extension < 1.0f+1.5f*dt+1e-4f);
}

OPENUSM_TEST(SwingAnchor, walk_controller_attaches_after_the_lockout_and_leaves_as_type_11) {
    using namespace openusm::world;
    const auto scene = wall_scene();
    JumpProfile profile{6,16,5,7,5,0,9.8f,0,0,0,0,3.75f,2.25f,0,0,0,0,0,0};
    const SwingParams params;
    TraversalInput hold{{},{0,0,1},false,false,true};
    hold.jump_profile = &profile;
    hold.swing = &params;
    WalkController body;
    body.position = {0,20,0};
    body.web_held = true;  // the button is already down: no to_swing launch
    constexpr float dt = 1.0f/120;
    int attach_frame = -1;
    for (int i = 0; i < 60 && attach_frame < 0; ++i) {
        body.step_traversal(scene,hold,dt);
        if (body.swing.attached) attach_frame = i;
    }
    // no_swing_timer must pass 0.2 s first (24 frames at 120 Hz).
    CHECK_TRUE(attach_frame >= 23 && attach_frame <= 25);
    CHECK_TRUE(body.swing.attached && near(body.swing.pivot[2],24,0.1f));
    CHECK_TRUE(near(body.swing.visual_point[2],29,0.1f));
    for (int i = 0; i < 40; ++i) body.step_traversal(scene,hold,dt);
    CHECK_TRUE(body.swing.attached);
    TraversalInput release = hold;
    release.ability = false;
    body.step_traversal(scene,release,dt);
    CHECK_FALSE(body.swing.attached);
    CHECK_EQ(int(body.jump_type),int(jump::JumpType::FastSwing));
    CHECK_TRUE(body.swing.no_swing_timer < dt*2);
}

OPENUSM_TEST(SwingAnchor, shared_ability_uses_ground_charge_and_air_swing) {
    using namespace openusm::world;
    auto scene=wall_scene();
    append_box_surface(scene,{0,19,0},{{{45,0,0},{0,1,0},{0,0,45}}});
    JumpProfile profile{};
    profile.allow_super_jump=true;
    profile.type_height[static_cast<std::size_t>(jump::JumpType::SuperJumpRun)]=4;
    SwingParams swing;
    TraversalInput input{{},{0,0,1},false,false,true};
    input.jump_profile=&profile;
    input.swing=&swing;
    WalkController body;
    body.position={0,20,0};
    body.grounded=true;
    constexpr float dt=1.0f/120;
    body.step_traversal(scene,input,dt);
    CHECK_EQ(int(body.jump_type),int(jump::JumpType::SuperJumpRun));
    for (int i=0; i<30; ++i) body.step_traversal(scene,input,dt);
    CHECK_FALSE(body.swing.attached);
    input.ability=false;
    body.step_traversal(scene,input,dt);
    input.ability=true;
    for (int i=0; i<30 && !body.swing.attached; ++i) body.step_traversal(scene,input,dt);
    CHECK_TRUE(body.swing.attached);
}

OPENUSM_TEST(SwingAnchor, walk_controller_swings_by_the_pelvis_and_needs_the_button_to_stick) {
    using namespace openusm::world;
    const auto scene = wall_scene();
    JumpProfile profile{6,16,5,7,5,0,9.8f,0,0,0,0,3.75f,2.25f,0,0,0,0,0,0};
    const SwingParams params;
    TraversalInput hold{{},{0,0,1},false,false,true};
    hold.jump_profile = &profile;
    hold.swing = &params;
    hold.floor_offset = 0.78f;
    WalkController body;
    body.position = {0,20,0};
    body.web_held = true;
    constexpr float dt = 1.0f/120;
    for (int i = 0; i < 60 && !body.swing.attached; ++i) body.step_traversal(scene,hold,dt);
    CHECK_TRUE(body.swing.attached);
    const auto hip = body.origin({0,1,0},hold.floor_offset);
    CHECK_TRUE(near(body.swing.constraint,swing_initial_length(length(minus(hip,body.swing.pivot)),body.swing.target_length),0.6f));
    for (int i = 0; i < 90; ++i) body.step_traversal(scene,hold,dt);
    // The body leans along the web and stays square.
    CHECK_TRUE(body.swing.body_up[2] > 0.1f);
    CHECK_TRUE(near(body.swing.body_up[1]*body.swing.body_forward[1]+body.swing.body_up[2]*body.swing.body_forward[2]+
                    body.swing.body_up[0]*body.swing.body_forward[0],0,1e-3f));
    // His own capsule, 0.5 m, meets the wall (z = 29) and not the walker's.
    auto flown = body;
    flown.position = {0,20,27.8f};
    float deepest = 0;
    for (int i = 0; i < 40; ++i) {
        flown.momentum = {0,0,25};
        flown.step_traversal(scene,hold,dt);
        deepest = std::max(deepest,flown.position[2]);
    }
    CHECK_TRUE(near(deepest,28.5f,2e-3f));
    // Touching the wall does not end the swing; stick-to-walls within 0.2 s does.
    auto touched = body;
    touched.swing.since_collision = 0;
    touched.swing.contact_normal = {0,0,-1};
    touched.position = {0,20,28.6f};
    auto free = touched;
    free.step_traversal(scene,hold,dt);
    CHECK_TRUE(free.swing.attached && !free.wall_normal);
    auto grab = hold;
    grab.climb = true;
    touched.step_traversal(scene,grab,dt);
    CHECK_FALSE(touched.swing.attached);
    CHECK_TRUE(touched.wall_normal.has_value());
}

OPENUSM_TEST(SwingStateCorpus, hero_swing_rows_match_the_defaults) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the hero BASE_AI swing rows");
    using namespace openusm;
    using namespace openusm::format;
    struct Hero {
        const char* pack;
        const char* actor;
        bool swings;
    };
    for (const Hero hero : {Hero{"ULTIMATE_SPIDERMAN","Spidey",true},Hero{"PETER_PARKER","Parker",false},
                            Hero{"VENOM","VENOM",false}}) {
        const auto bytes = fs::read_file(std::string(root)+"/"+hero.pack+".PCPACK");
        CHECK_OK(bytes,hero.pack);
        const auto directory = parse_pcpack_directory(bytes->data(),bytes->size());
        CHECK_OK(directory,"directory");
        int rows = 0;
        for (const auto& row : directory->generic_entries) {
            if (row.name_hash != retail_hash(hero.actor) || row.key_type != 56 || !row.payload_size) continue;
            const auto view = pcpack_payload_view(bytes->data(),bytes->size(),row);
            CHECK_OK(view,"BASE_AI payload");
            const auto ai = parse_base_ai(view->data,view->size);
            CHECK_OK(ai,"BASE_AI");
            ++rows;
            auto find = [&](const char* name) -> const AsgParam* {
                for (const auto& p : ai->params)
                    if (p.name_hash == retail_hash(name)) return &p;
                return nullptr;
            };
            auto real = [&](const char* name) {
                const auto* p = find(name);
                float value = -12345.0f;
                if (p) std::memcpy(&value,&p->value_bits,4);
                return value;
            };
            const auto* allow = find("loco_allow_swing");
            CHECK_TRUE(allow != nullptr);
            CHECK_EQ(allow->value_bits != 0,hero.swings);
            CHECK_EQ(openusm::world::swing_params_for(hero.actor).allow_swing,hero.swings);
            if (std::string(hero.actor) == "VENOM") {
                CHECK_TRUE(find("boost_force") == nullptr);
                continue;
            }
            const SwingParams params;
            CHECK_TRUE(near(real("swing_ground_avoidance_height_multiplier"),params.ground_avoidance_height_multiplier));
            CHECK_TRUE(near(real("swing_entry_smoothing"),params.entry_smoothing));
            CHECK_TRUE(find("reel_buttons_delay") == nullptr);  // optional row, defaults to 0
            CHECK_TRUE(near(real("boost_force"),params.boost_force));
            CHECK_TRUE(near(real("boost_cooldown"),params.boost_cooldown));
            CHECK_TRUE(near(real("boost_min_angle"),params.boost_min_angle_degrees));
            CHECK_TRUE(near(real("boost_max_angle"),params.boost_max_angle_degrees));
            CHECK_TRUE(near(real("web_swing_timer"),params.web_swing_timer));
        }
        CHECK_MSG(rows > 0,std::string("no BASE_AI row for ")+hero.actor);
    }
}

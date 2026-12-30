// Tests for the swing's web (world/web_rope): the curve of the line, the piece
// that curls below his hand and the webs he leaves hanging.
#include <cmath>
#include <vector>

#include "test_harness.h"
#include "world/web_rope.h"

namespace {

using namespace openusm::world;

float distance(const Point& a, const Point& b) { return std::hypot(a[0]-b[0],a[1]-b[1],a[2]-b[2]); }

SwingState on_a_web() {
    SwingState swing;
    swing.attached = true;
    swing.pivot = {0,20,0};
    swing.visual_point = {0,20,5};
    swing.constraint = 20;
    return swing;
}

}  // namespace

OPENUSM_TEST(WebRope, traversal_web_is_slim_with_and_without_a_texture) {
    CHECK_TRUE(traversal_web_radius(true) > 0 && traversal_web_radius(true) < WebLineStyle::tube_radius*0.5f);
    CHECK_TRUE(traversal_web_radius(false) > 0 && traversal_web_radius(false) < 0.018f);
}

OPENUSM_TEST(WebRope, the_line_and_its_tail_meet_at_the_fist_and_clear_both_forearms) {
    for (const float side : {-1.0f,1.0f}) {
        const WebGrip grip{{1,2,3},{1,1.7f,3},{side,0,0}};
        const auto fist = grip.hand();
        CHECK_TRUE(distance(fist,{1,2.075f,3}) < 1e-5f);
        std::vector<Point> clear{fist,{1,3,3},{1,30,3}};
        const auto before = clear;
        grip.clear_forearm(clear);
        CHECK_TRUE(clear == before);
        // A hanging tail and a long first spline segment pointing back
        // towards the elbow should both pass on the outside of the arm.
        WebTail tail;
        tail.place(fist);
        auto loose = web_tube_curve({tail.shape.begin(),tail.shape.end()},5);
        std::vector<Point> line{fist,{1,-1,3}};
        for (auto* curve : {&line,&loose}) {
            const auto end = curve->back();
            grip.clear_forearm(*curve);
            CHECK_TRUE(distance(curve->front(),fist) < 1e-5f && curve->back() == end);
            int alongside = 0;
            for (const auto& p : *curve) if (p[1] <= 2 && p[1] >= 1.7f) {
                CHECK_TRUE((p[0]-1)*side > 0.08f);
                ++alongside;
            }
            CHECK_TRUE(alongside > 3);
        }
    }
}

OPENUSM_TEST(WebRope, missing_forearm_track_keeps_the_wrist_fallback) {
    const Point wrist{1,2,3};
    const WebGrip grip{wrist,wrist,{1,0,0}};
    std::vector<Point> line{wrist,{1,0,3}};
    const auto before = line;
    grip.clear_forearm(line);
    CHECK_TRUE(grip.hand() == wrist && line == before);
}

OPENUSM_TEST(WebRope, a_curl_crossing_the_axis_wraps_around_the_arm) {
    const WebGrip grip{{0,0,0},{0,-0.3f,0},{1,0,0}};
    std::vector<Point> curve{grip.hand(),{0.01f,-0.14f,0},{-0.01f,-0.16f,0},{-0.03f,-0.18f,0}};
    grip.clear_forearm(curve);
    for (std::size_t i = 1; i < curve.size(); ++i) {
        const auto& a = curve[i-1];
        const auto& b = curve[i];
        if (a[1] <= 0) CHECK_TRUE(std::hypot(a[0]+b[0],a[2]+b[2])*0.5f > 0.07f);
    }
}

OPENUSM_TEST(WebRope, the_line_ends_on_the_hand_and_the_wall_and_leans_to_the_sag) {
    const auto swing = on_a_web();
    const Point hand{0,1.5f,0};
    const auto controls = swing_line_controls(swing,hand);
    CHECK_EQ(controls.size(),std::size_t{4});
    const auto curve = web_tube_curve(controls,10);
    CHECK_TRUE(distance(curve.front(),hand) < 1e-4f && distance(curve.back(),swing.visual_point) < 1e-4f);
    CHECK_EQ(curve.size(),std::size_t{28});  // 3 pieces of 10 points that share their ends
    // The middle of a B-spline takes 23/48 of each inner point.
    const float sag = swing_render_sag(swing,hand);
    const auto middle = web_tube_curve(controls,3)[3];
    const float straight = (hand[1]+swing.visual_point[1])/48+
                           (0.8f*hand[1]+0.2f*20+0.3f*hand[1]+0.7f*20)*23/48;
    CHECK_TRUE(sag > 1 && std::abs(straight-middle[1]-sag*46/48) < 1e-3f);
}

OPENUSM_TEST(WebRope, a_growing_web_ends_part_of_the_way_along_its_curve) {
    std::vector<Point> curve{{0,0,0},{0,2,0},{0,4,0},{0,6,0}};
    cut_web_curve(curve,3);
    CHECK_EQ(curve.size(),std::size_t{3});
    CHECK_TRUE(distance(curve.back(),{0,3,0}) < 1e-5f);
    cut_web_curve(curve,-1);
    CHECK_EQ(curve.size(),std::size_t{3});
    cut_web_curve(curve,50);
    CHECK_TRUE(distance(curve.back(),{0,3,0}) < 1e-5f);
}

OPENUSM_TEST(WebRope, a_released_web_hangs_from_its_anchor) {
    SwingWebs webs;
    auto swing = on_a_web();
    swing.pivot = swing.visual_point = {0,40,0};
    swing.constraint = 25;
    const Point hand{20,25,0};
    webs.step(CollisionSurface{},swing,hand,{10,0,0},1.0f/60);
    CHECK_TRUE(webs.swinging && webs.hanging[0].particles.empty());
    swing.attached = false;
    webs.step(CollisionSurface{},swing,hand,{10,0,0},1.0f/60);
    const auto& web = webs.hanging[0];
    CHECK_EQ(web.particles.size(),std::size_t{4});
    CHECK_TRUE(web.particles[0].fixed && !web.particles[3].fixed && web.collide);
    CHECK_TRUE(distance(web.particles[3].position,hand) < 1e-4f);
    // 0x5806E6: his speed counts less the nearer the hand.
    CHECK_TRUE(std::abs(web.particles[1].velocity[0]-20.0f/3) < 1e-3f && web.particles[3].velocity[0] == 0);
    float total = 0;
    for (const auto& p : web.particles) total += p.rest;
    for (int i = 0; i < 60*120; ++i) webs.step(CollisionSurface{},swing,hand,{},1.0f/60);
    CHECK_TRUE(distance(web.particles[0].position,{0,40,0}) < 1e-4f);
    CHECK_TRUE(web.particles[3].position[1] < 40-total*0.8f && web.particles[3].position[1] > 40-total*1.1f);
    // The fourth web he lets go takes the place of the first.
    for (int i = 0; i < 3; ++i) {
        swing.attached = true;
        webs.step(CollisionSurface{},swing,hand,{},1.0f/60);
        swing.attached = false;
        webs.step(CollisionSurface{},swing,hand,{},1.0f/60);
    }
    CHECK_EQ(webs.next,std::size_t{1});
}

OPENUSM_TEST(WebRope, the_end_he_holds_is_a_metre_long_and_streams_behind) {
    const auto swing = on_a_web();
    SwingWebs webs;
    Point hand{0,1.5f,0};
    // Above 25 m/s there is no curl left, only the rope (0x47A75E).
    for (int i = 0; i < 240; ++i) {
        hand[2] += 30.0f/60;
        webs.step(CollisionSurface{},swing,hand,{0,0,30},1.0f/60);
    }
    CHECK_TRUE(webs.tail.blend == 1);
    CHECK_TRUE(distance(webs.tail.shape[0],hand) < 1e-4f);
    float total = 0;
    for (std::size_t i = 1; i < WebTail::points; ++i) total += distance(webs.tail.shape[i],webs.tail.shape[i-1]);
    CHECK_TRUE(total > 0.9f && total < 1.35f);
    CHECK_TRUE(webs.tail.shape.back()[2] < hand[2]-0.3f);
    // Still, it is one of the three curls and stays by the hand.
    for (int i = 0; i < 60; ++i) webs.step(CollisionSurface{},swing,hand,{},1.0f/60);
    CHECK_TRUE(webs.tail.blend == 0);
    for (const auto& p : webs.tail.shape) CHECK_TRUE(distance(p,hand) < 1.2f);
}

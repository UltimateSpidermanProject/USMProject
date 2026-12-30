// Tests for the web zip and the two-phase jumps (N15 / N16): world/web_zip
// and WalkController. Synthetic cases test the software; the corpus cases read
// the shipped packs for the rows and the absences the port relies on.
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/ai_state_graph.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "test_harness.h"
#include "world/walk_controller.h"
#include "world/web_splat.h"
#include "world/web_zip.h"

namespace {

using namespace openusm::world;
namespace zip = openusm::world::web_zip;

constexpr float kStep = 1.0f/120.0f;

bool near(float a, float b, float tolerance = 1e-3f) { return std::fabs(a-b) <= tolerance; }
bool near(const Point& a, const Point& b, float tolerance = 1e-3f) {
    return near(a[0],b[0],tolerance) && near(a[1],b[1],tolerance) && near(a[2],b[2],tolerance);
}

// Spider-Man's rows (corpus case below).
zip::Params spidey() { return {true,15,30,40,20,30,30,4,1}; }

// BASE_AI jump rows with the PC physics defaults.
JumpProfile jumps() {
    return {6,16,5,7,5,0,9.8f,3,2,3.78f,8.5f,3.75f,2.25f,0,0,0,0,0,0};
}

zip::Ray ray_over(const std::vector<Triangle>& surface) {
    return [&surface](const Point& from, const Point& to) -> std::optional<zip::Anchor> {
        const auto hit = scene_contact(surface,from,to);
        if (!hit) return std::nullopt;
        return zip::Anchor{hit->point,hit->normal};
    };
}

// A floor and a wall whose face is the plane z = distance.
std::vector<Triangle> street(float distance, float height = 30) {
    std::vector<Triangle> surface;
    append_box_surface(surface,{0,-1,0},{{{80,0,0},{0,1,0},{0,0,80}}});
    append_box_surface(surface,{0,height,distance+5},{{{40,0,0},{0,height,0},{0,0,5}}});
    return surface;
}

}  // namespace

OPENUSM_TEST(WebZip, standing_zip_takes_the_surface_straight_ahead) {
    const auto surface = street(12);
    const auto ray = ray_over(surface);
    const auto hit = zip::find_anchor_standing(ray,spidey(),{0,1,0},{0,0,1},true);
    CHECK_TRUE(hit.has_value());
    CHECK_TRUE(near(hit->point,{0,1,12}) && near(hit->normal,{0,0,-1}));
    // Out of reach: 40 (web_zip_max_length), and no other try finds it.
    const auto away = street(60);
    CHECK_FALSE(zip::find_anchor_standing(ray_over(away),spidey(),{0,1.5f,0},{0,0,1},true).has_value());
}

OPENUSM_TEST(WebZip, airborne_tries_look_up_past_the_straight_line) {
    // A slab whose underside is at y = 20, from z = 45 on: the level tries
    // miss it; the 15 degree one (end + direction * 40) meets it.
    std::vector<Triangle> surface;
    append_box_surface(surface,{0,22,85},{{{40,0,0},{0,18,0},{0,0,40}}});
    const auto ray = ray_over(surface);
    CHECK_FALSE(zip::find_anchor_standing(ray,spidey(),{0,1,0},{0,0,1},true).has_value());
    const auto hit = zip::find_anchor_standing(ray,spidey(),{0,1,0},{0,0,1},false);
    CHECK_TRUE(hit.has_value());
    CHECK_TRUE(near(hit->point[2],45) && hit->point[1] > 4);
}

OPENUSM_TEST(WebZip, air_zip_does_not_extend_the_straight_shot_after_a_miss) {
    const auto close = street(39,5);
    const auto hit = zip::find_anchor_standing(ray_over(close),spidey(),{0,9,0},{0,0,1},false);
    CHECK_TRUE(hit && near(hit->point,{0,9,39}));
    // Beyond 40 m, only the rising rays can reach a building tall enough.
    const auto low = street(55,5);
    CHECK_FALSE(zip::find_anchor_standing(ray_over(low),spidey(),{0,9,0},{0,0,1},false));
    const auto tall = street(55,20);
    const auto raised = zip::find_anchor_standing(ray_over(tall),spidey(),{0,9,0},{0,0,1},false);
    CHECK_TRUE(raised && near(raised->point[2],55) && raised->point[1] > 16);
}

OPENUSM_TEST(WebZip, air_zip_miss_over_a_lower_roof_preserves_flight) {
    std::vector<Triangle> surface;
    append_box_surface(surface,{0,-1,0},{{{80,0,0},{0,1,0},{0,0,80}}});
    const auto ray = ray_over(surface);
    CHECK_FALSE(zip::find_anchor_standing(ray,spidey(),{0,5,0},{0,0,1},false));
    // Roof at y = 10, z = 14..36. The former 15 and 30 degree downward
    // assists would have started a zip here instead of continuing the jump.
    append_box_surface(surface,{0,5,25},{{{10,0,0},{0,5,0},{0,0,11}}});
    const auto profile = jumps();
    const auto params = spidey();
    for (const float height : {16.0f,22.0f}) {
        WalkController hero;
        hero.position = {0,height-params.floor_offset,0};
        hero.momentum = {0,0,25};
        hero.vertical_speed = 4;
        auto coasting = hero;
        TraversalInput input{{},{0,0,1}};
        input.jump_profile = &profile;
        input.zip = &params;
        input.floor_offset = params.floor_offset;
        coasting.step_traversal(surface,input,kStep);
        input.web_zip = true;
        hero.step_traversal(surface,input,kStep);
        CHECK_FALSE(hero.zip || hero.zip_started || hero.zip_fired);
        CHECK_TRUE(hero.position[2] > 0 && near(hero.position,coasting.position));
        CHECK_TRUE(near(hero.momentum,coasting.momentum));
        CHECK_TRUE(near(hero.vertical_speed,coasting.vertical_speed));
    }
}

OPENUSM_TEST(WebZip, target_slides_until_half_a_metre_is_free) {
    // A wall and a side wall at x = 0.2: the hit at x = 0 moves to x = -0.3.
    auto surface = street(12);
    append_box_surface(surface,{5.2f,10,8},{{{5,0,0},{0,10,0},{0,0,8}}});
    const auto hit = zip::correct_target(ray_over(surface),{{0,3,12},{0,0,-1}});
    CHECK_TRUE(hit.has_value());
    CHECK_TRUE(near(hit->point,{-0.3f,3,12},2e-3f));
    // A 0.6 wide slot has no room.
    append_box_surface(surface,{-5.4f,10,8},{{{5,0,0},{0,10,0},{0,0,8}}});
    CHECK_FALSE(zip::correct_target(ray_over(surface),{{0,3,12},{0,0,-1}}).has_value());
}

OPENUSM_TEST(WebZip, crawl_motion_lasts_the_square_of_its_duration) {
    auto motion = zip::begin_crawl({0,1,0},{0,1,0},{0,0,-1},{{0,21,0},{0,0,-1}},30);
    CHECK_TRUE(near(motion.duration,20.0f/30.0f));
    zip::CrawlPose pose;
    float time = 0;
    while (motion.clock < motion.duration && time < 2) {
        pose = zip::step_crawl(motion,kStep);
        time += kStep;
    }
    CHECK_TRUE(near(time,motion.duration*motion.duration,0.02f));
    CHECK_TRUE(near(pose.position,{0,21,0}));
    // Halfway between a wall frame and a floor frame: 45 degrees.
    const auto half = zip::reorient({0,1,0},{0,0,-1},{0,0,1},{0,1,0},0.5f);
    CHECK_TRUE(near(half.up,{0,0.70711f,-0.70711f}));
    CHECK_TRUE(near(half.forward,{0,0.70711f,0.70711f}));
}

OPENUSM_TEST(WebZip, either_button_can_start_the_chord_without_firing_a_shot) {
    for (const int fps : {30,60,120,240}) {
        const float dt = 1.0f/static_cast<float>(fps);
        zip::WebShotButton shot;
        CHECK_FALSE(shot.update(true,true,false,dt));
        for (int i = 1; i < fps/15; ++i) CHECK_FALSE(shot.update(false,true,false,dt));
        CHECK_FALSE(shot.update(false,true,true,dt));
        for (int i = 0; i < fps/4; ++i) CHECK_FALSE(shot.update(false,true,false,dt));
        CHECK_FALSE(shot.update(false,false,false,dt));
        CHECK_FALSE(shot.update(false,false,true,dt));
        CHECK_FALSE(shot.update(true,true,true,dt));
        CHECK_FALSE(shot.update(false,false,true,dt));
    }
}

OPENUSM_TEST(WebZip, shot_survives_render_frames_until_a_combat_tick) {
    zip::WebShotButton shot;
    constexpr float dt = 1.0f/240;
    shot.sample(true,true,false,dt,false);
    for (int i = 0; i < 26; ++i) shot.sample(false,true,false,dt,false);
    CHECK_TRUE(shot.ready);
    CHECK_EQ(shot.remaining,0.0f);
    shot.ready = false;  // combat consumes it once
    for (int i = 0; i < 48; ++i) shot.sample(false,true,false,dt,false);
    CHECK_FALSE(shot.ready);
    shot.sample(true,false,false,dt,false);  // tap between polls
    shot.sample(false,false,false,dt,false);
    CHECK_TRUE(shot.ready);
}

OPENUSM_TEST(WebZip, attack_commits_pending_tie_but_zip_has_priority) {
    zip::WebShotButton shot;
    shot.sample(true,true,false,kStep,false);
    CHECK_FALSE(shot.ready);
    shot.sample(false,true,false,kStep,true);
    CHECK_TRUE(shot.ready);
    CHECK_EQ(shot.remaining,0.0f);
    shot.sample(false,true,true,kStep,true);
    CHECK_FALSE(shot.ready);
    CHECK_TRUE(shot.consumed);
    shot.sample(false,true,false,kStep,true);
    CHECK_FALSE(shot.ready);
    shot.sample(false,false,false,kStep,false);
    shot.sample(true,true,false,kStep,true);
    CHECK_TRUE(shot.ready);
}

OPENUSM_TEST(WebZip, single_shot_tap_or_hold_fires_once) {
    zip::WebShotButton shot;
    CHECK_FALSE(shot.update(true,true,false,kStep));
    CHECK_TRUE(shot.update(false,false,false,kStep));
    CHECK_FALSE(shot.update(false,false,false,kStep));
    CHECK_FALSE(shot.update(true,true,false,kStep));
    int shots = 0;
    for (int i = 0; i < 60; ++i)
        if (shot.update(false,true,false,kStep)) {
            CHECK_TRUE(i >= 11 && i <= 12);
            ++shots;
        }
    CHECK_TRUE(shots == 1);
    CHECK_FALSE(shot.update(false,false,false,kStep));
}

OPENUSM_TEST(WebZip, buttons_wait_a_tenth_of_a_second) {
    zip::DelayedButton button;
    int steps = 0;
    while (!button.update(true,kStep) && steps < 60) ++steps;
    CHECK_TRUE(steps >= 11 && steps <= 12);
    CHECK_FALSE(button.update(false,kStep));
    CHECK_FALSE(button.update(true,kStep));  // the wait starts again
}

OPENUSM_TEST(WebZip, ground_zip_waits_for_the_clip_and_leaves_as_jump_type_12) {
    const auto surface = street(12);
    const auto profile = [] { auto p = jumps(); p.type_height[12] = 2; p.type_distance[12] = 20; return p; }();
    const auto params = spidey();
    WalkController hero;
    hero.position = {0,0,-20};
    hero.grounded = true;
    TraversalInput input{{},{0,0,1}};
    input.jump_profile = &profile;
    input.zip = &params;
    input.floor_offset = 1;
    input.web_zip = true;
    input.action_fired = false;
    input.action_done = false;
    hero.step_traversal(surface,input,kStep);
    CHECK_TRUE(hero.zip.has_value() && hero.zip_started && hero.zip->type == zip::ZipType::Ground);
    CHECK_TRUE(near(hero.zip->anchor.point,{0,1,12}));
    input.web_zip = false;
    for (int i = 0; i < 12; ++i) hero.step_traversal(surface,input,kStep);
    CHECK_TRUE(hero.grounded && near(hero.position,{0,0,-20}) && !hero.zip->fired);
    input.action_fired = true;  // the first ANIM_ACTION: the web leaves
    hero.step_traversal(surface,input,kStep);
    CHECK_TRUE(hero.zip_fired && hero.zip->fired && hero.grounded);
    input.action_done = true;   // the last one: the jump
    hero.step_traversal(surface,input,kStep);
    CHECK_FALSE(hero.zip.has_value());
    CHECK_EQ(int(hero.jump_type),int(jump::JumpType::ZipGround));
    CHECK_TRUE(!hero.grounded && hero.vertical_speed > 5 && hero.momentum[2] > 5);
}

OPENUSM_TEST(WebZip, no_rows_or_no_surface_means_no_zip) {
    const auto surface = street(12);
    const auto profile = jumps();
    auto params = spidey();
    params.allow = false;
    TraversalInput input{{},{0,0,1}};
    input.jump_profile = &profile;
    input.floor_offset = 1.2f;
    input.web_zip = true;
    WalkController hero;
    hero.grounded = true;
    hero.step_traversal(surface,input,kStep);  // no rows at all
    CHECK_FALSE(hero.zip.has_value());
    input.zip = &params;                       // loco_allow_web_zip 0
    hero.step_traversal(surface,input,kStep);
    CHECK_FALSE(hero.zip.has_value());
    params.allow = true;                       // the control
    hero.step_traversal(surface,input,kStep);
    CHECK_TRUE(hero.zip.has_value());
}

OPENUSM_TEST(WebZip, crawl_zip_carries_the_hero_up_the_wall_and_resumes_the_crawl) {
    const auto surface = street(12);
    const auto profile = jumps();
    const auto params = spidey();
    WalkController hero;
    hero.position = {0,3,11.5f};
    TraversalInput input{{},{0,0,1},false,true};
    input.jump_profile = &profile;
    input.zip = &params;
    input.floor_offset = 1;
    hero.step_traversal(surface,input,kStep);
    CHECK_TRUE(hero.wall_normal.has_value());
    const float start = hero.position[1];
    input.web_zip = true;
    hero.step_traversal(surface,input,kStep);
    CHECK_TRUE(hero.zip.has_value() && hero.zip->type == zip::ZipType::Crawl);
    input.web_zip = false;
    for (int i = 0; i < 240 && hero.zip; ++i) hero.step_traversal(surface,input,kStep);
    CHECK_FALSE(hero.zip.has_value());
    CHECK_TRUE(hero.wall_normal.has_value() && (*hero.wall_normal)[2] < -0.9f);
    CHECK_TRUE(hero.position[1] > start+15 && hero.position[1] < start+21);
}

OPENUSM_TEST(WebSplat, flat_edge_and_missing_surfaces) {
    namespace splat = openusm::world::web_splat;
    // A wall 4 m wide whose face is z = 12.
    std::vector<Triangle> surface;
    append_box_surface(surface,{0,10,17},{{{2,0,0},{0,10,0},{0,0,5}}});
    const splat::Ray ray = [&](const Point& from, const Point& to) -> std::optional<splat::Contact> {
        const auto hit = scene_contact(surface,from,to);
        if (!hit) return std::nullopt;
        return splat::Contact{hit->point,hit->normal};
    };
    const auto flat = splat::place(ray,{0,5,12},{0,0,-1},1);
    CHECK_TRUE(flat.has_value() && !flat->corner);
    CHECK_TRUE(near(flat->position,{0,5,11.9f}) && near(flat->facing,{0,0,-1}));
    // b = n x up = +x: solid on +b only at the left end, on -b at the right.
    const auto left = splat::place(ray,{-1.9f,5,12},{0,0,-1},1);
    CHECK_TRUE(left.has_value() && left->corner && near(left->facing,{0,0,-1}));
    CHECK_TRUE(near(left->position,{-1.95f,5,11.95f}));
    const auto right = splat::place(ray,{1.9f,5,12},{0,0,-1},1);
    CHECK_TRUE(right.has_value() && right->corner && near(right->facing,{1,0,0}));
    CHECK_FALSE(splat::place(ray,{0,19.9f,12},{0,0,-1},1).has_value());  // the top edge: two diagonal pairs
    CHECK_FALSE(splat::place(ray,{0,5,30},{0,0,1},1).has_value());
    splat::Cache cache;
    for (int i = 0; i < 6; ++i) cache.spawn(*flat);
    CHECK_EQ(cache.live(),splat::kSlots);
    CHECK_EQ(int(cache.marks()[1].alpha()),255);
    cache.frame_advance(11.25f);
    CHECK_EQ(int(cache.marks()[1].alpha()),128);
    cache.frame_advance(4);
    CHECK_EQ(cache.live(),std::size_t{0});
}

OPENUSM_TEST(TwoPhaseJump, wall_jump_holds_until_the_clip_lets_go) {
    const auto surface = street(2);
    auto profile = jumps();
    profile.wall_idle_height = 3;
    profile.wall_idle_distance = 12;
    WalkController hero;
    hero.position = {0,8,1.5f};
    TraversalInput input{{},{0,0,1},false,true};
    input.jump_profile = &profile;
    input.floor_offset = 1;
    input.action_done = false;
    hero.step_traversal(surface,input,kStep);
    CHECK_TRUE(hero.wall_normal.has_value());
    input.jump = true;
    hero.step_traversal(surface,input,kStep);
    CHECK_TRUE(hero.wind_up.has_value());
    CHECK_EQ(int(hero.wind_up->type),int(jump::JumpType::WallIdle));  // 6: no stick
    CHECK_TRUE(near(hero.wind_up->forward,{0,0,-1}) && near(hero.wind_up->up,{0,1,0}));
    input.jump = false;
    const auto held = hero.position;
    for (int i = 0; i < 30; ++i) hero.step_traversal(surface,input,kStep);
    CHECK_TRUE(hero.wind_up.has_value() && near(hero.position,held));  // 0.5 s without gravity
    input.action_done = true;
    hero.step_traversal(surface,input,kStep);
    CHECK_FALSE(hero.wind_up.has_value());
    CHECK_TRUE(hero.profiled_jump && hero.momentum[2] < -5 && hero.vertical_speed > 5);
    // With no clip to wait for, phase two follows in the same step.
    WalkController plain;
    plain.position = {0,8,1.5f};
    input.action_done.reset();
    plain.step_traversal(surface,input,kStep);
    input.jump = true;
    plain.step_traversal(surface,input,kStep);
    CHECK_TRUE(!plain.wind_up && plain.momentum[2] < -5);
}

OPENUSM_TEST(TwoPhaseJump, wall_super_jump_falls_back_to_the_wall_and_then_down) {
    const auto surface = street(2,60);
    auto profile = jumps();
    profile.allow_super_jump = true;
    profile.type_height[17] = 2.8f;
    profile.type_distance[17] = 27.5f;
    profile.type_height[16] = 20;
    profile.type_distance[16] = 60;
    WalkController hero;
    hero.position = {0,8,1.5f};
    TraversalInput input{{0,0,1},{0,0,1},false,true};
    input.jump_profile = &profile;
    input.floor_offset = 1;
    input.venom = true;
    hero.step_traversal(surface,input,kStep);
    CHECK_TRUE(hero.wall_normal.has_value());
    const float start = hero.position[1];
    input.ability = true;
    input.climb = false;
    hero.step_traversal(surface,input,kStep);
    CHECK_EQ(int(hero.jump_type),int(jump::JumpType::SuperJumpWall));  // 17: the wall goes on 7 ahead
    CHECK_TRUE(hero.wall_flight() && near(hero.gravity_direction,{0,0,1}));
    CHECK_TRUE(hero.vertical_speed > 10 && hero.momentum[2] < 0);  // up the wall and off it
    float gap = 0;
    int flight = 0;
    while (hero.wall_flight() && flight++ < 240) {
        hero.step_traversal(surface,input,kStep);
        gap = std::max(gap,2-hero.position[2]);
    }
    CHECK_TRUE(gap > 0.5f && hero.position[1] > start+4);
    CHECK_TRUE(static_cast<float>(flight)*kStep <= 0.77f);  // 0x91F748
    for (int i = 0; i < 62; ++i) hero.step_traversal(surface,input,kStep);
    CHECK_TRUE(near(hero.gravity_direction,{0,-1,0}));  // 0.5 s later
    // With a pre-launch clip to wait for (0x469B07) he stays on the wall, then
    // makes the same jump.
    WalkController held;
    held.position = {0,8,1.5f};
    input.climb = true;
    input.ability = false;
    held.step_traversal(surface,input,kStep);
    CHECK_TRUE(held.wall_normal.has_value());
    const auto from = held.crawl_origin(input.venom);
    input.ability = true;
    input.climb = false;
    input.action_done = false;
    for (int i = 0; i < 33; ++i) held.step_traversal(surface,input,kStep);
    CHECK_TRUE(held.wind_up && near(held.wind_up->up,{0,0,-1}));
    CHECK_TRUE(near(held.origin({0,1,0},input.floor_offset),from));
    input.action_done = true;
    held.step_traversal(surface,input,kStep);
    CHECK_TRUE(held.wall_flight() && held.vertical_speed > 10 && held.momentum[2] < 0);
    for (int i = 0; i < flight; ++i) held.step_traversal(surface,input,kStep);
    CHECK_TRUE(held.origin({0,1,0},input.floor_offset)[1] > from[1]+4);
}

OPENUSM_TEST(TwoPhaseJump, off_wall_from_the_air_needs_the_stick_into_the_wall) {
    const auto surface = street(2);
    auto profile = jumps();
    profile.type_height[4] = 3;
    profile.type_distance[4] = 12;
    profile.off_wall_facing_arc = 90;
    std::function<bool(const Point&)> post;  // what cannot be crawled
    const auto press = [&](const Point& stick) {
        WalkController hero;
        hero.position = {0,8,1.2f};
        hero.air_jump_available = true;
        TraversalInput input{stick,{0,0,1},true};
        input.jump_profile = &profile;
        input.floor_offset = 1;
        if (post) input.noncrawlable = &post;
        hero.step_traversal(surface,input,kStep);
        return hero;
    };
    const auto into = press({0,0,1});
    CHECK_EQ(int(into.jump_type),int(jump::JumpType::OffWall));
    CHECK_TRUE(into.momentum[2] < -5 && !into.air_jump_fired);
    // Triangles without area, or almost, are not walls: the second jump of a
    // run down the street bounced off the ones of its ground.
    auto open = street(30);
    open.push_back({{{-4,0,2},{0,0,2},{4,0,2}}});
    open.push_back({{{0,8,3},{0,8,3},{0,8,3}}});
    open.push_back({{{-400,8.5f,1.2f},{0,8.5f,1.2f},{400,8.5000001f,1.2f}}});
    WalkController runner;
    runner.position = {0,8,1.2f};
    runner.air_jump_available = true;
    TraversalInput run{{0,0,1},{0,0,1},true};
    run.jump_profile = &profile;
    run.floor_offset = 1;
    runner.step_traversal(open,run,kStep);
    CHECK_TRUE(runner.air_jump_fired && runner.momentum[2] > 0);
    const auto away = press({0,0,-1});
    CHECK_TRUE(away.air_jump_fired && away.jump_type != int(jump::JumpType::OffWall));
    CHECK_TRUE(press({}).air_jump_fired);
    // Off a lamp post there is no such jump: the press is the double jump.
    post = [](const Point& at) { return at[2] > 1.5f; };
    const auto past = press({0,0,1});
    CHECK_TRUE(past.air_jump_fired && past.momentum[2] > 0);
    CHECK_TRUE(past.jump_type != int(jump::JumpType::OffWall));
}

OPENUSM_TEST(TwoPhaseJump, a_standing_hero_has_no_horizontal_speed_left) {
    const auto surface = street(30);
    WalkController hero;
    hero.grounded = true;
    hero.momentum = {8,0,3};
    hero.step_traversal(surface,{},kStep);
    CHECK_TRUE(hero.grounded && hero.momentum == (Point{}));
}

namespace {

std::uint32_t u32(const std::uint8_t* p) { std::uint32_t v; std::memcpy(&v,p,4); return v; }
float f32(const std::uint8_t* p) { float v; std::memcpy(&v,p,4); return v; }

// SCN mash image: groups of entities, each `length, 16-aligned image, count,
// 8-byte records`; the first of a group has its vtable word at +0x10. The
// class is the u16 at +12 of the image header (table 0x95A5F0, 0x4FE6A0).
bool count_scene_classes(const std::uint8_t* b, std::size_t size, std::map<int,int>& classes) {
    const auto align = [](std::size_t v, std::size_t a) { return (v+a-1)/a*a; };
    if (size < 16 || u32(b) != 13) return false;
    std::size_t at = 16+std::size_t{u32(b+4)}*0x30;
    if (at+12 > size || u32(b+at) != 0) return false;
    const auto groups = u32(b+at+8);
    at += 12;
    for (std::uint32_t g = 0; g < groups; ++g) {
        if (at+4 > size) return false;
        const auto count = u32(b+at);
        at += 4;
        int kind = -1;
        for (std::uint32_t i = 0; i < count; ++i) {
            if (at+4 > size) return false;
            const auto length = u32(b+at);
            at = align(at+4,16);
            if (at+length > size || length < 16) return false;
            if (i == 0) {
                std::uint16_t id;
                std::memcpy(&id,b+at+12,2);
                kind = id;
            }
            ++classes[kind];
            at = align(at+length,4);
            if (at+4 > size) return false;
            const auto extra = u32(b+at);
            at = align(at+4,8)+std::size_t{extra}*8;
        }
    }
    return true;
}

}  // namespace

OPENUSM_TEST(WebZip, corpus_no_level_entity_is_an_anchor_or_a_pole) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the anchor census");
    std::map<int,int> classes;
    int packs = 0, scenes = 0, bad = 0;
    for (const auto& file : std::filesystem::directory_iterator(root)) {
        if (file.path().extension() != ".PCPACK") continue;
        const auto bytes = openusm::fs::read_file(file.path().string());
        if (!bytes) continue;
        const auto directory = openusm::format::parse_pcpack_directory(bytes->data(),bytes->size());
        if (!directory) continue;
        ++packs;
        for (const auto& r : directory->generic_entries) {
            if (r.key_type != 10 || !r.payload_size) continue;
            const auto view = openusm::format::pcpack_payload_view(bytes->data(),bytes->size(),r);
            if (!view) continue;
            ++scenes;
            if (!count_scene_classes(view->data,view->size,classes)) ++bad;
        }
    }
    std::printf("    packs=%d scenes=%d bad=%d lights=%d anchors=%d line_anchors=%d\n",packs,scenes,bad,
                classes[16],classes[20],classes[21]);
    CHECK_TRUE(packs > 600 && scenes > 200);
    CHECK_EQ(bad,0);
    // The control: the neighbouring marker classes are there.
    CHECK_TRUE(classes[16] > 0 && classes[17] > 0 && classes[18] > 0);
    // Class 20 anchor (flavor 0x19), class 21 line_anchor (0x1A, the poles).
    CHECK_EQ(classes[20],0);
    CHECK_EQ(classes[21],0);
}

OPENUSM_TEST(WebZip, corpus_base_ai_rows_and_mass) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the zip rows");
    struct Hero { const char* pack; const char* ai; const char* entity; float max, off_wall, zip_height, zip_distance; int tentacle; };
    for (const Hero& hero : {Hero{"ULTIMATE_SPIDERMAN","Spidey","ULTIMATE_SPIDERMAN",40,90,2,20,0},
                             Hero{"VENOM","VENOM","VENOM",60,90,2,45,1}}) {
        const auto bytes = openusm::fs::read_file(std::string(root)+"/"+hero.pack+".PCPACK");
        CHECK_TRUE(bool(bytes));
        const auto directory = openusm::format::parse_pcpack_directory(bytes->data(),bytes->size());
        CHECK_TRUE(bool(directory));
        bool rows = false, mass = false;
        for (const auto& r : directory->generic_entries) {
            if (!r.payload_size) continue;
            const auto view = openusm::format::pcpack_payload_view(bytes->data(),bytes->size(),r);
            if (!view) continue;
            if (r.key_type == 56 && r.name_hash == openusm::retail_hash(hero.ai)) {
                const auto ai = openusm::format::parse_base_ai(view->data,view->size);
                CHECK_TRUE(bool(ai));
                const auto bits = [&](const char* name) -> std::uint32_t {
                    for (const auto& p : ai->params)
                        if (p.name_hash == openusm::retail_hash(name)) return static_cast<std::uint32_t>(p.value_bits);
                    return 0xFFFFFFFFu;
                };
                const auto number = [&](const char* name) {
                    const auto v = bits(name);
                    float f;
                    std::memcpy(&f,&v,4);
                    return f;
                };
                rows = true;
                CHECK_EQ(int(bits("loco_allow_web_zip")),1);
                CHECK_EQ(int(bits("has_tentacle_zip")),hero.tentacle);
                CHECK_EQ(number("web_zip_angle1"),15.0f);
                CHECK_EQ(number("web_zip_angle2"),30.0f);
                CHECK_EQ(number("web_zip_max_length"),hero.max);
                CHECK_EQ(number("web_zip_from_crawl_max_length"),20.0f);
                CHECK_EQ(number("web_zip_speed"),30.0f);
                CHECK_EQ(number("web_zip_distance_limit"),30.0f);
                CHECK_EQ(number("web_zip_arc_height"),4.0f);
                CHECK_EQ(number("jump_zip_ground_height"),hero.zip_height);
                CHECK_EQ(number("jump_zip_ground_distance"),hero.zip_distance);
                CHECK_EQ(number("jump_off_wall_facing_arc"),hero.off_wall);
            }
            if (r.key_type == 4 && r.name_hash == openusm::retail_hash(hero.entity)) {
                // The physical_interface image starts with its magic 0x7ACE5BAD
                // at +0; MASS is +0x10 and the volume, 0.5, its neighbour +0x90.
                for (std::size_t at = 0; at+0x170 <= view->size; at += 4) {
                    const auto* p = view->data+at;
                    if (u32(p) != 0x7ACE5BADu || f32(p+0x164) != 1 || f32(p+0x168) != 1 || f32(p+0x16C) != 1) continue;
                    const float a = f32(p+0x8C), c = f32(p+0x90);
                    if (!(a > 0 && a <= 2 && std::fabs(c-0.5f) < 1)) continue;
                    mass = true;
                    CHECK_EQ(f32(p+0x10),1.0f);
                }
            }
        }
        CHECK_MSG(rows,hero.ai);
        CHECK_MSG(mass,hero.entity);
    }
}

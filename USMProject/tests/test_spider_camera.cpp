// The retail gameplay camera (world/spider_camera). The golden values are the
// output of USM.exe's own thirteen-mode chain (vtables 0x881E9C..0x882408),
// run in an x86 emulator over this same scene with the port's camera target.

#include <cmath>
#include <vector>

#include "test_harness.h"
#include "world/spider_camera.h"
#include "world/walk_controller.h"

using namespace openusm::world;
using namespace openusm::world::camera;

namespace {

bool near_to(float a, float b, float tolerance = 2e-3f) { return std::fabs(a-b) <= tolerance; }
float distance(const Point& a, const Point& b) {
    return std::sqrt((a[0]-b[0])*(a[0]-b[0])+(a[1]-b[1])*(a[1]-b[1])+(a[2]-b[2])*(a[2]-b[2]));
}
Input standing(const Point& at) {
    Input in;
    in.camera_root = in.entity_position = in.visual_center = at;
    return in;
}

// Four seconds at 60 Hz: run, camera stick, wall crawl with a turn request,
// and a fight with two enemies.
template<class Step>
void golden_scene(Step step) {
    Input in;
    in.camera_root = in.entity_position = in.visual_center = {3, 1, -2};
    SpiderCamera camera;
    camera.sync({{3, 3, -7}, {0, 0, 1}, {0, 1, 0}}, in);
    for (int i = 0; i < 240; ++i) {
        Point move{};
        in.look_x = in.look_y = 0;
        float correct = -1;
        if (i < 60) move = {2, 0, 6};
        else if (i < 120) in.look_x = 0.8f, in.look_y = -0.6f;
        else if (i < 180) {
            in.loco = kLocoCrawl;
            in.up = {1, 0, 0};
            in.facing = {0, 1, 0};
            move = {0, 3, 0};
            if (i == 130) correct = 0.5f;
        } else {
            in.loco = kLocoRun;
            in.up = {0, 1, 0};
            in.facing = {0, 0, 1};
            if (i == 180) in.enemies = {{{8, 4, 10}, 1.5f}, {{2, 4, 14}, 1.5f}};
        }
        for (std::size_t k = 0; k < 3; ++k) in.camera_root[k] += move[k]/60;
        in.entity_position = in.visual_center = in.camera_root;
        if (correct >= 0) camera.autocorrect(correct, in);
        camera.advance(in, 1.0f/60);
        step(i, correct, in, camera);
    }
}

struct Golden { int step; Point eye, forward; SpiderCamera::Mode mode; };

}  // namespace

OPENUSM_TEST(Camera, chain_matches_the_retail_code) {
    using M = SpiderCamera::Mode;
    const std::vector<Golden> golden{
        {29, {3.159427f, 2.574675f, -4.132683f}, {0.139337f, -0.245363f, 0.959365f}, M::Passive},
        {59, {3.774066f, 2.837069f, -1.132772f}, {0.212975f, -0.297331f, 0.930718f}, M::Passive},
        {89, {7.220348f, 6.736355f, 3.337321f}, {-0.453486f, -0.882018f, 0.128040f}, M::LookAround},
        {119, {5.047402f, 7.168754f, 5.176949f}, {-0.009592f, -0.970000f, -0.242915f}, M::LookAround},
        {149, {6.805588f, 0.001321f, 4.142913f}, {-0.566445f, 0.810247f, -0.150467f}, M::LookAround},
        {179, {6.772749f, -0.228998f, 4.048646f}, {-0.307045f, 0.951617f, -0.012179f}, M::Passive},
        {209, {9.232944f, 4.230252f, 2.967411f}, {-0.805754f, 0.171411f, 0.566903f}, M::Combat},
        {239, {8.964038f, 5.774173f, 2.182327f}, {-0.645073f, -0.225853f, 0.729980f}, M::Combat},
    };
    std::size_t compared = 0;
    golden_scene([&](int step, float, const Input&, const SpiderCamera& camera) {
        for (const auto& want : golden) {
            if (want.step != step) continue;
            ++compared;
            CHECK_TRUE(distance(camera.view().eye, want.eye) < 2e-3f);
            CHECK_TRUE(distance(camera.view().forward, want.forward) < 2e-3f);
            CHECK_TRUE(camera.mode() == want.mode);
        }
    });
    CHECK_EQ(compared, golden.size());
}

OPENUSM_TEST(Camera, others_shake_it_too_within_a_hundred_metres) {
    const auto eye_after = [](std::vector<Input::Shaker> shakers) {
        auto in = standing({0, 1, 0});
        SpiderCamera camera;
        camera.sync({{0, 3, -5}, {0, 0, 1}, {0, 1, 0}}, in);
        in.shakers = std::move(shakers);
        camera.advance(in, 1.0f/60);
        return camera.view().eye;
    };
    const auto calm = eye_after({});
    const Point other{calm[0]+8, calm[1], calm[2]};
    CHECK_TRUE(std::abs(eye_after({{other, {0, 0.2f, 0}}})[1]-calm[1]-0.1f) < 1e-3f);  // 0.2 * 1.5/(8/4+1)
    CHECK_TRUE(distance(eye_after({{{calm[0]+101, calm[1], calm[2]}, {0, 0.2f, 0}}}), calm) < 1e-6f);
}

OPENUSM_TEST(Camera, field_of_view_is_horizontal_at_four_by_three) {
    CHECK_TRUE(near_to(vertical_fov(kCameraFov)*57.29578f, 73.7398f, 0.01f));
}

OPENUSM_TEST(Camera, axis_dead_zones) {
    CHECK_EQ(device_axis(0.2f), 0.0f);     // under 7000
    CHECK_EQ(device_axis(0.28f), 0.0f);    // 0.084 is dropped below 0.1
    CHECK_TRUE(near_to(device_axis(1.0f), 1.0f, 1e-4f));
    CHECK_TRUE(near_to(device_axis(-1.0f), -1.0f, 1e-4f));
    CHECK_TRUE(device_axis(0.5f) > 0.3f && device_axis(0.5f) < 0.4f);
    // Default sensitivity 50: 0.051 per count, not limited to 1.
    CHECK_EQ(mouse_axis(4), 0.0f);
    CHECK_TRUE(near_to(mouse_axis(100), 6.214f, 0.01f));
}

OPENUSM_TEST(Camera, horizontal_look_keeps_pitch_on_level_ground) {
    auto in = standing({0, 1, 0});
    in.mouse_look = true;
    SpiderCamera camera;
    camera.sync({{0, 3, -5}, {0, 0, 1}, {0, 1, 0}}, in);
    const Frame start = camera.advance(in, 1.0f/60);
    in.look_x = 0.8f;
    in.look_y = 0.15f;  // below the camera's vertical threshold
    for (int i = 0; i < 30; ++i) camera.advance(in, 1.0f/60);
    CHECK_TRUE(std::abs(camera.view().forward[0]) > 0.5f);
    CHECK_TRUE(near_to(camera.view().forward[1], start.forward[1]));
    in.look_x = 0;
    in.look_y = 0.8f;
    for (int i = 0; i < 10; ++i) camera.advance(in, 1.0f/60);
    CHECK_TRUE(std::abs(camera.view().forward[1]-start.forward[1]) > 0.1f);
}

OPENUSM_TEST(Camera, mouse_sweep_stops_before_the_vertical_pole) {
    auto in = standing({0, 1, 0});
    in.mouse_look = true;
    SpiderCamera camera;
    camera.sync({{0, 3, -5}, {0, 0, 1}, {0, 1, 0}}, in);
    camera.advance(in, 1.0f/60);
    in.look_y = -40.0f;
    camera.advance(in, 1.0f/60);
    CHECK_TRUE(camera.view().forward[2] > 0);
    CHECK_TRUE(near_to(camera.view().forward[1], -0.97f));
    in.look_y = 40.0f;
    camera.advance(in, 1.0f/60);
    CHECK_TRUE(camera.view().eye[1] >= 0.249f);
    CHECK_TRUE(camera.view().forward[2] > 0);
}

OPENUSM_TEST(Camera, raw_mouse_turns_are_independent_of_packet_size_and_frame_rate) {
    const auto sweep = [](int hz, int packets, bool inverted, int sensitivity = 50) {
        auto in = standing({0, 1, 0});
        in.invert_horizontal = inverted;
        SpiderCamera camera;
        camera.place({{0, 1.525f, -4}, {0, 0, 1}, {0, 1, 0}}, in);
        const float dt = 1.0f/static_cast<float>(hz);
        const float dx = 120.0f/static_cast<float>(packets);
        for (int i = 0; i < packets; ++i) {
            apply_mouse_motion(in,dx,0,dt,sensitivity);
            camera.advance(in,dt);
        }
        return camera.view().forward;
    };
    const auto single = sweep(60,1,false);
    CHECK_TRUE(std::abs(single[0]) > 0.3f);
    CHECK_TRUE(distance(single,sweep(120,120,false)) < 0.002f);
    CHECK_TRUE(distance(single,sweep(30,30,false)) < 0.002f);
    CHECK_TRUE(near_to(single[0],-sweep(120,120,true)[0]));
    const auto slow = sweep(60,1,false,10);
    CHECK_TRUE(std::abs(slow[0]) > 0.08f);
    CHECK_TRUE(distance(slow,sweep(120,120,false,10)) < 0.002f);
}

OPENUSM_TEST(Camera, movement_between_mouse_packets_does_not_cancel_a_turn) {
    for (int loco : {kLocoRun,kLocoSwing,kLocoFall,kLocoWebZip}) {
        auto in = standing({0, 1, 0});
        in.loco = loco;
        SpiderCamera camera;
        camera.place({{0, 1.525f, -4}, {0, 0, 1}, {0, 1, 0}}, in);
        const float dt = 1.0f/120;
        apply_mouse_motion(in,1,1,dt,50);
        const auto start = camera.advance(in,dt).forward;
        CHECK_TRUE(std::abs(start[0]) > 0.001f && std::abs(start[1]) > 0.001f);
        in.look_x = in.look_y = 0;
        apply_mouse_motion(in,0,0,dt,50);
        for (int i=0; i<20; ++i) {
            in.camera_root[0] += 0.12f;
            in.entity_position = in.visual_center = in.camera_root;
            camera.advance(in,dt);
            CHECK_TRUE(camera.mode() == SpiderCamera::Mode::LookAround);
            CHECK_TRUE(distance(start,camera.view().forward) < 0.002f);
        }
        for (int i=0; i<15; ++i) camera.advance(in,dt);
        CHECK_TRUE(camera.mode() == SpiderCamera::Mode::Passive);
    }
}

OPENUSM_TEST(Camera, mouse_in_flight_respects_poles_and_releases_to_script_control) {
    auto in = standing({0, 1, 0});
    in.loco = kLocoSwing;
    SpiderCamera camera;
    camera.place({{0, 1.525f, -4}, {0, 0, 1}, {0, 1, 0}}, in);
    apply_mouse_motion(in,0,900,1.0f/60,50);
    camera.advance(in,1.0f/60);
    CHECK_TRUE(camera.view().forward[2] > 0);
    CHECK_TRUE(near_to(std::abs(camera.view().forward[1]),0.97f));
    in.look_x = in.look_y = 0;
    apply_mouse_motion(in,0,0,1.0f/60,50);
    camera.enable_look_around(false);
    camera.advance(in,1.0f/60);
    CHECK_TRUE(camera.mode() == SpiderCamera::Mode::Passive);
}

OPENUSM_TEST(Camera, venom_is_followed_from_farther_away) {
    SpiderCamera spider, venom;
    auto in = standing({0, 1, 0});
    spider.sync({{0, 2, -4}, {0, 0, 1}, {0, 1, 0}}, in);
    spider.advance(in, 1.0f/60);
    in.hero = HeroType::Venom;
    venom.sync({{0, 2, -4}, {0, 0, 1}, {0, 1, 0}}, in);
    venom.advance(in, 1.0f/60);
    CHECK_TRUE(near_to(spider.target().max_look, 4.4775f));
    CHECK_TRUE(near_to(venom.target().max_look, 5.6655f));
}

OPENUSM_TEST(Camera, script_follow_uses_the_mount_sphere_then_releases_it) {
    SpiderCamera camera;
    auto hero = standing({0, 1, 0});
    camera.sync({{0, 2, -4}, {0, 0, 1}, {0, 1, 0}}, hero);
    auto mount = standing({0, 2, 0});
    mount.hero = HeroType::None;
    mount.visual_radius = 5.584614f;  // CH_VWR_RHINO, nglMesh+0x30
    mount.visual_center[2] = 0.4964f;
    for (int hz : {30, 60, 120}) {
        for (int i = 0; i < hz*2; ++i) camera.advance(mount,1.0f/static_cast<float>(hz));
        CHECK_TRUE(near_to(camera.target().radius,2.5f));
        CHECK_TRUE(near_to(camera.target().visual_center[1],3.75f));
        CHECK_TRUE(near_to(camera.target().visual_center[2],0.4964f));
        CHECK_TRUE(near_to(camera.target().min_look,4.8375f));
        CHECK_TRUE(near_to(camera.target().max_look,8.0f));
        CHECK_TRUE(distance(camera.view().eye,camera.target().position) > 4.5f);
        for (int i = 0; i < hz*2; ++i) camera.advance(hero,1.0f/static_cast<float>(hz));
        CHECK_TRUE(near_to(camera.target().radius,0.75f));
        CHECK_TRUE(near_to(camera.target().max_look,4.4775f));
    }
}

OPENUSM_TEST(Camera, manual_orbit_keeps_clear_of_the_mounted_actor) {
    auto mount = standing({0, 2, 0});
    mount.hero = HeroType::None;
    mount.visual_radius = 5.584614f;
    mount.mouse_look = true;
    mount.look_x = 0.3f;
    const Frame close{{0, 4, -3}, {0, 0, 1}, {0, 1, 0}};
    SpiderCamera camera;
    camera.place(close,mount);
    const auto plain = camera.advance(mount,1.0f/60);
    mount.rider = Other{{0, 5, 0},1.335f};
    camera.place(close,mount);
    const auto safe = camera.advance(mount,1.0f/60);
    CHECK_TRUE(distance(plain.forward,safe.forward) < 1e-4f);
    CHECK_TRUE(distance(safe.eye,mount.visual_center) >= mount.visual_radius);
    CHECK_TRUE(distance(plain.eye,mount.visual_center) < mount.visual_radius);
    Collision wall;
    wall.cast = [](const Point& from, const Point& to, CastFilter) -> std::optional<Contact> {
        if (from[2] > -4 && to[2] < -4) return Contact{{from[0],from[1],-4},{0,0,1}};
        return std::nullopt;
    };
    camera.place(close,mount);
    CHECK_TRUE(camera.advance(mount,1.0f/60,wall).eye[2] > -4);
}

OPENUSM_TEST(Camera, autocorrect_turns_behind_the_hero) {
    auto in = standing({0, 1, 0});
    in.facing = {1, 0, 0};
    SpiderCamera camera;
    camera.place({{0, 2, -4}, {0, 0, 1}, {0, 1, 0}}, in);
    camera.advance(in, 1.0f/60);
    CHECK_TRUE(camera.view().forward[2] > 0.8f);  // place() keeps the view
    camera.autocorrect(0, in);
    camera.advance(in, 1.0f/60);
    CHECK_TRUE(camera.view().forward[0] > 0.8f);
    CHECK_TRUE(camera.view().eye[0] < -2);
}

OPENUSM_TEST(Camera, script_switches) {
    auto in = standing({0, 1, 0});
    in.enemies = {{{0, 1, 5}, 1.5f}};
    SpiderCamera camera;
    camera.place({{0, 2, -4}, {0, 0, 1}, {0, 1, 0}}, in);
    camera.advance(in, 1.0f/60);
    CHECK_TRUE(camera.mode() == SpiderCamera::Mode::Combat);
    camera.enable_combat(false);
    camera.advance(in, 1.0f/60);
    CHECK_TRUE(camera.mode() == SpiderCamera::Mode::Passive);
    camera.enable_combat(true);
    in.combat_toggle = true;  // CameraCenter
    camera.advance(in, 1.0f/60);
    CHECK_TRUE(camera.mode() == SpiderCamera::Mode::Passive);
    in.combat_toggle = false;
    camera.set_fixed_static({10, 5, 10}, {0, 1, 0});
    camera.advance(in, 1.0f/60);
    CHECK_TRUE(distance(camera.view().eye, {10, 5, 10}) < 1e-3f);
    camera.clear_fixed_static();
    CHECK_FALSE(camera.fixed_static());
}

OPENUSM_TEST(Camera, a_wall_pulls_the_eye_in) {
    // A wall 2 m behind the hero, facing him.
    const std::vector<Triangle> wall{{{{-20, -20, -2}, {20, -20, -2}, {20, 20, -2}}},
                                     {{{-20, -20, -2}, {20, 20, -2}, {-20, 20, -2}}}};
    const auto collision = surface_collision(wall);
    const auto in = standing({0, 1, 0});
    SpiderCamera free, blocked;
    for (auto* camera : {&free, &blocked}) camera->sync({{0, 2, -4}, {0, 0, 1}, {0, 1, 0}}, in);
    for (int i = 0; i < 60; ++i) {
        free.advance(in, 1.0f/60);
        blocked.advance(in, 1.0f/60, collision);
    }
    CHECK_TRUE(free.view().eye[2] < -3);
    CHECK_TRUE(blocked.view().eye[2] > -2);
    CHECK_TRUE(blocked.view().eye[2] < -1.5f);  // no more than 0.25 m off the wall
    CHECK_FALSE(collision.cast({0, 0, 0}, {0, 0, -5}, CastFilter::Marked).has_value());
    const auto close = collision.closest({0, 0, -1.9f}, 0.25f);
    CHECK_TRUE(close.has_value());
    if (close) CHECK_TRUE(near_to(close->normal[2], 1.0f));
    CHECK_FALSE(collision.closest({0, 0, -1}, 0.25f).has_value());
}

OPENUSM_TEST(Camera, the_final_eye_stays_clear_of_marked_walls) {
    std::vector<Triangle> wall;
    append_box_surface(wall,{0,0,-2},{{{20,0,0},{0,20,0},{0,0,0.10f}}});
    FaceMarks marks;
    for (const auto& face : wall) marks.eye_path.insert(face_key(face));
    const auto collision = surface_collision({wall,nullptr,nullptr,&marks});
    auto in = standing({0,1,0});
    in.shake = {0,0,-1};
    SpiderCamera camera;
    camera.sync({{0,2,-4},{0,0,1},{0,1,0}},in);
    for (int i = 0; i < 90; ++i)
        CHECK_TRUE(camera.advance(in,1.0f/60,collision).eye[2] > -1.9f);
}

// 0x4B9F0F / 0x4B9F8F / 0x4B9F08: what each of its two lines meets.
OPENUSM_TEST(SpiderCamera, box_marks_choose_the_line) {
    std::vector<Triangle> s;
    for (const float z : {-2.0f, -4.0f, -6.0f}) append_box_surface(s, {0, 0, z}, {{{2, 0, 0}, {0, 2, 0}, {0, 0, 0.1f}}});
    FaceMarks marks;
    for (std::size_t i = 0; i < 12; ++i) marks.no_camera.insert(face_key(s[i]));
    for (std::size_t i = 12; i < 24; ++i) marks.eye_path.insert(face_key(s[i]));
    const auto collision = surface_collision({s, nullptr,nullptr,&marks});
    const auto reaches = [&](CastFilter filter) {
        const auto hit = collision.cast({0, 0, 0}, {0, 0, -10}, filter);
        return hit ? hit->point[2] : 0.0f;
    };
    CHECK_TRUE(near_to(reaches(CastFilter::Marked), -3.9f));
    CHECK_TRUE(near_to(reaches(CastFilter::Unmarked), -5.9f));
    CHECK_TRUE(near_to(reaches(CastFilter::All), -3.9f));
    CHECK_FALSE(collision.closest({0, 0, -1.8f}, 0.25f).has_value());
    CHECK_TRUE(collision.closest({0, 0, -3.8f}, 0.25f).has_value());
}

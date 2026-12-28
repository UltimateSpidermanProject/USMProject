// Tests for engine/world/als_params: the hero gameplay -> ALS feeder.
//
// Synthetic cases pin the ported formulas against hand-derived values; they
// test the software, not the game. The corpus cases (OPENUSM_CORPUS) drive the
// real Spider-Man ALS (ULTIMATE_SPIDERMAN.PCPACK row 1189AB87) through the
// feeder: after the starting state, every transition comes from the params and
// category requests the feeder produced.

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "test_harness.h"
#include "world/als_machine.h"
#include "world/als_params.h"

using namespace openusm::world::als_params;
using openusm::retail_hash;
using openusm::world::jump::JumpType;
namespace als = openusm::world::als;

namespace {

bool near(float a, float b, float eps = 1e-4f) { return std::fabs(a - b) <= eps; }

// Last value written for `id` (the machine keeps the last of duplicates).
float last_value(const FrameOutput& o, std::uint32_t id, bool* found = nullptr) {
    float v = 0.0f;
    bool f = false;
    for (const auto& p : o.params)
        if (p.id == id) { v = p.value; f = true; }
    if (found != nullptr) *found = f;
    return v;
}

std::optional<float> ip(std::uint32_t id, const InternalInputs& in,
                        const std::vector<std::pair<std::uint32_t, float>>& ext = {}) {
    return internal_param(id, in, [&](std::uint32_t i) {
        for (const auto& e : ext)
            if (e.first == i) return e.second;
        return 0.0f;
    });
}

std::vector<std::pair<std::uint32_t, float>> vec_param(std::uint32_t id, const Vec3& v) {
    return {{id, v[0]}, {id + 1, v[1]}, {id + 2, v[2]}};
}

}  // namespace

// ---------------------------------------------------------------------------
// Internal parameters
// ---------------------------------------------------------------------------
OPENUSM_TEST(AlsParams, turn_angle_95_is_positive_toward_actor_x) {
    InternalInputs in;  // identity axes
    CHECK_TRUE(near(*ip(kTurnAngle, in, vec_param(kDesiredDir, {1, 0, 0})), 90.0f, 1e-3f));
    CHECK_TRUE(near(*ip(kTurnAngle, in, vec_param(kDesiredDir, {-1, 0, 0})), -90.0f, 1e-3f));
    CHECK_TRUE(near(*ip(kTurnAngle, in, vec_param(kDesiredDir, {0, 0, 1})), 0.0f, 1e-3f));
    // The up component is projected away before the angle is taken.
    const float s = std::sqrt(0.5f);
    CHECK_TRUE(near(*ip(kTurnAngle, in, vec_param(kDesiredDir, {s, 5.0f, s})), 45.0f, 1e-3f));
    // JumpToFly's FlyingTurnLeft rule (95 <= -5.0001) fires for a desired
    // direction toward actor -X.
    CHECK_TRUE(*ip(kTurnAngle, in, vec_param(kDesiredDir, {-0.2f, 0, 1})) < -5.0001f);
}

OPENUSM_TEST(AlsParams, headings_and_quadrant_127_128) {
    InternalInputs in;
    const auto h = [&](const Vec3& v) { return *ip(kHeadingDesiredDir, in, vec_param(kDesiredDir, v)); };
    const auto q = [&](const Vec3& v) { return *ip(kHeadingQuadrant, in, vec_param(kDesiredDir, v)); };
    CHECK_TRUE(near(h({1, 0, 0}), 90.0f, 1e-3f));
    CHECK_TRUE(near(h({-1, 0, 0}), -90.0f, 1e-3f));
    CHECK_TRUE(near(h({0, 0, 1}), 0.0f, 1e-3f));
    CHECK_TRUE(near(std::fabs(h({0, 0, -1})), 180.0f, 1e-3f));
    CHECK_EQ(q({0, 0, 1}), 0.0f);
    CHECK_EQ(q({1, 0, 0}), 1.0f);
    CHECK_EQ(q({0, 0, -1}), 2.0f);
    CHECK_EQ(q({-1, 0, 0}), 3.0f);
    // 124 is the heading of -param55, 125 of param30.
    CHECK_TRUE(near(*ip(kHeadingCombatDir, in, vec_param(kCombatDirA, {1, 0, 0})), -90.0f, 1e-3f));
    CHECK_TRUE(near(*ip(kHeadingMoveDir, in, vec_param(kMoveDir, {1, 0, 0})), 90.0f, 1e-3f));
    // 0x48A720 dead zone: a zero vector reads heading 0.
    CHECK_TRUE(near(h({0, 0, 0}), 0.0f));
}

OPENUSM_TEST(AlsParams, camera_angle_103_and_position_axes) {
    InternalInputs in;
    CHECK_EQ(*ip(kCameraAngle, in), 0.0f);  // no view camera
    in.camera_z = Vec3{1, 0, 0};
    CHECK_TRUE(near(*ip(kCameraAngle, in), -90.0f, 1e-3f));
    in.camera_z = Vec3{-1, 0, 0};
    CHECK_TRUE(near(*ip(kCameraAngle, in), 90.0f, 1e-3f));
    in.position = {3, 4, 5};
    CHECK_EQ(*ip(kPosX, in), 3.0f);
    CHECK_EQ(*ip(kPosY, in), 4.0f);
    CHECK_EQ(*ip(kPosYAgain, in), 4.0f);  // retail reads +4 twice
    in.z_axis = {0, 0, -1};
    CHECK_EQ(*ip(117, in), -1.0f);
    CHECK_EQ(*ip(109, in), 1.0f);
    CHECK_EQ(*ip(111, in), 1.0f);
}

OPENUSM_TEST(AlsParams, physics_params_121_126_129_and_unknowns) {
    InternalInputs in;
    in.altitude = 7.0f;
    CHECK_EQ(*ip(kAltitude, in), 0.0f);  // no physical interface
    in.has_physics = true;
    CHECK_EQ(*ip(kAltitude, in), 7.0f);
    in.altitude = -10000.0f;
    in.altitude_fallback = 2.5f;
    CHECK_EQ(*ip(kAltitude, in), 2.5f);
    in.velocity = {1, -2, 3};
    CHECK_EQ(*ip(119, in), -2.0f);
    CHECK_EQ(*ip(kPhysicsFlag, in), 0.0f);
    in.physics_flag_129 = true;
    CHECK_EQ(*ip(kPhysicsFlag, in), 1.0f);
    in.position = {0, 0, 0};
    CHECK_TRUE(near(*ip(kTargetDistance, in, vec_param(kTargetPos, {3, 0, 4})), 5.0f));
    CHECK_EQ(*ip(123, in), 0.0f);
    CHECK_FALSE(ip(98, in).has_value());
    CHECK_FALSE(ip(99, in).has_value());
    CHECK_FALSE(ip(100, in).has_value());
    CHECK_FALSE(ip(104, in).has_value());  // the machine's own
    CHECK_FALSE(ip(122, in).has_value());
    CHECK_FALSE(ip(130, in).has_value());
    CHECK_FALSE(ip(90, in).has_value());
}

OPENUSM_TEST(AlsParams, surface_tilt_96_97_and_pitch_114) {
    InternalInputs in;
    const float s = std::sqrt(0.5f);
    // Surface vector 36 tilted 45 degrees from the actor's up axis toward +z.
    CHECK_TRUE(near(*ip(kSurfaceTilt, in, vec_param(kSurfaceVec, {0, s, s})), 45.0f, 1e-3f));
    CHECK_TRUE(near(*ip(kSurfaceTiltSigned, in, vec_param(kSurfaceVec, {0, s, s})), 45.0f, 1e-3f));
    CHECK_TRUE(near(*ip(kSurfaceTiltSigned, in, vec_param(kSurfaceVec, {0, s, -s})), -45.0f, 1e-3f));
    // 114: elevation of 27 above the horizontal; 0 when |dot| < 1e-4.
    CHECK_TRUE(near(*ip(kDesiredPitch, in, vec_param(kDesiredDir, {0, s, s})), 45.0f, 1e-3f));
    CHECK_EQ(*ip(kDesiredPitch, in, vec_param(kDesiredDir, {0, 0, 1})), 0.0f);
}

OPENUSM_TEST(AlsParams, clip_clock_91_to_94) {
    InternalInputs in;
    CHECK_EQ(*ip(kClipElapsed, in), 0.0f);  // invalid handle
    in.clip = {true, 1.25f, 0.5f, true};
    CHECK_TRUE(near(*ip(kClipElapsed, in), 1.25f));
    CHECK_TRUE(near(*ip(kClipPhase, in), 2.5f));
    CHECK_TRUE(near(*ip(kClipCycleTime, in), 0.25f));
    CHECK_TRUE(near(*ip(kClipCycleNorm, in), 0.5f));
    in.clip.looping = false;  // non-looping clamps to the duration
    CHECK_TRUE(near(*ip(kClipCycleTime, in), 0.5f));
    CHECK_TRUE(near(*ip(kClipCycleNorm, in), 1.0f));
}

// ---------------------------------------------------------------------------
// External writers
// ---------------------------------------------------------------------------
OPENUSM_TEST(AlsParams, hero_inode_idle_timer_swing_hold_and_ground) {
    HeroInodeState st;
    HeroInodeInput in;
    in.dt = 0.5f;
    FrameOutput o;
    hero_inode_frame(st, in, o);
    hero_inode_frame(st, in, o);
    CHECK_TRUE(near(last_value(o, kIdleTime), 1.0f));
    CHECK_EQ(last_value(o, kGroundDistance), 10.0f);  // the ray missed
    CHECK_EQ(last_value(o, kSwingButtonHold), 0.0f);
    in.motion_force = 0.5f;
    in.ground_hit_y = 1.0f;
    in.position_y = 3.5f;
    in.swing_down = true;
    in.swing_hold = 0.2f;
    FrameOutput o2;
    hero_inode_frame(st, in, o2);
    CHECK_EQ(last_value(o2, kIdleTime), 0.0f);
    CHECK_TRUE(near(last_value(o2, kGroundDistance), 2.5f));
    CHECK_TRUE(near(last_value(o2, kSwingButtonHold), 0.25f));
    in.swing_flag20 = true;
    FrameOutput o3;
    hero_inode_frame(st, in, o3);
    CHECK_EQ(last_value(o3, kSwingButtonHold), 0.0f);
}

OPENUSM_TEST(AlsParams, run_state_speed_lock_on_and_directions) {
    RunState st;
    RunInput in;
    in.stick_neutral = false;
    in.raw_stick_x = 0.6f;
    in.raw_stick_y = 0.8f;
    in.world_stick = {0, 0, 2};
    FrameOutput o;
    run_state_frame(st, in, o);
    CHECK_TRUE(near(last_value(o, kSpeed), 7.0f));
    CHECK_EQ(last_value(o, kLockOnStrafe), 0.0f);
    CHECK_TRUE(near(last_value(o, kDesiredDir + 2), 1.0f));  // normalised stick
    CHECK_EQ(last_value(o, kUp + 1), 1.0f);
    // Camera-forward branch: action 0x10 > 0.8 and the other two < 0.8.
    in.action_10 = 1.0f;
    in.camera_z = {1, 0, 0};
    FrameOutput oc;
    run_state_frame(st, in, oc);
    CHECK_EQ(last_value(oc, kDesiredDir), 1.0f);
    CHECK_EQ(last_value(oc, kMoveDir), 1.0f);
    in.action_12 = 0.9f;
    FrameOutput on;
    run_state_frame(st, in, on);
    CHECK_EQ(last_value(on, kDesiredDir), 0.0f);
    // Walk/run disabled or a neutral stick write speed 0.
    in.loco_allow_walk_run = false;
    FrameOutput od;
    run_state_frame(st, in, od);
    CHECK_EQ(last_value(od, kSpeed), 0.0f);
    // Lock-on strafing only inside Idle_Walk_Run.
    in.loco_allow_walk_run = true;
    in.lock_on_target = in.quick_target_valid = true;
    in.current_category = retail_hash("Idle_Walk_Run");
    FrameOutput ol;
    run_state_frame(st, in, ol);
    CHECK_EQ(last_value(ol, kLockOnStrafe), 1.0f);
    in.current_category = retail_hash("Jump_Land");
    FrameOutput oj;
    run_state_frame(st, in, oj);
    CHECK_EQ(last_value(oj, kLockOnStrafe), 0.0f);
}

OPENUSM_TEST(AlsParams, run_activate_requests_idle_walk_run) {
    FrameOutput o;
    run_state_activate({retail_hash("Jump_In_Air"), true}, o);
    CHECK_EQ(o.requests.size(), std::size_t{1});
    CHECK_EQ(o.requests[0].hash, retail_hash("Idle_Walk_Run"));
    CHECK_FALSE(o.requests[0].force);
    FrameOutput l;
    run_state_activate({retail_hash("JUMP_LAND"), true}, l);  // case-insensitive hash
    CHECK_TRUE(l.requests.empty());
    FrameOutput n;
    run_state_activate({retail_hash("Jump_In_Air"), false}, n);
    CHECK_TRUE(n.requests.empty());
    CHECK_EQ(last_value(n, kUp + 1), 1.0f);
}

OPENUSM_TEST(AlsParams, jump_apex_fall_distance_and_speed) {
    JumpState st;
    JumpJetsInput in;
    in.velocity = {0, 5, 0};
    in.position_y = 2.0f;
    FrameOutput o;
    jump_apply_jets(st, in, o);
    CHECK_EQ(last_value(o, kFallDistance), -1.0f);
    CHECK_EQ(last_value(o, kSpeed), 0.0f);
    bool wrote27 = true;
    last_value(o, kDesiredDir, &wrote27);
    CHECK_FALSE(wrote27);  // jets off: no desired direction
    in.velocity = {0, -1, 0};
    in.position_y = 10.0f;
    jump_apply_jets(st, in, o);
    CHECK_EQ(st.apex_y, 10.0f);
    in.position_y = 4.0f;
    in.stick_neutral = false;
    FrameOutput o2;
    jump_apply_jets(st, in, o2);
    CHECK_TRUE(near(last_value(o2, kFallDistance), 6.0f));
    CHECK_EQ(last_value(o2, kSpeed), 5.0f);
    in.jets_on = true;
    in.gravity_vec = {0, -1, 0};
    in.world_stick = {3, 7, 0};
    FrameOutput o3;
    jump_apply_jets(st, in, o3);
    CHECK_EQ(last_value(o3, kUp + 1), 1.0f);
    CHECK_TRUE(near(last_value(o3, kDesiredDir), 1.0f));  // y removed, normalised
}

OPENUSM_TEST(AlsParams, jump_initiate_category_table) {
    const auto first = [](JumpInitiateInput in) {
        FrameOutput o;
        jump_initiate(in, o);
        return o.requests.empty() ? CategoryRequest{} : o.requests[0];
    };
    JumpInitiateInput in;
    in.type = JumpType::Run;
    CHECK_EQ(first(in).hash, retail_hash("Jump_Launch"));
    in.type = JumpType::Fall;
    CHECK_EQ(first(in).hash, retail_hash("Jump_In_Air"));
    in.type = JumpType::DoubleIdle;
    CHECK_EQ(first(in).hash, retail_hash("Jump_Double"));
    in.type = JumpType::OffWall;
    CHECK_EQ(first(in).hash, retail_hash("Jump_Off_Wall"));
    CHECK_TRUE(first(in).force);
    in.wall_probe_hit = true;
    CHECK_EQ(first(in).hash, retail_hash("Jump_Off_Wall_Fly"));
    in.ceiling_probe_hit = true;
    CHECK_EQ(first(in).hash, retail_hash("Jump_Off_Ceiling_Fly"));
    in.type = JumpType::WallRelease;
    CHECK_EQ(first(in).hash, retail_hash("Jump_Off_Ceiling_Fly"));
    in.ceiling_probe_hit = false;
    CHECK_EQ(first(in).hash, retail_hash("Jump_Release"));
    in.phase_two = true;
    CHECK_EQ(first(in).hash, 0u);
    in.phase_two = false;
    in.type = JumpType::GlassHouse;
    CHECK_TRUE(first(in).force_state);
    CHECK_EQ(first(in).hash, retail_hash("JumpLaunch"));
    in.type = JumpType::ZipAir;
    CHECK_EQ(first(in).hash, 0u);
    in.type = JumpType::InstantSuperJumpWall;
    CHECK_EQ(first(in).hash, retail_hash("Instant_Super_Wall_Jump_Launch"));
}

OPENUSM_TEST(AlsParams, dive_fall_requests_once) {
    DiveFallState st;
    DiveFallInput in;
    in.has_dive_fall = true;
    FrameOutput o;
    jump_dive_fall(st, in, o);
    CHECK_TRUE(o.requests.empty());  // ground within 15 units
    in.ground_within_15 = false;
    jump_dive_fall(st, in, o);
    jump_dive_fall(st, in, o);
    CHECK_EQ(o.requests.size(), std::size_t{1});
    CHECK_EQ(o.requests[0].hash, retail_hash("Jump_Dive_Fall"));
    DiveFallState s2;
    in.type = JumpType::Run;
    FrameOutput o2;
    jump_dive_fall(s2, in, o2);
    CHECK_TRUE(o2.requests.empty());
}

OPENUSM_TEST(AlsParams, wall_run_side_18_and_combat_move) {
    // Climbing with actor z tilted toward world +x by theta about actor y.
    const float th = 30.0f * 0.0174532925f;
    const Vec3 z{std::sin(th), std::cos(th), 0}, x{std::cos(th), -std::sin(th), 0};
    CHECK_TRUE(near(wall_run_side(x, z), (30.0f + 45.0f) / 90.0f, 1e-3f));
    CHECK_TRUE(near(wall_run_side({1, 0, 0}, {0, 1, 0}), 0.5f, 1e-4f));
    const float t2 = 80.0f * 0.0174532925f;
    CHECK_TRUE(near(wall_run_side({std::cos(t2), -std::sin(t2), 0}, {std::sin(t2), std::cos(t2), 0}),
                    1.0f, 1e-4f));
    CombatMoveInput c;
    c.move_category = retail_hash("Punch1");
    c.target_position = {0, 0, 2};
    c.reaction_flag = true;
    FrameOutput o;
    combat_move_start(c, o);
    CHECK_EQ(o.requests.size(), std::size_t{1});
    CHECK_TRUE(o.requests[0].force);
    CHECK_EQ(last_value(o, kTargetPos + 2), 2.0f);
    CHECK_EQ(last_value(o, kReaction), 1.0f);
    c.move_kind = 1;
    FrameOutput o1;
    combat_move_start(c, o1);
    CHECK_TRUE(o1.params.empty());
    CHECK_EQ(o1.requests.size(), std::size_t{1});
}

OPENUSM_TEST(AlsParams, crawl_and_swing_exit_params) {
    CrawlParamsRecord r;
    r.field_0 = 3;
    r.field_10 = {1, 2, 3};
    FrameOutput o;
    crawl_transition_params(r, o);
    CHECK_EQ(last_value(o, kCrawlNotField4), 1.0f);
    CHECK_EQ(last_value(o, kCrawlTransitionType), 3.0f);
    CHECK_EQ(last_value(o, 43), 2.0f);
    JumpFromSwingInput s;
    s.velocity = {3, -10, 4};
    s.swing_angle_8c = 0.5f;
    FrameOutput so;
    jump_from_swing_params(s, so);
    // y clamps to 0, then the vector is rescaled to |v|: entry = |v|.
    CHECK_TRUE(near(last_value(so, kSwingExitSpeed), std::sqrt(125.0f), 1e-3f));
    CHECK_TRUE(near(last_value(so, kSwingExitAngleA), 0.5f * 57.2957763f, 1e-3f));
}

// ---------------------------------------------------------------------------
// Wall crawl
// ---------------------------------------------------------------------------
namespace {

// A world of bounded planes for the crawl probes: a hit is the nearest
// crossing of a plane (point p, normal n) whose crossing point passes `keep`.
struct CrawlPlane {
    Vec3 p, n;
    std::function<bool(const Vec3&)> keep;
    bool noncrawlable = false, tight = false;
};

CrawlRaycast plane_world(std::vector<CrawlPlane> planes) {
    return [planes](const Vec3& a, const Vec3& b) -> std::optional<CrawlHit> {
        std::optional<CrawlHit> best;
        float best_t = 2.0f;
        for (const auto& pl : planes) {
            const float da = (a[0] - pl.p[0]) * pl.n[0] + (a[1] - pl.p[1]) * pl.n[1] + (a[2] - pl.p[2]) * pl.n[2];
            const float db = (b[0] - pl.p[0]) * pl.n[0] + (b[1] - pl.p[1]) * pl.n[1] + (b[2] - pl.p[2]) * pl.n[2];
            if ((da > 0) == (db > 0) || da == db) continue;
            const float t = da / (da - db);
            const Vec3 x{a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t};
            if (pl.keep && !pl.keep(x)) continue;
            if (t < best_t) {
                best_t = t;
                best = CrawlHit{x, pl.n, pl.noncrawlable, pl.tight};
            }
        }
        return best;
    };
}

bool vnear(const Vec3& a, const Vec3& b, float eps = 1e-4f) {
    return near(a[0], b[0], eps) && near(a[1], b[1], eps) && near(a[2], b[2], eps);
}

}  // namespace

OPENUSM_TEST(AlsParams, crawl_interior_wall_ahead) {
    // Standing at the origin facing +z, a wall at z = 1 facing the hero.
    const auto ray = plane_world({{{0, 0, 1}, {0, 0, -1}, {}}});
    CrawlCheckInput in;
    FrameOutput o;
    const auto r = crawl_check_interior(in, ray, &o);
    CHECK_TRUE(r.found);
    CHECK_EQ(r.record.field_0, 1);
    CHECK_TRUE(!r.record.field_4);
    CHECK_TRUE(!r.record.field_5);
    CHECK_EQ(r.record.field_8, 90.0f);   // dot(n, up) = 0 < sin 22.5
    CHECK_EQ(r.record.field_c, 0.0f);
    CHECK_TRUE(vnear(r.record.field_10, {0, 0, -1}));
    CHECK_TRUE(vnear(r.record.field_1c, {0, 0, 1}));
    CHECK_TRUE(near(r.record.field_28, 1.1f));  // 0x91F5E4[0] * scale 1
    CHECK_TRUE(r.surface_hit);
    CHECK_TRUE(r.cancel_motion.empty());
    // Lands in Spider-Man's usminttrn rule: 7 = 1, 9 in 0..105, 43 < 0.8,
    // 8 in -30..30, 6 >= 0.5.
    CHECK_EQ(last_value(o, kCrawlTransitionType), 1.0f);
    CHECK_EQ(last_value(o, kCrawlField08), 90.0f);
    CHECK_EQ(last_value(o, kCrawlField0C), 0.0f);
    CHECK_EQ(last_value(o, kCrawlNotField4), 1.0f);
    CHECK_EQ(last_value(o, kCrawlVecA + 1), 0.0f);
    // Venom reaches further (0x91F614[0] = 2.8) and the wall is still found.
    in.spidey = false;
    const auto v = crawl_check_interior(in, ray);
    CHECK_TRUE(v.found);
    CHECK_TRUE(near(v.record.field_28, 2.8f));
    // Out of reach: no wall within 1.1.
    const auto far_ray = plane_world({{{0, 0, 3}, {0, 0, -1}, {}}});
    in.spidey = true;
    CHECK_TRUE(!crawl_check_interior(in, far_ray).found);
    // No animated movement and a6 = 0: the gate fails first.
    in.frame_delta = {0, 0, 0};
    CHECK_TRUE(!crawl_check_interior(in, ray).found);
    in.skip_motion_check = true;
    CHECK_TRUE(crawl_check_interior(in, ray).found);
}

OPENUSM_TEST(AlsParams, crawl_interior_angles_and_blockers) {
    CrawlCheckInput in;
    // A surface leaning over the hero: dot(n, up) = 0.447 >= 0.3826834 -> 135.
    const float k = 1.0f / std::sqrt(1.25f);
    const auto lean = plane_world({{{0, 0, 1}, {0, 0.5f * k, -1.0f * k}, {}}});
    const auto a = crawl_check_interior(in, lean);
    CHECK_TRUE(a.found);
    CHECK_EQ(a.record.field_8, 135.0f);
    // A wall turned so dot(n, actor x) = -0.6: side +45 (interior sign).
    const auto turned = plane_world({{{0, 0, 1}, {-0.6f, 0, -0.8f}, {}}});
    const auto b = crawl_check_interior(in, turned);
    CHECK_TRUE(b.found);
    CHECK_EQ(b.record.field_c, 45.0f);
    const auto turned2 = plane_world({{{0, 0, 1}, {0.6f, 0, -0.8f}, {}}});
    CHECK_EQ(crawl_check_interior(in, turned2).record.field_c, -45.0f);
    // Non-crawlable wall: refused without cancelling the movement.
    const auto glass = plane_world({{{0, 0, 1}, {0, 0, -1}, {}, true, false}});
    const auto c = crawl_check_interior(in, glass);
    CHECK_TRUE(!c.found);
    CHECK_TRUE(c.cancel_motion.empty());
    // Tight surface: the record is tight and the reach uses t[2] = 0.9.
    const auto narrow = plane_world({{{0, 0, 0.8f}, {0, 0, -1}, {}, false, true}});
    const auto d = crawl_check_interior(in, narrow);
    CHECK_TRUE(d.found);
    CHECK_TRUE(d.record.field_4);
    CHECK_TRUE(near(d.record.field_28, 0.9f));
    // A second surface (z = 0.5 above y = 1) takes the grip of probe 1; the
    // wall is then in the way of probe 2 (off the grip along its normal).
    const auto boxed = plane_world({{{0, 0, 1}, {0, 0, -1}, {}}, {{0, 0, 0.5f}, {0, 0, 1}, [](const Vec3& p) { return p[1] > 1.0f; }}});
    const auto e = crawl_check_interior(in, boxed);
    CHECK_TRUE(!e.found);
    CHECK_EQ(e.cancel_motion.size(), std::size_t{1});
    CHECK_TRUE(vnear(e.cancel_motion[0], {0, 0, -1}));  // 0x47BF93: cancel(n, 0)
    // Outside the glass house: refused.
    in.in_glass_house = [](const Vec3&) { return false; };
    CHECK_TRUE(!crawl_check_interior(in, plane_world({{{0, 0, 1}, {0, 0, -1}, {}}})).found);
}

OPENUSM_TEST(AlsParams, crawl_exterior_over_a_ledge) {
    // Standing on a ledge (top y = 0 for z < 1) facing its edge; the face
    // below is the plane z = 1 facing +z, for y < 0.
    const auto ray = plane_world({{{0, 0, 0}, {0, 1, 0}, [](const Vec3& p) { return p[2] < 1.0f; }},
                                  {{0, 0, 1}, {0, 0, 1}, [](const Vec3& p) { return p[1] < 0.0f; }}});
    CrawlCheckInput in;
    in.position = {0, 0, 0.5f};
    FrameOutput o;
    const auto r = crawl_check_exterior(in, ray, &o);
    CHECK_TRUE(r.found);
    CHECK_EQ(r.record.field_0, 2);
    CHECK_EQ(r.record.field_8, 90.0f);
    CHECK_EQ(r.record.field_c, 0.0f);
    CHECK_TRUE(vnear(r.record.field_10, {0, 0, 1}));
    CHECK_TRUE(vnear(r.record.field_1c, {0, -0.1f, 1}));  // floor offset 0 + 0.1 below
    CHECK_TRUE(near(r.record.field_28, 1.0f));            // 0x91F5CC[0]
    // usmexttrn rule: 7 = 2, 9 in 0..105, 43 < 0.8, 8 in -30..30, 6 >= 0.5.
    CHECK_EQ(last_value(o, kCrawlTransitionType), 2.0f);
    // Floor continues ahead: no edge.
    const auto flat = plane_world({{{0, 0, 0}, {0, 1, 0}, {}}});
    CHECK_TRUE(!crawl_check_exterior(in, flat).found);
    // Something straight ahead: refused before any probe.
    const auto walled = plane_world({{{0, 0, 0}, {0, 1, 0}, [](const Vec3& p) { return p[2] < 1.0f; }},
                                     {{0, 0, 1}, {0, 0, 1}, [](const Vec3& p) { return p[1] < 0.0f; }},
                                     {{0, 0, 1.2f}, {0, 0, -1}, {}}});
    CHECK_TRUE(!crawl_check_exterior(in, walled).found);
    // The run-off-edge retag (0x6A6D21) keeps the rest of the record.
    CrawlParamsRecord seven = r.record;
    seven.field_0 = static_cast<std::int32_t>(CrawlTransitionType::RunOffEdge);
    FrameOutput o7;
    crawl_transition_params(seven, o7);
    CHECK_EQ(last_value(o7, kCrawlTransitionType), 7.0f);
}

OPENUSM_TEST(AlsParams, crawl_run_to_wall_and_finish) {
    RunToWallInput in;
    in.corner_plane_normal = {0, 0, -1};
    in.corner_80 = 0.2f;
    in.hit_normal = {0, 0, -1};
    in.hit_position = {0, 0, 1};
    CrawlParamsRecord rec;
    rec.field_4 = true;  // untouched by the RUN branch
    CHECK_TRUE(crawl_run_to_wall(in, rec));
    CHECK_EQ(rec.field_0, 6);
    CHECK_TRUE(rec.field_4);
    CHECK_EQ(rec.field_8, 90.0f);
    CHECK_TRUE(near(rec.field_28, 0.5f));
    in.controller_420_is_2 = true;
    CHECK_TRUE(crawl_run_to_wall(in, rec));
    CHECK_TRUE(near(rec.field_28, 1.3f));
    in.corner_80 = 0.8f;  // not < 0.8
    CHECK_TRUE(!crawl_run_to_wall(in, rec));
    in.corner_80 = 0.0f;
    in.corner_plane_normal = {0, 0, 1};  // facing away
    CHECK_TRUE(!crawl_run_to_wall(in, rec));

    // crawl_transition_state end of clip.
    CrawlParamsRecord t;
    t.field_0 = 1;
    t.field_10 = {0, 0, -1};
    CHECK_EQ(crawl_transition_finished_message(t, {0, 0, -1}), kCrawlMsgNotUpright);
    CHECK_EQ(crawl_transition_finished_message(t, {0, 1, 0}), kCrawlMsgToGround);
    t.field_0 = 4;
    t.field_10 = {0, 1, 0};
    CHECK_EQ(crawl_transition_finished_message(t, {0, 0, -1}), kCrawlMsgFall);
    t.field_0 = 0;  // type 0 ignores the record normal
    CHECK_EQ(crawl_transition_finished_message(t, {0, 0, -1}), kCrawlMsgNotUpright);
}

OPENUSM_TEST(AlsParams, crawl_frame_and_wallrun_params) {
    // On a wall facing -z: up = (0,0,-1), climbing along +y.
    CrawlFrameParamsInput p;
    p.ground_plane_normal = {0, 0, -1};
    p.y_axis = {0, 0, -1};
    p.z_axis = {0, 1, 0};
    p.surface_normal = {0, 0, -1};
    p.surface_position = {0, 2, 1};
    FrameOutput o;
    crawl_frame_params(p, o);
    CHECK_EQ(last_value(o, kSpeed), 0.0f);
    CHECK_TRUE(near(last_value(o, kDesiredDir + 1), 1.0f));
    CHECK_TRUE(near(last_value(o, kUp + 2), -1.0f));
    CHECK_TRUE(near(last_value(o, kCrawlVecB + 1), 2.0f));
    CHECK_EQ(last_value(o, kCrawlNotField4), 1.0f);
    // Stick to the side: projected onto the wall plane.
    p.stick_neutral = false;
    p.world_stick = {1, 0, 0};
    p.motion_force = 0.6f;
    FrameOutput s;
    crawl_frame_params(p, s);
    CHECK_TRUE(near(last_value(s, kSpeed), 0.6f));
    CHECK_TRUE(near(last_value(s, kDesiredDir), 1.0f));
    // Stick into the wall projects to nothing: falls back to actor z.
    p.world_stick = {0, 0, 1};
    FrameOutput w;
    crawl_frame_params(p, w);
    CHECK_TRUE(near(last_value(w, kDesiredDir + 1), 1.0f));
    // Not interruptable: nothing.
    p.interruptable = false;
    FrameOutput none;
    crawl_frame_params(p, none);
    CHECK_TRUE(none.params.empty());

    // update_wallrun: first frame stores z; turning 90 degrees later reads 1.
    CrawlWallRunState st;
    CrawlWallRunInput wr;
    wr.z_axis = {0, 1, 0};
    FrameOutput w0;
    crawl_wallrun_params(st, wr, w0);
    CHECK_EQ(last_value(w0, kWallRunDeviation), 0.0f);
    CHECK_EQ(last_value(w0, kWallRunBlend), 1.0f);
    wr.time_in_state = 0.5f;
    wr.z_axis = {1, 0, 0};
    FrameOutput w1;
    crawl_wallrun_params(st, wr, w1);
    CHECK_TRUE(near(last_value(w1, kWallRunDeviation), 1.0f));
    // Facing down the wall adds dot(-Y, z)^2.
    CrawlWallRunState down;
    wr.time_in_state = 0.0f;
    wr.z_axis = {0, -1, 0};
    FrameOutput w2;
    crawl_wallrun_params(down, wr, w2);
    CHECK_TRUE(near(last_value(w2, kWallRunDeviation), 1.0f));
    // Grab after 0.12 s forces 1; the Wall_Run blend eases 1 -> 0.7 over 2 s.
    CrawlWallRunState g;
    wr.z_axis = {0, 1, 0};
    wr.time_in_state = 1.0f;
    wr.grab_down = true;
    wr.layer0_in_wall_run = true;
    FrameOutput w3;
    crawl_wallrun_params(g, wr, w3);
    CHECK_EQ(last_value(w3, kWallRunDeviation), 1.0f);
    CHECK_TRUE(near(last_value(w3, kWallRunBlend), 0.85f));
}

OPENUSM_TEST(AlsParams, crawl_state_frame_messages) {
    CrawlStateFrameInput in;
    in.y_axis = {0, 0, -1};
    in.idle_time = 1.0f;
    CHECK_EQ(crawl_state_frame(in).message, kCrawlMsgNone);
    in.physics_standing = false;
    CHECK_EQ(crawl_state_frame(in).message, kCrawlMsgFall);
    in.physics_standing = true;
    in.y_axis = {0, 1, 0};
    CHECK_EQ(crawl_state_frame(in).message, kCrawlMsgToGround);
    // Recently moved (idle < 0.45): the interior check runs first.
    in.y_axis = {0, 0, -1};
    in.idle_time = 0.1f;
    int interior = 0, exterior = 0;
    in.check_interior = [&] { ++interior; return CrawlCheckResult{}; };
    in.check_exterior = [&] {
        ++exterior;
        CrawlCheckResult c;
        c.found = true;
        c.record.field_0 = 2;
        return c;
    };
    const auto r = crawl_state_frame(in);
    CHECK_EQ(r.message, kCrawlMsgTransition);
    CHECK_TRUE(r.transition.has_value());
    CHECK_EQ(interior, 1);
    CHECK_EQ(exterior, 1);
    // Loco mode 14 (water exit) runs the checks whatever the idle time, and
    // drops to mode 2 after one second.
    in.idle_time = 5.0f;
    in.loco_mode = 14;
    in.time_in_state = 2.0f;
    const auto m = crawl_state_frame(in);
    CHECK_TRUE(m.loco_mode_to_2);
    CHECK_EQ(m.message, kCrawlMsgNone);  // mode is 2 by the time it is tested
    in.time_in_state = 0.5f;
    CHECK_EQ(crawl_state_frame(in).message, kCrawlMsgTransition);
    // No ground plane after the recompute: fall, whatever else happened.
    in.ground_plane_after = [] { return Vec3{0, 0, 0}; };
    CHECK_EQ(crawl_state_frame(in).message, kCrawlMsgFall);
}

// ---------------------------------------------------------------------------
// Corpus: the real Spider-Man ALS driven by the feeder
// ---------------------------------------------------------------------------
namespace {

constexpr std::uint32_t kAlsKeyType = 3;
constexpr float kDt = 1.0f / 30.0f;

struct Loaded {
    std::vector<std::uint8_t> bytes;
    std::vector<std::pair<std::uint32_t, std::vector<std::uint8_t>>> rows;
};

Loaded load_pack(const std::string& path) {
    Loaded out;
    auto bytes = openusm::fs::read_file(path);
    if (!bytes) return out;
    out.bytes = std::move(*bytes);
    const auto dir = openusm::format::parse_pcpack_directory(out.bytes.data(), out.bytes.size());
    if (!dir) return out;
    for (const auto& row : dir->generic_entries) {
        if (row.key_type != kAlsKeyType || row.payload_size == 0) continue;
        const auto v = openusm::format::pcpack_payload_view(out.bytes.data(), out.bytes.size(), row);
        if (!v) continue;
        out.rows.emplace_back(row.name_hash, std::vector<std::uint8_t>(v->data, v->data + v->size));
    }
    return out;
}

const std::vector<std::uint8_t>* row_of(const Loaded& p, std::uint32_t hash) {
    for (const auto& r : p.rows)
        if (r.first == hash) return &r.second;
    return nullptr;
}

// One simulated hero: the feeder, the ALS, and the physics state.
struct Sim {
    als::AnimationLogicSystem& sys;
    HeroAlsFeeder feeder;
    InternalInputs in;
    HeroFrame f;
    std::vector<std::uint32_t> trace;  // distinct base states, in order

    explicit Sim(als::AnimationLogicSystem& a) : sys(a) {
        bind_internal_params(sys, &in);
        record();
    }
    void record() {
        const auto* s = sys.base().current_state();
        const std::uint32_t id = s != nullptr ? s->id : 0u;
        if (trace.empty() || trace.back() != id) trace.push_back(id);
    }
    std::uint32_t state() const { return trace.back(); }
    // One game frame: feeder writes, then the ALS pass, then physics.
    void step(bool entered = false) {
        f.mode_entered = entered;
        f.current_category = current_category(sys.base());
        f.interruptable = sys.base().is_interruptable();
        f.dt = kDt;
        in.position = f.position;
        in.velocity = f.velocity;
        in.z_axis = f.z_axis;
        in.x_axis = f.x_axis;
        in.y_axis = f.y_axis;
        const auto& clip = sys.base().clip();
        in.clip = {clip.valid, clip.time, 0.4f, false};
        feeder.feed(f, sys);
        sys.frame_advance(kDt);
        record();
        f.position[1] += f.velocity[1] * kDt;
    }
    // Runs until the state changes away from `from` or `limit` frames pass.
    int run_while(std::uint32_t from, int limit) {
        int n = 0;
        while (n < limit && state() == from) { step(); ++n; }
        return n;
    }
};

bool load_spiderman(std::optional<als::AlsResource>& out) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (root == nullptr || *root == '\0') return false;
    const auto pack = load_pack(std::string(root) + "/ULTIMATE_SPIDERMAN.PCPACK");
    const auto* bytes = row_of(pack, 0x1189AB87u);
    CHECK_MSG(bytes != nullptr, "ULTIMATE_SPIDERMAN.PCPACK ALS row 1189AB87");
    if (bytes == nullptr) return false;
    auto r = als::parse_als(bytes->data(), bytes->size());
    CHECK_OK(r, "Spider-Man ALS");
    if (!r) return false;
    out = std::move(*r);
    return true;
}

void print_trace(const char* label, const std::vector<std::uint32_t>& t) {
    std::printf("%s:", label);
    for (const auto id : t) std::printf(" %08X", id);
    std::printf("\n");
}

}  // namespace

OPENUSM_TEST(AlsParamsCorpus, spiderman_idle_run_jump_land_and_punch) {
    if (std::getenv("OPENUSM_CORPUS") == nullptr) SKIP_AT("set OPENUSM_CORPUS for ALS evidence");
    std::optional<als::AlsResource> res;
    if (!load_spiderman(res)) SKIP_AT("Spider-Man ALS unavailable");
    als::AnimationLogicSystem a(&*res);
    a.clip_duration = [](std::uint32_t) { return std::optional<float>(0.4f); };
    a.rand = [] { return 32767; };
    a.set_active(retail_hash("idle"));
    Sim sim(a);
    sim.f.mode = HeroMode::Run;
    sim.step(true);  // run_state::activate: Idle_Walk_Run is current -> dropped
    CHECK_EQ(sim.state(), retail_hash("idle"));

    // Full stick forward: param 0 = 7 -> group 12 -> RUN.
    sim.f.stick_neutral = false;
    sim.f.raw_stick_y = 1.0f;
    sim.f.world_stick = {0, 0, 1};
    sim.f.motion_force = 1.0f;
    sim.run_while(retail_hash("idle"), 5);
    CHECK_EQ(sim.state(), retail_hash("RUN"));

    // Run jump: Jump_Launch -> JumpLaunch, then JumpToFly at the clip end.
    sim.f.mode = HeroMode::Jump;
    sim.f.jump_type = JumpType::Run;
    sim.f.velocity = {0, 8, 0};
    sim.step(true);
    sim.step();
    CHECK_EQ(sim.state(), retail_hash("JumpLaunch"));
    const int launch = sim.run_while(retail_hash("JumpLaunch"), 40);
    CHECK_EQ(sim.state(), retail_hash("JumpToFly"));
    // Apex, then fall: param 69 grows while the state holds (95 stays 0 because
    // param 27 still points along actor z).
    sim.f.velocity = {0, -8, 0};
    for (int i = 0; i < 20; ++i) sim.step();
    CHECK_EQ(sim.state(), retail_hash("JumpToFly"));
    CHECK_TRUE(sim.feeder.jump().fall_distance > 4.0f);
    const float fall = sim.feeder.jump().fall_distance;

    // Landing: run_state::activate requests Idle_Walk_Run; param 0 >= 3 picks
    // StdJumpLandToRun, then Run_Half_Cycle and RUN.
    sim.f.mode = HeroMode::Run;
    sim.f.velocity = {0, 0, 0};
    sim.step(true);
    CHECK_EQ(sim.state(), retail_hash("StdJumpLandToRun"));
    sim.run_while(retail_hash("StdJumpLandToRun"), 40);
    CHECK_EQ(sim.state(), retail_hash("Run_Half_Cycle"));
    sim.run_while(retail_hash("Run_Half_Cycle"), 40);
    CHECK_EQ(sim.state(), retail_hash("RUN"));

    // Combat: a Punch1 move with its target 2 units ahead -> Punch1Close
    // (internal 126 = |param33 - position| in [0, 3]).
    CombatMoveInput c;
    c.move_category = retail_hash("Punch1");
    c.facing = sim.f.z_axis;
    c.target_position = {sim.f.position[0], sim.f.position[1], sim.f.position[2] + 2.0f};
    FrameOutput hit;
    combat_move_start(c, hit);
    apply(hit, a.base());
    sim.f.mode = HeroMode::Other;
    sim.step();
    CHECK_EQ(sim.state(), retail_hash("Punch1Close"));

    print_trace("Spider-Man feeder trace", sim.trace);
    std::printf("Spider-Man feeder: launch frames=%d fall=%.2f\n", launch, static_cast<double>(fall));
}

OPENUSM_TEST(AlsParamsCorpus, spiderman_neutral_landing_and_far_punch) {
    if (std::getenv("OPENUSM_CORPUS") == nullptr) SKIP_AT("set OPENUSM_CORPUS for ALS evidence");
    std::optional<als::AlsResource> res;
    if (!load_spiderman(res)) SKIP_AT("Spider-Man ALS unavailable");
    als::AnimationLogicSystem a(&*res);
    a.clip_duration = [](std::uint32_t) { return std::optional<float>(0.4f); };
    a.set_active(retail_hash("idle"));
    Sim sim(a);
    sim.f.mode = HeroMode::Run;
    sim.step(true);
    // Standing jump, released stick: apply_jets writes param 0 = 0, so the
    // landing takes StdJumpLandToIdl and returns to idle.
    sim.f.mode = HeroMode::Jump;
    sim.f.jump_type = JumpType::Run;
    sim.f.velocity = {0, 8, 0};
    sim.step(true);
    sim.run_while(retail_hash("JumpLaunch"), 40);
    for (int i = 0; i < 3; ++i) sim.step();  // jets frames latch param 0 = 0
    sim.f.mode = HeroMode::Run;
    sim.f.velocity = {0, 0, 0};
    sim.step(true);
    CHECK_EQ(sim.state(), retail_hash("StdJumpLandToIdl"));
    sim.run_while(retail_hash("StdJumpLandToIdl"), 40);
    CHECK_EQ(sim.state(), retail_hash("idle"));
    // A Punch1 with a target 10 units away -> Punch1Medium.
    CombatMoveInput c;
    c.move_category = retail_hash("Punch1");
    c.target_position = {0, 0, 10};
    FrameOutput hit;
    combat_move_start(c, hit);
    apply(hit, a.base());
    sim.f.mode = HeroMode::Other;
    sim.step();
    CHECK_EQ(sim.state(), retail_hash("Punch1Medium"));
    print_trace("Spider-Man neutral trace", sim.trace);
}

OPENUSM_TEST(AlsParamsCorpus, spiderman_dive_fall_and_big_landing) {
    if (std::getenv("OPENUSM_CORPUS") == nullptr) SKIP_AT("set OPENUSM_CORPUS for ALS evidence");
    std::optional<als::AlsResource> res;
    if (!load_spiderman(res)) SKIP_AT("Spider-Man ALS unavailable");
    als::AnimationLogicSystem a(&*res);
    a.clip_duration = [](std::uint32_t) { return std::optional<float>(0.4f); };
    a.set_active(retail_hash("idle"));
    Sim sim(a);
    sim.f.mode = HeroMode::Run;
    sim.f.position = {0, 100, 0};
    sim.step(true);
    // Walk off a roof: a Fall jump requests Jump_In_Air; with no ground in 15
    // units and has_dive_fall set, jump_state::frame_advance asks for
    // Jump_Dive_Fall -> DiveFall -> DiveFallCycle.
    sim.f.mode = HeroMode::Jump;
    sim.f.jump_type = JumpType::Fall;
    sim.f.has_dive_fall = true;
    sim.f.ground_within_15 = false;
    sim.f.velocity = {0, -20, 0};
    sim.step(true);
    const std::uint32_t in_air = sim.state();
    sim.step();
    CHECK_EQ(sim.state(), retail_hash("DiveFall"));
    sim.run_while(retail_hash("DiveFall"), 40);
    CHECK_EQ(sim.state(), retail_hash("DiveFallCycle"));
    while (sim.feeder.jump().fall_distance < 60.0f) sim.step();
    // Landing from >= 50 below the apex: Jump_Dive_Fall's Idle_Walk_Run rule
    // on param 69 selects BigFallHF.
    sim.f.mode = HeroMode::Run;
    sim.f.velocity = {0, 0, 0};
    sim.step(true);
    CHECK_EQ(sim.state(), retail_hash("BigFallHF"));
    std::printf("Spider-Man dive: Jump_In_Air entered %08X\n", in_air);
    print_trace("Spider-Man dive trace", sim.trace);
}

namespace {

// Spider-Man running at full stick, from idle.
void to_run(Sim& sim) {
    sim.f.mode = HeroMode::Run;
    sim.step(true);
    sim.f.stick_neutral = false;
    sim.f.raw_stick_y = 1.0f;
    sim.f.world_stick = {0, 0, 1};
    sim.f.motion_force = 1.0f;
    sim.run_while(retail_hash("idle"), 5);
}

// One crawl frame: hero_inode::update_crawl_als_params, then the game frame.
void crawl_step(Sim& sim, als::AnimationLogicSystem& a, const CrawlFrameParamsInput& p) {
    FrameOutput c;
    crawl_frame_params(p, c);
    apply(c, a.base());
    sim.step();
}

CrawlFrameParamsInput on_wall(const Vec3& hit) {
    // Climbing a wall that faces -z: up (0,0,-1), forward +y.
    CrawlFrameParamsInput p;
    p.ground_plane_normal = {0, 0, -1};
    p.x_axis = {1, 0, 0};
    p.y_axis = {0, 0, -1};
    p.z_axis = {0, 1, 0};
    p.surface_normal = {0, 0, -1};
    p.surface_position = hit;
    p.stick_neutral = false;
    p.world_stick = {0, 1, 0};
    p.motion_force = 0.5f;
    return p;
}

}  // namespace

OPENUSM_TEST(AlsParamsCorpus, spiderman_run_to_wall_crawl) {
    if (std::getenv("OPENUSM_CORPUS") == nullptr) SKIP_AT("set OPENUSM_CORPUS for ALS evidence");
    std::optional<als::AlsResource> res;
    if (!load_spiderman(res)) SKIP_AT("Spider-Man ALS unavailable");
    als::AnimationLogicSystem a(&*res);
    a.clip_duration = [](std::uint32_t) { return std::optional<float>(0.4f); };
    a.rand = [] { return 32767; };
    a.set_active(retail_hash("idle"));
    Sim sim(a);
    to_run(sim);
    CHECK_EQ(sim.state(), retail_hash("RUN"));

    // crawl_is_eligible_internals from RUN: a corner ahead -> type 6, then
    // crawl_transition_state::activate.
    RunToWallInput rw;
    rw.corner_plane_normal = {0, 0, -1};
    rw.corner_80 = 0.0f;
    rw.hit_normal = {0, 0, -1};
    rw.hit_position = {0, 0, 1};
    CrawlParamsRecord rec;
    CHECK_TRUE(crawl_run_to_wall(rw, rec));
    const auto p = on_wall(rw.hit_position);
    FrameOutput t;
    crawl_transition_activate(rec, p, t);
    apply(t, a.base());
    sim.f.mode = HeroMode::Other;
    crawl_step(sim, a, p);
    CHECK_EQ(sim.state(), 0x09A5424Fu);  // usmrun2wallcrl (7 in 5.5..6.5, 43 < 0.8)
    CHECK_EQ(current_category(a.base()), retail_hash("Crawl_Transition"));
    // The clip plays out (0.4 s here); the transition state then posts 0x49
    // (not upright) and the crawl state's activate requests Crawling, which
    // usmrun2wallcrl's signal-8FCF3017 rules route on param 0 = 0.5 ->
    // usmcrlrhnf1.
    for (int i = 0; i < 13; ++i) crawl_step(sim, a, p);
    CHECK_EQ(sim.state(), 0x09A5424Fu);
    CHECK_EQ(crawl_transition_finished_message(rec, p.y_axis), kCrawlMsgNotUpright);
    CrawlWallRunState wst;
    CrawlWallRunInput wr;
    wr.x_axis = p.x_axis;
    wr.z_axis = p.z_axis;
    FrameOutput act;
    crawl_state_activate(wst, p, wr, act);
    apply(act, a.base());
    crawl_step(sim, a, p);
    CHECK_EQ(sim.state(), 0xD5CFF86Au);
    CHECK_EQ(current_category(a.base()), retail_hash("Crawling"));
    // Releasing the stick: param 0 = 0 -> the hand-to-crouch clip.
    auto idle = p;
    idle.stick_neutral = true;
    for (int i = 0; i < 40 && sim.state() == 0xD5CFF86Au; ++i) crawl_step(sim, a, idle);
    const std::uint32_t stopped = sim.state();
    CHECK_MSG(stopped == 0xC5502AE9u || stopped == 0xE57C6A6Fu, "crawl stop clip");

    // A wall ahead while crawling: the interior check's type-1 record
    // (usminttrn) through crawl_transition_state::activate.
    const auto wall = [](const Vec3& a0, const Vec3& b0) -> std::optional<CrawlHit> {
        // the ceiling plane y = 3 facing down
        if ((a0[1] < 3.0f) == (b0[1] < 3.0f)) return std::nullopt;
        const float u = (3.0f - a0[1]) / (b0[1] - a0[1]);
        return CrawlHit{{a0[0] + (b0[0] - a0[0]) * u, 3.0f, a0[2] + (b0[2] - a0[2]) * u}, {0, -1, 0}};
    };
    CrawlCheckInput ci;
    ci.position = {0, 2.2f, 1};
    ci.x_axis = p.x_axis;
    ci.y_axis = p.y_axis;
    ci.z_axis = p.z_axis;
    const auto c = crawl_check_interior(ci, wall);
    CHECK_TRUE(c.found);
    CHECK_EQ(c.record.field_0, 1);
    CHECK_EQ(c.record.field_8, 90.0f);  // dot((0,-1,0), (0,0,-1)) = 0
    FrameOutput t2;
    crawl_transition_activate(c.record, p, t2);
    apply(t2, a.base());
    crawl_step(sim, a, p);
    const std::uint32_t entered = sim.state();
    CHECK_EQ(entered, 0x3129262Au);  // usminttrn (7 = 1, 9 = 90, 8 = 0, 43 < 0.8, 6 = 1)
    print_trace("Spider-Man crawl trace", sim.trace);
    std::printf("Spider-Man wall->ceiling entered %08X (category %08X)\n", entered,
                current_category(a.base()));
}

OPENUSM_TEST(AlsParamsCorpus, spiderman_run_off_edge) {
    if (std::getenv("OPENUSM_CORPUS") == nullptr) SKIP_AT("set OPENUSM_CORPUS for ALS evidence");
    std::optional<als::AlsResource> res;
    if (!load_spiderman(res)) SKIP_AT("Spider-Man ALS unavailable");
    als::AnimationLogicSystem a(&*res);
    a.clip_duration = [](std::uint32_t) { return std::optional<float>(0.4f); };
    a.rand = [] { return 32767; };
    a.set_active(retail_hash("idle"));
    Sim sim(a);
    to_run(sim);
    CHECK_EQ(sim.state(), retail_hash("RUN"));
    // A ledge ahead: the exterior check, retagged 7 by the RUN branch.
    const auto ledge = [](const Vec3& a0, const Vec3& b0) -> std::optional<CrawlHit> {
        // the face z = 1 (facing +z) below y = 0
        if ((a0[2] < 1.0f) == (b0[2] < 1.0f)) return std::nullopt;
        const float u = (1.0f - a0[2]) / (b0[2] - a0[2]);
        const Vec3 x{a0[0] + (b0[0] - a0[0]) * u, a0[1] + (b0[1] - a0[1]) * u, 1.0f};
        if (!(x[1] < 0.0f)) return std::nullopt;
        return CrawlHit{x, {0, 0, 1}};
    };
    CrawlCheckInput ci;
    ci.position = {0, 0, 0.5f};
    auto c = crawl_check_exterior(ci, ledge);
    CHECK_TRUE(c.found);
    c.record.field_0 = static_cast<std::int32_t>(CrawlTransitionType::RunOffEdge);
    CrawlFrameParamsInput p;  // still standing: ground plane up, facing +z
    p.ground_plane_normal = {0, 1, 0};
    p.surface_normal = c.surface.normal;
    p.surface_position = c.surface.position;
    FrameOutput t;
    crawl_transition_activate(c.record, p, t);
    apply(t, a.base());
    sim.f.mode = HeroMode::Other;
    crawl_step(sim, a, p);
    CHECK_EQ(sim.state(), 0x99C9B2F0u);  // usmexttrn (7 in 6.5..7.5, 43 < 0.8)
    print_trace("Spider-Man edge trace", sim.trace);
}

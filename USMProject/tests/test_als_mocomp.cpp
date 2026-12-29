// Tests for engine/world/als_mocomp: ALS motion compensators.
//
// Synthetic cases pin the arithmetic read from USM.exe; they test the
// software, never the format. Corpus cases (OPENUSM_CORPUS) re-measure the
// hero mocomp census and the clip loop bit.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/pcanim.h"
#include "format/pcanim_preview.h"
#include "format/pcmesh.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "test_harness.h"
#include "world/als_machine.h"
#include "world/als_mocomp.h"
#include "world/walk_controller.h"

using namespace openusm::world::als;

namespace {

bool approx(float a, float b, float eps = 1e-4f) { return std::fabs(a - b) <= eps; }
bool approx3(const MVec3& a, const MVec3& b, float eps = 1e-4f) {
    return approx(a[0], b[0], eps) && approx(a[1], b[1], eps) && approx(a[2], b[2], eps);
}

MocompFrame frame_at(MVec3 pos) {
    MocompFrame f;
    f.pose.pos = pos;
    return f;
}

}  // namespace

// ---------------------------------------------------------------------------
// Clip playback
// ---------------------------------------------------------------------------

OPENUSM_TEST(AlsMocomp, blend_time_first_matching_flag_wins) {
    CHECK(approx(blend_time(0x0020 | 0x0040, 2.0f), 0.0f));
    CHECK(approx(blend_time(0x0040 | 0x0080, 2.0f), 0.13333f));
    CHECK(approx(blend_time(0x0080 | 0x0100, 2.0f), 0.26666f));
    CHECK(approx(blend_time(0x0000, 2.0f), 0.0f));
    CHECK(approx(blend_time(0x0800, 2.0f), 0.0f));  // 0x800 is not a blend flag
}

OPENUSM_TEST(AlsMocomp, blend_by_length_is_a_fifth_capped_at_eight_frames) {
    CHECK(approx(blend_time(0x0100, 0.5f), 0.1f));      // 0.5 * 0.2
    CHECK(approx(blend_time(0x0100, 1.0f), 0.2f));
    CHECK(approx(blend_time(0x0100, 1.5f), 0.26666f));  // 0.3 capped
    CHECK(approx(blend_time(0x0100, 10.0f), 0.26666f)); // t >= 0.5 branch
}

OPENUSM_TEST(AlsMocomp, base_play_args_use_start_frame_over_thirty) {
    const auto a = base_play_args(0x0080 | 0x4000, 12, 1.0f);
    CHECK(approx(a.start_time, 12.0f / 30.0f));
    CHECK(approx(a.blend_time, 0.26666f));
    CHECK(a.bit14);
    CHECK_FALSE(base_play_args(0x0040, 0, 1.0f).bit14);
}

OPENUSM_TEST(AlsMocomp, loop_bit_wraps_and_non_loop_clamps) {
    CHECK(clip_loops(0x00010001u));
    CHECK_FALSE(clip_loops(0x00010000u));
    CHECK(approx(clip_time_seconds(2.25f, 0.0f, 2.0f, true), 0.5f));
    CHECK(approx(clip_time_seconds(0.0f, 3.0f, 2.0f, false), 2.0f));
    CHECK(approx(clip_time_seconds(0.0f, 1.0f, 2.0f, false), 1.0f));
}

OPENUSM_TEST(AlsMocomp, mocomp_restarts_on_class_change_or_flag_0x200) {
    CHECK(should_restart_mocomp(true, false, 0x20A, 0x20D, 0));
    CHECK_FALSE(should_restart_mocomp(true, false, 0x20A, 0x20A, 0));
    CHECK(should_restart_mocomp(true, false, 0x20A, 0x20A, kFlagRestartMocomp));
    CHECK_FALSE(should_restart_mocomp(false, false, 0x20A, 0x20D, kFlagRestartMocomp));
    CHECK_FALSE(should_restart_mocomp(true, true, 0x20A, 0x20D, 0));
}

OPENUSM_TEST(AlsMocomp, flag_0x800_hands_the_pose_to_physics) {
    CHECK(enters_biped_physics(0x0840, false));
    CHECK_FALSE(enters_biped_physics(0x0840, true));
    CHECK_FALSE(enters_biped_physics(0x0040, false));
}

OPENUSM_TEST(AlsMocomp, playback_speed_defaults_to_one_except_move_to_target) {
    CHECK(approx(*playback_speed_for(kMcUseAnimOnly, std::nullopt), 1.0f));
    CHECK(approx(*playback_speed_for(kMcFaceDesiredDir, 1.5f), 1.5f));
    CHECK_FALSE(playback_speed_for(kMcCombatMoveAndFace, std::nullopt).has_value());
    CHECK(approx(*playback_speed_for(kMcCombatMoveAndFace, 2.0f), 2.0f));
}

// ---------------------------------------------------------------------------
// Catalogue
// ---------------------------------------------------------------------------

OPENUSM_TEST(AlsMocomp, catalogue_covers_the_class_table) {
    int n = 0;
    for (std::uint32_t id = 0x1EA; id <= 0x211; ++id)
        if (mocomp_class_info(id) != nullptr) ++n;
    CHECK_EQ(n, 40);  // VERIFIED: 0x1EA..0x211, including Johnny
    CHECK(mocomp_class_info(0x1FE) != nullptr);
    CHECK_EQ(mocomp_class_info(0x1FE)->vtable, 0x878D80u);
    CHECK_EQ(mocomp_class_info(0x1FE)->post, mocomp_class_info(0x1FD)->post);
    CHECK(mocomp_class_info(0x212) == nullptr);
    CHECK_EQ(mocomp_class_info(kMcUseAnimOnly)->vtable, 0x878410u);
    CHECK_EQ(mocomp_class_info(kMcFaceDesiredDir)->post, 0x4A13B0u);
}

// ---------------------------------------------------------------------------
// Facing
// ---------------------------------------------------------------------------

OPENUSM_TEST(AlsMocomp, face_turn_rate_priority) {
    MocompParams p;
    CHECK(approx(face_turn_rate(p), 10.0f));
    p.p1 = 4.0f;
    CHECK(approx(face_turn_rate(p), 4.0f));
    p.pb_turn_time_0 = 0.0f;
    p.pb_turn_rate_0 = 2.0f;
    p.pb_turn_time_1 = 1.0f;
    p.pb_turn_rate_1 = 6.0f;
    p.p93_clip_phase = 0.25f;
    CHECK(approx(face_turn_rate(p), 3.0f));
    p.p93_clip_phase = 5.0f;  // clamped
    CHECK(approx(face_turn_rate(p), 6.0f));
    p.pb_turn_rate = 3.0f;
    CHECK(approx(face_turn_rate(p), 3.0f));
}

OPENUSM_TEST(AlsMocomp, face_toward_turns_toward_the_desired_dir) {
    Pose pose;  // facing +z
    const MVec3 up{0, 1, 0};
    const Pose full = face_toward(pose, {1, 0, 0}, up, 1.0f, 0.99f, 10.0f);
    CHECK(approx3(full.z, {1, 0, 0}));
    const Pose full_l = face_toward(pose, {-1, 0, 0}, up, 1.0f, 0.99f, 10.0f);
    CHECK(approx3(full_l.z, {-1, 0, 0}));
    const Pose half = face_toward(pose, {1, 0, 0}, up, 0.05f, 0.99f, 10.0f);  // 50% of 90 deg
    const float s = std::sqrt(0.5f);
    CHECK(approx3(half.z, {s, 0, s}));
}

OPENUSM_TEST(AlsMocomp, face_toward_dead_zone_and_tiny_dir) {
    Pose pose;
    const MVec3 up{0, 1, 0};
    // cos 5 deg = 0.9962 > 0.99: no turn while up == actor y.
    const float a = 5.0f * 0.0174532924f;
    const Pose same = face_toward(pose, {std::sin(a), 0, std::cos(a)}, up, 1.0f, 0.99f, 10.0f);
    CHECK(approx3(same.z, {0, 0, 1}));
    const Pose none = face_toward(pose, {0.001f, 0, 0}, up, 1.0f, 0.99f, 10.0f);
    CHECK(approx3(none.z, {0, 0, 1}));
}

OPENUSM_TEST(AlsMocomp, face_desired_dir_family_then_root_motion) {
    MocompParams p;
    p.p27_desired_dir = MVec3{1, 0, 0};
    p.pb_turn_rate = 100.0f;
    auto fr = frame_at({0, 0, 0});
    fr.root.t = {0, 0, 2};
    auto st = activate_mocomp(kMcFaceDesiredDir, p, fr);
    const auto r = step_mocomp(kMcFaceDesiredDir, st, p, fr);
    CHECK(r.moved_by_clip);
    CHECK(approx3(r.pose.z, {1, 0, 0}));
    CHECK(approx3(r.pose.pos, {2, 0, 0}));  // root delta is local: forward is now +x
    CHECK(approx3(r.frame_delta, {2, 0, 0}));
    CHECK(approx(*r.playback_speed, 1.0f));
}

OPENUSM_TEST(AlsMocomp, crawl_family_ignores_param_24) {
    MocompParams p;
    p.p27_desired_dir = MVec3{0, 0, 1};
    p.p24_up = MVec3{1, 0, 0};
    auto fr = frame_at({0, 0, 0});
    auto st = activate_mocomp(kMcFaceDesiredDirCrawl, p, fr);
    const auto r = step_mocomp(kMcFaceDesiredDirCrawl, st, p, fr);
    CHECK(approx3(r.pose.y, {0, 1, 0}));
    auto st2 = activate_mocomp(kMcFaceDesiredDir, p, fr);
    const auto r2 = step_mocomp(kMcFaceDesiredDir, st2, p, fr);
    CHECK(approx3(r2.pose.y, {1, 0, 0}));  // 0x20A uses param 24 as up
}

// ---------------------------------------------------------------------------
// Root motion and orientation snaps
// ---------------------------------------------------------------------------

OPENUSM_TEST(AlsMocomp, root_motion_scales_translation_by_param_15) {
    Pose pose;
    pose.z = {1, 0, 0};
    pose.x = {0, 0, -1};
    pose.pos = {5, 0, 0};
    RootDelta root;
    root.t = {0, 0, 1};
    CHECK(approx3(apply_root_motion(pose, root, std::nullopt).pos, {6, 0, 0}));
    CHECK(approx3(apply_root_motion(pose, root, 2.0f).pos, {7, 0, 0}));
    CHECK(approx3(apply_root_motion(pose, root, 2.0f).z, {1, 0, 0}));
}

OPENUSM_TEST(AlsMocomp, use_anim_only_is_pure_root_motion) {
    MocompParams p;
    p.p16_playback_speed = 0.5f;
    auto fr = frame_at({1, 2, 3});
    fr.root.t = {0, 1, 0};
    auto st = activate_mocomp(kMcUseAnimOnly, p, fr);
    const auto r = step_mocomp(kMcUseAnimOnly, st, p, fr);
    CHECK(approx3(r.pose.pos, {1, 3, 3}));
    CHECK(approx(*r.playback_speed, 0.5f));
}

OPENUSM_TEST(AlsMocomp, anim_only_classes_do_not_move) {
    MocompParams p;
    auto fr = frame_at({1, 2, 3});
    fr.root.t = {0, 0, 9};
    auto st = activate_mocomp(kMcAnimOnly, p, fr);
    const auto r = step_mocomp(kMcAnimOnly, st, p, fr);
    CHECK(approx3(r.pose.pos, {1, 2, 3}));
    CHECK_FALSE(r.moved_by_clip);
}

OPENUSM_TEST(AlsMocomp, face_away_snaps_on_the_first_frame_only) {
    MocompParams p;
    p.p55_combat_dir = MVec3{0, 5, 3};  // horizontal part (0, 3) -> faces -z
    auto fr = frame_at({0, 0, 0});
    auto st = activate_mocomp(kMcFaceAwayOnce, p, fr);
    const auto r = step_mocomp(kMcFaceAwayOnce, st, p, fr);
    CHECK(approx3(r.pose.z, {0, 0, -1}));
    CHECK_FALSE(st.first_frame);
    p.p55_combat_dir = MVec3{3, 0, 0};
    const auto r2 = step_mocomp(kMcFaceAwayOnce, st, p, fr);
    CHECK(approx3(r2.pose.z, {0, 0, 1}));  // no snap after the first frame
}

OPENUSM_TEST(AlsMocomp, orient_from_params_falls_back_when_parallel) {
    MocompParams p;
    p.p27_desired_dir = MVec3{0, 1, 0};
    p.p24_up = MVec3{0, 1, 0};
    auto fr = frame_at({0, 0, 0});
    auto st = activate_mocomp(kMcOrientFromParams, p, fr);
    const auto r = step_mocomp(kMcOrientFromParams, st, p, fr);
    CHECK(approx3(r.pose.z, {0, 0, 1}));  // actor z
    p.p27_desired_dir = MVec3{1, 0, 0};
    p.p24_up = MVec3{0, 0, -1};
    const auto r2 = step_mocomp(kMcOrientFromParams, st, p, fr);
    CHECK(approx3(r2.pose.z, {1, 0, 0}));
    CHECK(approx3(r2.pose.y, {0, 0, -1}));
    CHECK(nearly_parallel({0, 2, 0}, {0, -1, 0}, 0.01f));
    CHECK_FALSE(nearly_parallel({1, 0, 0}, {0, 1, 0}, 0.01f));
}

OPENUSM_TEST(AlsMocomp, tilt_up_only_past_phase_0_75) {
    MocompParams p;
    auto fr = frame_at({0, 0, 0});
    const float s = std::sqrt(0.5f);
    fr.pose.y = {s, s, 0};
    fr.pose.x = {s, -s, 0};
    auto st = activate_mocomp(kMcRootMotionTiltUp, p, fr);
    p.p93_clip_phase = 0.75f;
    CHECK(approx3(step_mocomp(kMcRootMotionTiltUp, st, p, fr).pose.y, {s, s, 0}));
    p.p93_clip_phase = 1.0f;
    CHECK(approx3(step_mocomp(kMcRootMotionTiltUp, st, p, fr).pose.y, {0, 1, 0}));
}

OPENUSM_TEST(AlsMocomp, wall_run_slerps_toward_the_desired_direction) {
    // 0x4A2713 -> 0x495450: rate 10 * dt 1/30 = a third of the 90 degrees.
    MocompParams p;
    p.p27_desired_dir = MVec3{1, 0.5f, 0};
    auto fr = frame_at({0, 0, 0});
    auto st = activate_mocomp(kMcWallRun, p, fr);
    const auto r = step_mocomp(kMcWallRun, st, p, fr);
    CHECK(approx3(r.pose.z, {0.5f, 0, std::sqrt(0.75f)}));
    CHECK(approx3(r.pose.y, {0, 1, 0}));
}

OPENUSM_TEST(AlsMocomp, crawl_zip_pose_belongs_to_the_traversal) {
    MocompParams p;
    auto fr = frame_at({1, 2, 3});
    auto st = activate_mocomp(0x1F8, p, fr);
    const auto r = step_mocomp(0x1F8, st, p, fr);
    CHECK(r.physics_owns_pose && !r.unported);
    CHECK(approx3(r.pose.pos, {1, 2, 3}));
}

// ---------------------------------------------------------------------------
// Physics and move-to-target
// ---------------------------------------------------------------------------

OPENUSM_TEST(AlsMocomp, biped_physics_owns_the_pose) {
    MocompParams p;
    auto fr = frame_at({1, 1, 1});
    fr.root.t = {0, 0, 5};
    auto st = activate_mocomp(kMcBeginBipedPhysics, p, fr);
    const auto r = step_mocomp(kMcBeginBipedPhysics, st, p, fr);
    CHECK(r.physics_owns_pose);
    CHECK(approx3(r.pose.pos, {1, 1, 1}));
}

OPENUSM_TEST(AlsMocomp, biped_physics_activation_arithmetic) {
    MocompParams p;
    p.pb_velocity_left_c = 0.5f;
    p.pb_velocity_y_left_c = 0.0f;
    p.pb_force_scale = 2.0f;
    p.p83_force_dir = {1, 0, 0};
    const auto a = biped_physics_activate(p, {4, 6, 8}, 2.0f);
    CHECK(approx3(a.velocity, {2, 0, 4}));
    CHECK(a.apply_impulse);
    CHECK(approx3(a.impulse, {1, 5, 0}));  // (2, force_y 10, 0) / mass 2
    CHECK(approx(a.deactivate_velocity_scale, 1.0f));
    MocompParams q;
    q.pb_force_y = 0.0f;
    CHECK_FALSE(biped_physics_activate(q, {0, 0, 0}, 1.0f).apply_impulse);
}

OPENUSM_TEST(AlsMocomp, crawl_type_table) {
    const bool expect[8] = {false, false, true, true, true, true, false, true};
    for (int t = 0; t < 8; ++t) CHECK_EQ(crawl_type_uses_positive_vec(t), expect[t]);
    CHECK_FALSE(crawl_type_uses_positive_vec(8));
    CHECK_FALSE(crawl_type_uses_positive_vec(-1));
}

OPENUSM_TEST(AlsMocomp, crawl_transition_direction_and_target) {
    MocompParams p;
    p.p42_crawl_vec_a = MVec3{1, 0, 0};
    p.p7_crawl_type = 2.0f;
    auto fr = frame_at({0, 0, 0});
    const auto pos = activate_mocomp(kMcCrawlTransition, p, fr);
    CHECK(approx3(pos.move.desired_dir, {1, 0, 0}));
    p.p7_crawl_type = 0.0f;
    CHECK(approx3(activate_mocomp(kMcCrawlTransition, p, fr).move.desired_dir, {-1, 0, 0}));
    p.p8_crawl_angle_deg = 180.0f;
    CHECK(approx3(activate_mocomp(kMcCrawlTransition, p, fr).move.desired_dir, {1, 0, 0}));
    p.p8_crawl_angle_deg.reset();
    p.p39_crawl_vec_b = MVec3{3, 7, 0};  // target = vec39 - D * 0.5, horizontal only
    const auto st = activate_mocomp(kMcCrawlTransition, p, fr);
    CHECK(approx3(st.move.target, {3.5f, 0, 0}));
    CHECK(approx(st.move.movement_speed, 5.0f));
    CHECK(st.refresh_eta_every_frame);
}

OPENUSM_TEST(AlsMocomp, crawl_transition_homes_every_frame) {
    MocompParams p;
    p.p39_crawl_vec_b = MVec3{10, 0, 0};
    p.p27_desired_dir = MVec3{0, 0, 1};
    auto fr = frame_at({0, 0, 0});
    auto st = activate_mocomp(kMcCrawlTransition, p, fr);
    for (int i = 0; i < 3; ++i) {
        const auto r = step_mocomp(kMcCrawlTransition, st, p, fr);
        CHECK(r.dest_reached);
        CHECK_FALSE(r.moved_by_clip);
        // capped at movement_speed * dt = 5 / 30
        CHECK(approx(r.pose.pos[0], 5.0f / 30.0f, 1e-3f));
    }
}

OPENUSM_TEST(AlsMocomp, pre_interact_holds_after_eta_while_0x200_follows_the_clip) {
    MocompParams p;
    auto fr = frame_at({0, 0, 0});
    fr.root.t = {0, 0, 1};
    auto hold = activate_mocomp(kMcPreInteract, p, fr);
    auto clip = activate_mocomp(kMcMoveToTargetNoTurn, p, fr);
    (void)step_mocomp(kMcPreInteract, hold, p, fr);  // eta 1e-4 -> homes once
    (void)step_mocomp(kMcMoveToTargetNoTurn, clip, p, fr);
    const auto rh = step_mocomp(kMcPreInteract, hold, p, fr);
    const auto rc = step_mocomp(kMcMoveToTargetNoTurn, clip, p, fr);
    CHECK(approx3(rh.pose.pos, {0, 0, 0}));
    CHECK_FALSE(rh.moved_by_clip);
    CHECK(approx3(rc.pose.pos, {0, 0, 1}));
    CHECK(rc.moved_by_clip);
}

OPENUSM_TEST(AlsMocomp, combat_move_and_face_defaults) {
    MocompParams p;
    auto fr = frame_at({0, 0, 0});
    const auto st = activate_mocomp(kMcCombatMoveAndFace, p, fr);
    CHECK(approx(st.move.movement_speed, -1.0f));
    CHECK(approx(st.move.turn_rate, 720.0f * 0.0174532924f, 1e-3f));
    const auto g = activate_mocomp(kMcMoveToTargetGeneric, p, fr);
    CHECK(approx(g.move.movement_speed, 0.0f));
    CHECK(approx(g.move.turn_rate, 0.0f));
}

// 0x4A1870 / 0x4A16B0: the Walk and RUN of gangs, cops and mercenaries.
OPENUSM_TEST(AlsMocomp, locomotion_scales_the_step_and_the_clip) {
    MocompParams p;
    p.p27_desired_dir = MVec3{0.0f, 0.0f, 1.0f};
    auto f = frame_at({1.0f, 2.0f, 3.0f});
    f.root.t = {0.0f, 0.0f, 0.2f};
    auto s = activate_mocomp(kMcLocomotion, p, f);
    CHECK_TRUE(approx3(step_mocomp(kMcLocomotion, s, p, f).pose.pos, {1.0f, 2.0f, 3.2f}));
    p.pb_translate_scale = 0.5f;
    CHECK_TRUE(approx3(step_mocomp(kMcLocomotion, s, p, f).pose.pos, {1.0f, 2.0f, 3.1f}));
    // It turns like 0x20A: a tenth of the way at 10/s and 0.01 s.
    p.p27_desired_dir = MVec3{1.0f, 0.0f, 0.0f};
    f.dt = 0.01f;
    const auto turned = step_mocomp(kMcLocomotion, s, p, f).pose.z;
    CHECK_TRUE(approx(std::atan2(turned[0], turned[2]), 0.1f * 1.5707963f, 1e-3f));

    // A 2 m clip of 1 s: 3 m/s wants it 1.5 times faster.
    const MVec3 end{0.0f, 0.0f, 2.0f};
    CHECK_FALSE(locomotion_playback_speed(p, end, 1.0f).has_value());  // no speed asked for
    p.p0_ground_speed = 3.0f;
    CHECK_TRUE(approx(locomotion_playback_speed(p, end, 1.0f).value_or(0.0f), 1.5f));
    p.pb_desired_speed = 1.0f;  // the state's own speed wins over param 0
    CHECK_TRUE(approx(locomotion_playback_speed(p, end, 1.0f).value_or(0.0f), 0.5f));
    CHECK_FALSE(locomotion_playback_speed(p, {0.0f, 0.0f, 0.005f}, 1.0f).has_value());
    p.pb_desired_speed = -1.0f;
    CHECK_FALSE(locomotion_playback_speed(p, end, 1.0f).has_value());
}

// 0x4A1DE0: a pedestrian follows the ground and stays in his lane.
OPENUSM_TEST(AlsMocomp, pedestrians_keep_to_the_ground_and_the_lane) {
    MocompParams p;
    CHECK_TRUE(approx3(keep_on_path({1.0f, 2.0f, 3.0f}, 0.1f, p), {1.0f, 2.0f, 3.0f}));  // nothing asked
    p.p74_ground_y = 3.0f;
    CHECK_TRUE(approx(keep_on_path({0.0f, 2.0f, 0.0f}, 0.1f, p)[1], 2.8f));  // flat: 0.8 of the way
    p.p75_ground_slope = 0.5f;
    CHECK_TRUE(approx(keep_on_path({0.0f, 2.0f, 0.0f}, 0.1f, p)[1], 2.05f));  // climbs with the step
    p.p75_ground_slope = -0.5f;
    CHECK_TRUE(approx(keep_on_path({0.0f, 2.0f, 0.0f}, 0.1f, p)[1], 3.0f));  // wrong way: snaps
    CHECK_TRUE(approx(keep_on_path({0.0f, 2.0f, 0.0f}, 0.0f, p)[1], 2.0f));  // standing still

    MocompParams lane;
    lane.p79_lane_normal = {1.0f, 0.0f, 0.0f};  // the edge is at x = 0, margin 0.35
    CHECK_TRUE(approx(keep_on_path({0.6f, 0.0f, 0.0f}, 0.1f, lane)[0], 0.35f));   // 0.25 too far out
    CHECK_TRUE(approx(keep_on_path({0.0f, 0.0f, 0.0f}, 0.1f, lane)[0], 0.0f));    // inside
    CHECK_TRUE(approx(keep_on_path({-1.0f, 0.0f, 0.0f}, 0.1f, lane)[0], -0.7f));  // 1.35 in, 1.05 allowed
    CHECK_TRUE(approx(keep_on_path({5.0f, 0.0f, 0.0f}, 0.1f, lane)[0], 5.0f));    // hopelessly lost
    lane.p82_lane_kind = 1.0f;
    CHECK_TRUE(approx(keep_on_path({0.9f, 0.0f, 0.0f}, 0.1f, lane)[0], 0.7f));
}

// 0x4A7CC0: a boss's jump: impulse, gravity, homing and landing.
OPENUSM_TEST(AlsMocomp, ballistic_jump_lands_on_its_target) {
    CHECK_TRUE(approx(fall_time(0.0f, 0.0f, 9.8f, 1.0f), 2.0f));
    CHECK_TRUE(approx(fall_time(0.0f, 100.0f, 9.8f, 1.0f), -1.0f));  // out of reach

    MocompParams p;
    p.p33_target = MVec3{6.0f, 0.0f, 8.0f};
    p.p83_force_dir = {0.0f, 10.0f, 0.0f};
    auto f = frame_at({0.0f, 1.0f, 0.0f});
    f.dt = 1.0f / 60.0f;
    f.rest_height = 1.0f;
    p.p33_target = MVec3{6.0f, 1.0f, 8.0f};
    auto s = activate_mocomp(kMcBallistic, p, f);
    float top = 0.0f;
    int frames = 0;
    MocompResult r;
    for (; frames < 600; ++frames) {
        r = step_mocomp(kMcBallistic, s, p, f);
        f.pose = r.pose;
        top = std::max(top, r.pose.pos[1]);
        if (r.landed) break;
    }
    CHECK_TRUE(approx(top, 1.0f + 100.0f / (2.0f * 9.81f), 0.15f));
    CHECK_TRUE(approx(static_cast<float>(frames) / 60.0f, 2.0f * 10.0f / 9.81f, 0.05f));
    // Homing stops 0.1 s before the landing and tolerates 0.32 m.
    CHECK_TRUE(std::hypot(r.pose.pos[0] - 6.0f, r.pose.pos[2] - 8.0f) < 0.6f);
    CHECK_TRUE(approx3(r.pose.z, {0.6f, 0.0f, 0.8f}, 0.1f));  // it faces its flight, to 5 degrees
    // On the ground 500 m/s^2 stop him in one frame.
    f.pose = r.pose;
    const auto still = step_mocomp(kMcBallistic, s, p, f);
    CHECK_TRUE(still.landed && approx(still.pose.pos[1], 1.0f));
    CHECK_TRUE(approx(std::hypot(s.velocity[0], s.velocity[2]), 0.0f));
}

// 0x4B0530 / 0x4B06A0: up to three clips, linear weights, the winner stays.
OPENUSM_TEST(AlsMocomp, the_player_keeps_three_clips) {
    ClipStack s;
    s.advance(0.1f);
    CHECK_TRUE(s.layers().empty());
    s.play(1, 0.5f, 0.0f);
    s.advance(0.1f);
    CHECK_EQ(s.layers().size(), std::size_t{1});
    CHECK_TRUE(approx(s.layers()[0].time, 0.6f) && approx(s.layers()[0].weight, 1.0f));

    s.play(2, 0.0f, 0.4f);
    s.advance(0.1f, 2.0f);
    CHECK_EQ(s.layers().size(), std::size_t{2});
    CHECK_TRUE(approx(s.layers()[1].weight, 0.25f));  // drawn with dt / blend at once
    CHECK_TRUE(approx(s.layers()[1].time, 0.2f));
    CHECK_TRUE(approx(s.layers()[0].time, 0.7f));  // the old clip keeps running

    // Interrupted: the second blend goes on under the third clip.
    s.play(3, 0.0f, 0.2f);
    s.advance(0.1f);
    CHECK_EQ(s.layers().size(), std::size_t{3});
    CHECK_TRUE(approx(s.layers()[1].weight, 0.5f) && approx(s.layers()[2].weight, 0.5f));

    // A fourth clip bakes the oldest, which stops moving.
    s.play(4, 0.0f, 1.0f);
    CHECK_EQ(s.layers().size(), std::size_t{4});
    const float baked = s.layers()[0].time;
    s.advance(0.05f);
    CHECK_TRUE(s.layers()[0].anim == 1u && approx(s.layers()[0].time, baked));
    // A fifth bakes the next one instead: never more than one still pose.
    s.play(5, 0.0f, 1.0f);
    CHECK_EQ(s.layers().size(), std::size_t{4});
    CHECK_EQ(s.layers()[0].anim, 2u);
    // Clip 3 completes: everything older goes, clips 4 and 5 stay on it.
    s.advance(0.06f);
    CHECK_EQ(s.layers().size(), std::size_t{3});
    CHECK_EQ(s.layers()[0].anim, 3u);
    // The same clip played again starts over on top of itself.
    s.play(5, 0.0f, 0.0f);
    s.advance(0.01f);
    CHECK_EQ(s.layers().size(), std::size_t{1});
    CHECK_TRUE(approx(s.layers()[0].time, 0.01f));
}

OPENUSM_TEST(AlsMocomp, held_by_the_target) {
    // Spider-Man's Fd_Feed_Close_By_Ven and Feed_Loop_By_Venom blocks.
    MocompParams p;
    p.pb_target_offset = {0, 0, 0.5f};
    p.pb_target_cheat_k = 0.2f;
    p.pb_restore_visible_timer = 0.09f;
    p.held_by.emplace();
    p.held_by->pos = {0, 0, 2};
    p.held_by->z = {0, 0, -1};
    p.held_by->x = {-1, 0, 0};
    auto fr = frame_at({0, 0, 0});
    auto st = activate_mocomp(0x1FC, p, fr);
    auto r = step_mocomp(0x1FC, st, p, fr);
    CHECK(approx3(r.pose.pos, {0, 0, 0.3f}));  // a fifth of the 1.5 left
    CHECK_FALSE(r.visible.has_value());
    fr.pose.pos = {0, 0, 1.4f};
    r = step_mocomp(0x1FC, st, p, fr);
    CHECK(r.visible.has_value() && !*r.visible);
    CHECK(approx(r.pose.pos[2], 1.42f));
    r = step_mocomp(0x1FC, st, p, fr);
    CHECK(r.visible.has_value() && *r.visible);
    p.pb_restore_visible_timer = 0;
    st = activate_mocomp(0x1FC, p, fr);
    for (int i = 0; i < 20; ++i) r = step_mocomp(0x1FC, st, p, fr);
    CHECK(r.visible.has_value() && !*r.visible);  // no timer: hidden to the end
}

#include "test_als_flying_pose.inl"  // 0x1F9, 0x1FB, 0x210

OPENUSM_TEST(AlsMocomp, unported_classes_leave_the_pose) {
    MocompParams p;
    auto fr = frame_at({1, 2, 3});
    auto st = activate_mocomp(0x205, p, fr);
    const auto r = step_mocomp(0x205, st, p, fr);
    CHECK(r.unported);
    CHECK(approx3(r.pose.pos, {1, 2, 3}));
    CHECK_FALSE(r.playback_speed.has_value());
}

// ---------------------------------------------------------------------------
// Corpus
// ---------------------------------------------------------------------------
namespace {

std::map<std::uint32_t, int> hero_classes(const std::string& path, std::uint32_t als_hash, bool& found) {
    std::map<std::uint32_t, int> out;
    found = false;
    auto bytes = openusm::fs::read_file(path);
    if (!bytes) return out;
    const auto dir = openusm::format::parse_pcpack_directory(bytes->data(), bytes->size());
    if (!dir) return out;
    for (const auto& row : dir->generic_entries) {
        if (row.key_type != kAlsKeyType || row.name_hash != als_hash || row.payload_size == 0) continue;
        const auto v = openusm::format::pcpack_payload_view(bytes->data(), bytes->size(), row);
        if (!v) continue;
        const auto r = parse_als(v->data, v->size);
        if (!r || !r->base) continue;
        found = true;
        for (const auto& s : r->base->states)
            if (s.class_id == kBaseLayerScriptedState) ++out[s.base_layer_field_54];
    }
    return out;
}

}  // namespace

OPENUSM_TEST(AlsMocompCorpus, hero_mocomp_census) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (root == nullptr || *root == '\0') SKIP_AT("set OPENUSM_CORPUS for mocomp evidence");
    const std::map<std::uint32_t, int> spidey{
        {0x1ED, 19}, {0x1F0, 57}, {0x1F5, 1},  {0x1F6, 5},  {0x1F7, 32}, {0x1F8, 1},
        {0x1FC, 3},  {0x200, 1},  {0x201, 4},  {0x202, 2},  {0x204, 39}, {0x206, 14},
        {0x207, 22}, {0x208, 1},  {0x20A, 53}, {0x20D, 37}, {0x211, 8}};
    const std::map<std::uint32_t, int> venom{
        {0x1ED, 6},  {0x1F0, 7},  {0x1F5, 1},  {0x1F7, 32}, {0x1F8, 1},  {0x1F9, 2},
        {0x1FF, 5},  {0x200, 1},  {0x201, 2},  {0x202, 1},  {0x203, 2},  {0x204, 54},
        {0x206, 15}, {0x207, 2},  {0x20A, 62}, {0x20D, 38}, {0x210, 4},  {0x211, 8}};
    struct Hero { const char* pack; std::uint32_t hash; const std::map<std::uint32_t, int>* expect; };
    // VERIFIED: ALS 96478E0A, eight direct states and eight weighted states in all three packs.
    const std::map<std::uint32_t, int> johnny{{0x1F9, 8}, {0x1FE, 8}, {0x20A, 1}};
    const Hero heroes[] = {{"CH_VWR_JOHNNY_STORM.PCPACK", 0x96478E0Au, &johnny},
                           {"PK_LM_STORM_RACES.PCPACK", 0x96478E0Au, &johnny},
                           {"VENOM_TRICK_RACE_RES.PCPACK", 0x96478E0Au, &johnny},
                           {"ULTIMATE_SPIDERMAN.PCPACK", 0x1189AB87u, &spidey},
                           {"PETER_PARKER.PCPACK", 0xA4797464u, &spidey},
                           {"PETER_HOODED.PCPACK", 0x92CBC372u, &spidey},
                           {"VENOM.PCPACK", 0x08909065u, &venom}};
    for (const auto& h : heroes) {
        bool found = false;
        const auto got = hero_classes(std::string(root) + "/" + h.pack, h.hash, found);
        CHECK_MSG(found, h.pack);
        CHECK_MSG(got == *h.expect, h.pack);
        for (const auto& [cls, n] : got) CHECK_MSG(mocomp_class_info(cls) != nullptr, h.pack);
    }
}

OPENUSM_TEST(AlsMocompCorpus, spiderman_clip_loop_bits) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (root == nullptr || *root == '\0') SKIP_AT("set OPENUSM_CORPUS for mocomp evidence");
    auto bytes = openusm::fs::read_file(std::string(root) + "/ULTIMATE_SPIDERMAN.PCPACK");
    if (!bytes) {
        CHECK_MSG(false, "ULTIMATE_SPIDERMAN.PCPACK unreadable");
        return;
    }
    const auto dir = openusm::format::parse_pcpack_directory(bytes->data(), bytes->size());
    if (!dir) {
        CHECK_MSG(false, "ULTIMATE_SPIDERMAN.PCPACK directory");
        return;
    }
    int clips = 0, loops = 0;
    std::map<std::string, bool> by_name;
    for (const auto& row : dir->tl_entries) {
        if (row.tl_type != 8) continue;
        const auto v = openusm::format::pcpack_payload_view(bytes->data(), bytes->size(), row);
        if (!v) continue;
        const auto b = openusm::format::parse_pcanim(v->data, v->size);
        if (!b) continue;
        for (const auto& c : b->clips) {
            ++clips;
            const bool l = clip_loops(c.header_words[13]);
            if (l) ++loops;
            by_name[std::string(c.name.text())] = l;
        }
    }
    CHECK_EQ(clips, 195);
    CHECK_EQ(loops, 27);
    CHECK(by_name["usmidl"]);
    CHECK(by_name["usmrun"]);
    CHECK(by_name["usmswingnorm0"]);
    CHECK_FALSE(by_name["usmdivefall"]);
}

// ---------------------------------------------------------------------------
// Root motion of a clip (controller vt+0x74 -> fakeroot GetPose deltas)
// ---------------------------------------------------------------------------
namespace {

std::array<float, 16> root_at(float z, float x = 0.0f) {
    std::array<float, 16> m{};
    m[0] = m[5] = m[10] = m[15] = 1.0f;
    m[12] = x;
    m[14] = z;
    return m;
}

}  // namespace

OPENUSM_TEST(AlsRootMotion, loop_track_deltas_wrap_through_the_end_pose) {
    // Four 30 Hz samples stepping 0.1 forward, end pose one step past.
    const std::vector<std::array<float, 16>> s{root_at(0.0f), root_at(0.1f), root_at(0.2f), root_at(0.3f)};
    RootTrack t{&s, root_at(0.4f), true, 4.0f / 30.0f};
    CHECK(approx(clip_root_delta(t, 0.0f, 1.0f / 30.0f).t[2], 0.1f));
    CHECK(approx(clip_root_delta(t, 0.0f, 1.0f / 60.0f).t[2], 0.05f));                // between samples
    CHECK(approx(clip_root_delta(t, 3.5f / 30.0f, 4.5f / 30.0f).t[2], 0.1f));         // across the wrap
    CHECK(approx(clip_root_delta(t, 0.0f, 9.0f / 30.0f).t[2], 0.9f, 1e-3f));          // two whole cycles
    CHECK(approx(clip_root_delta(t, 0.0f, 4.0f / 30.0f).t[2], 0.4f));                 // exactly one cycle
    CHECK(approx3(clip_root_delta(t, 0.2f, 0.1f).t, {0, 0, 0}));                      // time ran backwards
    CHECK(approx3(clip_root_delta(RootTrack{}, 0.0f, 1.0f).t, {0, 0, 0}));            // no track
}

OPENUSM_TEST(AlsRootMotion, one_shot_track_clamps_at_its_last_sample) {
    const std::vector<std::array<float, 16>> s{root_at(0.0f), root_at(0.1f), root_at(0.2f), root_at(0.3f)};
    RootTrack t{&s, root_at(0.3f), false, 3.0f / 30.0f};
    CHECK(approx(clip_root_delta(t, 2.0f / 30.0f, 10.0f / 30.0f).t[2], 0.1f));
    CHECK(approx(clip_root_delta(t, 0.2f, 0.5f).t[2], 0.0f));  // already past the end
}

OPENUSM_TEST(AlsRootMotion, delta_rows_are_the_po_rows) {
    // A quarter turn: x = -z, z = +x, and a step of 1 along the old z.
    std::array<float, 16> turned{};
    turned[2] = -1.0f;  // x row (0, 0, -1)
    turned[5] = 1.0f;   // y row
    turned[8] = 1.0f;   // z row (1, 0, 0)
    turned[14] = 1.0f;
    turned[15] = 1.0f;
    const std::vector<std::array<float, 16>> s{root_at(0.0f), turned};
    const RootTrack t{&s, turned, false, 1.0f / 30.0f};
    const auto d = clip_root_delta(t, 0.0f, 1.0f / 30.0f);
    CHECK(approx3(d.z, {1, 0, 0}));
    CHECK(approx3(d.x, {0, 0, -1}));
    CHECK(approx3(d.t, {0, 0, 1}));
}

OPENUSM_TEST(AlsRootMotion, blend_weights_the_incoming_clip) {
    RootDelta run, idle;
    run.t = {0.0f, 0.0f, 0.3f};
    idle.t = {0.0f, 0.0f, 0.0f};
    CHECK(approx(blend_root_delta(idle, run, 0.0f).t[2], 0.0f));
    CHECK(approx(blend_root_delta(idle, run, 0.25f).t[2], 0.075f));
    CHECK(approx(blend_root_delta(idle, run, 1.0f).t[2], 0.3f));
    CHECK(approx(blend_root_delta(idle, run, 4.0f).t[2], 0.3f));  // clamped
    CHECK(approx3(blend_root_delta(idle, run, 0.5f).z, {0, 0, 1}));
}

OPENUSM_TEST(AlsRootMotion, root_motion_drives_the_walk_controller_on_the_ground) {
    using namespace openusm::world;
    std::vector<Triangle> surface;
    append_box_surface(surface, {0, -1, 0}, {{{50, 0, 0}, {0, 1, 0}, {0, 0, 50}}});
    const auto stepped = [&](std::optional<Point> root, Point move) {
        WalkController body;
        body.grounded = true;
        TraversalInput in;
        in.movement = move;
        in.forward = {0, 0, 1};
        in.root_motion = root;
        body.step_traversal(surface, in, 1.0f / 30.0f);
        return body;
    };
    // usmrun's per-frame root step (0.2768 at 30 Hz) and nothing from the stick.
    const auto run = stepped(Point{0.0f, 0.0f, 0.2768f}, {1, 0, 0});
    CHECK(approx(run.position[2], 0.2768f, 1e-4f));
    CHECK(approx(run.position[0], 0.0f, 1e-4f));
    CHECK(run.grounded);
    // Idle (zero root motion) with the stick held does not move either.
    CHECK(approx3(stepped(Point{}, {0, 0, 1}).position, {0, 0, 0}));
    // Without root motion the native fallback still drives at 6 * stick.
    CHECK(approx(stepped(std::nullopt, {0, 0, 1}).position[2], 0.2f, 1e-4f));
}

OPENUSM_TEST(AlsRootMotion, root_motion_drives_the_crawl_in_the_wall_plane) {
    using namespace openusm::world;
    std::vector<Triangle> surface;
    append_box_surface(surface, {0, 5, 1.5f}, {{{10, 0, 0}, {0, 10, 0}, {0, 0, 1}}});  // face at z = 0.5
    const Point n{0, 0, -1};
    CHECK(approx3(crawl_stick({0, 0, 1}, {0, 0, 1}, n), {0, 1, 0}));  // push toward the wall: up
    CHECK(approx3(crawl_stick({1, 0, 0}, {0, 0, 1}, n), {1, 0, 0}));  // sideways stays sideways
    const auto climbed = [&](std::optional<Point> root) {
        WalkController body;
        body.position = {0, 2, 0.33f};
        body.wall_normal = n;
        TraversalInput in;
        in.movement = {0, 0, 1};
        in.forward = {0, 0, 1};
        in.climb = true;
        in.root_motion = root;
        body.step_traversal(surface, in, 1.0f / 30.0f);
        return body;
    };
    // usmcrlrhnf1's per-frame root step (0.184) up the face; a component into
    // the wall is dropped, the stick magnitude is not used.
    const auto up = climbed(Point{0.0f, 0.184f, 0.5f});
    CHECK(approx(up.position[1], 2.184f, 1e-3f));
    CHECK(approx(up.position[2], 0.33f, 1e-3f));
    CHECK(approx(up.climb_distance, 0.184f, 1e-3f));
    CHECK(up.wall_normal.has_value());
    // Native fallback: climb_speed along the crawl stick, as before.
    const auto native = climbed(std::nullopt);
    CHECK(approx(native.position[1], 2.0f + WalkController::climb_speed / 30.0f, 1e-3f));
}

// U07: the top of a wall starts the retail Crawl_Transition (check_exterior
// 0x47BFF0 -> mocomp 0x1F7 target) and the hero always ends off the wall.
OPENUSM_TEST(AlsRootMotion, crawl_over_the_top_starts_the_exterior_transition_and_lands) {
    using namespace openusm::world;
    std::vector<Triangle> surface;
    // A block: face at z = 1 (outward -z), roof at y = 10, 4 m deep.
    append_box_surface(surface, {0, 5, 3}, {{{10, 0, 0}, {0, 5, 0}, {0, 0, 2}}});
    const auto climb = [&](bool finish_on_arrival) {
        WalkController body;
        body.position = {0, 6, 0.83f};
        body.wall_normal = Point{0, 0, -1};
        TraversalInput in;
        in.movement = {0, 0, 1};
        in.forward = {0, 0, 1};
        in.climb = true;
        std::optional<WalkController::Ledge> seen;
        for (int i = 0; i < 600 && (body.wall_normal || body.ledge); ++i) {
            if (body.ledge && !seen) seen = body.ledge;
            if (body.ledge && finish_on_arrival) {
                // As the ALS does at the clip's end: the pelvis of
                // usmexttrnwallcrl2idl (0.067, -0.893, 1.769) in the actor
                // frame (x, y = wall normal, z = up the face).
                const auto l = *body.ledge;
                // The 0x1F7 homing delivered as root motion, all at once.
                in.root_motion = Point{l.target[0] - body.position[0], l.target[1] - body.position[1],
                                       l.target[2] - body.position[2]};
                body.step_traversal(surface, in, 1.0f / 60.0f);
                in.root_motion.reset();
                CHECK(approx3(body.position, l.target, 1e-4f));
                const Point x{1, 0, 0};
                Point pelvis = body.crawl_origin(false);
                for (std::size_t a = 0; a < 3; ++a)
                    pelvis[a] += 0.0674f * x[a] - 0.8933f * l.up[a] + 1.7686f * l.forward[a];
                CHECK(body.finish_crawl_transition(surface, pelvis));
                break;
            }
            body.step_traversal(surface, in, 1.0f / 60.0f);
        }
        CHECK(seen.has_value());
        if (seen) {
            CHECK_EQ(seen->record.field_0, static_cast<std::int32_t>(als_params::CrawlTransitionType::Exterior));
            CHECK(seen->record.field_5);
            CHECK(approx(seen->record.field_1c[1], 10.0f, 1e-3f));  // the roof hit
            CHECK(approx(seen->record.field_28, 1.0f));               // 0x91F5CC t[5]
            // hit - Y * 1.0 (0x4A81D5) for the actor, 0.75 over the position.
            CHECK(approx(seen->target[1], 9.0f - 0.75f, 1e-3f));
            CHECK(approx(seen->target[2], 0.83f, 1e-3f));             // off the wall's normal (0x4A8228)
            CHECK(approx3(seen->up, {0, 0, -1}));                     // set_po(Y, old y)
            CHECK(approx3(seen->forward, {0, 1, 0}));
        }
        return body;
    };
    const auto native = climb(false);  // no ALS: homing at 5.0, NATIVE stand point
    CHECK_FALSE(native.wall_normal.has_value());
    CHECK_FALSE(native.ledge.has_value());
    CHECK(native.grounded);
    CHECK(approx(native.position[1], 10.0f, 1e-3f));
    CHECK(native.position[2] > 1.0f);
    const auto als_driven = climb(true);  // the ALS hands over the clip's pelvis
    CHECK_FALSE(als_driven.wall_normal.has_value());
    CHECK(als_driven.grounded);
    CHECK(approx(als_driven.position[1], 10.0f, 1e-3f));
    // The actor crawls 0.42 off the face (0x937F20); its pelvis ends inside.
    CHECK(approx(als_driven.position[2], 1.0f - 0.42f + 0.8933f, 1e-3f));
    // Nothing under the pelvis: the hero falls, it never stays on the wall.
    WalkController off;
    off.wall_normal = Point{0, 0, -1};
    CHECK_FALSE(off.finish_crawl_transition(surface, {30, 3, 30}));
    CHECK_FALSE(off.grounded);
    CHECK_FALSE(off.wall_normal.has_value());
}

// A side edge whose next face is too narrow to crawl on: check_exterior 0x47BFF0
// refuses the corner and takes the outward step back (0x47D425 -> 0x4E3970), so
// the hero stays on his face and can still climb along it.
OPENUSM_TEST(AlsRootMotion, crawl_stops_at_a_side_edge_too_thin_to_turn) {
    using namespace openusm::world;
    std::vector<Triangle> surface;
    append_box_surface(surface, {0, 15, 1.1f}, {{{6, 0, 0}, {0, 15, 0}, {0, 0, 0.1f}}});  // face z = 1, 0.2 thick
    for (const bool venom : {false, true}) {
        WalkController body;
        body.position = {0, 6, 0.83f};
        body.wall_normal = Point{0, 0, -1};
        TraversalInput in;
        in.forward = {0, 0, 1};
        in.movement = {1, 0, 0};
        in.climb = true;
        in.venom = venom;
        in.root_motion = Point{0.1f, 0, 0};
        for (int i = 0; i < 300; ++i) body.step_traversal(surface, in, 1.0f / 60.0f);
        CHECK(body.wall_normal.has_value());
        CHECK_FALSE(body.ledge.has_value());
        CHECK(body.position[0] > 3.5f);   // it did crawl to the edge
        CHECK(body.position[0] < 6.0f);   // and not past it
        CHECK(approx(body.position[1], 6.0f, 1e-3f));
        // Only the outward part goes: up and out still climbs.
        in.root_motion = Point{0.1f, 0.1f, 0};
        for (int i = 0; i < 20; ++i) body.step_traversal(surface, in, 1.0f / 60.0f);
        CHECK(body.wall_normal.has_value());
        CHECK(body.position[0] < 6.0f);
        CHECK(approx(body.position[1], 8.0f, 0.11f));
    }
}

// Under an overhang (a cornice) the interior check 0x47B1E0 runs before the
// exterior one (crawl_state 0x47D98B / 0x47D9D8): the hero goes onto the
// ceiling (type 1, not up-righted, 0x4B resumes the crawl there), out to its
// edge, over it onto the cornice's face (type 2, not up-righted) and over the
// cornice top (type 2 up-righted), standing. It never hangs under it.
OPENUSM_TEST(AlsRootMotion, crawl_under_an_overhang_takes_the_ceiling_and_its_face) {
    using namespace openusm::world;
    std::vector<Triangle> surface;
    append_box_surface(surface, {0, 5, 3}, {{{10, 0, 0}, {0, 5, 0}, {0, 0, 2}}});        // face z = 1, roof 10
    append_box_surface(surface, {0, 6.75f, 0.25f}, {{{10, 0, 0}, {0, 0.75f, 0}, {0, 0, 0.75f}}});  // cornice
    WalkController body;
    body.position = {0, 2, 0.83f};
    body.wall_normal = Point{0, 0, -1};
    TraversalInput in;
    in.forward = {0, 0, 1};
    in.climb = true;
    std::vector<std::int32_t> types;
    std::vector<bool> upright;
    bool on_ceiling = false, on_cornice_face = false;
    for (int i = 0; i < 1200 && (body.wall_normal || body.ledge || !body.grounded); ++i) {
        // The stick: out along the ceiling, else up the face.
        const bool ceiling = body.wall_normal && (*body.wall_normal)[1] < -0.5f;
        in.movement = ceiling ? Point{0, 0, -1} : Point{0, 0, 1};
        const bool had_ledge = body.ledge.has_value();
        body.step_traversal(surface, in, 1.0f / 60.0f);
        if (body.ledge && !had_ledge) {
            types.push_back(body.ledge->record.field_0);
            upright.push_back(body.ledge->record.field_5);
        }
        on_ceiling |= ceiling;
        on_cornice_face |= body.wall_normal && (*body.wall_normal)[2] < -0.9f && body.position[2] < -0.5f;
    }
    CHECK_EQ(types.size(), std::size_t{3});
    if (types.size() == 3) {
        CHECK_EQ(types[0], static_cast<std::int32_t>(als_params::CrawlTransitionType::Interior));
        CHECK_FALSE(upright[0]);
        CHECK_EQ(types[1], static_cast<std::int32_t>(als_params::CrawlTransitionType::Exterior));
        CHECK_FALSE(upright[1]);
        CHECK(upright[2]);
    }
    CHECK(on_ceiling);
    CHECK(on_cornice_face);
    CHECK(body.grounded);
    CHECK_FALSE(body.wall_normal.has_value());
    CHECK(approx(body.position[1], 7.5f, 1e-3f));                  // the cornice top
    CHECK(body.position[2] > -0.5f && body.position[2] < 1.0f);
}

namespace {

struct HeroBank {
    std::vector<std::uint8_t> game, hero;
    std::optional<openusm::format::PcanimBank> clips;
    std::optional<openusm::format::Pcmesh> model;
    std::optional<openusm::format::DecodedPcMesh> geometry;
    openusm::format::PcmeshBytes skeleton{}, mesh{}, bank{};
};

std::optional<openusm::format::PcmeshBytes> pack_row(const std::vector<std::uint8_t>& pack,
                                                     const openusm::format::PcPackDirectory& dir, std::uint8_t type) {
    for (const auto& row : dir.tl_entries) {
        if (row.tl_type != type || row.vector_index != 0) continue;
        const auto v = openusm::format::pcpack_payload_view(pack.data(), pack.size(), row);
        if (v) return openusm::format::PcmeshBytes{v->data, v->size};
    }
    return std::nullopt;
}

bool load_hero_bank(const std::string& root, HeroBank& h) {
    using namespace openusm::format;
    auto game = openusm::fs::read_file(root + "/GAME.PCPACK");
    auto hero = openusm::fs::read_file(root + "/ULTIMATE_SPIDERMAN.PCPACK");
    if (!game || !hero) return false;
    h.game = std::move(*game);
    h.hero = std::move(*hero);
    const auto gd = parse_pcpack_directory(h.game.data(), h.game.size());
    const auto hd = parse_pcpack_directory(h.hero.data(), h.hero.size());
    if (!gd || !hd) return false;
    for (const auto& row : gd->tl_entries)
        if (row.tl_type == 11 && row.name_hash == openusm::retail_hash("ultimate_spiderman") && row.payload_size)
            if (const auto v = pcpack_payload_view(h.game.data(), h.game.size(), row)) h.skeleton = {v->data, v->size};
    const auto mesh = pack_row(h.hero, *hd, 2);
    const auto bank = pack_row(h.hero, *hd, 8);
    if (!mesh || !bank || !h.skeleton.data) return false;
    h.mesh = *mesh;
    h.bank = *bank;
    auto clips = parse_pcanim(h.bank.data, h.bank.size);
    auto model = parse_pcmesh(h.mesh.data, h.mesh.size);
    if (!clips || !model) return false;
    h.clips = std::move(*clips);
    h.model = std::move(*model);
    auto geometry = decode_pcmesh_mesh(h.mesh.data, h.mesh.size, *h.model, 0);
    if (!geometry) return false;
    h.geometry = std::move(*geometry);
    return true;
}

std::optional<openusm::format::PcanimPreview> hero_clip(const HeroBank& h, const char* name) {
    for (std::size_t c = 0; c < h.clips->clips.size(); ++c) {
        if (std::string(h.clips->clips[c].name.text()) != name) continue;
        auto p = openusm::format::build_pcanim_preview(h.bank, c, h.skeleton, h.mesh, h.model->meshes[0], *h.geometry);
        if (p) return std::move(*p);
    }
    return std::nullopt;
}

}  // namespace

OPENUSM_TEST(AlsRootMotionCorpus, spiderman_locomotion_root_speeds) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (root == nullptr || *root == '\0') SKIP_AT("set OPENUSM_CORPUS for root motion evidence");
    HeroBank h;
    CHECK_MSG(load_hero_bank(root, h), "Spider-Man bank, mesh and skeleton");
    if (!h.clips) return;
    // Forward root speed in m/s over one clip duration (mesh is 1.92 tall).
    struct Expect { const char* name; float speed; bool loops; };
    const Expect expect[] = {{"usmrun", 8.305f, true},       {"usmwalk", 2.621f, true},
                             {"usmcrlrhnf1", 5.526f, false}, {"usmcrllhnf1", 5.604f, false},
                             {"usmcrltight", 1.491f, true},  {"usmcrch2crl", 5.165f, false},
                             {"usmidl", 0.0f, true},         {"usmcrchidl", 0.0f, true}};
    for (const auto& e : expect) {
        const auto clip = hero_clip(h, e.name);
        CHECK_MSG(clip.has_value(), e.name);
        if (!clip) continue;
        CHECK_MSG(clip->looping == e.loops, e.name);
        // One-shots last (frames-1)/30, loops frames/30.
        const float frames = static_cast<float>(clip->frames) - (e.loops ? 0.0f : 1.0f);
        CHECK_MSG(approx(clip->duration, frames / 30.0f, 1e-3f), e.name);
        const RootTrack t{&clip->fakeroot, clip->fakeroot_end, clip->looping, clip->duration};
        const auto whole = clip_root_delta(t, 0.0f, clip->duration);
        const float speed = std::sqrt(whole.t[0] * whole.t[0] + whole.t[1] * whole.t[1] + whole.t[2] * whole.t[2]) /
                            clip->duration;
        std::printf("SPIDERMAN_ROOT_SPEED %s %.3f m/s\n", e.name, static_cast<double>(speed));
        CHECK_MSG(approx(speed, e.speed, 0.01f), e.name);
        // Frame-by-frame deltas over three cycles add up to the whole.
        if (e.loops && e.speed > 0.0f) {
            float z = 0.0f;
            const float dt = 1.0f / 30.0f;
            for (int f = 0; f < static_cast<int>(clip->frames) * 3; ++f)
                z += clip_root_delta(t, static_cast<float>(f) * dt, static_cast<float>(f + 1) * dt).t[2];
            CHECK_MSG(approx(z, 3.0f * e.speed * clip->duration, 0.05f), e.name);
        }
    }
}

OPENUSM_TEST(AlsRootMotionCorpus, spiderman_locomotion_states_turn_rate_and_blends) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (root == nullptr || *root == '\0') SKIP_AT("set OPENUSM_CORPUS for root motion evidence");
    auto bytes = openusm::fs::read_file(std::string(root) + "/ULTIMATE_SPIDERMAN.PCPACK");
    CHECK_MSG(bytes.has_value(), "ULTIMATE_SPIDERMAN.PCPACK");
    if (!bytes) return;
    const auto dir = openusm::format::parse_pcpack_directory(bytes->data(), bytes->size());
    std::optional<AlsResource> res;
    for (const auto& row : dir->generic_entries) {
        if (row.key_type != kAlsKeyType || row.name_hash != 0x1189AB87u || row.payload_size == 0) continue;
        const auto v = openusm::format::pcpack_payload_view(bytes->data(), bytes->size(), row);
        if (v)
            if (auto r = parse_als(v->data, v->size)) res = std::move(*r);
    }
    CHECK_MSG(res.has_value(), "Spider-Man ALS");
    if (!res) return;
    AnimationLogicSystem als(&*res);
    struct Expect { std::uint32_t state, mocomp; float blend, duration; std::optional<float> turn_rate; };
    const Expect expect[] = {
        {0x003B4B7Eu, 0x20D, 0.26666f, 1.400f, std::nullopt},  // IDLE usmidl (0x110: by length, capped)
        {0x0042EC0Fu, 0x20A, 0.21333f, 1.0667f, std::nullopt}, // WALK usmwalk (0x100)
        {0x0001F475u, 0x20A, 0.16f, 0.800f, std::nullopt},     // RUN usmrun (0x100)
        {0xD5CFF86Au, 0x206, 0.0f, 0.300f, std::nullopt},      // crawl right hand (0x20)
        {0x01308084u, 0x1F6, 0.0f, 0.533f, 3.0f},              // Wall_Run: pb turn_rate 3
    };
    for (const auto& e : expect) {
        als.set_active(e.state);
        const auto* s = als.base().current_state();
        CHECK_MSG(s != nullptr && s->id == e.state, "state");
        if (s == nullptr) continue;
        CHECK_EQ(s->base_layer_field_54, e.mocomp);
        CHECK(approx(blend_time(s->flags, e.duration), e.blend, 1e-3f));
        const auto p = read_mocomp_params(als.base(), als);
        CHECK(p.pb_turn_rate == e.turn_rate);
        // No hero code writes param 1: the 0x20A / 0x206 turn rate is the
        // 10.0 default (0x91FA3C) for walk, run and crawl.
        if (!e.turn_rate) CHECK(approx(face_turn_rate(p), 10.0f));
        CHECK_FALSE(p.p15_movement_scale.has_value());
    }
    // U07: the over-the-top states carry no "movement_speed", so mocomp 0x1F7
    // homes at its 5.0 default (0x4A5EF9).
    for (const std::uint32_t st : {0x5C49B4F3u, 0xDD575DD2u}) {  // usmexttrnwallcrl[tight]2idl
        als.set_active(st);
        const auto* s = als.base().current_state();
        CHECK(s != nullptr && s->base_layer_field_54 == kMcCrawlTransition);
        CHECK_FALSE(read_mocomp_params(als.base(), als).pb_movement_speed.has_value());
    }
    // U06: Crawl_Transition's incoming rules send a hero arriving from the air
    // (jump, swing, wall jump categories) straight to Wall_Run (01308084).
    std::size_t to_wall_run = 0;
    if (const auto* k = als.base().find_category(0x4B8CFF23u))
        for (const auto& r : k->incoming_rules)
            if (r.action.dest == 0x01308084u && r.source_is_category &&
                (r.source == 0x08641048u || r.source == 0x9AE7A2B6u || r.source == 0x94C7208Du))
                ++to_wall_run;
    CHECK_EQ(to_wall_run, std::size_t{3});  // Swing, jump launch, jump to fly
}

// U06 / U07 evidence, PCANIM_REAL_CORPUS. The wall-run meta items
// (usmmeta_wall_run, linear blend 0x1E9 by param 18) all carry 9.997 m of
// root along z per 0.5333 s (18.745 m/s at playback 1; update_wallrun's
// param 16 scales the clock to 0.7..1.0). The Crawl_Transition clips that take
// the hero over the top carry NO root motion (mocomp 0x1F7 homes instead);
// their end pelvis is where 0x45A4C0 puts the actor. usmidl's pelvis is the
// clip origin, so the clip frame is the actor frame.
OPENUSM_TEST(AlsRootMotionCorpus, spiderman_wall_run_and_exterior_transition_root_motion) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (root == nullptr || *root == '\0') SKIP_AT("set OPENUSM_CORPUS for root motion evidence");
    HeroBank h;
    CHECK_MSG(load_hero_bank(root, h), "Spider-Man bank, mesh and skeleton");
    if (!h.clips) return;
    struct Expect {
        const char* name;
        float duration, root_z;
        bool loops;
        std::optional<MVec3> pelvis;
    };
    const Expect expect[] = {
        {"usmwallrun", 0.5333f, 9.9972f, true, std::nullopt},
        {"usmwallrunl", 0.5333f, 9.9972f, true, std::nullopt},
        {"usmwallrunr", 0.5333f, 9.9972f, true, std::nullopt},
        {"usmexttrnwallcrl2idl", 0.5667f, 0.0f, false, MVec3{0.0674f, -0.8933f, 1.7686f}},
        {"usmexttrnwallcrltight2idl", 0.5667f, 0.0f, false, MVec3{0.0508f, -0.7974f, 1.7139f}},
        {"usmexttrn", 0.4667f, 0.0f, false, MVec3{0.0f, -1.5840f, 1.4150f}},
        {"usmcrlhopfence", 1.0f, 0.0f, false, MVec3{-0.0244f, -1.3843f, 0.9639f}},
        {"usmidl", 1.4f, 0.0f, true, MVec3{0.0f, -0.0020f, 0.0f}},
    };
    for (const auto& e : expect) {
        const auto clip = hero_clip(h, e.name);
        CHECK_MSG(clip.has_value(), e.name);
        if (!clip) continue;
        const RootTrack t{&clip->fakeroot, clip->fakeroot_end, clip->looping, clip->duration};
        const auto whole = clip_root_delta(t, 0.0f, clip->duration);
        std::printf("SPIDERMAN_ROOT_CLIP %s loops=%d dur=%.4f t=(%.4f %.4f %.4f) m/s=%.3f\n", e.name,
                    clip->looping ? 1 : 0, static_cast<double>(clip->duration), static_cast<double>(whole.t[0]),
                    static_cast<double>(whole.t[1]), static_cast<double>(whole.t[2]),
                    static_cast<double>(whole.t[2] / clip->duration));
        CHECK_MSG(clip->looping == e.loops, e.name);
        CHECK_MSG(approx(clip->duration, e.duration, 1e-3f), e.name);
        CHECK_MSG(approx3(whole.t, {0.0f, 0.0f, e.root_z}, 1e-3f), e.name);
        CHECK_MSG(approx3(whole.z, {0.0f, 0.0f, 1.0f}, 1e-3f), e.name);  // no turn
        if (e.pelvis) {
            CHECK_MSG(clip->final_pelvis.has_value(), e.name);
            if (clip->final_pelvis) {
                const auto& m = *clip->final_pelvis;
                CHECK_MSG(approx3({m[12], m[13], m[14]}, *e.pelvis, 1e-3f), e.name);
            }
        }
    }
}

// Where a crawl clip keeps the surface: the lowest vertex under the actor.
OPENUSM_TEST(AlsRootMotionCorpus, spiderman_crawl_clips_surface_plane) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (root == nullptr || *root == '\0') SKIP_AT("set OPENUSM_CORPUS for the crawl clips");
    HeroBank h;
    CHECK_MSG(load_hero_bank(root, h), "Spider-Man bank, mesh and skeleton");
    if (!h.clips) return;
    for (const char* name : {"usmidl", "usmcrlidl", "usmcrltight", "usmcrlrhnf1", "usmwallrun", "usmfall2wall",
                             "usmwallrun2idl", "usmexttrnwallcrl2idl", "usmexttrn"}) {
        const auto clip = hero_clip(h, name);
        if (!clip) {
            std::printf("SPIDERMAN_PLANE %s missing\n", name);
            continue;
        }
        const auto stride = clip->positions.size() / clip->frames;
        const auto low = [&](std::size_t frame) {
            float y = 1e9f;
            for (std::size_t v = 0; v < stride; ++v) y = std::min(y, clip->positions[frame * stride + v][1]);
            return static_cast<double>(y);
        };
        std::printf("SPIDERMAN_PLANE %s first=%.3f middle=%.3f last=%.3f\n", name, low(0), low(clip->frames / 2),
                    low(clip->frames - 1));
        // 0x937F20 holds the crawler 0.42 off his wall.
        if (std::string(name) == "usmcrltight" || std::string(name) == "usmcrlrhnf1")
            CHECK_MSG(std::fabs(low(clip->frames / 2) + 0.42) < 0.04, name);
        if (std::string(name) == "usmidl") CHECK_MSG(std::fabs(low(0) + 0.779) < 0.01, name);
    }
}

// N15 / N16: the ANIM_ACTION frames that pace the web zip (first: the web
// leaves; last: the jump) and the two-phase wall jumps, and the absence of the
// states a pole swing or a super jump would need.
OPENUSM_TEST(AlsRootMotionCorpus, spiderman_zip_and_wind_up_signals) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (root == nullptr || *root == '\0') SKIP_AT("set OPENUSM_CORPUS for the clip signals");
    HeroBank h;
    CHECK_MSG(load_hero_bank(root, h), "Spider-Man bank, mesh and skeleton");
    if (!h.clips) return;
    struct Expect { const char* name; std::vector<std::size_t> frames; };
    const Expect expect[] = {{"usmidlzipline", {3, 12}}, {"usmfly2zipline", {3, 12}}, {"usmcrlzipline", {8, 18}},
                             {"usmwalljmpl", {3}},       {"usmwalljmpl_pre", {1}},    {"usmwalljmpdwn", {5}},
                             {"usmwalljmpceiling", {5}}, {"usmwalljmplflip", {}}};
    for (const auto& e : expect) {
        const auto clip = hero_clip(h, e.name);
        CHECK_MSG(clip.has_value(), e.name);
        if (!clip) continue;
        std::vector<std::size_t> frames;
        for (const auto& event : clip->events)
            if (event.name_hash == openusm::retail_hash("ANIM_ACTION")) frames.push_back(event.frame);
        CHECK_MSG(frames == e.frames, e.name);
    }
    const auto dir = openusm::format::parse_pcpack_directory(h.hero.data(), h.hero.size());
    std::size_t zips = 0, poles = 0, supers = 0, wind_ups = 0;
    for (const auto& row : dir->generic_entries) {
        if (row.key_type != kAlsKeyType || row.payload_size == 0) continue;
        const auto v = openusm::format::pcpack_payload_view(h.hero.data(), h.hero.size(), row);
        if (!v) continue;
        const auto als = parse_als(v->data, v->size);
        if (!als || !als->base) continue;
        for (const auto& s : als->base->states) {
            zips += s.category == openusm::retail_hash("Web_Zip");
            wind_ups += s.category == openusm::retail_hash("Jump_Off_Wall_Fly");
            poles += s.category == openusm::retail_hash("Pole_Swing");
            supers += s.category == openusm::retail_hash("Super_Jump_Launch");
        }
    }
    CHECK_TRUE(zips >= 3 && wind_ups >= 3);  // the control
    CHECK_EQ(poles, std::size_t{0});
    CHECK_EQ(supers, std::size_t{0});
}

// N24: engage_water_exit 0x6944D0 hangs the hero on the quay wall behind the
// marker, below its edge, and crawling up takes him onto it.
OPENUSM_TEST(AlsRootMotion, water_exit_hangs_on_the_quay) {
    using namespace openusm::world;
    std::vector<Triangle> surface;
    append_box_surface(surface, {0, -5, 5}, {{{20, 0, 0}, {0, 5.2f, 0}, {0, 0, 4.7f}}});  // quay: face z = 0.3, top 0.2
    // Marker on the quay's edge, its z into the wall.
    const std::array<float, 16> marker{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0.2f, 0.3f, 1};
    for (const bool venom : {false, true}) {
        WalkController body;
        body.position = {0, -2, -30};
        body.vertical_speed = -9;
        CHECK_TRUE(body.engage_water_exit(surface, marker, venom));
        CHECK_TRUE(body.wall_normal && (*body.wall_normal)[2] < -0.99f);
        CHECK_FALSE(body.grounded);
        CHECK_TRUE(body.position[1] < 0.2f);
        CHECK_TRUE(body.position[2] < 0.3f);
        TraversalInput in;
        in.forward = in.movement = {0, 0, 1};
        in.climb = true;
        in.venom = venom;
        for (int i = 0; i < 240 && !body.grounded; ++i) body.step_traversal(surface, in, 1.0f / 60.0f);
        CHECK_TRUE(body.grounded);
        CHECK_TRUE(approx(body.position[1], 0.2f, 0.05f));
    }
    WalkController lost;
    lost.position = {0, -2, -30};
    CHECK_FALSE(lost.engage_water_exit({}, marker, false));
    CHECK_TRUE(lost.position == (Point{0, -2, -30}));
}

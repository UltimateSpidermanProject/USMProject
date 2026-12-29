// Hero motion during a combo move (combat_state 0x4476E0 destination and the
// als::combat_move_and_face mocomp 0x49AC80). Synthetic tests exercise the
// ported arithmetic; corpus tests (OPENUSM_CORPUS) re-read the move data and
// the ALS mocomp class from the retail packs.

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>
#include <vector>

#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/ai_state_graph.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "test_harness.h"
#include "world/als_machine.h"
#include "world/combat_motion.h"
#include "world/combo_system.h"
#include "world/walk_controller.h"

using namespace openusm::world::combat;
using openusm::retail_hash;

namespace {

bool near(float a, float b, float eps = 1.0e-4f) { return std::fabs(a - b) <= eps; }
bool near3(const Vec3& a, const Vec3& b, float eps = 1.0e-4f) {
    return near(a[0], b[0], eps) && near(a[1], b[1], eps) && near(a[2], b[2], eps);
}

CombatTargetInput air_punch(const Vec3& actor, const Vec3& target) {
    CombatTargetInput in;
    in.move_kind = 5;
    in.standoff_horizontal = 1.3f;
    in.standoff_vertical = 0.0f;
    in.actor_position = actor;
    in.has_target = true;
    in.target_position = target;
    return in;
}

}  // namespace

// ---------------------------------------------------------------------------
// combat_state destination.
// ---------------------------------------------------------------------------

OPENUSM_TEST(CombatMotion, reach_uses_strict_separate_horizontal_and_signed_vertical_tests) {
    auto in = air_punch({0,3,0},{0,1,4});
    in.move_kind = 4;
    in.standoff_horizontal = 4;
    in.standoff_vertical = 2;
    in.tolerance = 1;
    auto st = combat_state_activate(in.actor_position);
    const auto reachable = [&] { return update_combat_target(st,in).reachable; };
    CHECK(reachable());
    in.target_position[2] = 5;
    CHECK_FALSE(reachable());
    in.target_position[2] = 3;
    CHECK_FALSE(reachable());
    in.target_position = {0,2,4};
    CHECK_FALSE(reachable());
    in.target_position[1] = 5;  // same absolute separation, opposite direction
    CHECK_FALSE(reachable());
    in.move_kind = 6;
    in.anim_action_eta = 0.01f;
    CHECK(reachable());
    in.anim_action_eta = 0;
    CHECK_FALSE(reachable());
    in.move_kind = 8;
    CHECK(reachable());
}

OPENUSM_TEST(CombatMotion, tracking_loss_drift_and_time_are_distinct) {
    openusm::world::combo::ComboMove move;
    move.target_type = 0;
    move.results_field_78 = 2;
    CHECK_FALSE(freeze_tracking(move,true,2,1,0.25f));
    CHECK_FALSE(freeze_tracking(move,true,1.99f,2,0.25f));
    CHECK(freeze_tracking(move,true,2,1.01f,0.25f));
    for (int mode : {3,12,16}) {
        move.results_field_28 = mode;
        CHECK_FALSE(freeze_tracking(move,true,3,2,0.25f));
        CHECK(freeze_tracking(move,false,0,0,0.25f));
    }
    move.target_type = 4;
    CHECK_FALSE(freeze_tracking(move,false,3,2,0.25f));
}

OPENUSM_TEST(CombatMotion, destination_stands_off_horizontally_at_target_height) {
    // Hero 2.8 m above and 10 m behind the target: kind 5 homes in 3D to a
    // point 1.3 m short of the target, at the target's height.
    auto st = combat_state_activate({0.0f, 2.8f, 0.0f});
    const auto r = update_combat_target(st, air_punch({0.0f, 2.8f, 0.0f}, {0.0f, 0.0f, 10.0f}));
    CHECK(r.param_written);
    CHECK(r.destination.has_value());
    CHECK(near3(*r.destination, {0.0f, 0.0f, 8.7f}));
    CHECK(near3(r.target_param, {0.0f, 0.0f, 8.7f}));
    CHECK(near3(st.stored, {0.0f, 0.0f, 8.7f}));
}

OPENUSM_TEST(CombatMotion, vertical_standoff_points_toward_the_actor) {
    auto in = air_punch({0.0f, 0.0f, 0.0f}, {3.0f, 4.0f, 4.0f});
    in.standoff_horizontal = 1.0f;
    in.standoff_vertical = 0.5f;
    const Vec3 d = homing_destination(in.actor_position, in.target_position, in.target_forward, 1.0f, 0.5f);
    // h = (0.6, 0, 0.8); v = (0, 1, 0): target above the actor.
    CHECK(near3(d, {2.4f, 3.5f, 3.2f}));
    // Tiny height difference: v stays (0, dy, 0) unnormalized.
    const Vec3 flat = homing_destination({0.0f, 0.0f, 0.0f}, {0.0f, 0.0005f, 2.0f}, {0.0f, 0.0f, 1.0f}, 1.0f,
                                         10.0f);
    CHECK(near(flat[1], 0.0005f - 0.0005f * 10.0f, 1.0e-6f));
}

OPENUSM_TEST(CombatMotion, directly_overhead_uses_target_forward) {
    // |horizontal|^2 <= 1e-6: the target's forward axis is used as stored.
    const Vec3 d = homing_destination({0.0f, 5.0f, 0.0f}, {0.0005f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 2.0f, 0.0f);
    CHECK(near3(d, {0.0005f - 2.0f, 0.0f, 0.0f}));
}

OPENUSM_TEST(CombatMotion, kind_gates_and_kind4_height) {
    const Vec3 actor{0.0f, 3.0f, 0.0f}, target{0.0f, 0.0f, 10.0f};
    // Kind 4: stored destination keeps the target height; the param uses the
    // actor's own y.
    {
        auto st = combat_state_activate(actor);
        auto in = air_punch(actor, target);
        in.move_kind = 4;
        const auto r = update_combat_target(st, in);
        CHECK(near(st.stored[1], 0.0f));
        CHECK(near(r.target_param[1], 3.0f));
        CHECK(near(r.target_param[2], 8.7f));
    }
    // Kind 1: no params at all.
    {
        auto st = combat_state_activate(actor);
        auto in = air_punch(actor, target);
        in.move_kind = 1;
        const auto r = update_combat_target(st, in);
        CHECK_FALSE(r.param_written);
        CHECK_FALSE(r.destination.has_value());
    }
    // Kinds 0, 2, 3, 7, 8, 9: +0x68 unchanged (here the activate position).
    for (int kind : {0, 2, 3, 7, 8, 9}) {
        auto st = combat_state_activate(actor);
        auto in = air_punch(actor, target);
        in.move_kind = kind;
        const auto r = update_combat_target(st, in);
        CHECK(r.param_written);
        CHECK(near3(r.target_param, actor));
    }
    // Kind 6: only on the per-frame call and once ANIM_ACTION has passed.
    {
        auto st = combat_state_activate(actor);
        auto in = air_punch(actor, target);
        in.move_kind = 6;
        in.move_starting = true;
        CHECK_FALSE(update_combat_target(st, in).destination.has_value());
        in.move_starting = false;
        in.anim_action_eta = 0.2f;
        CHECK_FALSE(update_combat_target(st, in).destination.has_value());
        in.anim_action_eta = -0.1f;
        CHECK(update_combat_target(st, in).destination.has_value());
    }
    // No target: nothing computed.
    {
        auto st = combat_state_activate(actor);
        auto in = air_punch(actor, target);
        in.has_target = false;
        CHECK(near3(update_combat_target(st, in).target_param, actor));
    }
}

OPENUSM_TEST(CombatMotion, frozen_tracking_and_drift_accumulator) {
    const Vec3 actor{0.0f, 0.0f, 0.0f};
    auto st = combat_state_activate(actor);
    CHECK_EQ(st.drift, -1.0f);
    update_combat_target(st, air_punch(actor, {0.0f, 0.0f, 10.0f}));
    CHECK_EQ(st.drift, 1.0e-4f);
    update_combat_target(st, air_punch(actor, {0.0f, 0.0f, 12.0f}));
    CHECK(near(st.drift, 1.0e-4f + 2.0f));
    auto in = air_punch(actor, {0.0f, 0.0f, 20.0f});
    in.tracking_frozen = true;
    const auto r = update_combat_target(st, in);
    CHECK(r.destination.has_value());
    CHECK(near3(r.target_param, {0.0f, 0.0f, 10.7f}));  // the last stored one
}

OPENUSM_TEST(CombatMotion, facing_param_lags_one_frame_behind_to_target) {
    auto st = combat_state_activate({0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f});
    auto r = update_combat_target(st, air_punch({0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 10.0f}));
    CHECK(near3(r.facing_param, {1.0f, 0.0f, 0.0f}));     // the activate forward
    CHECK(near3(r.to_target_param, {0.0f, 0.0f, 1.0f}));
    r = update_combat_target(st, air_punch({0.0f, 0.0f, 0.0f}, {0.0f, 3.0f, 4.0f}));
    CHECK(near3(r.facing_param, {0.0f, 0.0f, 1.0f}));     // last frame's direction
    CHECK(near3(r.to_target_param, {0.0f, 0.6f, 0.8f}));  // full 3D unit vector
    // Kind 2 refreshes +0x5C but keeps +0x38.
    auto in = air_punch({0.0f, 0.0f, 0.0f}, {-2.0f, 0.0f, 0.0f});
    in.move_kind = 2;
    r = update_combat_target(st, in);
    CHECK(near3(r.facing_param, {0.0f, 0.0f, 1.0f}));
    CHECK(near3(r.to_target_param, {-1.0f, 0.0f, 0.0f}));
}

// ---------------------------------------------------------------------------
// combat_move_and_face.
// ---------------------------------------------------------------------------

OPENUSM_TEST(CombatMotion, initial_eta_signal_order_and_fallbacks) {
    CHECK_EQ(initial_eta(0.2f, 0.5f, 1.0f), 0.2f);
    CHECK_EQ(initial_eta(-1.0f, 0.3f, 1.0f), 0.3f);
    CHECK_EQ(initial_eta(-1.0f, -1.0f, 0.75f), 0.75f);
    CHECK_EQ(initial_eta(0.0f, 0.4f, 0.6f), 0.6f);  // ATTACK at 0 stops the search
    CHECK_EQ(initial_eta(-1.0f, -1.0f, 0.0f), kMinEta);
}

OPENUSM_TEST(CombatMotion, homes_linearly_and_arrives_exactly_on_the_signal) {
    const float dt = 1.0f / 30.0f;
    const Vec3 start{0.0f, 2.8f, 0.0f};
    const Vec3 dest{0.0f, 0.0f, 8.7f};
    auto m = activate_move_and_face(start, {0.0f, 0.0f, 1.0f}, {0.0f, 1.0f, 0.0f}, 0.3f);
    CHECK_EQ(m.movement_speed, -1.0f);
    CHECK(near(m.turn_rate, 4.0f * 3.14159274f));  // 720 deg/s (0x4A5D68)
    Vec3 pos = start;
    const float dist = std::sqrt(2.8f * 2.8f + 8.7f * 8.7f);
    int frames = 0, events = 0, event_frame = -1;
    for (; frames < 30; ++frames) {
        MoveAndFaceFrame f;
        f.dt = dt;
        f.target_param = dest;
        f.position = pos;
        f.animated_position = {pos[0], pos[1] + 0.05f, pos[2]};  // the clip's own motion
        const auto s = step_move_and_face(m, f);
        if (frames == 0) {
            CHECK(s.homing);
            // First homing frame latches |T-P|/eta * 1.5 + 5 and is not capped.
            CHECK(near(m.movement_speed, dist / 0.3f * 1.5f + 5.0f, 1.0e-3f));
            CHECK(near(std::sqrt(s.frame_delta[0] * s.frame_delta[0] + s.frame_delta[1] * s.frame_delta[1] +
                                 s.frame_delta[2] * s.frame_delta[2]),
                       dist * dt / 0.3f, 1.0e-4f));
        }
        if (s.dest_reached) {
            if (events++ == 0) event_frame = frames;
            CHECK(near3(s.position, dest, 1.0e-4f));
        }
        if (!s.homing) {
            CHECK(s.orientation_from_animation);
            CHECK(near3(s.position, f.animated_position));
            break;
        }
        pos = s.position;
    }
    std::printf("CombatMotion: arrival event at frame %d, homing frames %d\n", event_frame, frames);
    // Float eta may land a hair above 0 after the event frame; retail then
    // clamps it to dt and raises the event once more on a zero-length step.
    CHECK(events >= 1);
    CHECK(event_frame >= 8 && event_frame <= 10);
    CHECK(near3(pos, dest, 1.0e-4f));
}

OPENUSM_TEST(CombatMotion, missed_air_strikes_keep_height_live_and_resume_momentum_after_attack) {
    using namespace openusm::world;
    const std::vector<Triangle> empty;
    JumpProfile profile{};
    // ATTACK times of usmairattack1 and usmairkck. The post-signal root
    // delta is synthetic so the test can detect a lost or double step.
    const auto check_arc = [&](float eta, float launch, int hz) {
        const float dt = 1.0f/static_cast<float>(hz);
        WalkController body;
        body.grounded = false;
        body.profiled_jump = true;
        body.position = {0,30,0};
        body.momentum = {0,0,10};
        body.vertical_speed = launch;
        auto target = combat_state_activate(body.position,{0,0,1});
        auto move = activate_move_and_face(body.position,{0,0,1},{0,1,0},eta);
        CombatTargetInput input;
        input.move_kind = 4;
        input.dt = dt;
        for (int i=0; i<hz/2; ++i) {
            const bool preparing = move.eta > 0;
            const auto prior = body.position;
            body.step_air_strike(CollisionSurface(empty),profile,0.78f,preparing,dt);
            input.actor_position = body.position;
            const auto params = update_combat_target(target,input);
            MoveAndFaceFrame frame;
            frame.dt = dt;
            frame.position = body.position;
            frame.animated_position = body.position;
            frame.animated_position[0] += dt;
            frame.target_param = params.target_param;
            body.position = step_move_and_face(move,frame).position;
            CHECK(near(body.position[1],prior[1]+body.vertical_speed*dt));
            if (i == 0) CHECK((body.position[1] > prior[1]) == (launch > 0));
            CHECK(body.momentum[2] > 9.0f);
            CHECK(near(body.position[0],prior[0] + (preparing ? 0.0f : dt)));
            if (preparing) CHECK_EQ(body.position[2],0.0f);
            else CHECK(body.position[2] > prior[2]);
        }
        CHECK(body.position[2] > 0);
        CHECK(body.vertical_speed < -3);
    };
    for (const auto eta : {0.20f, 13.0f/30}) for (const auto hz : {30,60,120}) {
        check_arc(eta,-3,hz);
        check_arc(eta,12,hz);
    }
}

OPENUSM_TEST(CombatMotion, missed_air_strike_lands_during_windup_and_slides_against_walls) {
    using namespace openusm::world;
    std::vector<Triangle> scene;
    append_box_surface(scene,{0,-0.5f,0},{{{20,0,0},{0,0.5f,0},{0,0,20}}});
    append_box_surface(scene,{0,5,3},{{{20,0,0},{0,5,0},{0,0,0.5f}}});
    JumpProfile profile{};
    for (bool preparing : {true,false}) {
        WalkController body;
        body.grounded = false;
        body.air_jump_available = false;
        body.position = {0,3,0};
        body.momentum = {0,0,20};
        body.vertical_speed = -1;
        for (int i=0; i<120; ++i)
            body.step_air_strike(CollisionSurface(scene),profile,0.78f,preparing,1.0f/120);
        CHECK(body.grounded);
        CHECK(body.air_jump_available);
        CHECK(near(body.position[1],0.0f));
        CHECK(near(body.position[2],preparing ? 0.0f : 2.0f,0.03f));
        CHECK(near3(body.momentum,{}));
        CHECK_EQ(body.vertical_speed,0.0f);
    }
}

OPENUSM_TEST(CombatMotion, eta_below_dt_arrives_in_one_frame) {
    auto m = activate_move_and_face({0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 1.0f, 0.0f}, 0.01f);
    MoveAndFaceFrame f;
    f.target_param = Vec3{0.0f, 0.0f, 3.0f};
    const auto s = step_move_and_face(m, f);
    CHECK(near3(s.position, {0.0f, 0.0f, 3.0f}));
    CHECK(s.dest_reached);
    CHECK_EQ(m.eta, 0.0f);
}

OPENUSM_TEST(CombatMotion, speed_cap_reset_and_stay) {
    const float dt = 0.1f;
    // Positive movement_speed caps the step.
    float speed = 2.0f;
    Vec3 p = move_toward_target({0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 10.0f}, dt, 0.5f, speed);
    CHECK(near3(p, {0.0f, 0.0f, 0.2f}));
    // Needed speed under the cap: uncapped.
    p = move_toward_target({0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, dt, 0.1f, speed);
    CHECK(near3(p, {0.0f, 0.0f, 0.1f}));
    // Zero (or any non -1 value <= 0) resets to -1 without capping.
    speed = 0.0f;
    p = move_toward_target({0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 10.0f}, dt, 0.5f, speed);
    CHECK_EQ(speed, -1.0f);
    CHECK(near3(p, {0.0f, 0.0f, 5.0f}));
    // Target equal to the position: no motion and no latch.
    speed = -1.0f;
    p = move_toward_target({1.0f, 2.0f, 3.0f}, {1.0f, 2.0f, 3.0f}, dt, 0.5f, speed);
    CHECK(near3(p, {1.0f, 2.0f, 3.0f}));
    CHECK_EQ(speed, -1.0f);
}

OPENUSM_TEST(CombatMotion, turn_rate_cap_and_dead_zone) {
    const float dt = 1.0f / 30.0f;
    const float rate = kDefaultTurnRateDegrees * kDegreesToRadians;
    // Desired dir = -x: a quarter turn; with f = 1 the 720 deg/s cap binds.
    float a = turn_toward({0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {1.0f, 0.0f, 0.0f}, {-1.0f, 0.0f, 0.0f}, dt, 1.0f,
                          rate);
    CHECK(near(a, rate * dt, 1.0e-6f));
    // The other side: negative.
    a = turn_toward({0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {1.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, dt, 1.0f, rate);
    CHECK(near(a, -rate * dt, 1.0e-6f));
    // Small fraction under the cap: angle * f.
    a = turn_toward({0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {1.0f, 0.0f, 0.0f}, {-1.0f, 0.0f, 1.0f}, dt, 0.05f,
                    rate);
    CHECK(near(a, 0.785398f * 0.05f, 1.0e-5f));
    // Inside the 0.01 rad dead zone: no turn.
    a = turn_toward({0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {1.0f, 0.0f, 0.0f}, {-0.005f, 0.0f, 1.0f}, dt, 1.0f,
                    rate);
    CHECK_EQ(a, 0.0f);
    // Desired dir parallel to up: no turn.
    a = turn_toward({0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, dt, 1.0f, rate);
    CHECK_EQ(a, 0.0f);
    // The stepped forward turns toward the desired direction.
    auto m = activate_move_and_face({0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 1.0f, 0.0f}, 0.3f);
    MoveAndFaceFrame f;
    f.desired_dir_param = Vec3{-1.0f, 0.0f, 0.0f};
    const auto s = step_move_and_face(m, f);
    CHECK(s.forward[0] < 0.0f);
}

OPENUSM_TEST(CombatMotion, retail_atan2_guards) {
    CHECK(near(retail_atan2(1.0f, 1.0f), 0.785398f));
    CHECK(near(retail_atan2(1.0f, 0.0005f), 1.5707964f));
    CHECK(near(retail_atan2(-1.0f, 0.0f), -1.5707964f));
    CHECK_EQ(retail_atan2(0.0005f, 0.0005f), 0.0f);
}

// ---------------------------------------------------------------------------
// Corpus.
// ---------------------------------------------------------------------------

namespace {

std::optional<std::vector<std::uint8_t>> read_pack(const char* root, const char* pack) {
    auto bytes = openusm::fs::read_file(std::string(root) + "/" + pack);
    if (!bytes) return std::nullopt;
    return std::move(*bytes);
}

}  // namespace

OPENUSM_TEST(CombatMotionCorpus, spidey_air_punch_is_a_kind5_homing_move) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for combat motion evidence");
    const auto bytes = read_pack(root, "ULTIMATE_SPIDERMAN.PCPACK");
    CHECK_MSG(bytes.has_value(), "ULTIMATE_SPIDERMAN.PCPACK");
    const auto dir = openusm::format::parse_pcpack_directory(bytes->data(), bytes->size());
    CHECK_OK(dir, "directory");
    std::optional<openusm::world::combo::ComboTable> table;
    for (const auto& row : dir->generic_entries) {
        if (row.name_hash != retail_hash("Spidey") || row.key_type != 56 || row.payload_size == 0) continue;
        const auto view = openusm::format::pcpack_payload_view(bytes->data(), bytes->size(), row);
        if (!view) continue;
        const auto ai = openusm::format::parse_base_ai(view->data, view->size);
        if (!ai || !ai->combo) continue;
        auto t = openusm::world::combo::decode_combo_table(view->data, view->size, *ai->combo);
        if (t) table = std::move(*t);
    }
    CHECK_MSG(table.has_value(), "Spidey BASE_AI combo table");
    CHECK(table->moves.size() > 20);
    const auto& move = table->moves[20];
    CHECK_EQ(move.category_hash, retail_hash("Air_Punch"));
    CHECK_EQ(move.results_field_2c, 5);
    CHECK_EQ(move.results_field_30, 1.3f);
    CHECK_EQ(move.results_field_34, 0.0f);
    CHECK_EQ(move.results_field_78, 5.0f);
    CHECK_EQ(move.range_horizontal_max, 20.0f);
    CHECK_EQ(move.range_vertical_max, 15.0f);
    // Census over the table: which kinds home (4/5/6).
    int homing = 0;
    for (const auto& m : table->moves) homing += (m.results_field_2c >= 4 && m.results_field_2c <= 6) ? 1 : 0;
    std::printf("Spidey combo: %zu moves, %d with kind 4/5/6\n", table->moves.size(), homing);
    const auto in = target_input_for(move);
    CHECK_EQ(in.move_kind, 5);
    CHECK_EQ(in.standoff_horizontal, 1.3f);
}

OPENUSM_TEST(CombatMotionCorpus, spidey_air_attacks_use_combat_move_and_face) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for combat motion evidence");
    const auto bytes = read_pack(root, "ULTIMATE_SPIDERMAN.PCPACK");
    CHECK_MSG(bytes.has_value(), "ULTIMATE_SPIDERMAN.PCPACK");
    const auto dir = openusm::format::parse_pcpack_directory(bytes->data(), bytes->size());
    CHECK_OK(dir, "directory");
    using namespace openusm::world::als;
    std::size_t checked = 0;
    for (const auto& row : dir->generic_entries) {
        if (row.key_type != kAlsKeyType || row.name_hash != 0x1189AB87u || row.payload_size == 0) continue;
        const auto view = openusm::format::pcpack_payload_view(bytes->data(), bytes->size(), row);
        if (!view) continue;
        const auto r = parse_als(view->data, view->size);
        CHECK_OK(r, "Spider-Man ALS");
        CHECK(r->base.has_value());
        for (const char* name : {"AirPunchFast", "AirPunch2Fast", "AirPunchNoTarget",
                                 "AirKickFast", "AirKick2Fast", "AirKickNoTarget"}) {
            bool found = false;
            for (const auto& s : r->base->states) {
                if (s.id != retail_hash(name)) continue;
                found = true;
                CHECK_EQ(s.base_layer_field_54, kCombatMoveAndFaceClass);
                CHECK_FALSE(s.params.has_value());  // movement_speed / turn_rate defaults
                ++checked;
            }
            CHECK_MSG(found, name);
        }
        for (const auto& c : r->base->categories) {
            if (c.id == retail_hash("Air_Punch")) CHECK_FALSE(c.params.has_value());
        }
    }
    CHECK_EQ(checked, std::size_t{6});
}

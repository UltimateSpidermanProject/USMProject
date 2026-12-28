#include "world/combat_motion.h"

#include <cmath>
#include <cstring>

namespace openusm::world::combat {
namespace {

float dot(const Vec3& a, const Vec3& b) noexcept { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

// PC 0x4016C0: in-place normalize, skipped when |v|^2 <= 1e-10 (0x86F854).
void normalize(Vec3& v) noexcept {
    const float l2 = v[0] * v[0] + v[1] * v[1] + v[2] * v[2];
    if (!(l2 > 1.0e-10f)) return;
    const float inv = 1.0f / std::sqrt(l2);
    v[0] *= inv;
    v[1] *= inv;
    v[2] *= inv;
}

// v - u * (u . v)
Vec3 reject(const Vec3& v, const Vec3& u) noexcept {
    const float d = dot(u, v);
    return {v[0] - u[0] * d, v[1] - u[1] * d, v[2] - u[2] * d};
}

bool is_exactly(float value, std::uint32_t bits) noexcept {
    std::uint32_t b = 0;
    std::memcpy(&b, &value, sizeof b);
    return b == bits;
}

constexpr float kHorizontalEpsSq = 9.99999997e-07f;  // 0x87E6F8
constexpr float kAtanGuard = 0.001f;                 // 0x87E67C
constexpr float kHalfPi = 1.57079637f;               // 0x91F4D8

}  // namespace

// ---------------------------------------------------------------------------
// combat_state
// ---------------------------------------------------------------------------

CombatTargetState bounce_activate(const Vec3& stick, const Vec3& point, const Vec3& normal) noexcept {
    auto s = combat_state_activate(point, stick);
    s.facing = normal;  // 0x4571E2
    return s;
}

CombatTargetState combat_state_activate(const Vec3& actor_position, const Vec3& stick) noexcept {
    CombatTargetState s;
    s.facing = stick;     // 0x456D94 (+0x38)
    s.to_target = stick;  // 0x456DD9 (+0x5C = +0x38)
    s.stored = actor_position;    // 0x456E02
    s.drift = -1.0f;              // 0x456E13
    return s;
}

Vec3 homing_destination(const Vec3& actor_position, const Vec3& target_position, const Vec3& target_forward,
                        float standoff_horizontal, float standoff_vertical) noexcept {
    // 0x447A9F: d = target - actor.
    const float dx = target_position[0] - actor_position[0];
    const float dy = target_position[1] - actor_position[1];
    const float dz = target_position[2] - actor_position[2];
    // 0x447AE9: horizontal direction, y zeroed; normalized when its squared
    // length exceeds 1e-6, else the target's forward axis as stored (0x447B4B).
    Vec3 h{dx, 0.0f, dz};
    if (dx * dx + dz * dz > kHorizontalEpsSq) {
        normalize(h);
    } else {
        h = target_forward;
    }
    // 0x447B65: vertical direction (0, dy, 0), normalized when dy^2 > 1e-6.
    Vec3 v{0.0f, dy, 0.0f};
    if (dy * dy > kHorizontalEpsSq) normalize(v);
    // 0x447CC2..0x447D52: target - h * field_30 - v * field_34.
    Vec3 out;
    out[0] = (target_position[0] - h[0] * standoff_horizontal) - v[0] * standoff_vertical;
    out[1] = (target_position[1] - h[1] * standoff_horizontal) - v[1] * standoff_vertical;
    out[2] = (target_position[2] - h[2] * standoff_horizontal) - v[2] * standoff_vertical;
    return out;
}

bool freeze_tracking(const combo::ComboMove& move, bool has_target, float drift,
                     float elapsed, float world_step) noexcept {
    if (move.target_type == 4) return false;  // 0x468A1B
    if (!has_target) return true;             // 0x468A3F -> 0x468D0E
    const auto mode = move.results_field_28;
    if ((mode >= 3 && mode <= 12) || mode == 16) return false;  // 0x468C39
    // 0x468ADC subtracts world+0x168 from controller slot +0x38.
    // 0x468C4C..99 compares the previous drift and 3 * step (0x87EBC4).
    return drift >= move.results_field_78 && 3.0f * world_step < elapsed - world_step;
}

bool target_reachable(const CombatTargetInput& in) noexcept {
    const auto kind = in.move_kind;
    if (in.has_target && kind >= 4 && kind <= 7 && !(kind == 6 && in.anim_action_eta > 0.0f)) {
        // 0x4479BB..0x447A4A and 0x48A6D0: both comparisons are strict.
        // The signed vertical difference is actor minus target, before fabs.
        const auto dx = in.actor_position[0] - in.target_position[0];
        const auto dz = in.actor_position[2] - in.target_position[2];
        const auto dy = in.actor_position[1] - in.target_position[1];
        return std::fabs(std::sqrt(dx*dx + dz*dz) - in.standoff_horizontal) < in.tolerance &&
               std::fabs(dy - in.standoff_vertical) < in.tolerance;
    }
    return true;
}

CombatTargetResult update_combat_target(CombatTargetState& state, const CombatTargetInput& in) noexcept {
    CombatTargetResult r;
    const std::int32_t kind = in.move_kind;
    r.reachable = target_reachable(in);
    // Jump table 0x447F98: kinds 4 and 5 compute; kind 6 only when the
    // ANIM_ACTION eta is <= 0 and this is the per-frame call (0x447C9E).
    bool compute = false;
    if (in.has_target) {
        if (kind == 4 || kind == 5) {
            compute = true;
        } else if (kind == 6) {
            compute = !(in.anim_action_eta > 0.0f) && !in.move_starting;
        }
    }
    // Direction cases 0x447DB3 (3, 8 and 4/5/6 after the destination) and
    // 0x447DCD (2). Kinds 0, 1, 7 and a failed kind-6 gate skip them.
    const bool directions = in.has_target && (kind == 2 || kind == 3 || kind == 8 || compute);
    if (directions && !in.tracking_frozen) {
        Vec3 to{in.target_position[0] - in.actor_position[0], in.target_position[1] - in.actor_position[1],
                in.target_position[2] - in.actor_position[2]};
        normalize(to);  // 0x447DEF
        if (kind != 2) state.facing = state.to_target;  // 0x447DB3 -> +0x38
        state.to_target = to;                           // 0x447E65 -> +0x5C
    }
    if (kind == 9) {  // 0x447BAB..0x447C85, stored with or without a target (0x447E21)
        for (std::size_t k = 0; k < 3; ++k) state.facing[k] += in.stick[k] * in.guide_speed * in.dt;
        normalize(state.facing);
    }
    if (compute) {
        const Vec3 dest = homing_destination(in.actor_position, in.target_position, in.target_forward,
                                             in.standoff_horizontal, in.standoff_vertical);
        r.destination = dest;
        // 0x447D5A: drift accumulator. Negative -> 1e-4; else += |dest - stored|.
        if (state.drift < 0.0f) {
            state.drift = 1.0e-4f;
        } else {
            const float ex = dest[0] - state.stored[0];
            const float ey = dest[1] - state.stored[1];
            const float ez = dest[2] - state.stored[2];
            state.drift += std::sqrt(ex * ex + ey * ey + ez * ez);
        }
        // 0x447E07..0x447E25: stored when a target exists and +0xFA is clear,
        // or for kind 9 (which never computes, so it stores the old value).
        if (!in.tracking_frozen) state.stored = dest;
    }
    // 0x447E86..0x447EFF: the param comes from +0x68; kind 4 uses the actor's
    // own y (0x447EAA); kind 1 writes nothing (0x447EB2).
    r.param_written = kind != 1;
    r.facing_param = state.facing;
    r.to_target_param = state.to_target;
    r.target_param = state.stored;
    if (kind == 4) r.target_param[1] = in.actor_position[1];
    return r;
}

CombatTargetInput target_input_for(const combo::ComboMove& move) noexcept {
    CombatTargetInput in;
    in.move_kind = move.results_field_2c;
    in.standoff_horizontal = move.results_field_30;
    in.standoff_vertical = move.results_field_34;
    in.tolerance = move.results_field_78;
    return in;
}

// ---------------------------------------------------------------------------
// combat_move_and_face
// ---------------------------------------------------------------------------

float initial_eta(float attack_eta, float anim_action_eta, float clip_time_left) noexcept {
    // 0x496C70 loop over {ATTACK, ANIM_ACTION}: stop at the first >= 0.
    float eta = !(attack_eta < 0.0f) ? attack_eta : anim_action_eta;
    // 0x496CA2: not > 0 -> clip duration minus current time (0x496D90).
    if (!(eta > 0.0f)) eta = clip_time_left;
    // 0x496DE6: below 1e-4 -> 1e-4.
    if (eta < kMinEta) eta = kMinEta;
    return eta;
}

MoveAndFace activate_move_and_face(const Vec3& actor_position, const Vec3& actor_forward, const Vec3& actor_up,
                                   float eta, const MoveAndFaceParams& params) noexcept {
    MoveAndFace m;
    m.target = actor_position;   // 0x4A5C8B (+0x20)
    m.desired_dir = actor_forward;  // 0x4A5CBA (+0x2C, row +0x20)
    m.up = actor_up;             // 0x4A5CE7 (+0x38, row +0x10)
    m.movement_speed = params.movement_speed;                          // 0x4A5DD7
    m.turn_rate = params.turn_rate_degrees * kDegreesToRadians;        // 0x4A5D7B
    m.eta = eta;
    return m;
}

float retail_atan2(float y, float x) noexcept {
    if (!(std::fabs(x) < kAtanGuard)) return std::atan2(y, x);  // fpatan
    if (!(std::fabs(y) < kAtanGuard)) return y > 0.0f ? kHalfPi : -kHalfPi;
    return 0.0f;
}

Vec3 move_toward_target(const Vec3& position, const Vec3& target, float dt, float f,
                        float& movement_speed) noexcept {
    // 0x496ED1: target equal to the position on every axis -> stay.
    if (target[0] == position[0] && target[1] == position[1] && target[2] == position[2]) return position;
    Vec3 d{target[0] - position[0], target[1] - position[1], target[2] - position[2]};
    const float len = std::sqrt(d[2] * d[2] + d[1] * d[1] + d[0] * d[0]);
    if (len > 0.0f) {
        const float inv = 1.0f / len;  // 0x86F840 = 1.0
        d[0] *= inv;
        d[1] *= inv;
        d[2] *= inv;
    }
    float step = len * f;  // 0x496F82
    if (movement_speed > 0.0f) {
        // 0x496F96: cap at movement_speed * dt.
        if (step / dt > movement_speed) step = dt * movement_speed;
    } else if (is_exactly(movement_speed, 0xBF800000u)) {
        // 0x496FBD: latch on the first homing frame; this frame is not capped.
        movement_speed = std::fabs(step / dt) * kSpeedLatchScale + kSpeedLatchBias;
    } else {
        movement_speed = -1.0f;  // 0x496FD6
    }
    return {d[0] * step + position[0], d[1] * step + position[1], d[2] * step + position[2]};
}

float turn_toward(const Vec3& up_in, const Vec3& forward, const Vec3& x_axis, const Vec3& desired_dir, float dt,
                  float f, float turn_rate) noexcept {
    Vec3 up = up_in;
    normalize(up);  // 0x4AA25D (guard 1e-10)
    Vec3 d = reject(desired_dir, up);
    if (!(dot(d, d) > 1.0e-4f)) return 0.0f;  // 0x4AA382
    normalize(d);
    Vec3 fw = reject(forward, up);
    if (!(dot(fw, fw) > 1.0e-4f)) return 0.0f;  // 0x4AA410
    normalize(fw);
    Vec3 side = reject({-x_axis[0], -x_axis[1], -x_axis[2]}, up);  // 0x4AA2DD: negated x axis
    normalize(side);
    float angle = retail_atan2(dot(d, side), dot(d, fw));  // 0x4AA4D1
    if (!(angle > kTurnDeadZone) && !(angle < -kTurnDeadZone)) return 0.0f;
    angle *= f;  // 0x4AA4F7
    if (turn_rate > 0.0f) {
        const float rate = angle / dt;
        if (std::fabs(rate) > turn_rate) {
            angle = dt * turn_rate;
            if (!(rate > 0.0f) && rate != 0.0f) angle = -angle;  // 0x4AA53D
        }
    }
    return angle;
}

MoveAndFaceStep step_move_and_face(MoveAndFace& m, const MoveAndFaceFrame& fr) noexcept {
    MoveAndFaceStep s;
    // 0x496E60 -> 0x4A5A90 / 0x4A5B00 / 0x4A5B70: refresh cached params.
    if (fr.target_param) m.target = *fr.target_param;
    if (fr.desired_dir_param) m.desired_dir = *fr.desired_dir_param;
    if (fr.up_param) m.up = *fr.up_param;
    // 0x497390: 0 < eta < dt -> eta = dt (arrive this frame).
    if (m.eta > 0.0f && m.eta < fr.dt) m.eta = fr.dt;
    // 0x4970E0 / 0x497240: mode +0x4C / +0x50 (1) while eta > 0, else +0x54 /
    // +0x58 (2, the clip).
    s.homing = !(m.eta <= 0.0f);
    s.forward = fr.forward;
    if (s.homing) {
        const float f = fr.dt / m.eta;  // 0x497041, 0x4971B1
        s.position = move_toward_target(fr.position, m.target, fr.dt, f, m.movement_speed);
        s.turn_angle = turn_toward(m.up, fr.forward, fr.x_axis, m.desired_dir, fr.dt, f, m.turn_rate);
        if (s.turn_angle != 0.0f) {
            Vec3 up = m.up;
            normalize(up);
            Vec3 fw = reject(fr.forward, up);
            normalize(fw);
            Vec3 side = reject({-fr.x_axis[0], -fr.x_axis[1], -fr.x_axis[2]}, up);
            normalize(side);
            const float c = std::cos(s.turn_angle), sn = std::sin(s.turn_angle);
            s.forward = {fw[0] * c + side[0] * sn, fw[1] * c + side[1] * sn, fw[2] * c + side[2] * sn};
        }
    } else {
        s.position = fr.animated_position;
        s.orientation_from_animation = true;
    }
    s.frame_delta = {s.position[0] - fr.position[0], s.position[1] - fr.position[1],
                     s.position[2] - fr.position[2]};
    m.eta -= fr.dt;  // 0x4973C0
    s.dest_reached = std::fabs(m.eta) < kMinEta;  // 0x49AC40 (1e-4 at 0x8711FC)
    return s;
}

}  // namespace openusm::world::combat

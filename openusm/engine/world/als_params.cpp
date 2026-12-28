#include "world/als_params.h"

#include <cmath>
#include <utility>

#include "core/retail_string_hash.h"

namespace openusm::world::als_params {

namespace {

constexpr float kRadToDeg = 57.2957763671875f;   // 0x87E734
constexpr float kDegToRad = 0.01745329238474369f;  // 0x870F14
constexpr float kTwoPi = 6.2831854820251465f;    // 0x91F844
constexpr float kHalfPi = 1.5707963705062866f;   // 0x91F4D8 / 0x937D84
constexpr float kQuarterPi = 0.7853981852531433f;  // 0x882080

constexpr std::uint32_t hash(const char* s) {
    std::size_t n = 0;
    while (s[n] != '\0') ++n;
    return retail_hash_bytes(s, n);
}

// Category names: string_hash globals resolved from their initialisers.
constexpr std::uint32_t kIdleWalkRun = hash("Idle_Walk_Run");   // 0x96C1E8 / 0x87EB2C
constexpr std::uint32_t kJumpLand = hash("Jump_Land");          // 0x96C41C
constexpr std::uint32_t kJumpLaunch = hash("Jump_Launch");      // 0x9583A0
constexpr std::uint32_t kJumpInAir = hash("Jump_In_Air");       // 0x95848C
constexpr std::uint32_t kJumpDouble = hash("Jump_Double");      // 0x95883C
constexpr std::uint32_t kJumpOffWall = hash("Jump_Off_Wall");   // 0x9584B4
constexpr std::uint32_t kJumpOffWallFly = hash("Jump_Off_Wall_Fly");        // 0x9584A4
constexpr std::uint32_t kJumpOffCeilingFly = hash("Jump_Off_Ceiling_Fly");  // 0x958734
constexpr std::uint32_t kJumpRelease = hash("Jump_Release");    // 0x958490
constexpr std::uint32_t kJumpToSwing = hash("Jump_To_Swing");   // 0x958414
constexpr std::uint32_t kJumpFromSwing = hash("Jump_From_Swing");  // 0x958CC8
constexpr std::uint32_t kSuperJumpLaunch = hash("Super_Jump_Launch");            // 0x958810
constexpr std::uint32_t kSuperWallJumpLaunch = hash("Super_Wall_Jump_Launch");   // 0x9584D0
constexpr std::uint32_t kInstantSuperWallJumpLaunch =
    hash("Instant_Super_Wall_Jump_Launch");                                       // 0x9587C4
constexpr std::uint32_t kJumpDiveFall = hash("Jump_Dive_Fall");  // 0x9585B0
constexpr std::uint32_t kJumpLaunchState = hash("JumpLaunch");   // 0x95889C (a state id)

float dot(const Vec3& a, const Vec3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Vec3 sub(const Vec3& a, const Vec3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
Vec3 scale(const Vec3& a, float s) { return {a[0] * s, a[1] * s, a[2] * s}; }
Vec3 neg(const Vec3& a) { return {-a[0], -a[1], -a[2]}; }
float length(const Vec3& a) { return std::sqrt(dot(a, a)); }  // 0x401690
// 0x401870: out = cross(a, b).
Vec3 cross(const Vec3& a, const Vec3& b) {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
// 0x4016C0: in place; left unchanged when |v|^2 <= 1e-10 (0x86F854).
Vec3 normalized(Vec3 v) {
    const float l2 = dot(v, v);
    if (l2 > 1e-10f) v = scale(v, 1.0f / std::sqrt(l2));
    return v;
}

// 0x48A720: atan2 with a 0.001 dead zone on the x argument.
float guarded_atan2(float y, float x) {
    if (std::fabs(x) < 0.001f) {
        if (std::fabs(y) < 0.001f) return 0.0f;
        return y > 0.0f ? kHalfPi : -kHalfPi;
    }
    return std::atan2(y, x);
}

// 0x4937C0(z, x, v): heading of v relative to the actor, degrees in
// (-180, 180]: atan2(x.v, z.v), wrapped through floor to [0, 2pi), then
// minus 360 above 180.
float heading_deg(const Vec3& z, const Vec3& x, const Vec3& v) {
    const float a = guarded_atan2(dot(x, v), dot(z, v));
    const float t = a / kTwoPi;
    float d = (t - std::floor(t)) * kTwoPi * kRadToDeg;
    if (d > 180.0f) d -= 360.0f;
    return d;
}

// 0x4CCA80 (via 0x4D0320 with po rows x, z): signed angle (radians) from a
// to b in the actor's xz plane, a2 = (-(x.a), z.a). 0x5038D0 computes
// atan2(first, second) through an asin approximation (0x4ADC40); std::atan2
// is used here (INFERENCE for the exact bits; sign and quadrant VERIFIED).
float xz_angle_rad(const Vec3& x, const Vec3& z, const Vec3& a, const Vec3& b) {
    const float xa = dot(x, a), za = dot(z, a), xb = dot(x, b), zb = dot(z, b);
    const float crs = xa * zb - xb * za;
    const float dt = xa * xb + za * zb;
    if (std::fabs(crs) + std::fabs(dt) == 0.0f) return 0.0f;
    return std::atan2(crs, dt);
}

}  // namespace

// ---------------------------------------------------------------------------
// Internal parameters (0x49CFD0, table 0x49DEBC)
// ---------------------------------------------------------------------------
std::optional<float> internal_param(std::uint32_t id, const InternalInputs& in,
                                    const ExternalReader& external) {
    const auto ext = [&](std::uint32_t i) { return external ? external(i) : 0.0f; };
    // get_vector_param (0x49FBC0).
    const auto vec = [&](std::uint32_t i) -> Vec3 {
        if (i < 91) return {ext(i), ext(i + 1), ext(i + 2)};
        if (i >= 108 && i <= 110) return in.y_axis;
        if (i >= 111 && i <= 113) return in.x_axis;
        if (i >= 115 && i <= 117) return in.z_axis;
        return {0, 0, 0};  // 114 and others: zero vector (0x49FCDD)
    };
    const ClipClock& c = in.clip;
    // Player phase is stored unwrapped (player+0x18); time = phase * duration.
    const float phase = c.duration > 0.0f ? c.time / c.duration : 0.0f;
    // vfunc+0x30 (0x497E50): looping -> frac(phase) * duration (truncation
    // through _ftol); otherwise vfunc+0x38 clamped to the duration.
    const auto cycle_time = [&]() {
        if (c.looping) return (phase - std::trunc(phase)) * c.duration;
        const float t = phase * c.duration;
        return t > c.duration ? c.duration : t;
    };

    switch (id) {
        case kClipElapsed:  // 0x49DA4E -> 0x4AD1F0 vfunc+0x38 (0x497EF0)
            return c.valid ? phase * c.duration : 0.0f;
        case kClipCycleTime:  // 0x49DAA1 -> vfunc+0x30
            return c.valid ? cycle_time() : 0.0f;
        case kClipPhase:  // 0x49DAF4 -> vfunc+0x40 (0x497F20)
            return c.valid ? phase : 0.0f;
        case kClipCycleNorm:  // 0x49DB47: vfunc+0x30 / anim duration (0x4AF1A0)
            return c.valid && c.duration != 0.0f ? cycle_time() / c.duration : 0.0f;

        case kTurnAngle: {  // 0x49D16F
            // Param 27 projected off the actor's y axis, normalised; angle to
            // the z axis, negative unless (z x p).y_axis > 0.
            const Vec3 z = vec(115), d = vec(27), y = vec(108);
            const Vec3 p = normalized(sub(d, scale(y, dot(d, y))));
            const Vec3 zp = cross(z, p);
            float a = std::atan2(length(zp), dot(z, p));
            if (!(dot(zp, y) > 0.0f)) a = -a;
            return a * kRadToDeg;
        }
        case kSurfaceTilt: {  // 0x49D352: asin(|n36 x y|) in degrees
            const Vec3 y = normalized(vec(108)), s = normalized(vec(36));
            return std::asin(length(cross(s, y))) * kRadToDeg;
        }
        case kSurfaceTiltSigned: {  // 0x49D3C1: 96, negated unless p36 . z > 0
            const float a = *internal_param(kSurfaceTilt, in, external) * kDegToRad;
            const float d = dot(vec(36), vec(115));
            return (d > 0.0f ? a : -a) * kRadToDeg;
        }
        case kHeadingParam58:   // 0x49DD69: push 0x3A
        case kHeadingParam58b:  // 0x49DDAF: same computation
            return heading_deg(in.z_axis, in.x_axis, vec(58));
        case kCameraAngle: {  // 0x49D0CB: 0 without a view camera
            if (!in.camera_z) return 0.0f;
            return xz_angle_rad(in.x_axis, in.z_axis, in.z_axis, *in.camera_z) * kRadToDeg;
        }
        case kPosX: return in.position[0];  // 0x49D859
        case kPosY: return in.position[1];  // 0x49D876
        case kPosYAgain: return in.position[1];  // 0x49D894 reads +4 again (retail)
        case 108: return in.y_axis[0];
        case 109: return in.y_axis[1];
        case 110: return in.y_axis[2];
        case 111: return in.x_axis[0];
        case 112: return in.x_axis[1];
        case 113: return in.x_axis[2];
        case kDesiredPitch: {  // 0x49D2B1: 90 - acos(y . n27) when |dot| >= 1e-4
            const float d = dot(normalized(vec(108)), normalized(vec(27)));
            if (!(std::fabs(d) >= 0.0001f)) return 0.0f;
            return 90.0f - std::acos(d) * kRadToDeg;
        }
        case 115: return in.z_axis[0];
        case 116: return in.z_axis[1];
        case 117: return in.z_axis[2];
        case 118: return in.velocity[0];  // 0x49D9BF, 0x4CA0D0
        case 119: return in.velocity[1];
        case 120: return in.velocity[2];
        case kAltitude: {  // 0x49CFF2
            if (!in.has_physics) return 0.0f;
            return in.altitude == -10000.0f ? in.altitude_fallback : in.altitude;
        }
        case 123: return 0.0f;  // no table entry of its own: the default
        case kHeadingCombatDir:  // 0x49DBC1: -param55
            return heading_deg(in.z_axis, in.x_axis, neg(vec(55)));
        case kHeadingMoveDir:  // 0x49DBF9: param 30
            return heading_deg(in.z_axis, in.x_axis, vec(30));
        case kTargetDistance:  // 0x49DC3F: |param33 - position|
            return length(sub(vec(33), in.position));
        case kHeadingDesiredDir:  // 0x49DCAA: param 27
            return heading_deg(in.z_axis, in.x_axis, vec(27));
        case kHeadingQuadrant: {  // 0x49DCB1, bucketing internal 127
            const float v = *internal_param(kHeadingDesiredDir, in, external);
            if (v >= -45.0f && v < 45.0f) return 0.0f;
            if (v >= 45.0f && v < 135.0f) return 1.0f;
            if (v >= -135.0f && v < -45.0f) return 3.0f;
            return 2.0f;  // >= 135 or < -135
        }
        case kPhysicsFlag:  // 0x49D127
            return in.has_physics && in.physics_flag_129 ? 1.0f : 0.0f;
        default:
            return std::nullopt;  // 104 (machine), 98/99/100/122 UNKNOWN, out of range
    }
}

void bind_internal_params(als::AnimationLogicSystem& als, const InternalInputs* in) {
    als.internal_param = [&als, in](std::uint32_t id) -> std::optional<float> {
        if (in == nullptr) return std::nullopt;
        return internal_param(id, *in,
                              [&als](std::uint32_t i) { return als.base().get_param(als, i); });
    };
}

// ---------------------------------------------------------------------------
// Output plumbing
// ---------------------------------------------------------------------------
void add_param(FrameOutput& out, std::uint32_t id, float value) {
    out.params.push_back({id, value});
}

void add_param3(FrameOutput& out, std::uint32_t id, const Vec3& v) {
    for (std::uint32_t i = 0; i < 3; ++i) out.params.push_back({id + i, v[i]});
}

std::uint32_t current_category(const als::StateMachine& m) {
    return m.current_state() != nullptr ? m.current_state()->category : 0u;
}

void apply(const FrameOutput& out, als::StateMachine& layer0) {
    for (const auto& p : out.params) layer0.set_desired_param(p.id, p.value);
    for (const auto& r : out.requests) {
        if (r.force_state) {
            layer0.force_als_state(r.hash);
            continue;
        }
        // 0x689D80: without `force`, a request for the current category is dropped.
        if (!r.force && current_category(layer0) == r.hash) continue;
        layer0.request_category_transition(r.hash);
    }
}

// ---------------------------------------------------------------------------
// Writers
// ---------------------------------------------------------------------------
void hero_inode_frame(HeroInodeState& st, const HeroInodeInput& in, FrameOutput& out) {
    // 0x6A7A56..0x6A7A78: ground distance, 10 (0x937F6C) on a miss.
    st.ground_distance = in.ground_hit_y ? in.position_y - *in.ground_hit_y : 10.0f;
    // 0x6A7A80..0x6A7ACA: param 17.
    float hold = 0.0f;
    if (!in.swing_flag20 && in.swing_down) hold = in.swing_hold + 0.05f;
    // 0x6A7ACE..0x6A7AF3: idle timer.
    st.idle_time += in.dt;
    if (in.motion_force > 0.0001f) st.idle_time = 0.0f;
    add_param(out, kSwingButtonHold, hold);
    add_param(out, kIdleTime, st.idle_time);
    add_param(out, kGroundDistance, st.ground_distance);
}

void run_state_activate(const RunActivateInput& in, FrameOutput& out) {
    // 0x4585C1..0x458605: unless already in Jump_Land, when interruptable.
    if (in.current_category != kJumpLand && in.interruptable)
        out.requests.push_back({kIdleWalkRun, false, false});
    // 0x458658: list {24 = YVEC (0x91F4E8)}, set on layer 0 at 0x458681.
    add_param3(out, kUp, {0.0f, 1.0f, 0.0f});
}

void run_state_frame(RunState& st, const RunInput& in, FrameOutput& out) {
    // 0x4737B7..0x473845.
    const bool moving = in.loco_allow_walk_run && !in.stick_neutral;
    const float stick = std::sqrt(in.raw_stick_x * in.raw_stick_x + in.raw_stick_y * in.raw_stick_y);
    add_param(out, kSpeed, moving ? stick * 7.0f : 0.0f);

    // 0x4738A1..0x473917.
    const bool lock_on = in.lock_on_target && in.quick_target_valid;
    const bool strafe = lock_on && in.current_category == kIdleWalkRun;
    add_param(out, kLockOnStrafe, strafe ? 1.0f : 0.0f);
    // The facing logic below uses the flag AFTER the category test cleared it.

    Vec3 desired{}, move{};
    if (!moving) {
        // 0x473C2D: actor z, or (lock-on) the direction to the target with a
        // 0.3 (0x91F750) hysteresis on both positions.
        desired = in.actor_z;
        if (strafe) {
            Vec3 h = in.actor_position, t = in.target_position;
            if (length(sub(h, st.last_hero)) < 0.3f && length(sub(t, st.last_target)) < 0.3f) {
                h = st.last_hero;
                t = st.last_target;
            }
            desired = neg(normalized(sub(h, t)));
            st.last_hero = h;
            st.last_target = t;
        }
        move = desired;
    } else {
        // 0x473A72..0x473C28. The fence-hop adjustment of the stick
        // (0x4696B0) is not ported (UNKNOWN).
        const Vec3 stick_dir = normalized(in.world_stick);
        Vec3 move_dir = stick_dir;
        if (strafe) move_dir = neg(normalized(sub(in.actor_position, in.target_position)));
        if (in.action_10 > 0.8f && in.action_12 < 0.8f && in.action_13 < 0.8f) {
            desired = in.camera_z;
            move = in.camera_z;
        } else {
            desired = move_dir;
            move = stick_dir;
        }
    }
    add_param3(out, kDesiredDir, desired);
    add_param3(out, kMoveDir, move);
    add_param3(out, kUp, {0.0f, 1.0f, 0.0f});  // 0x473E04: YVEC
}

void jump_initiate(const JumpInitiateInput& in, FrameOutput& out) {
    using jump::JumpType;
    const auto req = [&](std::uint32_t h, bool force) { out.requests.push_back({h, force, false}); };
    switch (in.type) {  // table 0x45A46C
        case JumpType::Fall:        // 0x459E5F -> 0x45A3B3
        case JumpType::PoleSwing:   // 0x45A390
            req(kJumpInAir, false);
            break;
        case JumpType::Run:  // 0x459DF0
            req(kJumpLaunch, false);
            break;
        case JumpType::Double:
        case JumpType::DoubleIdle:  // 0x459E86
            req(kJumpDouble, false);
            break;
        case JumpType::OffWall:
        case JumpType::WallRelease:
        case JumpType::WallIdle:
        case JumpType::WallCrawl: {  // 0x459F94; phase two requests nothing
            if (in.phase_two) break;
            std::uint32_t h = kJumpOffWall;  // 0x45A130
            if (in.wall_probe_hit)
                h = in.ceiling_probe_hit ? kJumpOffCeilingFly : kJumpOffWallFly;
            if (in.type == JumpType::WallRelease && h != kJumpOffCeilingFly)
                h = kJumpRelease;  // 0x45A23C
            else if (in.loco_allow_super_jump)
                h = kJumpOffWallFly;  // 0x45A25A
            req(h, true);  // 0x45A266: a6 = 1
            break;
        }
        case JumpType::WallRun:  // 0x459EBF; phase one only
            if (!in.phase_two) req(kJumpOffWallFly, false);
            break;
        case JumpType::ToSwing:  // 0x45A322
            req(kJumpToSwing, false);
            break;
        case JumpType::SlowSwing:
        case JumpType::FastSwing:  // 0x45A35A
            req(kJumpFromSwing, false);
            break;
        case JumpType::GlassHouse:  // 0x45A3D9: als_inode 0x689D20
            out.requests.push_back({kJumpLaunchState, true, true});
            break;
        case JumpType::SuperJumpRun:  // 0x459B89; phase one only
            if (!in.phase_two) req(kSuperJumpLaunch, false);
            break;
        case JumpType::SuperJumpWallIdle:  // 0x459BEB
            req(kSuperJumpLaunch, false);
            break;
        case JumpType::SuperJumpWall:  // 0x459CF8; phase one only
            if (!in.phase_two) req(kSuperWallJumpLaunch, false);
            break;
        case JumpType::InstantSuperJumpWall:  // 0x459C24
            req(kInstantSuperWallJumpLaunch, false);
            break;
        case JumpType::ZipGround:   // 0x459E29
        case JumpType::ZipAir:      // 0x459E41
        case JumpType::FlyingStart:  // 0x45A3F7
            break;
    }
}

void jump_apply_jets(JumpState& st, const JumpJetsInput& in, FrameOutput& out) {
    using jump::JumpType;
    // 0x458A09..0x458A41: record the apex the first frame vy < 0.
    if (st.apex_y < -1000.0f && in.velocity[1] < 0.0f) st.apex_y = in.position_y;
    // 0x458A4C..0x458A7D.
    st.fall_distance = -1.0f;
    if (st.apex_y > in.position_y) st.fall_distance = st.apex_y - in.position_y;
    // 0x458A80..0x458A95.
    const float speed = in.stick_neutral ? 0.0f : 5.0f;
    // 0x458AA6..0x458B0C: 24 = -(physical_interface+0x74) when the jets run.
    if (in.jets_on) add_param3(out, kUp, neg(in.gravity_vec));
    add_param(out, kFallDistance, st.fall_distance);
    add_param(out, kSpeed, speed);
    // 0x458DF2..0x458F36 / 0x4593A4: param 27 only while the jets run.
    if (in.jets_on) {
        if (!in.stick_neutral) {
            // horizontal stick (y zeroed), normalised; actor z when ~zero.
            Vec3 d = normalized({in.world_stick[0], 0.0f, in.world_stick[2]});
            const bool wall = in.type == JumpType::OffWall || in.type == JumpType::WallIdle ||
                              in.type == JumpType::WallCrawl || in.type == JumpType::WallRun;
            if (wall) {
                // jump_state+0x34 (0x458E38): replaced by actor z when <= 1e-4.
                if (!(dot(d, d) > 0.0001f)) d = in.actor_z;
                d = normalized(d);
            } else if (!(dot(d, d) > 0.0001f)) {
                d = in.actor_z;  // 0x458EDD
            }
            add_param3(out, kDesiredDir, d);
        } else {
            add_param3(out, kDesiredDir, in.actor_z);  // 0x45939A: physics abs_po z
        }
    }
}

void jump_dive_fall(DiveFallState& st, const DiveFallInput& in, FrameOutput& out) {
    // 0x473EF6..0x473F3F.
    if (in.type != jump::JumpType::Fall || in.blocker_24_is_2 || st.requested) return;
    if (in.ground_within_15 || !in.has_dive_fall) return;
    st.requested = true;
    out.requests.push_back({kJumpDiveFall, false, false});
}

void jump_from_swing_params(const JumpFromSwingInput& in, FrameOutput& out) {
    // 0x44ADA0..0x44AF69: the length of (vx, max(vy*bias, 0), vz) rescaled
    // to |v| * vel_mul, measured in xz.
    const float len = length(in.velocity);
    Vec3 v{in.velocity[0], in.velocity[1] * in.y_bias, in.velocity[2]};
    if (v[1] < 0.0f) v[1] = 0.0f;
    v = scale(normalized(v), len * in.vel_mul);
    const float entry = std::sqrt(v[0] * v[0] + v[2] * v[2]);
    add_param(out, kSwingExitSpeed, entry);
    add_param(out, kSwingExitAngleA, in.swing_angle_8c * kRadToDeg);
    add_param(out, kSwingExitAngleB, in.swing_angle_90 * kRadToDeg);
}

void crawl_transition_params(const CrawlParamsRecord& r, FrameOutput& out) {
    add_param(out, kCrawlNotField4, r.field_4 ? 0.0f : 1.0f);
    add_param(out, kCrawlTransitionType, static_cast<float>(r.field_0));
    add_param(out, kCrawlField08, r.field_8);
    add_param(out, kCrawlField0C, r.field_c);
    add_param3(out, kCrawlVecA, r.field_10);
    add_param3(out, kCrawlVecB, r.field_1c);
    add_param(out, kCrawlField28, r.field_28);
}

float wall_run_side(const Vec3& x_axis, const Vec3& z_axis) {
    float a = -xz_angle_rad(x_axis, z_axis, {0.0f, 1.0f, 0.0f}, z_axis);
    if (a < -kQuarterPi) a = -kQuarterPi;
    else if (a > kQuarterPi) a = kQuarterPi;
    return (a + kQuarterPi) / kHalfPi;
}

void wall_run_params(const Vec3& x_axis, const Vec3& z_axis, FrameOutput& out) {
    add_param(out, kWallRunSide, wall_run_side(x_axis, z_axis));
}

// ---------------------------------------------------------------------------
// Wall crawl
// ---------------------------------------------------------------------------
namespace {

constexpr float kFloorNormalY = 0.7324219f;  // 0x87EB68
constexpr float kNearHit2 = 0.64f;           // 0x87E6E8
constexpr float kColinearTol = 0.01f;        // 0x3C23D70A (is_colinear argument)
constexpr float kFiveDegrees = 0.0872665f;   // 0x87F098
constexpr Vec3 kYVec{0.0f, 1.0f, 0.0f};      // 0x91F4E8

// Probe tables, [0] reach, [1] probe offset along the new forward, [2] tight
// reach, [3] tight offset, [4] interior grip depth, [5] floor-result length.
constexpr float kInteriorSpidey[6] = {1.1f, 1.6f, 0.9f, 0.4f, 1.2f, 1.0f};  // 0x91F5E4
constexpr float kInteriorVenom[6] = {2.8f, 2.1f, 1.4f, 0.6f, 2.8f, 1.6f};   // 0x91F614
constexpr float kExteriorSpidey[6] = {1.0f, 1.2f, 1.0f, 0.4f, 1.2f, 1.0f};  // 0x91F5CC
constexpr float kExteriorVenom[6] = {2.0f, 2.5f, 1.0f, 0.4f, 2.0f, 1.35f};  // 0x91F5FC

Vec3 add(const Vec3& a, const Vec3& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
Vec3 madd(const Vec3& a, const Vec3& v, float s) { return add(a, scale(v, s)); }
float dist2(const Vec3& a, const Vec3& b) {
    const Vec3 d = sub(a, b);
    return dot(d, d);
}

// vector3d::is_colinear 0x5BF0B0: |dot(normalize(a), normalize(b))| > 1 - tol.
bool colinear(const Vec3& a, const Vec3& b, float tol) {
    return 1.0f - tol < std::fabs(dot(normalized(a), normalized(b)));
}

// 0x6879F0: u x (v x u), the projection of v onto the plane of u (scaled by
// |u|^2).
Vec3 plane_proj(const Vec3& v, const Vec3& u) { return cross(u, cross(v, u)); }

struct Axes {
    Vec3 x, y, z;
};

// oldmath_po::set_po 0x5BD050(a, b, pos): y = normalize(b),
// x = normalize(y x normalize(a)), z = x x y.
Axes set_po(const Vec3& a, const Vec3& b) {
    Axes r;
    r.y = normalized(b);
    r.x = normalized(cross(r.y, normalized(a)));
    r.z = cross(r.x, r.y);
    return r;
}

// oldmath_po::set_rot 0x5BD4D0(axis, angle) then po multiply 0x48F770.
// INFERENCE: the rows are turned right-handed about the axis by the angle;
// the multiply order (and so the sense) of 0x48F770 was not traced, and the
// retail sine/cosine is fast_sin_cos_approx.
Vec3 rotate_about(const Vec3& v, const Vec3& k, float ang) {
    const float c = std::cos(ang), s = std::sin(ang);
    return add(add(scale(v, c), scale(cross(k, v), s)), scale(k, dot(k, v) * (1.0f - c)));
}
void rotate_axes(Axes& a, const Vec3& k, float ang) {
    a.x = rotate_about(a.x, k, ang);
    a.y = rotate_about(a.y, k, ang);
    a.z = rotate_about(a.z, k, ang);
}

// One line_info probe. On a miss check_collision leaves hit_pos at the
// segment end (0x52EEB4) and clear() left hit_norm (0, 0, 1) (0x48C9D0).
struct Seg {
    Vec3 start{}, end{};
    bool hit = false;
    CrawlHit h;
};
Seg cast(const CrawlRaycast& ray, const Vec3& s, const Vec3& e) {
    Seg g;
    g.start = s;
    g.end = e;
    g.h.position = e;
    g.h.normal = {0.0f, 0.0f, 1.0f};
    if (ray) {
        if (auto h = ray(s, e)) {
            g.hit = true;
            g.h = *h;
        }
    }
    return g;
}

bool motion_gate(const CrawlCheckInput& in) {
    // 0x47B2CB / 0x47C0DB: |delta|^2 < 1e-4 fails (test ah,5; jnp).
    if (in.skip_motion_check) return true;
    return in.frame_delta_valid && !(dot(in.frame_delta, in.frame_delta) < 1e-4f);
}

bool in_glass(const CrawlCheckInput& in, const Vec3& p) {
    return !in.in_glass_house || in.in_glass_house(p);
}

float corner_angle(const Vec3& n, const Vec3& y_old) {
    // 0x47BE97 / 0x47D5B0: 135 unless dot < 0.3826834 (sin 22.5).
    return dot(n, y_old) < 0.3826834f ? 90.0f : 135.0f;
}

CrawlCheckResult found(CrawlCheckResult r, const Seg& surf, FrameOutput* out) {
    r.found = true;
    r.surface_hit = true;
    r.surface = surf.h;
    if (out != nullptr) crawl_transition_params(r.record, *out);  // 0x694180
    return r;
}

}  // namespace

CrawlCheckResult crawl_check_interior(const CrawlCheckInput& in, const CrawlRaycast& ray,
                                      FrameOutput* out) {
    CrawlCheckResult r;
    if (!motion_gate(in)) return r;
    const float* t = in.spidey ? kInteriorSpidey : kInteriorVenom;
    const float reach = t[in.force_tight ? 2 : 0] * in.scale_z;
    // 0x47B3FD: straight ahead along the actor's z.
    Seg surf = cast(ray, in.position, madd(in.position, in.z_axis, reach));
    if (!surf.hit) return r;
    bool headroom = false;  // [esp+0x13]
    if (surf.h.normal[1] > kFloorNormalY) {
        // 0x47B485: a floor-like surface ahead: probe straight down instead,
        // then 2 up from just off that hit (0x47B59D, 0.025).
        const Vec3 first_n = surf.h.normal;
        surf = cast(ray, in.position, madd(in.position, kYVec, -reach));
        const Vec3 s = madd(surf.h.position, surf.h.normal, 0.025f);
        const Seg up = cast(ray, s, madd(s, kYVec, 2.0f));
        if (!up.hit) {
            headroom = true;
        } else if (dist2(s, up.h.position) < kNearHit2) {
            r.cancel_motion.push_back(neg(first_n));  // 0x47B8C4
            return r;
        }
    }
    const Vec3 n = surf.h.normal;
    const bool floor_like = n[1] > kFloorNormalY;
    // 0x47B6CA: hero_inode 0x68A9D0 (non-crawlable) only passes as a floor
    // with headroom.
    if (surf.h.noncrawlable && !(floor_like && headroom)) return r;
    if (dot(in.y_axis, n) > 0.9848078f) return r;  // 0x47B720, cos 10 deg
    if (colinear(n, in.y_axis, kColinearTol)) return r;
    if (!surf.hit) return r;  // 0x47B798 corner collision byte
    bool tight = in.force_tight || surf.h.tight;  // 0x47B7A0 / 0x694A30
    // 0x47B7E7: new frame with y = n, forward z along the surface.
    const Axes v0 = set_po(in.y_axis, n);
    Axes v = v0;
    const float d = dot(n, in.x_axis);
    if (d <= -0.5f || d >= 0.5f) rotate_axes(v, n, (d > 0.0f ? -1.0f : 1.0f) * kFiveDegrees);
    auto fail = [&]() {  // 0x47BF93
        r.cancel_motion.push_back(n);
        return r;
    };
    const bool floor_result = floor_like && headroom;
    // Probe 1 (0x47B972): from the position, along the new forward, down onto
    // the surface by t[4]; must hit something crawlable. Retried once tight.
    auto grip = [&](float off, Seg& g) {
        const Vec3 s = madd(in.position, v.z, off);
        g = cast(ray, s, madd(s, n, -t[4]));
        return g.hit && !g.h.noncrawlable;
    };
    Seg g;
    if (!grip(floor_result ? 0.5f : t[tight ? 3 : 1], g)) {
        if (tight) return fail();
        tight = true;
        if (!grip(t[3], g)) return fail();
    }
    // Probe 2 (0x47BB3E): off the grip hit along its normal must be clear.
    const Vec3 s2 = madd(g.h.position, g.h.normal, 0.1f);
    if (cast(ray, s2, madd(s2, g.h.normal, (floor_result ? 2.0f : 1.0f) - 0.1f)).hit) return fail();
    // Probe 3 (0x47BC2D): off the surface, along the unrotated forward.
    const Vec3 s3 = madd(surf.h.position, n, floor_result ? 1.0f : 0.5f);
    if (cast(ray, s3, madd(s3, v0.z, t[tight ? 3 : 1] + 0.1f)).hit) return fail();
    if (!(dot(n, in.y_axis) > -0.1736482f)) return fail();  // 0x47BD2D
    if (!in_glass(in, surf.h.position)) return fail();
    CrawlParamsRecord& rec = r.record;
    rec.field_0 = static_cast<std::int32_t>(CrawlTransitionType::Interior);
    rec.field_4 = tight;
    rec.field_1c = surf.h.position;
    if (floor_result) {
        // 0x47BD76: up-right the actor, set_po(-Y, old y).
        const Axes a = set_po(neg(kYVec), in.y_axis);
        r.new_axes = std::array<Vec3, 3>{a.x, a.y, a.z};
        rec.field_5 = true;
        rec.field_8 = 90.0f;
        rec.field_c = 0.0f;
        rec.field_10 = kYVec;
        rec.field_28 = t[5];  // 0x47BE56: unscaled
    } else {
        rec.field_5 = false;
        rec.field_8 = corner_angle(n, in.y_axis);
        rec.field_c = d <= -0.5f ? 45.0f : (d >= 0.5f ? -45.0f : 0.0f);  // 0x47BED9
        rec.field_10 = n;
        rec.field_28 = t[tight ? 2 : 0] * in.scale_z;  // 0x47BF1F
    }
    return found(std::move(r), surf, out);
}

CrawlCheckResult crawl_check_exterior(const CrawlCheckInput& in, const CrawlRaycast& ray,
                                      FrameOutput* out) {
    CrawlCheckResult r;
    if (!motion_gate(in)) return r;
    const float* t = in.spidey ? kExteriorSpidey : kExteriorVenom;
    const float reach = t[in.force_tight ? 2 : 0] * in.scale_z;
    // 0x47C1B0: nothing may be straight ahead.
    if (cast(ray, in.position, madd(in.position, in.z_axis, reach)).hit) return r;
    // 0x47C295: below the floor offset, from `reach` ahead back toward the
    // actor: the face under the edge.
    const float fo = in.floor_offset + 0.1f;
    const Vec3 base = madd(in.position, in.y_axis, -fo);
    const Vec3 ss = madd(base, in.z_axis, reach);
    const Seg surf = cast(ray, ss, madd(base, in.z_axis, -in.scale_z));
    // 0x47C44C: and no floor at the far point.
    const Seg floor_ahead = cast(ray, madd(ss, in.y_axis, fo), madd(ss, in.y_axis, -0.1f));
    const Vec3 n = surf.h.normal;
    if (!surf.hit || floor_ahead.hit || !(dot(n, in.y_axis) < 0.92f)) return r;  // 0x47C57F
    const bool floor_like = n[1] > kFloorNormalY;
    bool flat_top = false;  // [esp+0x2b]
    if (floor_like) {
        const Vec3 s = madd(surf.h.position, n, 2.0f);  // 0x47C5DF
        const Seg up = cast(ray, s, madd(s, kYVec, 2.0f));
        if (!up.hit && !colinear(in.y_axis, kYVec, kColinearTol)) {
            flat_top = true;
        } else if (dist2(s, up.h.position) < kNearHit2) {  // 0x47C8D2
            r.cancel_motion.push_back(neg(n));
            return r;
        }
    }
    bool tight = in.force_tight || surf.h.tight;  // 0x47C758
    Vec3 a2 = neg(in.y_axis);                      // 0x47C78D
    if (colinear(a2, n, kColinearTol)) a2 = in.z_axis;
    const Axes v0 = set_po(a2, n);
    Axes v = v0;
    const float d = dot(n, in.x_axis);
    if (!(floor_like && flat_top) && (d <= -0.5f || d >= 0.5f))
        rotate_axes(v, n, (d < 0.0f ? -1.0f : 1.0f) * kFiveDegrees);  // 0x47C8B6
    auto fail = [&]() {  // 0x47D425
        r.cancel_motion.push_back(neg(n));
        return r;
    };
    // 0x47C9D0: down the face, just off it, must be clear. Retried tight.
    auto clear_down = [&](float len) {
        const Vec3 s = sub(madd(surf.h.position, n, 0.2f), scale(v.z, 0.5f));
        return !cast(ray, s, madd(s, v.z, len)).hit;
    };
    if (!clear_down(t[tight ? 3 : 1])) {
        if (tight) return fail();
        tight = true;
        if (!clear_down(t[3])) return fail();
    }
    // 0x47CC55: grip the face further along (depth 0.6, tight retry 0.3).
    auto grip = [&](float off, float depth, Seg& g) {
        const Vec3 s = madd(madd(surf.h.position, n, 0.1f), v.z, off);
        g = cast(ray, s, madd(s, n, -depth));
        return g.hit && !g.h.noncrawlable;
    };
    Seg g;
    bool ok = grip(t[tight ? 3 : 1], 0.6f, g);
    if (!ok && !tight) {
        tight = true;
        ok = grip(t[3], 0.3f, g);
    }
    bool lip = false;            // [esp+0x1f]
    bool nothing_below = false;  // [esp+0x33]
    Vec3 p2s{}, p2d{};
    float p2len = 0;
    if (!ok) {
        // 0x47CEEF: no grip: only a floor-like top can hop.
        if (!floor_like) return fail();
        tight = in.force_tight || surf.h.tight;
        const Vec3 s = madd(madd(surf.h.position, n, 0.1f), v.z, 0.5f);
        g = cast(ray, s, madd(s, n, -0.9f));
        lip = !g.hit;
        if (lip) {
            const Vec3 e2 = madd(s, n, -1.1f);
            nothing_below = !cast(ray, s, e2).hit;
            p2s = e2;
            p2d = v0.z;
            p2len = 0.7f;
        } else if (std::fabs(g.h.position[1] - surf.h.position[1]) > 0.1f) {  // 0x47D0D9
            return fail();
        }
    }
    if (!lip) {
        // 0x47D124: off the grip hit along its normal.
        p2s = madd(g.h.position, g.h.normal, 0.5f);
        p2d = g.h.normal;
        p2len = (floor_like && flat_top ? 2.0f : 1.0f) - 0.1f;
    }
    if (cast(ray, p2s, madd(p2s, p2d, p2len)).hit) return fail();
    // 0x47D1FF: off the surface along the unrotated forward. Retried tight.
    const Vec3 s3 = madd(surf.h.position, n, lip ? 0.1f : (floor_like && flat_top ? 1.0f : 0.5f));
    auto clear3 = [&](float len) { return !cast(ray, s3, madd(s3, v0.z, len)).hit; };
    if (!clear3(lip ? 0.7f : t[tight ? 3 : 1] + 0.1f)) {
        bool retried = false;
        if (!tight) {
            tight = true;
            retried = clear3(lip ? 1.5f : t[3] + 0.1f);
        }
        if (!retried) {
            r.cancel_motion.push_back(n);  // 0x47D417, then 0x47D425
            return fail();
        }
    }
    if (!in_glass(in, surf.h.position)) return fail();
    CrawlParamsRecord& rec = r.record;
    rec.field_4 = tight;
    rec.field_1c = surf.h.position;
    if (floor_like && flat_top) {
        // 0x47D489: up-right the actor, set_po(Y, old y).
        const Axes a = set_po(kYVec, in.y_axis);
        r.new_axes = std::array<Vec3, 3>{a.x, a.y, a.z};
        rec.field_0 = static_cast<std::int32_t>(
            !lip ? CrawlTransitionType::Exterior
                 : (nothing_below ? CrawlTransitionType::HopToFly : CrawlTransitionType::HopFence));
        rec.field_5 = true;
        rec.field_8 = 90.0f;
        rec.field_c = 0.0f;
        rec.field_10 = kYVec;
        rec.field_28 = in.scale_z * (lip ? 1.25f : t[5]);
    } else {
        rec.field_0 = static_cast<std::int32_t>(CrawlTransitionType::Exterior);
        rec.field_5 = false;
        rec.field_8 = corner_angle(n, in.y_axis);
        rec.field_c = d <= -0.5f ? -45.0f : (d >= 0.5f ? 45.0f : 0.0f);  // 0x47D5F2
        rec.field_10 = n;
        rec.field_28 = lip ? in.scale_z * 1.25f : t[tight ? 2 : 0] * in.scale_z;
    }
    return found(std::move(r), surf, out);
}

bool crawl_run_to_wall(const RunToWallInput& in, CrawlParamsRecord& rec) {
    // 0x6A6BCB / 0x6A6BE3.
    if (!(dot(in.corner_plane_normal, in.actor_z) < 0.0f)) return false;
    if (!(in.corner_80 < 0.8f)) return false;
    rec.field_0 = static_cast<std::int32_t>(CrawlTransitionType::RunToWall);
    rec.field_8 = 90.0f;
    rec.field_c = 0.0f;
    rec.field_10 = in.hit_normal;
    rec.field_1c = in.hit_position;
    rec.field_28 = in.controller_420_is_2 ? 1.3f : 0.5f;  // 0x6A6C06 / 0x6A6C10
    return true;
}

void crawl_frame_params(const CrawlFrameParamsInput& in, FrameOutput& out) {
    if (!in.interruptable) return;  // 0x6A644F
    Vec3 up = in.ground_plane_normal;
    if (dot(up, up) < 0.1f) up = in.y_axis;  // 0x6A64A2
    const bool z_col = colinear(in.z_axis, up, kColinearTol);
    Vec3 dir;
    float speed = 0.0f;
    if (in.stick_neutral) {
        dir = normalized(plane_proj(z_col ? in.y_axis : in.z_axis, up));
    } else {
        dir = plane_proj(in.world_stick, up);  // 0x6A6604
        if (!(dot(dir, dir) > 0.1f)) dir = z_col ? in.y_axis : in.z_axis;
        dir = normalized(dir);
        speed = in.motion_force;
    }
    add_param(out, kSpeed, speed);
    add_param3(out, kDesiredDir, dir);
    add_param3(out, kUp, normalized(up));
    add_param3(out, kCrawlVecA, in.surface_normal);
    add_param3(out, kCrawlVecB, in.surface_position);
    add_param(out, kCrawlNotField4, 1.0f);
}

void crawl_wallrun_params(CrawlWallRunState& st, const CrawlWallRunInput& in, FrameOutput& out) {
    if (!(st.deviation < 0.0f) && !(in.time_in_state < 0.1f)) {
        st.deviation = 1.0f - std::fabs(dot(st.saved_z, in.z_axis));  // 0x44B7EE
    } else {
        st.saved_z = in.z_axis;
        st.deviation = 0.0f;
    }
    const float down = -in.z_axis[1];  // dot((0,-1,0), z)
    if (!(down < 0.0f)) st.deviation += down * down;
    if (!in.grab_bit5 && in.grab_down && in.time_in_state > 0.12f) st.deviation = 1.0f;
    float blend = 1.0f;
    if (in.layer0_in_wall_run) {
        float u = in.time_in_state / 2.0f;
        if (u > 1.0f) u = 1.0f;
        blend = (1.0f - 0.7f) * (1.0f - u) + 0.7f;
    }
    add_param(out, kWallRunDeviation, st.deviation);
    add_param(out, kWallRunBlend, blend);
    wall_run_params(in.x_axis, in.z_axis, out);  // 0x44B9E7
}

void crawl_request_crawling(FrameOutput& out) { out.requests.push_back({hash("Crawling"), false, false}); }
void crawl_request_transition(FrameOutput& out) {
    out.requests.push_back({hash("Crawl_Transition"), false, false});
}

void crawl_state_activate(CrawlWallRunState& st, const CrawlFrameParamsInput& p,
                          const CrawlWallRunInput& w, FrameOutput& out) {
    st = CrawlWallRunState{};
    crawl_request_crawling(out);
    crawl_frame_params(p, out);
    crawl_wallrun_params(st, w, out);
}

void crawl_transition_activate(const CrawlParamsRecord& rec, const CrawlFrameParamsInput& p,
                               FrameOutput& out) {
    crawl_request_transition(out);
    wall_run_params(p.x_axis, p.z_axis, out);
    crawl_frame_params(p, out);
    crawl_transition_params(rec, out);
}

CrawlStateFrameResult crawl_state_frame(const CrawlStateFrameInput& in) {
    CrawlStateFrameResult r;
    int mode = in.loco_mode;
    if (mode == 14 && in.time_in_state > 1.0f) {  // 0x47D7A4
        r.loco_mode_to_2 = true;
        mode = 2;
    }
    if (!in.physics_standing) {
        r.message = kCrawlMsgFall;  // 0x47D8D0
    } else if (in.y_axis[1] > 0.8f) {
        r.message = kCrawlMsgToGround;  // 0x47D91B
    } else if (in.idle_time < 0.45f || mode == 14) {  // 0x47D937
        if (in.interior_enabled && in.check_interior) {
            auto c = in.check_interior();
            if (c.found) r.transition = std::move(c);
        }
        if (!r.transition && in.exterior_enabled && in.check_exterior) {
            auto c = in.check_exterior();
            if (c.found) r.transition = std::move(c);
        }
        if (r.transition) r.message = kCrawlMsgTransition;  // 0x47D9EF
    }
    if (in.ground_plane_after) {  // 0x47DA02
        const Vec3 g = in.ground_plane_after();
        if (dot(g, g) < 1e-4f) r.message = kCrawlMsgFall;
    }
    return r;
}

int crawl_transition_finished_message(const CrawlParamsRecord& rec, const Vec3& y_axis) {
    const bool upright =
        y_axis[1] > 0.8f || (rec.field_0 != 0 && rec.field_10[1] > kFloorNormalY);  // 0x45AB7A
    if (!upright) return kCrawlMsgNotUpright;
    return rec.field_0 == static_cast<std::int32_t>(CrawlTransitionType::HopToFly) ? kCrawlMsgFall
                                                                                  : kCrawlMsgToGround;
}

void combat_move_start(const CombatMoveInput& in, FrameOutput& out) {
    // 0x447EB2: kind 1 skips the list. Kind 4's target y (0x447EAA) comes
    // from a value not traced; the caller passes the final target.
    if (in.move_kind != 1) {
        add_param3(out, kDesiredDir, in.facing);
        add_param3(out, kUp, in.up);
        add_param3(out, kCombatDirB, in.to_target);
        add_param3(out, kCombatDirA, in.to_target);
        add_param3(out, kTargetPos, in.target_position);
        if (in.reaction_flag) add_param(out, kReaction, 1.0f);
    }
    // 0x447F3F..0x447F61: a4 = 1, a6 = 1.
    if (in.request) out.requests.push_back({in.move_category, true, false});
}

// ---------------------------------------------------------------------------
// Feeder
// ---------------------------------------------------------------------------
FrameOutput HeroAlsFeeder::frame(const HeroFrame& f) {
    FrameOutput out;
    // INFERENCE: the order of hero_inode::frame_advance and the ai state's
    // frame_advance within a frame. Their param sets are disjoint, so the
    // order does not change the machine's view.
    switch (f.mode) {
        case HeroMode::Run:
            if (f.mode_entered) {
                run_ = RunState{};  // 0x45860D..0x458642
                run_state_activate({f.current_category, f.interruptable}, out);
            }
            {
                RunInput r;
                r.loco_allow_walk_run = f.loco_allow_walk_run;
                r.stick_neutral = f.stick_neutral;
                r.raw_stick_x = f.raw_stick_x;
                r.raw_stick_y = f.raw_stick_y;
                r.world_stick = f.world_stick;
                r.action_10 = f.action_10;
                r.action_12 = f.action_12;
                r.action_13 = f.action_13;
                r.camera_z = f.camera_z;
                r.actor_z = f.z_axis;
                r.actor_position = f.position;
                r.current_category = f.current_category;
                r.lock_on_target = f.lock_on_target;
                r.quick_target_valid = f.quick_target_valid;
                r.target_position = f.target_position;
                run_state_frame(run_, r, out);
            }
            break;
        case HeroMode::Jump: {
            if (f.mode_entered) {
                jump_ = JumpState{};   // 0x459A7F: apex = -1e6
                dive_ = DiveFallState{};
                JumpInitiateInput j;
                j.type = f.jump_type;
                j.phase_two = f.jump_phase_two;
                j.wall_probe_hit = f.wall_probe_hit;
                j.ceiling_probe_hit = f.ceiling_probe_hit;
                j.loco_allow_super_jump = f.loco_allow_super_jump;
                jump_initiate(j, out);
            } else {
                // jump_state::frame_advance (0x473E70): process_flying ->
                // apply_jets, then the dive-fall request. INFERENCE: the
                // activation frame runs initiate only.
                JumpJetsInput a;
                a.velocity = f.velocity;
                a.position_y = f.position[1];
                a.stick_neutral = f.stick_neutral;
                a.world_stick = f.world_stick;
                a.actor_z = f.z_axis;
                a.type = f.jump_type;
                a.jets_on = f.jets_on;
                a.gravity_vec = f.gravity_vec;
                jump_apply_jets(jump_, a, out);
                DiveFallInput d;
                d.type = f.jump_type;
                d.has_dive_fall = f.has_dive_fall;
                d.ground_within_15 = f.ground_within_15;
                jump_dive_fall(dive_, d, out);
            }
            break;
        }
        case HeroMode::Other:
            break;
    }
    HeroInodeInput h;
    h.dt = f.dt;
    h.ground_hit_y = f.ground_hit_y;
    h.position_y = f.position[1];
    h.swing_down = f.swing_down;
    h.swing_flag20 = f.swing_flag20;
    h.swing_hold = f.swing_hold;
    h.motion_force = f.motion_force;
    hero_inode_frame(hero_, h, out);
    return out;
}

void HeroAlsFeeder::feed(const HeroFrame& f, als::AnimationLogicSystem& als) {
    apply(frame(f), als.base());
}

}  // namespace openusm::world::als_params

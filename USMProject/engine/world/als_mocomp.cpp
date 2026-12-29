#include "world/als_mocomp.h"

#include <algorithm>
#include <cmath>

#include "core/retail_string_hash.h"
#include "format/pcanim_preview.h"
#include "world/web_zip.h"

namespace openusm::world::als {
namespace {

constexpr float kDegToRad = 0.0174532924f;   // 0x870F14
constexpr float kNormalizeEps = 1.0e-10f;    // 0x86F854 (0x4016C0 guard)
constexpr float kSmallSq = 1.0e-4f;          // 0x8711FC
constexpr float kFacingThreshold = 0.99f;    // 0x87EB44, 0x20A family vt+0x58
constexpr float kDefaultFaceRate = 10.0f;    // 0x91FA3C (.data), 0x4A1557
constexpr float kWallRunDefaultRate = 10.0f; // 0x4A259A
constexpr float kTiltPhase = 0.75f;          // 0x87EA34
constexpr float kParallelTol = 0.01f;        // 0x3C23D70A, 0x4A33C6
constexpr float kCrawlOffsetDefault = 0.5f;  // 0x870D44, 0x4A8170
constexpr float kCrawlDirMinSq = 0.01f;      // 0x870F1C, 0x4A803D
constexpr float kFrame = 0.0333333f;         // 0x87E6D8 (0x3D088889)
constexpr float kBlend4 = 0.13333f;          // 0x880B00
constexpr float kBlend8 = 0.26666f;          // 0x880AFC
constexpr float kBlendScale = 0.2f;          // 0x871BD4
constexpr float kBipedForceY = 10.0f;        // 0x4A491E
constexpr float kMoveTurnDefaultDeg = 720.0f;  // 0x44340000 at 0x4A5D68 / 0x4A5F55
constexpr float kMoveSpeedFast = 5.0f;         // 0x40A00000 at 0x4A5EF9
constexpr float kGravity = -9.81f;             // double 0x880AC8, 0x496097
constexpr float kGravityFall = 9.8f;           // 0x921E3C, 0x4CA07B
constexpr float kMinSpeed = 0.01f;             // 0x870F1C, 0x4A17E9 / 0x4A17FA
constexpr float kPathStep = 0.8f;              // 0x91FA44, 0x4A1F6A
constexpr float kLaneWide = 0.7f;              // 0x88139C, param 82 == 1
constexpr float kLaneNarrow = 0.35f;           // 0x881398
constexpr float kLaneWidth = 1.05f;            // 0x881394
constexpr float kHomingRate = 200.0f;          // 0x91FA48, 0x1FF +0x64
constexpr float kHomingMin = 0.1f;             // 0x91FA28 (s), 0x91FA24 (m^2)
constexpr float kFlightFacing = 0.0872664650f; // double 0x8813B0 (5 degrees)
const MVec3 kWorldUp{0.0f, 1.0f, 0.0f};        // 0x91F858

float dot(const MVec3& a, const MVec3& b) noexcept { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
MVec3 cross(const MVec3& a, const MVec3& b) noexcept {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
MVec3 add(const MVec3& a, const MVec3& b) noexcept { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
MVec3 sub(const MVec3& a, const MVec3& b) noexcept { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
MVec3 scale(const MVec3& a, float s) noexcept { return {a[0] * s, a[1] * s, a[2] * s}; }
MVec3 neg(const MVec3& a) noexcept { return {-a[0], -a[1], -a[2]}; }

// PC 0x4016C0: in place, skipped when |v|^2 <= 1e-10.
MVec3 normalized(MVec3 v) noexcept {
    const float l2 = dot(v, v);
    if (!(l2 > kNormalizeEps)) return v;
    return scale(v, 1.0f / std::sqrt(l2));
}

// PC 0x58FFE0: a - n * dot(a, n).
MVec3 reject(const MVec3& a, const MVec3& n) noexcept { return sub(a, scale(n, dot(a, n))); }

// 0x5BD4D0 set_rot(axis, angle) + 0x5BD2B0 xform. INFERENCE: row-vector
// rotation, v' = v cos a + (v x axis) sin a + axis (axis . v)(1 - cos a). With
// it the sign test of 0x499E80 (negate when D is on the +x side) turns toward
// D, which is what "set_facing_to_dir" must do.
MVec3 rotate_about(const MVec3& v, const MVec3& axis, float angle) noexcept {
    const float c = std::cos(angle), s = std::sin(angle);
    const MVec3 vxa = cross(v, axis);
    const float d = dot(axis, v) * (1.0f - c);
    return {v[0] * c + vxa[0] * s + axis[0] * d, v[1] * c + vxa[1] * s + axis[1] * d,
            v[2] * c + vxa[2] * s + axis[2] * d};
}

// 0x5BD050 set_po(forward, up, position). The basis it builds from a
// non-orthogonal pair is UNKNOWN; this keeps `up` and the part of `forward`
// orthogonal to it (INFERENCE), and x = up x forward (identity po: x = y x z).
Pose make_pose(const MVec3& forward, const MVec3& up, const MVec3& position) noexcept {
    Pose p;
    p.y = normalized(up);
    p.z = normalized(reject(forward, p.y));
    p.x = cross(p.y, p.z);
    p.pos = position;
    return p;
}

float clamp_unit(float c) noexcept { return c < -1.0f ? -1.0f : (c > 1.0f ? 1.0f : c); }

// 0x48C560: y0 + (y1 - y0) * clamp((x - x0) / (x1 - x0), 0, 1).
float clamped_lerp(float x0, float y0, float x1, float y1, float x) noexcept {
    float f = (x - x0) / (x1 - x0);
    if (f < 0.0f) f = 0.0f;
    else if (f > 1.0f) f = 1.0f;
    return y0 + (y1 - y0) * f;
}

MocompResult base_result(const MocompFrame& fr) noexcept {
    MocompResult r;
    r.pose = fr.pose;
    return r;
}

#include "als_flying_pose.inl"  // pose-only flight helpers

void finish(MocompResult& r, const MocompFrame& fr) noexcept { r.frame_delta = sub(r.pose.pos, fr.pose.pos); }

}  // namespace

// ---------------------------------------------------------------------------
// Catalogue, VERIFIED: class table stores 0x4359E8..0x435B50, vtable slots
// +0x18 and +0x24 dumped from .rdata.
// ---------------------------------------------------------------------------

const MocompClassInfo* mocomp_class_info(std::uint32_t id) noexcept {
    using M = MocompMotion;
    static const MocompClassInfo kTable[] = {
        {0x1EA, 0x875658, 0x4A0F30, 0x495810, M::kAnimOnlyNoMotion},
        {0x1EB, 0x8790B8, 0x4A5BE0, 0x49AC80, M::kMoveToTarget},
        {0x1EC, 0x878C90, 0x4A8390, 0x4A57B0, M::kUnported},
        {0x1ED, 0x879218, 0x4A48C0, 0x4969B0, M::kBipedPhysics},
        {0x1EE, 0x878910, 0x4A3940, 0x495C80, M::kUnported},
        {0x1EF, 0x878D08, 0x4A8390, 0x4A57B0, M::kUnported},
        {0x1F0, 0x878F58, 0x4A5D40, 0x49AC80, M::kMoveToTarget},
        {0x1F1, 0x879008, 0x4A5DF0, 0x49AC80, M::kMoveToTarget},
        {0x1F2, 0x879168, 0x4A5E90, 0x49AC80, M::kMoveToTarget},
        {0x1F3, 0x878820, 0x4A2FF0, 0x4A9A50, M::kUnported},
        {0x1F4, 0x878780, 0x4A2AD0, 0x4A95B0, M::kUnported},
        {0x1F5, 0x8787D0, 0x4A2E10, 0x495810, M::kAnimOnlyNoMotion},
        {0x1F6, 0x8786E0, 0x4A0F30, 0x4A24E0, M::kWallRun},
        {0x1F7, 0x8792C8, 0x4A7E40, 0x49AC80, M::kMoveToTarget},
        {0x1F8, 0x878730, 0x4A2880, 0x4959D0, M::kWebZipCrawl},
        {0x1F9, 0x878B40, 0x4A8350, 0x4A55D0, M::kDirectFlight},
        {0x1FA, 0x878C18, 0x4A8390, 0x4A57B0, M::kUnported},
        {0x1FB, 0x8789B0, 0x4A3BD0, 0x49A260, M::kElectroFall},
        {0x1FC, 0x878A50, 0x4A4220, 0x4AA0E0, M::kHeldByTarget},
        {0x1FD, 0x878BA0, 0x4A8390, 0x4A57B0, M::kUnported},
        // VERIFIED: id 0x495130, 0x435A74. As with 0x1FD, flight_motion
        // applies movement, not the generic ALS post pass.
        {0x1FE, 0x878D80, 0x4A8390, 0x4A57B0, M::kUnported},
        {0x1FF, 0x878A00, 0x4A3C50, 0x4A7CC0, M::kBallistic},
        {0x200, 0x878DF8, 0x4A5BE0, 0x49AC80, M::kMoveToTarget},
        {0x201, 0x878EA8, 0x4A5D20, 0x49AC80, M::kMoveToTarget},
        {0x202, 0x8783C0, 0x4396D0, 0x495810, M::kAnimOnlyNoMotion},
        {0x203, 0x878AF0, 0x4A8320, 0x4A5200, M::kUnported},
        {0x204, 0x878690, 0x4A24B0, 0x4A2240, M::kFaceAwayFromCombatDirOnce},
        {0x205, 0x8788C0, 0x4A0F30, 0x4A35A0, M::kUnported},
        {0x206, 0x879378, 0x4A0F30, 0x4A13B0, M::kFaceDesiredDirActorUp},
        {0x207, 0x878870, 0x4A0F30, 0x4A3200, M::kOrientFromParams},
        // 0x208 also runs a pre step 0x49A1C0: pre_playback_speed.
        {0x208, 0x878510, 0x4A0F30, 0x4A13B0, M::kFaceDesiredDir},
        {0x209, 0x878570, 0x4A0F30, 0x4A1870, M::kLocomotion},
        {0x20A, 0x8784B0, 0x4A0F30, 0x4A13B0, M::kFaceDesiredDir},
        // 0x20B/0x20C/0x20F share post 0x4A13B0 but replace vt+0x54 (0x4A1DE0,
        // 0x4A1C30) or vt+0x50 (0x4A4C10). No shipped state uses the last two.
        {0x20B, 0x8785D0, 0x4A0F30, 0x4A13B0, M::kPedestrian},
        {0x20C, 0x878630, 0x4A0F30, 0x4A13B0, M::kUnported},
        {0x20D, 0x878410, 0x4A0F30, 0x4A9410, M::kRootMotion},
        {0x20E, 0x878460, 0x4A1220, 0x4A9410, M::kRootMotion},
        {0x20F, 0x879268, 0x4A0F30, 0x4A13B0, M::kUnported},
        {0x210, 0x878AA0, 0x4A4420, 0x4A7D60, M::kZipFlight},
        {0x211, 0x878960, 0x4A0F30, 0x4A9EF0, M::kRootMotionTiltUp},
    };
    for (const auto& e : kTable)
        if (e.class_id == id) return &e;
    return nullptr;
}

// ---------------------------------------------------------------------------
// Clip playback
// ---------------------------------------------------------------------------

float blend_time(std::uint16_t flags, float duration) noexcept {
    if (flags & kFlagNoBlend) return 0.0f;
    if (flags & kFlagBlend4Frames) return kBlend4;
    if (flags & kFlagBlend8Frames) return kBlend8;
    if (flags & kFlagBlendByLength) {
        // 0x497DF7: t = duration * 0.2; t >= 0.5 -> 0.26666, else min(t, 0.26666).
        const float t = duration * kBlendScale;
        if (!(t < 0.5f)) return kBlend8;
        return kBlend8 < t ? kBlend8 : t;
    }
    return 0.0f;  // 0x497E41
}

float clip_time_seconds(float normalized_time, float player_time, float duration, bool loops) noexcept {
    if (loops) return (normalized_time - std::trunc(normalized_time)) * duration;  // 0x497E7E _ftol
    return player_time > duration ? duration : player_time;                      // 0x497EBC
}

BasePlayArgs base_play_args(std::uint16_t flags, std::int32_t anim_start_frame, float duration) noexcept {
    BasePlayArgs a;
    a.start_time = static_cast<float>(anim_start_frame) * kFrame;  // 0x4A6506 fild * 0x87E6D8
    a.blend_time = blend_time(flags, duration);
    a.bit14 = (flags & kFlagPlayerBit14) != 0;
    return a;
}

void ClipStack::play(std::uint32_t anim, float start_time, float blend_time) {
    if (layers_.size() >= kClips) {  // 0x4B057D
        auto baked = layers_[layers_.size() - kClips];
        baked.speed = baked.rate = 0.0f;
        baked.weight = 1.0f;
        layers_.erase(layers_.begin(), layers_.end() - static_cast<std::ptrdiff_t>(kClips - 1));
        layers_.insert(layers_.begin(), baked);
    }
    ClipLayer top;
    top.anim = anim;
    top.time = start_time;
    top.rate = blend_time != 0.0f ? 1.0f / blend_time : 0.0f;  // 0x4B05F5
    top.weight = blend_time != 0.0f ? 0.0f : 1.0f;             // 0x4AD90A
    layers_.push_back(top);
}

void ClipStack::advance(float dt, float speed) noexcept {
    if (layers_.empty()) return;
    layers_.back().speed = speed;
    for (std::size_t i = layers_.size(); i-- > 0;) {  // newest first
        auto& layer = layers_[i];
        layer.time += dt * layer.speed;
        layer.weight = std::min(1.0f, layer.weight + dt * layer.rate);
        if (layer.weight < 1.0f) continue;
        layers_.erase(layers_.begin(), layers_.begin() + static_cast<std::ptrdiff_t>(i));  // 0x4B07DD
        return;
    }
}

std::optional<float> playback_speed_for(std::uint32_t class_id, std::optional<float> param16) noexcept {
    const auto* info = mocomp_class_info(class_id);
    if (info == nullptr || info->motion == MocompMotion::kUnported) return std::nullopt;
    if (info->motion == MocompMotion::kMoveToTarget) return param16;  // 0x49AC89
    return param16.value_or(1.0f);                                    // 0x4A0F90
}

bool should_restart_mocomp(bool transitioned, bool suspended, std::uint32_t current_class,
                           std::uint32_t state_class, std::uint16_t flags) noexcept {
    if (suspended || !transitioned) return false;  // 0x498DB3, 0x498DD4
    return current_class != state_class || (flags & kFlagRestartMocomp) != 0;  // 0x498DF2 / 0x498E03
}

bool enters_biped_physics(std::uint16_t flags, bool physics_flag_80000) noexcept {
    return (flags & kFlagBipedPhysics) != 0 && !physics_flag_80000;
}

// ---------------------------------------------------------------------------
// Shared pieces
// ---------------------------------------------------------------------------

float face_turn_rate(const MocompParams& p, float fallback) noexcept {
    if (p.pb_turn_rate) return *p.pb_turn_rate;  // 0x4A1025
    if (p.pb_turn_time_0)                        // 0x4A1146
        return clamped_lerp(*p.pb_turn_time_0, p.pb_turn_rate_0.value_or(0.0f), p.pb_turn_time_1.value_or(0.0f),
                            p.pb_turn_rate_1.value_or(0.0f), p.p93_clip_phase);
    if (p.p1 > 0.0f) return p.p1;  // 0x4A11EA
    return fallback;
}

Pose apply_root_motion(const Pose& pose, const RootDelta& root, std::optional<float> movement_scale) noexcept {
    const float s = movement_scale.value_or(1.0f);  // 0x4A0F60 / 0x4A93A0
    const MVec3 t = scale(root.t, s);
    const auto row = [&](const MVec3& r) {
        return add(add(scale(pose.x, r[0]), scale(pose.y, r[1])), scale(pose.z, r[2]));
    };
    Pose out;
    out.x = row(root.x);
    out.y = row(root.y);
    out.z = row(root.z);
    out.pos = add(row(t), pose.pos);
    return out;
}

Pose face_toward(const Pose& pose, const MVec3& desired, const MVec3& up, float dt, float threshold,
                 float rate) noexcept {
    // 0x4958C0: both projected off `up` (0x58FFE0).
    MVec3 d = reject(desired, up);
    MVec3 f = reject(pose.z, up);
    // 0x499E80.
    if (dot(d, d) < kSmallSq) return pose;  // 0x499EB4
    d = normalized(d);
    f = dot(f, f) < kSmallSq ? d : normalized(f);         // 0x499EFF
    const bool up_differs = dot(up, pose.y) < 1.0f;       // 0x499F88
    const float c = clamp_unit(dot(f, d));                // 0x499FC5..0x499FF1
    if (!(c <= threshold) && !up_differs) return pose;    // 0x499FF5
    float angle = std::acos(c);                           // 0x48A630
    if (dot(d, pose.x) > 0.0f) angle = -angle;            // 0x49A053
    float k = dt * rate;                                  // 0x49A06E
    if (k > 1.0f) k = 1.0f;
    angle *= k;
    const MVec3 fwd = rotate_about(f, up, angle);         // 0x49A137 / 0x49A14D
    return make_pose(fwd, up, pose.pos);                  // 0x49A196, entity_set_abs_po 0x4E1100
}

bool nearly_parallel(const MVec3& a, const MVec3& b, float tol) noexcept {
    return std::fabs(dot(normalized(a), normalized(b))) > 1.0f - tol;
}

float fall_time(float from, float to, float vy, float gravity_scale) noexcept {
    const float a = kGravityFall * gravity_scale * -0.5f, c = -(to - from);
    const float disc = vy * vy - 4.0f * a * c;  // 0x5019B0
    if (a == 0.0f || disc < 0.0f) return -1.0f;
    const float root = std::sqrt(disc);
    return std::max((-vy + root) / (2.0f * a), (-vy - root) / (2.0f * a));  // 0x4CA0A1
}

float pre_playback_speed(std::uint32_t class_id, StateMachine& base) noexcept {
    return class_id == 0x208 ? base.get_optional_pb_float(retail_hash("playback_speed")).value_or(1.0f) : 1.0f;
}

std::optional<float> locomotion_playback_speed(const MocompParams& p, const MVec3& end, float duration) noexcept {
    const auto wanted = p.pb_desired_speed ? p.pb_desired_speed : p.p0_ground_speed;  // 0x4A1729
    if (!wanted || *wanted < 0.0f || !(duration > 0.0f)) return std::nullopt;         // 0x4A176A
    const float own = std::sqrt(dot(end, end)) / duration;                            // 0x4A17E2
    if (!(own > kMinSpeed) || !(*wanted > kMinSpeed)) return std::nullopt;
    return *wanted / own;  // 0x4A1824
}

MVec3 keep_on_path(const MVec3& position, float travelled, const MocompParams& p) noexcept {
    MVec3 out = position;
    if (p.p75_ground_slope == 0.0f) {  // 0x4A1F22
        if (p.p74_ground_y != 0.0f) out[1] += (p.p74_ground_y - out[1]) * kPathStep;
    } else if (travelled > kSmallSq) {  // 0x4A202B
        float rise = p.p74_ground_y - out[1];
        const float slope = p.p75_ground_slope;
        if ((rise > 0.0f && slope > 0.0f) || (rise < 0.0f && slope < 0.0f)) rise = slope * travelled;  // 0x4A2089
        out[1] += rise;
    }
    const MVec3& n = p.p79_lane_normal;
    if (!(dot(n, n) > kSmallSq)) return out;  // 0x4A1FC0
    const float margin = p.p82_lane_kind == 1.0f ? kLaneWide : kLaneNarrow;  // 0x4A2009
    const float dx = out[0] - (p.p76_lane_point[0] + n[0] * margin);
    const float dz = out[2] - (p.p76_lane_point[2] + n[2] * margin);
    const float inside = -n[0] * dx - n[2] * dz;  // the height never counts, 0x4A2110
    if (inside < 0.0f) {
        if (inside > -1.0f) out = add(out, scale(n, inside));  // 0x4A2133
    } else if (inside > kLaneWidth && inside - kLaneWidth < 1.0f) {
        out = add(out, scale(n, inside - kLaneWidth));  // 0x4A2174
    }
    return out;
}

bool crawl_type_uses_positive_vec(std::int32_t type) noexcept {
    // 0x449858: {0,0,1,1,1,1,0,1}; > 7 -> false.
    static const bool kTable[8] = {false, false, true, true, true, true, false, true};
    return type >= 0 && type <= 7 && kTable[static_cast<unsigned>(type)];
}

BipedPhysicsActivation biped_physics_activate(const MocompParams& p, const MVec3& velocity, float mass) noexcept {
    BipedPhysicsActivation a;
    a.velocity = velocity;  // 0x4A4936 get_velocity
    if (p.pb_velocity_left_c) a.velocity = scale(a.velocity, *p.pb_velocity_left_c);  // 0x4A496D
    if (p.pb_velocity_y_left_c) a.velocity[1] *= *p.pb_velocity_y_left_c;
    a.deactivate_velocity_scale = p.pb_velocity_left_deactivate_c.value_or(1.0f);  // 0x4A49E7
    float force = 0.0f;
    if (p.pb_force_scale) force = *p.pb_force_scale;
    else if (p.p86_force != 0.0f) force = p.p86_force;  // 0x4A4A31
    const float force_y = p.pb_force_y.value_or(kBipedForceY);
    const float rot = p.pb_rotate_xz_ang ? *p.pb_rotate_xz_ang * kDegToRad : 0.0f;  // 0x4A4AC2
    if (force == 0.0f && force_y == 0.0f) return a;  // 0x4A4ACC
    MVec3 imp = scale(p.p83_force_dir, force);       // 0x4A4AFC (83..85)
    if (force_y != 0.0f) imp[1] = force_y;           // 0x4A4B55
    if (rot != 0.0f) imp = rotate_about(imp, kWorldUp, rot);  // 0x4A4B89 set_rotate_y; sense INFERENCE
    a.apply_impulse = true;
    a.impulse = scale(imp, 1.0f / mass);  // 0x4A4BB8: 1 / rigid_body+0x130
    return a;
}

// ---------------------------------------------------------------------------
// activate / step
// ---------------------------------------------------------------------------

MocompState activate_mocomp(std::uint32_t class_id, const MocompParams& p, const MocompFrame& fr) noexcept {
    MocompState s;
    s.class_id = class_id;
    s.first_frame = true;  // 0x4A24D4 (0x204)
    // 0x4A837B reads 30 when present. UNKNOWN when absent on entry:
    // leave the vector at zero until the first direction arrives.
    if (class_id == 0x1F9 && p.p30_move_dir) s.flight_dir = *p.p30_move_dir;
    if (class_id == 0x210) s.flight_dir = fr.pose.z;  // VERIFIED: 0x4A4461
    const auto* info = mocomp_class_info(class_id);
    if (info == nullptr || info->motion != MocompMotion::kMoveToTarget) {
        if (class_id == kMcBeginBipedPhysics)
            s.biped_deactivate_velocity_scale = p.pb_velocity_left_deactivate_c.value_or(1.0f);
        // 0x4A3C50: the velocity starts at zero and the first target is kept.
        s.held_timer = p.pb_restore_visible_timer;  // 0x4964FD
        if (class_id == kMcBallistic && p.p33_target && *p.p33_target != MVec3{}) s.first_target = p.p33_target;
        return s;
    }
    // Move-to-target family. Base 0x4A5BE0: +0x44 = +0x48 = 0, modes 1/1 then
    // 2/2, +0x20 = position; then eta from vt+0x50.
    combat::MoveAndFaceParams mp{0.0f, 0.0f};
    float eta = 0.0f;
    switch (class_id) {
    case kMcCombatMoveAndFace:
    case kMcCombatMoveAndIgnoreFace:  // 0x4A5DF0 also reads "turn_rate" into an unresolved field
        mp.movement_speed = p.pb_movement_speed.value_or(-1.0f);          // 0x4A5DCA
        mp.turn_rate_degrees = p.pb_turn_rate.value_or(kMoveTurnDefaultDeg);  // 0x4A5D68
        break;
    case kMcMoveToTargetFast:
    case kMcCrawlTransition:
        mp.movement_speed = p.pb_movement_speed.value_or(kMoveSpeedFast);     // 0x4A5EF9
        mp.turn_rate_degrees = p.pb_turn_rate.value_or(kMoveTurnDefaultDeg);  // 0x4A5F55
        break;
    default: break;  // 0x1EB, 0x200, 0x201: 0 / 0
    }
    if (class_id == kMcMoveToTargetFast || class_id == kMcCrawlTransition) {
        eta = combat::kMinEta;  // vt+0x50 = 0x497520
        s.refresh_eta_every_frame = true;  // vt+0x64 = 0x497530
        s.refresh_params = false;          // vt+0x54..+0x5C = 0x4969D0..0x4969F0 (ret)
    } else {
        eta = combat::initial_eta(fr.attack_eta, fr.anim_action_eta, fr.clip_time_left);  // 0x496C40
    }
    s.hold_after_eta = class_id == kMcPreInteract;  // 0x4A5D2E: +0x54 = +0x58 = 0
    s.move = combat::activate_move_and_face(fr.pose.pos, fr.pose.z, fr.pose.y, eta, mp);
    // activate_move_and_face converts degrees; a 0 rate stays 0.
    if (mp.turn_rate_degrees == 0.0f) s.move.turn_rate = 0.0f;

    if (class_id == kMcCrawlTransition) {  // 0x4A7E40
        const MVec3 up = fr.pose.y;        // 0x4A7E72 (+0x38)
        MVec3 d;
        if (p.p42_crawl_vec_a && p.p7_crawl_type) {  // 0x4A7E85 / 0x4A7E9A
            const auto type = static_cast<std::int32_t>(std::floor(*p.p7_crawl_type + 0.5f));
            d = crawl_type_uses_positive_vec(type) ? *p.p42_crawl_vec_a : neg(*p.p42_crawl_vec_a);
        } else if (p.p27_desired_dir) {
            d = *p.p27_desired_dir;  // 0x4A7F45
        } else {
            d = fr.pose.z;  // 0x4A7FAE
        }
        d = reject(d, up);                                // 0x4A7FDF
        if (!(dot(d, d) >= kCrawlDirMinSq)) d = fr.pose.z;  // 0x4A803D / 0x4A8050
        d = normalized(d);
        if (p.p8_crawl_angle_deg) d = rotate_about(d, up, *p.p8_crawl_angle_deg * kDegToRad);  // 0x4A8126
        s.move.up = up;
        s.move.desired_dir = d;
        if (p.p39_crawl_vec_b) {  // 0x4A815E
            const float k = p.p51_crawl_offset.value_or(kCrawlOffsetDefault);
            const MVec3 t = sub(*p.p39_crawl_vec_b, scale(d, k));  // 0x4A81D5
            const MVec3 off = reject(sub(t, fr.pose.pos), up);     // 0x4A8228
            s.move.target = add(fr.pose.pos, off);                 // 0x4A829E
        }
    }
    return s;
}

MocompResult step_mocomp(std::uint32_t class_id, MocompState& st, const MocompParams& p,
                         const MocompFrame& fr) noexcept {
    MocompResult r = base_result(fr);
    const auto* info = mocomp_class_info(class_id);
    if (info == nullptr || info->motion == MocompMotion::kUnported) {
        r.unported = true;
        return r;
    }
    r.playback_speed = playback_speed_for(class_id, p.p16_playback_speed);

    switch (info->motion) {
    case MocompMotion::kAnimOnlyNoMotion:
        break;  // 0x495810
    case MocompMotion::kBipedPhysics:
        r.physics_owns_pose = true;  // 0x4969B0
        break;
    case MocompMotion::kWebZipCrawl:
        r.physics_owns_pose = true;  // 0x4959D0, web_zip::step_crawl
        break;
    case MocompMotion::kRootMotion:  // 0x4A9410
        r.pose = apply_root_motion(fr.pose, fr.root, p.p15_movement_scale);
        r.moved_by_clip = true;
        break;
    case MocompMotion::kFaceDesiredDir:
    case MocompMotion::kLocomotion:
    case MocompMotion::kPedestrian:
    case MocompMotion::kFaceDesiredDirActorUp: {  // 0x4A13B0, 0x4A1870
        const bool actor_up = info->motion == MocompMotion::kFaceDesiredDirActorUp;
        const MVec3 d = p.p27_desired_dir.value_or(fr.pose.z);  // 0x4A1260 / 0x4A4D60
        MVec3 u = actor_up ? fr.pose.y : p.p24_up.value_or(fr.pose.y);
        u = normalized(u);                                      // 0x4A149B
        const MVec3 dp = reject(d, u);                          // 0x4A14D0
        const float rate = face_turn_rate(p, kDefaultFaceRate); // 0x4A1568
        const float threshold = info->motion == MocompMotion::kPedestrian ? 1.0f : kFacingThreshold;  // vt+0x58
        const Pose turned = face_toward(fr.pose, dp, u, fr.dt, threshold, rate);
        r.pose = apply_root_motion(turned, fr.root, p.p15_movement_scale);  // 0x4A161A
        if (info->motion == MocompMotion::kLocomotion)  // 0x4A1BAE
            r.pose.pos = add(fr.pose.pos, scale(sub(r.pose.pos, fr.pose.pos), p.pb_translate_scale.value_or(1.0f)));
        if (info->motion == MocompMotion::kPedestrian)
            r.pose.pos = keep_on_path(r.pose.pos, std::hypot(fr.root.t[0], fr.root.t[2]), p);
        r.moved_by_clip = true;
        break;
    }
    case MocompMotion::kFaceAwayFromCombatDirOnce: {  // 0x4A2240
        Pose cur = fr.pose;
        if (st.first_frame) {
            const MVec3 c = p.p55_combat_dir.value_or(MVec3{});  // 0x4A2333..0x4A2366
            const MVec3 v = normalized({-c[0], 0.0f, -c[2]});
            if (dot(v, v) > kSmallSq) cur = make_pose(v, kWorldUp, cur.pos);  // 0x4A23CD
            st.first_frame = false;                                          // 0x4A2405
        }
        r.pose = apply_root_motion(cur, fr.root, p.p15_movement_scale);
        r.moved_by_clip = true;
        break;
    }
    case MocompMotion::kOrientFromParams: {  // 0x4A3200
        MVec3 d = p.p27_desired_dir.value_or(MVec3{});
        MVec3 u = p.p24_up.value_or(MVec3{});
        if (!(dot(u, u) > kSmallSq)) u = fr.pose.y;  // 0x4A3381
        if (nearly_parallel(d, u, kParallelTol))     // 0x4A33F5
            d = nearly_parallel(fr.pose.z, u, kParallelTol) ? fr.pose.y : fr.pose.z;  // 0x4A3455
        const Pose snapped = make_pose(d, u, fr.pose.pos);  // 0x4A34D8
        r.pose = apply_root_motion(snapped, fr.root, p.p15_movement_scale);
        r.moved_by_clip = true;
        break;
    }
    case MocompMotion::kWallRun: {  // 0x4A24E0
        const float rate = p.pb_turn_rate.value_or(kWallRunDefaultRate);  // 0x4A25A6
        const MVec3 u = fr.pose.y;
        const MVec3 d = normalized(cross(u, cross(p.p27_desired_dir.value_or(MVec3{}), u)));  // 0x490810
        Pose turned = fr.pose;
        if (dot(d, d) > kSmallSq) {  // 0x4A26D3
            // 0x4A2713 -> 0x495450: slerp toward (d, up) by rate * dt.
            const float t = std::clamp(rate * fr.dt, 0.0f, 1.0f);
            const auto blended = web_zip::reorient(fr.pose.z, fr.pose.y, d, u, t);
            turned = make_pose(blended.forward, blended.up, fr.pose.pos);
        }
        r.pose = apply_root_motion(turned, fr.root, p.p15_movement_scale);
        r.moved_by_clip = true;
        break;
    }
    case MocompMotion::kRootMotionTiltUp: {  // 0x4A9EF0
        Pose cur = apply_root_motion(fr.pose, fr.root, p.p15_movement_scale);
        const float ph = p.p93_clip_phase;
        if (kTiltPhase < ph) {
            const MVec3 up = add(scale(kWorldUp, ph), scale(cur.y, 1.0f - ph));
            const MVec3 un = normalized(sub(up, scale(cur.z, dot(cur.z, up))));
            cur = make_pose(cur.z, un, cur.pos);
        }
        r.pose = cur;
        r.moved_by_clip = true;
        break;
    }
    case MocompMotion::kMoveToTarget: {  // 0x49AC80
        auto& m = st.move;
        if (st.refresh_eta_every_frame) m.eta = combat::kMinEta;  // vt+0x64 0x497530
        const Pose animated = apply_root_motion(fr.pose, fr.root, p.p15_movement_scale);  // vt+0x98
        combat::MoveAndFaceFrame mf;
        mf.dt = fr.dt;
        if (st.refresh_params) {
            mf.target_param = p.p33_target;
            mf.desired_dir_param = p.p27_desired_dir;
            mf.up_param = p.p24_up;
        }
        mf.position = fr.pose.pos;
        mf.forward = fr.pose.z;
        mf.x_axis = fr.pose.x;
        mf.animated_position = animated.pos;
        const auto step = combat::step_move_and_face(m, mf);
        r.dest_reached = step.dest_reached;
        if (step.homing) {
            r.pose.pos = step.position;
            if (step.turn_angle != 0.0f) r.pose = make_pose(step.forward, m.up, step.position);
        } else if (!st.hold_after_eta) {
            r.pose = animated;  // modes 2/2 (0x49713E / 0x49731A)
            r.moved_by_clip = true;
        }  // else modes 0/0: current pose (0x497107 / 0x4972EA)
        break;
    }
    case MocompMotion::kBallistic: {  // 0x4A7CC0
        MVec3& v = st.velocity;
        if (!st.landed) v[1] += kGravity * fr.gravity_scale * fr.dt;  // 0x496080, 0x4A4016
        if (p.p83_force_dir != st.impulse) {                          // 0x4A4080: a new impulse, once
            st.impulse = p.p83_force_dir;
            v = add(v, st.impulse);
        }
        r.pose = apply_root_motion(fr.pose, fr.root, p.p15_movement_scale);  // 0x4960D0
        r.pose.pos = add(r.pose.pos, scale(v, fr.dt));
        r.moved_by_clip = true;
        st.landed = fr.rest_height && r.pose.pos[1] - *fr.rest_height < kMinSpeed;  // 0x4953A7
        if (st.landed) {
            r.pose.pos[1] = *fr.rest_height;
            r.landed = true;
            // 0x495F50: slide to a stop, or stop dead when never pushed.
            const float slow = p.pb_land_max_slowdown_rate, step = fr.dt * slow;
            if (st.impulse == MVec3{}) {
                v = {};
                break;
            }
            v[1] = std::fabs(v[1]) < slow ? 0.0f : v[1] - (v[1] > 0.0f ? step : -step);
            const float ground = std::hypot(v[0], v[2]);
            const float keep = step > ground ? 0.0f : 1.0f - step / ground;
            v[0] *= keep;
            v[2] *= keep;
            break;
        }
        if (p.p33_target && *p.p33_target != MVec3{}) {  // 0x4A3E70
            MVec3 target = *p.p33_target;
            if (!st.first_target) st.first_target = target;
            const MVec3 drift = sub(target, *st.first_target);
            const float most = p.p61_max_target_drift;
            if (most > 0.0f && most * most < dot(drift, drift))
                target = add(*st.first_target, scale(normalized(drift), most));
            // 0x496310: where the fall will end, and the push that corrects it.
            const MVec3 from = add(r.pose.pos, scale(r.pose.z, p.pb_delta_pos_z));
            const float left = fall_time(from[1], target[1], v[1], fr.gravity_scale);
            const float ex = target[0] - (from[0] + v[0] * left), ez = target[2] - (from[2] + v[2] * left);
            if (left > kHomingMin && ex * ex + ez * ez > kHomingMin) {
                float px = ex / left, pz = ez / left;
                const float most_push = fr.dt * kHomingRate, push = std::hypot(px, pz);
                if (push > most_push) px *= most_push / push, pz *= most_push / push;
                v[0] += px;
                v[2] += pz;
            }
        }
        if (v[0] * v[0] + v[2] * v[2] > 1.0f)  // 0x4A4100: face the flight
            r.pose = face_toward(r.pose, scale(v, p.pb_reverse_facing ? -1.0f : 1.0f), kWorldUp, fr.dt,
                                 std::cos(kFlightFacing), face_turn_rate(p, kDefaultFaceRate));
        break;
    }
    case MocompMotion::kHeldByTarget: {  // 0x4AA0E0
        if (!st.held_over && st.held_timer > 0.0f) {
            st.held_timer -= fr.dt;
            if (st.held_timer <= 0.0f) {
                st.held_over = true;
                r.visible = true;
                break;
            }
        }
        if (st.held_over) {
            r.pose = apply_root_motion(fr.pose, fr.root, p.p15_movement_scale);
            r.moved_by_clip = true;
            break;
        }
        if (!p.held_by) break;  // 0x496510: without one he stays where he is
        const Pose& by = *p.held_by;
        const MVec3 o = p.pb_target_offset;
        const MVec3 goal = add(add(add(by.pos, scale(by.x, o[0])), scale(by.y, o[1])), scale(by.z, o[2]));
        // 0x49A590: k of the way per frame, whatever its length.
        const float k = std::clamp(p.pb_target_cheat_k, 1.0e-4f, 1.0f);
        const MVec3 rest = sub(goal, fr.pose.pos);
        if (rest[0] * rest[0] + rest[2] * rest[2] < 0.25f) r.visible = false;
        r.pose.pos = add(fr.pose.pos, scale(rest, k));
        // 0x4A4360: against the other's z, at 5 degrees (0x8813B0).
        r.pose = face_toward(r.pose, scale(by.z, -1.0f), kWorldUp, fr.dt, std::cos(0.0872665f),
                             face_turn_rate(p, kDefaultFaceRate));
        break;
    }
    case MocompMotion::kDirectFlight:
        direct_flight(r, st, p, fr);
        break;
    case MocompMotion::kElectroFall:
        // VERIFIED: 0x4A3BF7 takes the zero vector, 0x4A3C23 sets -20
        // (0xC1A00000); 0x49A275 integrates velocity before position.
        st.velocity[1] += -20.0f * fr.dt;
        r.pose.pos = add(fr.pose.pos, scale(st.velocity, fr.dt));
        clamp_flying_pose(r, fr);  // vt+0x30 = 0x495360, no landed reset
        break;
    case MocompMotion::kZipFlight:
        zip_flight(r, st, p, fr);
        break;
    case MocompMotion::kUnported: break;
    }
    finish(r, fr);
    return r;
}

// ---------------------------------------------------------------------------
// Root motion of a clip
// ---------------------------------------------------------------------------

namespace {

using Mat = std::array<float, 16>;
constexpr float kSampleRate = 30.0f;  // 0x87E6D8 is 1/30; PCANIM_REAL_CORPUS frames/duration

Mat identity_mat() noexcept {
    Mat m{};
    m[0] = m[5] = m[10] = m[15] = 1.0f;
    return m;
}

MVec3 row_of(const Mat& m, std::size_t r) noexcept { return {m[r * 4], m[r * 4 + 1], m[r * 4 + 2]}; }

// Lerp of two rigid transforms, basis rebuilt from the lerped z and y rows.
Mat lerp_rigid(const Mat& a, const Mat& b, float f) noexcept {
    Mat m{};
    for (std::size_t i = 0; i < 16; ++i) m[i] = a[i] + (b[i] - a[i]) * f;
    const Pose p = make_pose(row_of(m, 2), row_of(m, 1), row_of(m, 3));
    const MVec3 rows[4] = {p.x, p.y, p.z, p.pos};
    for (std::size_t r = 0; r < 4; ++r)
        for (std::size_t c = 0; c < 3; ++c) m[r * 4 + c] = rows[r][c];
    m[3] = m[7] = m[11] = 0.0f;
    m[15] = 1.0f;
    return m;
}

RootDelta to_root_delta(const Mat& m) noexcept {
    RootDelta d;
    d.x = row_of(m, 0);
    d.y = row_of(m, 1);
    d.z = row_of(m, 2);
    d.t = row_of(m, 3);
    return d;
}

Mat track_end(const RootTrack& track) noexcept {
    if (track.end) return *track.end;
    return track.samples->empty() ? identity_mat() : track.samples->back();  // INFERENCE fallback
}

}  // namespace

std::array<float, 16> sample_root_track(const RootTrack& track, float t) noexcept {
    if (track.samples == nullptr || track.samples->empty()) return identity_mat();
    const auto& s = *track.samples;
    const float duration = track.duration > 0.0f ? track.duration : 0.0f;
    if (!(t > 0.0f)) return s.front();
    if (t >= duration) return track.loops ? track_end(track) : s.back();
    const float cursor = t * kSampleRate;
    const auto i = static_cast<std::size_t>(cursor);
    const float f = cursor - static_cast<float>(i);
    if (i + 1 < s.size()) return lerp_rigid(s[i], s[i + 1], f);
    // Past the last sample: a loop's final interval runs to its end pose.
    return track.loops ? lerp_rigid(s.back(), track_end(track), f) : s.back();
}

RootDelta clip_root_delta(const RootTrack& track, float previous_time, float time) noexcept {
    if (track.samples == nullptr || track.samples->empty() || !(time > previous_time) || !(track.duration > 0.0f))
        return {};
    const float d = track.duration;
    if (!track.loops) {
        const float a = std::clamp(previous_time, 0.0f, d), b = std::clamp(time, 0.0f, d);
        if (!(b > a)) return {};
        return to_root_delta(format::pcanim_root_delta(sample_root_track(track, a), sample_root_track(track, b)));
    }
    const float c0 = std::floor(std::max(previous_time, 0.0f) / d), c1 = std::floor(std::max(time, 0.0f) / d);
    const float l0 = std::max(previous_time, 0.0f) - c0 * d, l1 = std::max(time, 0.0f) - c1 * d;
    const Mat prev = sample_root_track(track, l0), cur = sample_root_track(track, l1);
    if (c1 <= c0) return to_root_delta(format::pcanim_root_delta(prev, cur));
    // 0x5FEF3A: current * end * inverse(previous); each further whole cycle
    // adds one end pose (the start pose is identity in every clip measured).
    Mat ends = track_end(track);
    for (float k = c0 + 1.0f; k < c1; k += 1.0f)
        ends = format::pcanim_root_wrap_delta(identity_mat(), track_end(track), ends);  // end * ends
    return to_root_delta(format::pcanim_root_wrap_delta(prev, ends, cur));
}

RootDelta blend_root_delta(const RootDelta& outgoing, const RootDelta& incoming, float weight) noexcept {
    const float w = std::clamp(weight, 0.0f, 1.0f);
    const auto mix = [w](const MVec3& a, const MVec3& b) { return add(a, scale(sub(b, a), w)); };
    const Pose p = make_pose(mix(outgoing.z, incoming.z), mix(outgoing.y, incoming.y), mix(outgoing.t, incoming.t));
    RootDelta r;
    r.x = p.x;
    r.y = p.y;
    r.z = p.z;
    r.t = p.pos;
    return r;
}

MocompParams read_mocomp_params(StateMachine& base, AnimationLogicSystem& als) {
    MocompParams p;
    const auto scalar = [&](std::uint32_t id) -> std::optional<float> {
        float v = 0.0f;
        if (base.has_external_param(id, v)) return v;
        return std::nullopt;
    };
    const auto vector = [&](std::uint32_t id) -> std::optional<MVec3> {
        float x = 0.0f;
        if (!base.has_external_param(id, x)) return std::nullopt;
        float y = 0.0f, z = 0.0f;
        if (!base.has_external_param(id + 1, y)) y = 0.0f;  // get_param: absent reads 0
        if (!base.has_external_param(id + 2, z)) z = 0.0f;
        return MVec3{x, y, z};
    };
    p.p15_movement_scale = scalar(15);
    p.p16_playback_speed = scalar(16);
    p.p24_up = vector(24);
    p.p27_desired_dir = vector(27);
    p.p30_move_dir = vector(30);  // VERIFIED: 0x4A5602..0x4A565A
    p.p33_target = vector(33);
    p.p39_crawl_vec_b = vector(39);
    p.p42_crawl_vec_a = vector(42);
    p.p55_combat_dir = vector(55);
    p.p7_crawl_type = scalar(7);
    p.p8_crawl_angle_deg = scalar(8);
    p.p51_crawl_offset = scalar(51);
    p.p1 = scalar(1).value_or(0.0f);
    p.p93_clip_phase = base.get_param(als, 93);
    const auto pb = [&](const char* name) { return base.get_optional_pb_float(retail_hash(name)); };
    p.pb_turn_rate = pb("turn_rate");
    p.pb_turn_time_0 = pb("turn_time_0");
    p.pb_turn_rate_0 = pb("turn_rate_0");
    p.pb_turn_time_1 = pb("turn_time_1");
    p.pb_turn_rate_1 = pb("turn_rate_1");
    p.pb_movement_speed = pb("movement_speed");
    p.pb_target_offset = {pb("target_offset_x").value_or(0.0f), pb("target_offset_y").value_or(0.0f),
                          pb("target_offset_z").value_or(0.0f)};
    p.pb_target_cheat_k = pb("target_cheat_k").value_or(0.25f);
    p.pb_restore_visible_timer = pb("restore_visible_timer").value_or(0.0f);
    p.p0_ground_speed = scalar(0);
    // VERIFIED: post 0x4A7D60 reads these only for the AI web zip.
    if (base.current_state() && base.current_state()->base_layer_field_54 == 0x210) {
        // 0x4A45A0 reads all three members even if 30 was absent.
        p.p30_move_dir = MVec3{scalar(30).value_or(0.0f), scalar(31).value_or(0.0f), scalar(32).value_or(0.0f)};
        p.p2_speed_rate = scalar(2).value_or(0.0f);
        p.p21_drop = scalar(21).value_or(0.0f);
        p.p22_rise = scalar(22).value_or(0.0f);
        p.p23_rise_time = scalar(23).value_or(0.0f);
        p.pb_zip_playback = pb("playback_speed").value_or(1.0f);
    }
    p.pb_desired_speed = pb("desired_speed");
    p.pb_translate_scale = pb("translate_scale");
    p.p74_ground_y = scalar(74).value_or(0.0f);
    p.p75_ground_slope = scalar(75).value_or(0.0f);
    p.p76_lane_point = vector(76).value_or(MVec3{});
    p.p79_lane_normal = vector(79).value_or(MVec3{});
    p.p82_lane_kind = scalar(82).value_or(0.0f);
    p.p61_max_target_drift = scalar(61).value_or(0.0f);
    p.p83_force_dir = vector(83).value_or(MVec3{});
    p.pb_land_max_slowdown_rate = pb("land_max_slowdown_rate").value_or(500.0f);
    p.pb_delta_pos_z = pb("delta_pos_z").value_or(0.0f);
    p.pb_reverse_facing = base.get_optional_pb_int(retail_hash("reverse_facing"), 0) != 0;
    return p;
}

}  // namespace openusm::world::als

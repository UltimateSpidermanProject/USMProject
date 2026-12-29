#pragma once

// ALS motion compensators ("mocomps"): how an ALS state moves its actor.
// Ported from the PC executable (USM.exe, image base 0x400000). Tags follow
// Evidence: VERIFIED = read from the disassembly (data: measured on the
// retail corpus), INFERENCE = argued, not read, UNKNOWN = not recovered and
// never defaulted here.
//
// WHERE THE CLASS COMES FROM -- VERIFIED.
//   base_layer_scripted_state (class 0x212) carries a mocomp class id at
//   +0x54 (als_machine.h State::base_layer_field_54). The class table at
//   0x957040 maps id -> vtable (filled by 0x432B60, stores 0x4359E8..0x435B50).
//   Only base-layer states have one; layer machines never run a mocomp.
//
// RUNTIME ORDER, per ALS per frame -- VERIFIED.
//   pre-controller pass 0x49ED90 (ALS vtable 0x881460 slots +0x18..+0x38):
//     ... play_new_animations 0x4A6400 -> update_pending_params 0x4A65C0 ->
//     0x498DB0 (re-create the mocomp, see should_restart_mocomp) ->
//     0x498E20 mocomp vt+0x20 pre_anim_action(dt * time_scale)
//   controller pass 0x49EED0 -> 0x498E80: animation controller advance.
//   post pass 0x49EF00 -> 0x4AB700: mocomp vt+0x24 post_anim_action(dt *
//     time_scale). That post step is what moves the actor. While the ALS is
//     suspended (ALS+0x7C) a temporary use_anim_only (vtable 0x878410) runs
//     instead (0x4AB776).
//   time_scale: actor vt+0x10C true -> 0x4ADE50(actor vt+0x110()), else the
//   global 0x95C770+0x158 (0x498E39 / 0x4AB72A).
//
// MOCOMP VTABLE (all classes share the layout) -- VERIFIED slots:
//   +0x0C class id, +0x18 activate(als), +0x1C deactivate, +0x20 pre,
//   +0x24 post, +0x2C apply root motion (0x4A9390), +0x3C
//   set_facing_to_dir_internal (0x499E80), +0x40 set_anim_playback_speed
//   (0x4A0FC0), +0x44 movement scale (param 15, 0x4A0F60), +0x48 playback
//   speed (param 16, 0x4A0F90). motion_compensator::activate 0x4A0F30 sets
//   +4 als, +8 layer-0 machine, +0xC actor, +0x10 = 10.0.
//
// NOT PORTED (UNKNOWN unless stated): the orthonormalize after composing
// (0x48D840), set_po's basis construction (0x5BD050), and the classes listed
// kUnported in mocomp_class_info() (known, not ported: their pose is left
// alone and MocompResult::unported is set).
// The fliers among them (0x1EC, 0x1EF, 0x1FA, 0x1FD and 0x1FE) move
// by world/flight_motion, which their brain and their path use.

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "world/als_machine.h"
#include "world/combat_motion.h"

namespace openusm::world::als {

using MVec3 = std::array<float, 3>;  // x, y (up), z

// ---------------------------------------------------------------------------
// Class catalogue
// ---------------------------------------------------------------------------

// How a class moves the actor. One entry per post_anim_action family.
enum class MocompMotion : std::uint8_t {
    // 0x495810: sets the playback speed and nothing else. The clip does NOT
    // move the actor; whatever else owns the pose (code, physics) keeps it.
    kAnimOnlyNoMotion,
    // 0x4A9410 use_anim_only: pose = clip root delta composed on the pose.
    kRootMotion,
    // 0x4A13B0 with source 0x4A1260: turn toward param 27 about param 24
    // (fallbacks: actor z / actor y) at "turn rate", then root motion.
    kFaceDesiredDir,
    // 0x4A13B0 with source 0x4A4D60: as above but the up axis is always the
    // actor's own y axis (param 24 ignored).
    kFaceDesiredDirActorUp,
    // 0x4A2240: on the first frame face opposite param 55 (horizontal),
    // then root motion.
    kFaceAwayFromCombatDirOnce,
    // 0x4A3200: orientation snapped to (forward param 27, up param 24) every
    // frame, then root motion.
    kOrientFromParams,
    // 0x49AC80 (move toward a target until an eta, then a per-class mode).
    kMoveToTarget,
    // 0x4969B0: playback speed only; biped physics owns the pose. Activate
    // 0x4A48C0 applies an impulse, deactivate 0x496930 scales the velocity.
    kBipedPhysics,
    // 0x4A24E0: turn toward param 27 (projected off the actor's up) through
    // 0x495450 (web_zip::reorient), then root motion.
    kWallRun,
    // 0x4AA0E0: held by the actor in his combat target (the hero fed on by
    // Venom): 20% of the way to a point in the other's frame every frame, out
    // of sight once there, until a timer hands over to the root motion.
    kHeldByTarget,
    // 0x4959D0: the crawl web zip. The traversal runs web_zip::step_crawl and
    // owns the pose; nothing is written here.
    kWebZipCrawl,
    // 0x4A9EF0: root motion, then past clip phase 0.75 tilt the up axis
    // toward world up by the clip phase.
    kRootMotionTiltUp,
    // 0x4A1870: kFaceDesiredDir whose displacement is scaled by the param
    // block's "translate_scale". Its pre step 0x4A16B0 sets the clip speed
    // from the wanted ground speed (locomotion_playback_speed). It is the
    // Walk and RUN of every gang member, cop and mercenary.
    kLocomotion,
    // 0x4A13B0 with vt+0x54 = 0x4A1DE0 and threshold 1 (0x4959C0): the
    // pedestrians' walk. keep_on_path follows the ground and the lane.
    kPedestrian,
    // 0x4A7CC0: the ballistic jump of the bosses (Carnage, Goblin, Venom as
    // an enemy, Sable, Wolverine): gravity, an impulse, homing, a landing.
    kBallistic,
    kDirectFlight,     // VERIFIED: 0x4A55D0, world velocity then clip motion
    kElectroFall,      // VERIFIED: 0x49A260, gravity without the clip
    kZipFlight,        // VERIFIED: 0x4A7D60, Venom AI and Carnage
    // Post function not ported.
    kUnported,
};

struct MocompClassInfo {
    std::uint32_t class_id = 0;
    std::uint32_t vtable = 0;    // class table 0x957040 + 4 * id
    std::uint32_t activate = 0;  // vt+0x18
    std::uint32_t post = 0;      // vt+0x24 post_anim_action
    MocompMotion motion = MocompMotion::kUnported;
};

// Every class id the class table registers in 0x1EA..0x211. VERIFIED:
// 0x435978 -> 0x435A74 stores 0x878D80 for 0x1FE. The call is for 0x1FF.
[[nodiscard]] const MocompClassInfo* mocomp_class_info(std::uint32_t class_id) noexcept;

inline constexpr std::uint32_t kMcBeginBipedPhysics = 0x1ED;
inline constexpr std::uint32_t kMcMoveToTargetGeneric = 0x1EB;
inline constexpr std::uint32_t kMcCombatMoveAndFace = 0x1F0;
inline constexpr std::uint32_t kMcCombatMoveAndIgnoreFace = 0x1F1;
inline constexpr std::uint32_t kMcMoveToTargetFast = 0x1F2;
inline constexpr std::uint32_t kMcCrawlToAir = 0x1F5;
inline constexpr std::uint32_t kMcWallRun = 0x1F6;
inline constexpr std::uint32_t kMcCrawlTransition = 0x1F7;
inline constexpr std::uint32_t kMcBallistic = 0x1FF;
inline constexpr std::uint32_t kMcMoveToTargetNoTurn = 0x200;
inline constexpr std::uint32_t kMcPreInteract = 0x201;
inline constexpr std::uint32_t kMcAnimOnly = 0x202;
inline constexpr std::uint32_t kMcFaceAwayOnce = 0x204;
inline constexpr std::uint32_t kMcFaceDesiredDirCrawl = 0x206;
inline constexpr std::uint32_t kMcOrientFromParams = 0x207;
inline constexpr std::uint32_t kMcFaceDesiredDir208 = 0x208;
inline constexpr std::uint32_t kMcLocomotion = 0x209;
inline constexpr std::uint32_t kMcFaceDesiredDir = 0x20A;
inline constexpr std::uint32_t kMcPedestrian = 0x20B;
inline constexpr std::uint32_t kMcUseAnimOnly = 0x20D;
inline constexpr std::uint32_t kMcUseAnimOnly20E = 0x20E;
inline constexpr std::uint32_t kMcRootMotionTiltUp = 0x211;

// ---------------------------------------------------------------------------
// State flags as the animation side reads them (state +0xC word)
// ---------------------------------------------------------------------------

inline constexpr std::uint16_t kFlagNoBlend = 0x0020;        // 0x497DD4
inline constexpr std::uint16_t kFlagBlend4Frames = 0x0040;   // 0x497DD8
inline constexpr std::uint16_t kFlagBlend8Frames = 0x0080;   // 0x497DE3
inline constexpr std::uint16_t kFlagBlendByLength = 0x0100;  // 0x497DEE
inline constexpr std::uint16_t kFlagRestartMocomp = 0x0200;  // 0x498E00
inline constexpr std::uint16_t kFlagBipedPhysics = 0x0800;   // 0x49CD04
inline constexpr std::uint16_t kFlagBipedNoWarmup = 0x2000;  // 0x498F99
// 0x49BA3E: (flags >> 14) & 1 is passed to the controller's play call as a
// bool. VERIFIED that it is forwarded; what the player does with it UNKNOWN.
inline constexpr std::uint16_t kFlagPlayerBit14 = 0x4000;

// ---------------------------------------------------------------------------
// Clip playback rules
// ---------------------------------------------------------------------------

// 0x497DD0, VERIFIED: blend-in time of a base-layer clip, from the STATE
// flags and the clip duration (anim +0x38). First match wins:
//   0x20 -> 0, 0x40 -> 0.13333 (0x880B00), 0x80 -> 0.26666 (0x880AFC),
//   0x100 -> min(duration * 0.2 (0x871BD4), 0.26666), none -> 0.
// The blend is a property of the state being entered; there is no blend-out
// time: the next clip's blend-in replaces the old one.
[[nodiscard]] float blend_time(std::uint16_t state_flags, float clip_duration) noexcept;

// Looping is a property of the CLIP, not of the state: anim +0x34 bit 0
// (0x497E50 wraps the time when it is set, else clamps to the duration).
// +0x34 is PCANIM clip header word 13 (+0x38 is word 14, the duration).
// Measured on ULTIMATE_SPIDERMAN.PCPACK: 27 of 195 clips carry 0x00010001
// (usmidl, usmrun, usmwalk, usmdivefallcyc, usmswingnorm0..11, ...) and the
// other 168 carry 0x00010000.
[[nodiscard]] constexpr bool clip_loops(std::uint32_t clip_header_word13) noexcept {
    return (clip_header_word13 & 1u) != 0;
}

// 0x497E50, VERIFIED for the looping branch: frac(normalized time) *
// duration. Non-looping: the player's time clamped to the duration.
[[nodiscard]] float clip_time_seconds(float normalized_time, float player_time, float duration,
                                      bool loops) noexcept;

// 0x4A6400 -> 0x49B9A0, VERIFIED: what the base machine hands the player when
// a clip (re)starts. start_time = anim_start_frame / 30 (0x87E6D8); the
// player's "modifier" argument is the constant 1 (0x4A650E).
struct BasePlayArgs {
    float start_time = 0.0f;
    float blend_time = 0.0f;
    bool bit14 = false;
};
[[nodiscard]] BasePlayArgs base_play_args(std::uint16_t state_flags, std::int32_t anim_start_frame,
                                          float clip_duration) noexcept;

// The clips on screen and their weights: usm_anim_player<nalAnyPose, 3>
// (+0x10 count, +0x14 the clips, newest first), VERIFIED.
//   play 0x4B0530: the new clip goes on top with weight 0 and rate 1 / blend
//     (weight 1 when the blend is 0). With three clips alive the oldest is
//     first blended into the base pose (0x4AFFB0) and dropped. The base layer
//     always passes "modifier" 1 (0x4A650E), so a clip restarts even when it
//     is already on top, and two loops do not share their phase (the code
//     for both exists, 0x4B055A / 0x4B063F).
//   advance 0x4B06A0: every clip keeps running, its weight grows by dt * rate
//     (0x492940, linear), and a clip that reaches 1 deletes the older ones.
//     It runs after play in the same frame, so a new clip is first drawn with
//     dt / blend, never with 0.
//   mix 0x4B0860: base pose, then each clip from the oldest to the newest:
//     pose = blend(pose, clip, weight) (pose vt+0x34).
struct ClipLayer {
    std::uint32_t anim = 0;
    float time = 0.0f;    // unwrapped, seconds
    float weight = 1.0f;
    float rate = 0.0f;    // 1 / blend time
    float speed = 1.0f;
};
class ClipStack {
public:
    static constexpr std::size_t kClips = 3;  // 0x4B057A
    void play(std::uint32_t anim, float start_time, float blend_time);
    // `speed` is the playback speed of the newest clip.
    void advance(float dt, float speed = 1.0f) noexcept;
    void clear() noexcept { layers_.clear(); }
    // Oldest first. The first one is drawn whole. With a fourth clip the
    // first is the baked pose: a frozen clip (INFERENCE: what was blended
    // under it is lost, retail bakes the mix).
    [[nodiscard]] const std::vector<ClipLayer>& layers() const noexcept { return layers_; }

private:
    std::vector<ClipLayer> layers_;
};

// Playback speed, VERIFIED: every post_anim_action except the move-to-target
// family calls set_anim_playback_speed(param 16 if it has been set, else 1.0)
// (0x4A0F90 / 0x4A0FC0). The move-to-target family (0x49AC80) only sets it
// when param 16 is present, keeping the previous speed otherwise.
[[nodiscard]] std::optional<float> playback_speed_for(std::uint32_t class_id,
                                                      std::optional<float> param16) noexcept;

// 0x498DB0, VERIFIED: the mocomp is re-created and activated (0x498F30:
// deactivate old, create from the class table, activate) when the base
// machine's transition succeeded this frame (ALS+0x2C, the base machine's
// +0x14 status byte) AND (the class differs OR the new state has flag 0x200).
// Skipped while the ALS is suspended (ALS+0x7C).
[[nodiscard]] bool should_restart_mocomp(bool base_transition_succeeded, bool als_suspended,
                                         std::uint32_t current_class, std::uint32_t state_class,
                                         std::uint16_t state_flags) noexcept;

// 0x49CD00 (post_logic tail), VERIFIED condition: the base state has flag
// 0x800 and the actor's physical_interface flags (+0xC) do not have 0x80000
// -> enter_biped_physics (0x498F70). Inside it (VERIFIED branch, INFERENCE
// naming): without flag 0x2000 the mocomp pre, controller and mocomp post run
// once more with dt = 1/30 (0x3D088889) before physics takes over; with 0x2000
// physical_interface::set_velocity (0x4CA1C0) is called instead. So flag 0x800
// means "physics owns the position from now on".
[[nodiscard]] bool enters_biped_physics(std::uint16_t base_state_flags,
                                        bool physics_flag_80000) noexcept;

// ---------------------------------------------------------------------------
// Inputs
// ---------------------------------------------------------------------------

// The actor's abs_po rows (row-vector po: x, y = up, z = forward, position).
struct Pose {
    MVec3 x{1.0f, 0.0f, 0.0f};
    MVec3 y{0.0f, 1.0f, 0.0f};
    MVec3 z{0.0f, 0.0f, 1.0f};
    MVec3 pos{};
};

// This frame's clip root delta as the controller's vt+0x74 reports it, in
// the same row layout. VERIFIED: it starts as identity (every post fills an
// identity po first) and only its translation row is scaled by param 15.
// VERIFIED: it is composed as root * pose, a delta in the actor's local
// frame. 0x4A93D6 builds the pair {A = the root po (esi), B = the entity po
// (+0x14)} and calls 0x415A30 with this = A; 0x415A30 -> 0x48E900 writes row
// r < 3 = A's row r as a direction through B's rows and row 3 = A's position
// through B (the native rewrite of 0x48E900 in the usm_switch recompilation,
// src/vita/native.c, agrees).
struct RootDelta {
    MVec3 x{1.0f, 0.0f, 0.0f};
    MVec3 y{0.0f, 1.0f, 0.0f};
    MVec3 z{0.0f, 0.0f, 1.0f};
    MVec3 t{};
};

// What the mocomps read from the ALS (state_machine::get_param / the state
// or category param block). An absent external param reads as 0 through
// get_param; the presence tests (0x493660) are modelled by std::optional.
struct MocompParams {
    std::optional<float> p15_movement_scale;  // 0x4A0F60
    std::optional<float> p16_playback_speed;  // 0x4A0F90
    std::optional<MVec3> p24_up;
    std::optional<MVec3> p27_desired_dir;
    std::optional<MVec3> p33_target;
    std::optional<MVec3> p39_crawl_vec_b;
    std::optional<MVec3> p42_crawl_vec_a;
    std::optional<MVec3> p55_combat_dir;
    std::optional<float> p7_crawl_type;
    std::optional<float> p8_crawl_angle_deg;
    std::optional<float> p51_crawl_offset;
    float p1 = 0.0f;               // external param 1 (turn-rate fallback); writer UNKNOWN
    float p93_clip_phase = 0.0f;   // internal 93
    // Param block (state, then category; get_optional_pb_float).
    std::optional<float> pb_turn_rate;      // "turn_rate"
    std::optional<float> pb_turn_time_0;    // "turn_time_0"
    std::optional<float> pb_turn_rate_0;    // "turn_rate_0"
    std::optional<float> pb_turn_time_1;    // "turn_time_1"
    std::optional<float> pb_turn_rate_1;    // "turn_rate_1"
    std::optional<float> pb_movement_speed; // "movement_speed"
    // begin_biped_physics (0x4A48C0) param block.
    std::optional<float> pb_velocity_left_c, pb_velocity_y_left_c, pb_velocity_left_deactivate_c;
    std::optional<float> pb_force_scale, pb_force_y, pb_rotate_xz_ang;
    float p86_force = 0.0f;   // fallback for force_scale when non-zero
    MVec3 p83_force_dir{};    // 83..85
    // locomotion (0x209).
    std::optional<float> p0_ground_speed;     // 0x4A174B, wanted speed in m/s
    std::optional<float> pb_desired_speed;    // "desired_speed", before param 0
    std::optional<float> pb_translate_scale;  // "translate_scale", 0x4A1B42
    // pedestrian (0x20B): ground height and its slope along the path, a point
    // of the lane's edge, the edge's normal and the lane kind.
    float p74_ground_y = 0.0f, p75_ground_slope = 0.0f, p82_lane_kind = 0.0f;
    MVec3 p76_lane_point{}, p79_lane_normal{};
    // ballistic (0x1FF).
    float p61_max_target_drift = 0.0f;           // 0x4A3F4F
    float pb_land_max_slowdown_rate = 500.0f;    // 0x49A422
    float pb_delta_pos_z = 0.0f;                 // 0x4962A4
    bool pb_reverse_facing = false;              // 0x49A3C1
    // held by the target (0x1FC): 0x496450's param block and the other's pose.
    MVec3 pb_target_offset{};                    // "target_offset_x" / _y / _z
    float pb_target_cheat_k = 0.25f;             // "target_cheat_k", clamped 1e-4..1
    float pb_restore_visible_timer = 0.0f;       // "restore_visible_timer"
    std::optional<Pose> held_by;
    // VERIFIED: 0x4A55F0, 0x4A4510..0x4A46B0, 0x4A7E09.
    std::optional<MVec3> p30_move_dir;
    float p2_speed_rate = 0.0f;
    float p21_drop = 0.0f, p22_rise = 0.0f, p23_rise_time = 0.0f;
    float pb_zip_playback = 1.0f;
};

// 0x4A16B0 (0x209 pre step), VERIFIED: the clip speed that makes the feet
// match the wanted ground speed: desired / (|end pose translation| /
// duration). nullopt (the speed is left alone) when no speed is wanted, when
// it is negative, or when either speed is <= 0.01 (0x870F1C).
[[nodiscard]] std::optional<float> locomotion_playback_speed(const MocompParams& p, const MVec3& clip_end,
                                                             float clip_duration) noexcept;

// 0x49A1C0 (0x208 pre step), VERIFIED: the clip speed "playback_speed" of the
// state or its category, 1.0 when absent; 1.0 for every other class. Shipped
// use on the heroes: Wounded_Fireball_GG_Get_Up, 1.5.
[[nodiscard]] float pre_playback_speed(std::uint32_t class_id, StateMachine& base) noexcept;

// 0x4A1DE0 (0x20B vt+0x54), VERIFIED: the position correction after a
// pedestrian's root motion. `travelled` is this frame's horizontal root
// translation. Not included: the push away from neighbours (0x6AE3A0).
[[nodiscard]] MVec3 keep_on_path(const MVec3& position, float travelled, const MocompParams& p) noexcept;

// 0x4A0FF0, VERIFIED: the turn rate (a fraction of the remaining angle per
// second, see step) of the 0x20A family:
//   "turn_rate" pb param if present; else if "turn_time_0" is present the
//   clamped lerp (0x48C560) from (turn_time_0, turn_rate_0) to (turn_time_1,
//   turn_rate_1) evaluated at internal param 93; else external param 1 when
//   it is > 0; else the default 10.0 (0x91FA3C).
[[nodiscard]] float face_turn_rate(const MocompParams& p, float fallback = 10.0f) noexcept;

// ---------------------------------------------------------------------------
// Per-actor state and the dispatcher
// ---------------------------------------------------------------------------

struct MocompState {
    std::uint32_t class_id = 0;
    bool first_frame = true;              // 0x204 +0x14
    combat::MoveAndFace move;             // move-to-target family (+0x20..+0x64)
    bool hold_after_eta = false;          // 0x201: post-eta modes 0/0
    bool refresh_eta_every_frame = false; // 0x1F2/0x1F7: vt+0x64 = 1e-4
    bool refresh_params = true;           // 0x1F2/0x1F7: refresh slots are no-ops
    float biped_deactivate_velocity_scale = 1.0f;  // 0x1ED +0x1C
    // 0x1FF.
    MVec3 velocity{};                     // +0x24
    MVec3 impulse{};                      // +0x3C, last 83..85 applied
    std::optional<MVec3> first_target;    // +0x58 / +0x49
    bool landed = false;                  // +0x20
    float held_timer = 0.0f;              // 0x1FC +0x48
    bool held_over = false;               // 0x1FC +0x4C
    MVec3 flight_dir{};  // 0x1F9 +0x14, 0x210 +0x1C
    float zip_speed = 0.0f, zip_time = 0.0f, zip_rise = 0.0f;  // 0x4A444C, 0x4A44D5
};

struct MocompFrame {
    float dt = 1.0f / 30.0f;  // already multiplied by the time scale
    Pose pose;                // actor abs_po before the post step
    RootDelta root;           // this frame's clip root delta
    // Move-to-target family: event etas at activation (0x496C40).
    float attack_eta = -1.0f, anim_action_eta = -1.0f, clip_time_left = 0.0f;
    // 0x1FB, 0x1FF, 0x210: the height the actor's origin rests at (floor + pelvis height,
    // 0x49537C..0x4953A2) and physical_interface +0xD0.
    std::optional<float> rest_height;
    float gravity_scale = 1.0f;
};

struct MocompResult {
    Pose pose;                        // pose after the post step
    MVec3 frame_delta{};              // pose.pos - frame.pose.pos (actor vt+0x280)
    std::optional<float> playback_speed;  // set_anim_playback_speed argument, if called
    bool moved_by_clip = false;       // root motion was composed this frame
    bool physics_owns_pose = false;   // 0x1ED, 0x1F8: nothing written
    bool dest_reached = false;        // move-to-target ANIM_DEST_REACHED
    bool landed = false;              // 0x1FB, 0x1FF, 0x210: resting on the floor
    std::optional<bool> visible;      // 0x1FC: set_visible, if called
    bool unported = false;            // class not ported: pose unchanged
};

// vt+0x18 activate for `class_id`, at `pose`. VERIFIED per class; see .cpp.
[[nodiscard]] MocompState activate_mocomp(std::uint32_t class_id, const MocompParams& params,
                                          const MocompFrame& frame) noexcept;

// vt+0x24 post_anim_action. `state.class_id` must equal `class_id`.
MocompResult step_mocomp(std::uint32_t class_id, MocompState& state, const MocompParams& params,
                         const MocompFrame& frame) noexcept;

// Pieces, exposed for tests.

// 0x4A9390 (+0x2C): pose' = root (translation * param 15) composed on pose.
[[nodiscard]] Pose apply_root_motion(const Pose& pose, const RootDelta& root,
                                     std::optional<float> movement_scale) noexcept;

// 0x4958C0 -> 0x499E80 set_facing_to_dir_internal, VERIFIED: F = pose.z and
// D projected off U (0x58FFE0), both normalized (D tested against 1e-4 first,
// F falling back to D when tiny). The turn happens when F.D <= threshold or U
// differs from the actor's y axis (U.y_axis < 1); the angle is
// acos(clamp(F.D)) * min(dt * rate, 1). The new pose keeps the position, up =
// U, forward = F turned toward D (rotation sense: INFERENCE, toward D).
[[nodiscard]] Pose face_toward(const Pose& pose, const MVec3& desired_dir, const MVec3& up, float dt,
                               float threshold, float rate) noexcept;

// 0x5BF0B0, VERIFIED: |dot(normalize a, normalize b)| > 1 - tol.
[[nodiscard]] bool nearly_parallel(const MVec3& a, const MVec3& b, float tol) noexcept;

// 0x4CA060, VERIFIED: seconds until a body at `from` with upward speed `vy`
// passes `to`: the larger root of -g/2 t^2 + vy t - (to - from) = 0 with
// g = 9.8 * gravity_scale, or -1 when it never gets there.
[[nodiscard]] float fall_time(float from, float to, float vy, float gravity_scale) noexcept;

// 0x449830, VERIFIED (index table 0x449858): crawl transition types 2, 3,
// 4, 5 and 7 use +param 42; others use -param 42.
[[nodiscard]] bool crawl_type_uses_positive_vec(std::int32_t type) noexcept;

// ---------------------------------------------------------------------------
// Root motion of a clip (what the controller's vt+0x74 reports per frame)
// ---------------------------------------------------------------------------
//
// VERIFIED chain: character_anim_controller vt+0x74 (0x497FC0) -> skeleton
// vt+0x1C (0x7345A0: the first component flagged 0x2, the fakeroot) ->
// GetTrajectoryData 0x5FBA30 copies the component's 7-float pose (quat +
// translation), which GetPose fills with current * inverse(previous)
// (0x5FF018) or, across a loop wrap, current * end * inverse(previous)
// (0x5FEF3A); 0x5C76F0 turns it into the po the mocomp composes. The pure
// delta formulas are format::pcanim_root_delta / pcanim_root_wrap_delta.
//
// PCANIM_REAL_CORPUS (ULTIMATE_SPIDERMAN.PCPACK, measured with these
// functions): the samples are 30 Hz; a one-shot clip lasts (frames-1)/30 and
// its end pose is its last sample, a looping clip lasts frames/30 and its end
// pose is one sample past the last. Forward root speeds: usmrun 8.305 m/s,
// usmwalk 2.621 m/s, usmcrlrhnf1 5.526 m/s, usmcrllhnf1 5.604 m/s,
// usmcrltight 1.491 m/s, usmidl / usmcrchidl 0 (see test_als_mocomp).
//
// INFERENCE: between two samples the root is interpolated linearly (rows and
// position), the basis re-orthonormalised. The nal decompressor's own
// interpolation was not read; every locomotion clip measured has a constant
// per-frame step and no rotation, so the choice does not move them.
struct RootTrack {
    const std::vector<std::array<float, 16>>* samples = nullptr;  // PcanimPreview::fakeroot
    std::optional<std::array<float, 16>> end;                     // PcanimPreview::fakeroot_end
    bool loops = false;                                           // PcanimPreview::looping
    float duration = 0.0f;                                        // PcanimPreview::duration
};

// The absolute root at clip time `t` (clamped to [0, duration]).
[[nodiscard]] std::array<float, 16> sample_root_track(const RootTrack& track, float t) noexcept;

// The root delta between two readings of an UNWRAPPED clip clock (the ALS
// keeps time += dt, AnimationLogicSystem::frame_advance). Looping clips wrap
// (one or more whole cycles between the readings), one-shot clips clamp to
// [0, duration]. A clip that (re)started this frame is measured from its
// start time (ClipRequest::start_time). Identity when `time <= previous`
// or the track is empty.
[[nodiscard]] RootDelta clip_root_delta(const RootTrack& track, float previous_time, float time) noexcept;

// The root delta while the base clip cross-fades (0x497DD0 blend-in).
// INFERENCE: the fakeroot component's pose is blended with the same weight
// as the rest of the pose (`weight` = blend-in progress of the new clip,
// 0 = all `outgoing`); the mixer's component blend was not read. It is what
// turns idle -> run into a ramp over the run state's blend-in (0.16 s)
// instead of a jump to 8.3 m/s.
[[nodiscard]] RootDelta blend_root_delta(const RootDelta& outgoing, const RootDelta& incoming,
                                         float weight) noexcept;

// The MocompParams the post step reads, from the base machine: external
// params through the presence test 0x493660 (15, 16, 24, 27, 33, 39, 42,
// 55, 7, 8, 51; vector params read id..id+2 like get_vector_param 0x49FBC0),
// param 1, internal 93, and the float param block of the current state then
// its category (turn_rate, turn_time_0/1, turn_rate_0/1, movement_speed).
[[nodiscard]] MocompParams read_mocomp_params(StateMachine& base, AnimationLogicSystem& als);

// begin_biped_physics activate 0x4A48C0, VERIFIED arithmetic.
struct BipedPhysicsActivation {
    MVec3 velocity{};             // set_velocity argument
    bool apply_impulse = false;   // force != 0 or force_y != 0
    MVec3 impulse{};              // already divided by the mass (0x4A4BC0)
    float deactivate_velocity_scale = 1.0f;
};
[[nodiscard]] BipedPhysicsActivation biped_physics_activate(const MocompParams& p, const MVec3& velocity,
                                                            float mass) noexcept;

}  // namespace openusm::world::als

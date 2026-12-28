#pragma once

// Retail hero motion while a combo move plays, ported from the PC executable
// (USM.exe, image base 0x400000). Evidence labels: VERIFIED = read from
// the disassembly (and, for data, measured on the retail corpus); INFERENCE =
// argued, not read; UNKNOWN = not recovered, never defaulted here.
//
// The retail chain, PC_EXE:
//   1. combat_state (vtable 0x87AFC0) runs every frame (0x456AD0):
//      vt+0x4C = 0x4689E0 (victim messages, sets +0xFA), then
//      vt+0x40 = 0x4476E0(dt, move, 1, 0) which recomputes the homing
//      destination combat_state+0x68 and writes it as ALS param 33, then
//      vt+0x44 = check_for_hits. On activate (0x456CD0) +0x68 is the actor
//      position (0x456E02), +0x80 is -1 (0x456E13), +0xFA is 0, and 0x4476E0
//      runs once with its last argument 1 (0x45736E).
//   2. The hero's ALS state for the move carries a motion compensator. For
//      Spider-Man's air attacks (AirPunchFast, AirKickFast, their "2" and
//      "NoTarget" variants) it is class 0x1F0 = als::combat_move_and_face
//      (state field +0x54 measured on every Spider-Man ALS row; class table
//      store 0x4359C4 -> vtable 0x878F58, whose slot +0x0C returns 0x1F0).
//      The ALS runs it after the animation controller (0x498E20 runs the
//      no-op pre step; the per-frame body is vt+0x24 = 0x49AC80) with the
//      frame time multiplied by the world/actor time scale (0x498E46,
//      0x498E64).
//   3. The mocomp is KINEMATIC: it writes the actor's absolute pose through
//      entity_set_abs_po (0x4E1100) and records the displacement as the
//      frame delta (actor vt+0x280 = 0x4CC830). It never touches the
//      physical_interface velocity, forces or gravity.
//
// What the hero does, VERIFIED:
//   - On mocomp activation the time to the hit, "eta", is the ETA of the
//     ATTACK signal of the clip, else ANIM_ACTION, else the time left in the
//     clip; never below 1e-4 (0x496C40).
//   - While eta > 0 the position moves straight toward ALS param 33 so that it
//     arrives exactly when eta reaches 0: step = |T - P| * dt / eta, capped at
//     movement_speed * dt. movement_speed is the ALS param "movement_speed";
//     when it is -1 (its default) it is latched on the first homing frame to
//     |T - P| / eta * 1.5 + 5 (0x496E90). The facing turns toward ALS param 27
//     by the same fraction, capped by "turn_rate" (default 720 deg/s,
//     0x4A5D68).
//   - Once eta <= 0 position and orientation come from the animation's root
//     motion (mode 2, 0x497107 / 0x49731A).
//   - The frame eta crosses 0 raises event ANIM_DEST_REACHED (0x49AC40).
//
// combat_state's homing destination (0x4476E0), VERIFIED, for move kinds
// (results.field_2c) 4, 5 and 6 with a target:
//   destination = target - h * field_30 - v * field_34
// where h is the horizontal unit direction actor->target and v is (0, +-1, 0)
// toward the target's height. Kind 4 then replaces the param's y with the
// attacker's own y. Other kinds leave combat_state+0x68 as it was.

#include <array>
#include <cstdint>
#include <optional>

#include "world/combo_system.h"

namespace openusm::world::combat {

using Vec3 = std::array<float, 3>;  // x, y (up), z

// ---------------------------------------------------------------------------
// 1. combat_state homing destination (0x4476E0)
// ---------------------------------------------------------------------------

// combat_state fields that persist across frames.
struct CombatTargetState {
    Vec3 stored{};        // +0x68: destination, ALS param 33 source
    float drift = -1.0f;  // +0x80: accumulated movement of the destination
    Vec3 facing{0.0f, 0.0f, 1.0f};     // +0x38: ALS param 27 (mocomp turn target)
    Vec3 to_target{0.0f, 0.0f, 1.0f};  // +0x5C: ALS params 58 and 55
};

// 0x456CD0 (activate): +0x38 = +0x5C = the controller's world stick (vt+0x50
// with 2, 0x456D7A), +0x68 = actor position, +0x80 = -1. A kind 6 move then
// takes +0x68 from the bounce point (combat_inode vt+0x90, +0xB8) and +0x38
// from its wall normal (vt+0x94, +0xC4), 0x4571E2: see bounce_activate.
[[nodiscard]] CombatTargetState combat_state_activate(const Vec3& actor_position,
                                                      const Vec3& stick = {0.0f, 0.0f, 1.0f}) noexcept;
[[nodiscard]] CombatTargetState bounce_activate(const Vec3& stick, const Vec3& point, const Vec3& normal) noexcept;

struct CombatTargetInput {
    std::int32_t move_kind = 0;        // results.field_2c (move+0x30)
    float standoff_horizontal = 0.0f;  // results.field_30 (move+0x34)
    float standoff_vertical = 0.0f;    // results.field_34 (move+0x38)
    float tolerance = 0.0f;             // results.field_78 (move+0x7C)
    Vec3 actor_position{};             // abs_po row +0x30
    // combo current target (combat_inode+0x1C) resolved; position = its abs
    // po row +0x30, forward = row +0x20 (used when the horizontal delta is
    // below 1e-3 m, 0x447B1F).
    bool has_target = false;
    Vec3 target_position{};
    Vec3 target_forward{0.0f, 0.0f, 1.0f};
    // combat_state+0xFA. Set by 0x4689E0 when the target is lost and by a
    // drift/time test there (0x468C84). Once set the
    // destination is no longer stored.
    bool tracking_frozen = false;
    // 0x4476E0's last argument: true when called from activate/start, false
    // from the per-frame call. Kind 6 only tracks when it is false.
    bool move_starting = false;
    // ALS layer 0 ETA of ANIM_ACTION (vt+0x54). Kind 6 only tracks when <= 0.
    float anim_action_eta = 0.0f;
    // Kind 9 (Venom's claws and tentacles), 0x447BAB: the stick steers +0x38 by
    // stick * guide_speed * dt. +0x84 is BASE_AI "guide_speed", 3 by default;
    // no pack sets it.
    Vec3 stick{};
    float guide_speed = 3.0f;
    float dt = 0.0f;
};

struct CombatTargetResult {
    // false for kind 1: no ALS params are written (0x447EB2).
    bool param_written = false;
    // ALS param 33 (kTargetPos): +0x68, with y = actor y for kind 4.
    Vec3 target_param{};
    // ALS param 27 (+0x38) and 58/55 (+0x5C) after this call. For kinds
    // 2/3/4/5/6/8 with a tracked target, +0x5C becomes the unit 3D vector
    // actor -> target (0x447DEF) and +0x38 takes the PREVIOUS +0x5C (kind 2:
    // keeps +0x38), so the mocomp turns toward last frame's direction
    // (0x447DB3..0x447E32). Kind 9 follows the stick (0x447BAB).
    Vec3 facing_param{};
    Vec3 to_target_param{};
    // The destination computed this frame (kinds 4/5/6 that passed their
    // gate), whether or not it was stored.
    std::optional<Vec3> destination;
    // combat_state+0x88 (0x447955..0x447A56), queried via vt+0x64
    // (0x4476D0) at ATTACK. Target loss separately sets +0xFA.
    bool reachable = true;
};

// 0x4689E0: the ordinary target-tracking path before update_combat_target.
// A true result latches +0xFA for the rest of this move. The ATTACK
// callback independently sets the same latch when !reachable (0x4563F6).
[[nodiscard]] bool freeze_tracking(const combo::ComboMove& move, bool has_target,
                                    float drift, float elapsed, float world_step) noexcept;

// One call of 0x4476E0's destination part.
CombatTargetResult update_combat_target(CombatTargetState& state, const CombatTargetInput& in) noexcept;
[[nodiscard]] bool target_reachable(const CombatTargetInput& in) noexcept;

// The destination formula alone (0x447A9F..0x447D52), for a present target.
[[nodiscard]] Vec3 homing_destination(const Vec3& actor_position, const Vec3& target_position,
                                      const Vec3& target_forward, float standoff_horizontal,
                                      float standoff_vertical) noexcept;

// ---------------------------------------------------------------------------
// 2. als::combat_move_and_face (class 0x1F0, vtable 0x878F58)
// ---------------------------------------------------------------------------

inline constexpr std::uint32_t kCombatMoveAndFaceClass = 0x1F0;
inline constexpr std::uint32_t kCombatMoveAndIgnoreFaceClass = 0x1F1;  // vtable 0x879008
// 0x4A5D40: get_param("movement_speed", -1.0) and get_param("turn_rate",
// 720.0: push 0x44340000 at 0x4A5D68) * 0.0174532924 (0x870F14). The Spider-Man ALS rows carry no state or
// category params for the air attacks, so these defaults apply there.
inline constexpr float kDefaultMovementSpeed = -1.0f;
inline constexpr float kDefaultTurnRateDegrees = 720.0f;
inline constexpr float kDegreesToRadians = 0.0174532924f;  // 0x870F14
// 0x496FC5 / 0x496FCB: latched speed = |needed| * 1.5 + 5.
inline constexpr float kSpeedLatchScale = 1.5f;  // 0x87E708
inline constexpr float kSpeedLatchBias = 5.0f;   // 0x871BD8
inline constexpr float kMinEta = 1.0e-4f;        // 0x496DF6, 0x8711FC
inline constexpr float kTurnDeadZone = 0.01f;    // 0x870F1C / 0x87EA3C (radians)

struct MoveAndFaceParams {
    float movement_speed = kDefaultMovementSpeed;      // ALS "movement_speed"
    float turn_rate_degrees = kDefaultTurnRateDegrees;  // ALS "turn_rate"
};

// 0x496C40 + 0x496D90: the first of (ATTACK eta, ANIM_ACTION eta) that is
// >= 0 (an absent signal reports a negative eta; INFERENCE from the >= 0
// test), else the ANIM_ACTION eta; when that is not > 0, the time left in the
// clip (anim +0x38 minus the current time). Clamped to >= 1e-4.
[[nodiscard]] float initial_eta(float attack_eta, float anim_action_eta, float clip_time_left) noexcept;

// Per-actor mocomp state.
struct MoveAndFace {
    float eta = kMinEta;             // +0x64
    float movement_speed = kDefaultMovementSpeed;  // +0x44
    float turn_rate = kDefaultTurnRateDegrees * kDegreesToRadians;  // +0x48, rad/s
    Vec3 target{};                   // +0x20 (ALS param 33)
    Vec3 desired_dir{};              // +0x2C (ALS param 27)
    Vec3 up{0.0f, 1.0f, 0.0f};       // +0x38 (ALS param 24)
};

// 0x4A5BE0 + 0x4A5D40: +0x20 = actor position, +0x2C = actor z axis,
// +0x38 = actor y axis, then the params are read and eta computed.
[[nodiscard]] MoveAndFace activate_move_and_face(const Vec3& actor_position, const Vec3& actor_forward,
                                                 const Vec3& actor_up, float eta,
                                                 const MoveAndFaceParams& params = {}) noexcept;

struct MoveAndFaceFrame {
    float dt = 1.0f / 30.0f;  // already scaled by the time scale
    // ALS params present this frame (0x493660). Absent leaves the cached one.
    std::optional<Vec3> target_param;       // 33..35
    std::optional<Vec3> desired_dir_param;  // 27..29
    std::optional<Vec3> up_param;           // 24..26
    // Actor pose before the mocomp (0x4973DA copies abs_po).
    Vec3 position{};
    Vec3 forward{0.0f, 0.0f, 1.0f};  // z axis, row +0x20
    Vec3 x_axis{1.0f, 0.0f, 0.0f};   // row +0x00
    // Position after applying this frame's clip root motion (0x4AA630).
    Vec3 animated_position{};
};

struct MoveAndFaceStep {
    Vec3 position{};            // new abs position (0x4E1100)
    Vec3 frame_delta{};         // position - frame.position (0x4CC830)
    bool homing = false;        // eta was > 0: mode 1; else the clip drives (mode 2)
    // Yaw about `up`, radians, toward desired_dir (0 when inside the dead
    // zone or not homing). VERIFIED magnitude; the rotation sense (toward the
    // desired direction) is INFERENCE: 0x5BD4D0's axis convention not read.
    float turn_angle = 0.0f;
    Vec3 forward{};             // frame.forward turned by turn_angle (in plane)
    bool orientation_from_animation = false;
    bool dest_reached = false;  // ANIM_DEST_REACHED raised this frame
};

// 0x49AC80 (vt+0x24) minus the playback-speed hook (param 16, not ported):
//   refresh params (0x496E60) -> clamp eta into dt (0x497390) -> move/turn
//   (0x4973D0) -> eta -= dt (0x4973C0) -> event when |eta| < 1e-4 (0x49AC40).
MoveAndFaceStep step_move_and_face(MoveAndFace& mocomp, const MoveAndFaceFrame& frame) noexcept;

// 0x496E90, exposed for tests: one homing step from `position` with
// fraction f = dt / eta. Updates the latched movement speed.
[[nodiscard]] Vec3 move_toward_target(const Vec3& position, const Vec3& target, float dt, float f,
                                      float& movement_speed) noexcept;

// 0x4AA220's angle, exposed for tests: signed yaw toward `desired_dir`.
[[nodiscard]] float turn_toward(const Vec3& up, const Vec3& forward, const Vec3& x_axis,
                                const Vec3& desired_dir, float dt, float f, float turn_rate) noexcept;

// 0x48A720: atan2(y, x) with the retail guards (|x| <= 1e-3 -> +-pi/2 by the
// sign of y, or 0 when |y| <= 1e-3 too).
[[nodiscard]] float retail_atan2(float y, float x) noexcept;

// Convenience: the move data 0x4476E0 reads.
[[nodiscard]] CombatTargetInput target_input_for(const combo::ComboMove& move) noexcept;

}  // namespace openusm::world::combat

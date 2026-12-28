#pragma once

// Retail jump launch, per jump type, as pure functions.
//
// Ported from the PC executable (USM.exe, image base 0x400000). Every rule
// below is tagged with the retail address it was read from; tags follow
// Evidence (VERIFIED = read from the disassembly, INFERENCE = argued, not
// read; UNKNOWN = not recovered, never defaulted here).
//
// The retail flow, PC_EXE:
//   jump_state::initiate (0x4599C0) switches on hero_inode+0x50 (jump type,
//   jump table 0x45A46C over 0..20). Each case writes the air-control scale
//   jump_state+0x94 and its ramp rate +0x98, calls one launcher that writes the
//   launch force jump_state+0x4C, and initiate ends with
//   physics_inode 0x68B190 -> physical_interface vtable+0x2C (0x4ECFF0,
//   apply_force_increment, force type 1). On the default (non-biped,
//   non-prop) branch that ADDS force/mass to a pending increment
//   (physical_interface+0x38), and 0x4F8590 adds that increment to the
//   velocity on the next physics step. A launch therefore ADDS to the current
//   velocity; launchers that want a clean start overwrite the velocity first
//   (set_velocity 0x68B0B0 / cancel_all_velocity 0x4CEDA0), and that write is
//   reported in LaunchResult::velocity.

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

namespace openusm::world::jump {

using Vec3 = std::array<float, 3>;

// PC_EXE: g_gravity at 0x921E3C.
inline constexpr float kGravity = 9.8f;

enum class JumpType : std::uint8_t {
    Fall = 0,
    Run = 1,
    Double = 2,
    DoubleIdle = 3,
    OffWall = 4,
    WallRelease = 5,
    WallIdle = 6,
    WallRun = 7,
    WallCrawl = 8,
    ToSwing = 9,
    SlowSwing = 10,
    FastSwing = 11,
    ZipGround = 12,
    ZipAir = 13,
    GlassHouse = 14,
    SuperJumpRun = 15,
    SuperJumpWallIdle = 16,
    SuperJumpWall = 17,
    InstantSuperJumpWall = 18,
    PoleSwing = 19,
    FlyingStart = 20,
};
inline constexpr int kJumpTypeCount = 21;

struct ParamNames {
    std::string_view height, distance;
};

// PC_EXE: jump_params[21] at 0x958CD0, 16-byte entries {height hash,
// distance hash}. Names recovered from the string_hash initialisers
// (push 0; push cstr; push 0; mov ecx, global; call 0x547A00).
[[nodiscard]] const std::array<ParamNames, kJumpTypeCount>& jump_param_names() noexcept;

// PC_EXE 0x4BD9E0 physical_interface::calculate_force_vector.
// g = 9.8 * gravity_multiplier. Heights below 0.01 become 0.01 (0x4BDA0F).
// If g <= 0 both outputs stay 0. vertical = sqrt(2*h*g); airtime T = 2v/g;
// horizontal = distance / T when |T| > 1e-4, else 0.
struct ForceComponents {
    float vertical = 0, horizontal = 0;
};
[[nodiscard]] ForceComponents calculate_force_vector(float height, float distance,
                                                     float gravity_multiplier) noexcept;

// PC_EXE 0x44A580: dir * horizontal + up * vertical. The direction keeps its
// magnitude; it is not normalised.
[[nodiscard]] Vec3 combine_force(const Vec3& direction, const Vec3& up, float height,
                                 float distance, float gravity_multiplier) noexcept;

// PC_EXE 0x44A640 compute_force: as combine_force, but `up` is negated when
// the height is negative (0x44A6D6). The height itself is passed on unchanged,
// so calculate_force_vector then clamps it to 0.01.
[[nodiscard]] Vec3 compute_force(const Vec3& direction, const Vec3& up, float height,
                                 float distance, float gravity_multiplier) noexcept;

// PC_EXE 0x4BDCB0 physical_interface::calculate_perfect_force_vector.
// g' = 9.8*mult*0.5; vy = sqrt((max_y-start.y)*g'*4); T = vy/(2g') +
// sqrt((max_y-target.y)/g'); result = ((tx-sx)/T, vy, (tz-sz)/T). There are
// no guards: a negative radicand yields NaN, exactly as the x87 code would.
[[nodiscard]] Vec3 calculate_perfect_force_vector(const Vec3& start, const Vec3& target, float max_y,
                                                  float gravity_multiplier) noexcept;

// Which retail routine writes jump_state+0x4C.
enum class Launcher : std::uint8_t {
    None,           // initiate writes no force for this type/phase
    ZeroForce,      // initiate stores the zero vector 0x958080 (BSS)
    Ground,         // 0x44AB30 initiate_from_ground
    Air,            // 0x44B220 initiate_from_air
    Wall,           // 0x459630 (wall family)
    FromWall,       // 0x44A770 initiate_from_wall (no calculate_force_vector)
    Swing,          // 0x44ADA0 initiate_from_swing
    ZipAir,         // 0x459770
    GlassHouse,     // 0x44B300
    SuperJump,      // 0x44AD40: actor up.y > 0.98 -> Ground, else FromWall
    SuperJumpWall,  // 0x44AD70: always Ground (its 0.98 compare is dead)
    PoleSwing,      // 0x44B120
};

// When jump_state+0x83 (jets air control enabled) is set.
enum class AirControlStart : std::uint8_t {
    // frame_advance_jump_type_specifics (0x469AC0) sets it on the first frame
    // after initiate (byte table 0x469ED8 index 0 or 1). Because
    // jump_state::frame_advance (0x473E70) runs process_flying -> apply_jets
    // (0x46A02F) BEFORE the specifics (vtable+0x40), the jets do not act on
    // the activation frame itself.
    FirstFrame,
    // Set right after the phase-two initiate (0x469E45, 0x469CD8, 0x469B79).
    AfterPhaseTwo,
    // Set inside initiate itself (type 18, 0x459CEC).
    AtInitiate,
};

// Which button release turns on the jump_mario release brake (+0x82) in
// apply_jets (0x458B46..0x458BEC).
enum class ReleaseButton : std::uint8_t {
    None,       // no button test; +0x82 only set by code (e.g. 0x469C6A)
    Jump,       // controller button 7 (types 1,2,3,4,6,7,8,19; 0x458B82)
    SuperJump,  // controller button 12 (types 15,16,17,18; 0x458B4C)
};

struct JumpTypeTraits {
    // Launcher used by a single-phase type, or by phase two of a two-phase type.
    Launcher launcher = Launcher::None;
    // Two-phase types run initiate twice: phase one while hero_inode+0x7C is
    // clear (it sets the flag), phase two from frame_advance_jump_type_specifics
    // once the wind-up animation ends (it clears the flag after the call).
    bool two_phase = false;
    Launcher phase_one_launcher = Launcher::None;
    // jump_state+0x94 and +0x98 written by initiate (0x91F6F4 = 1.0,
    // 0x91F6EC = 0.4, 0x91F6F0 = 2.0, immediate 0.5).
    float air_control_scale = 1, air_control_rate = 0;
    AirControlStart air_control_start = AirControlStart::FirstFrame;
    ReleaseButton release_button = ReleaseButton::None;
};
[[nodiscard]] JumpTypeTraits jump_type_traits(JumpType type) noexcept;

struct LaunchContext {
    JumpType type = JumpType::Run;
    // hero_inode+0x7C at the initiate call. Only read by the two-phase types.
    bool phase_two = false;
    // hero_inode+0x54, the previous jump type (read by Launcher::Air).
    JumpType previous_type = JumpType::Fall;
    // physics_inode abs_po rows (0x68B030): +0x10 up, +0x20 forward, +0x30 position.
    Vec3 actor_up{0, 1, 0}, actor_forward{0, 0, 1}, actor_position{};
    // controller_inode vtable+0x50 axis 0 (world-space stick, with magnitude).
    Vec3 stick{};
    // UNKNOWN source: (controller_inode+0xC)->+0x8C vtable+0x4C, a float that
    // multiplies the stick in initiate_from_ground (0x44ABAE). Caller supplies.
    float stick_scale = 1;
    // physical_interface velocity before initiate (0x68B120).
    Vec3 velocity{};
    // hero_inode+0x1B0 line_info +0x24: the normal of the current crawl surface
    // (also +0x1D4 in initiate, 0x45A095). Read by Launcher::Wall.
    Vec3 surface_normal{};
    // physical_interface+0xD0, read by 0x68B170 when the force is built.
    float gravity_multiplier = 1;
    // BASE_AI jump_<type>_height / _distance (jump_params[type]). Not read by
    // PoleSwing (constants) nor ZipAir (web_zip params).
    float height = 0, distance = 0;
    // Swing (0x44ADA0): jump_from_swing_y_bias, jump_from_swing_vel_mul,
    // web_swing_jump_nerf_threshhold, swing_inode+0x28 (swing time).
    float swing_y_bias = 1, swing_vel_mul = 1, swing_nerf_threshold = 0, swing_time = 0;
    // ZipAir (0x459770): web_zip_inode+0x34 target, web_zip_distance_limit,
    // web_zip_arc_height.
    Vec3 zip_target{};
    float zip_distance_limit = 0, zip_arc_height = 0;
    // GlassHouse (0x44B300): glass_house_inode+0x24 point.
    Vec3 glass_house_target{};
    // FlyingStart: initiate writes no force, so the previous jump_state+0x4C
    // is applied again. Who fills it beforehand is UNKNOWN.
    Vec3 carried_force{};
};

struct LaunchResult {
    // Physics velocity after the launcher's own set_velocity / cancel writes,
    // and before the force is added. Equals the context velocity when the
    // launcher writes none (velocity_written == false).
    Vec3 velocity{};
    bool velocity_written = false;
    // jump_state+0x4C, applied through apply_force_increment.
    Vec3 force{};
    float air_control_scale = 1, air_control_rate = 0;
    // jump_state+0x83 when initiate returns (only type 18 leaves it set).
    bool air_control_on = false;
    // New actor z axis when the launcher reorients the actor (FromWall:
    // po(z=dir, y=world up) 0x44A9A0/0x44A9B2; GlassHouse 0x44B4F3/0x44B501).
    std::optional<Vec3> facing;
    // The launcher that actually ran (SuperJump resolved to Ground/FromWall).
    Launcher launcher = Launcher::None;
};

// One call of jump_state::initiate (0x4599C0) for ctx.type / ctx.phase_two.
// Not modelled (they need the world, the animation system or the controller):
// phase one of types 4/5/6/8 may switch the type to 5 from two raycasts
// (0x45A168..0x45A1EC) and sets physical_interface+0xA4 to 0.5 or 0.1; type 7
// phase one sets it to 0.5; type 17 sets a gravity vector; initiate also
// seeds the gravity phase (already ported in WalkController).
[[nodiscard]] LaunchResult initiate_launch(const LaunchContext& ctx) noexcept;

// PC_EXE 0x4ECFF0 default branch + 0x4F8590: velocity + force/mass; a mass of
// exactly 0 applies nothing (0x4ED051). The hero's mass is the data-driven
// "MASS" ifc number (0x4C9500 -> physical_interface+0x10); its value is
// UNKNOWN, so it is a required argument here.
[[nodiscard]] Vec3 apply_force_increment(const Vec3& velocity, const Vec3& force, float mass) noexcept;

// The velocity on the physics step after initiate: result.velocity + force/mass.
[[nodiscard]] Vec3 launch_velocity(const LaunchResult& result, float mass) noexcept;

// PC_EXE 0x449F30, called first thing in apply_jets (0x4588B9): when
// |rate| >= FLT_EPSILON (0x87E678) the scale moves by rate*dt, clamped to [0,1].
[[nodiscard]] float advance_air_control_scale(float scale, float rate, float seconds) noexcept;

// PC_EXE process_flying (0x469EF0), on a jump-button press in the air:
// 0x449DF0 + a surface test -> type 4; else 0x449D90 -> type 3 when the stick
// is neutral (controller vtable+0x4C), type 2 otherwise. Both are skipped when
// the BASE_AI int named by the hash global 0x9584E8 (loco_allow_super_jump)
// is 1. time_in_jump is hero_inode+0x70.
[[nodiscard]] bool can_jump_off_wall_from_air(JumpType current, bool air_control_on,
                                              float time_in_jump) noexcept;
[[nodiscard]] bool can_double_jump(JumpType current, bool air_control_on, float time_in_jump) noexcept;
[[nodiscard]] JumpType double_jump_type(bool stick_neutral) noexcept;

}  // namespace openusm::world::jump

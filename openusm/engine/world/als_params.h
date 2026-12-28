#pragma once

// What hero gameplay feeds into the ALS (animation logic system) state machine.
//
// Ported from USM.exe (PC, image base 0x400000). Every rule cites the retail
// routine it was read from. Evidence labels:
//   VERIFIED  the control flow / constant was read from the disassembly.
//   INFERENCE argued from a name or from usage, not read to the bottom.
//   UNKNOWN   not recovered; exposed as caller input or reported as absent,
//             never defaulted to a guessed value.
//
// The retail plumbing (VERIFIED):
//   * External params (ids < 91) are written as an als::param_list: the
//     writers build the list with add_param (0x499620, one float) and
//     add_param3 (0x499690, writes id, id+1, id+2 from a vector3d), then call
//     state_machine vtable+0x08 (set_desired_params, list append +
//     cull_duplicates_keep_last 0x49E1D0) on ALS layer 0 (0x689BA0(0)).
//     StateMachine::set_desired_param of the ported machine is that append.
//   * Category requests go through als_inode::request_category_transition
//     (0x689D80, args hash, layer, a4, a5, force). Unless `force` is set it
//     does nothing when the layer's current category already equals the hash
//     (vfunc+0 get_category_id compare at 0x689DC6); otherwise it calls the
//     layer's vtable+0x10 (request_category_transition).
//   * als_inode 0x689D20 calls the layer's vtable+0x24 (force_als_state).
//   * Internal params 91..129 come from state_machine::get_internal_param
//     (0x49CFD0, switch table 0x49DEBC over id-91). Vector-valued external
//     params are read through get_vector_param (0x49FBC0): ids < 91 read
//     params id, id+1, id+2; ids 108..117 read the actor's abs_po rows.

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include "world/als_machine.h"
#include "world/jump_types.h"

namespace openusm::world::als_params {

using Vec3 = std::array<float, 3>;  // x, y (up), z

// ---------------------------------------------------------------------------
// External parameter ids (< 91). Writer addresses are the add_param sites.
// "meaning" is what the writer stores; how the ALS data uses it is noted where
// the Spider-Man / Venom data filters on it.
// ---------------------------------------------------------------------------
// run_state::frame_advance 0x47386E: |controller axis (vtable+0x54) xy| * 7.0
// (0x87EFB8), 0 when loco_allow_walk_run is 0 or the axis is neutral.
// jump_state::apply_jets 0x458B41: 5.0 when the stick is not neutral, else 0.
// Spider-Man data: idle < 0.1 <= walk < 6 <= run; land-to-run when >= 3.
inline constexpr std::uint32_t kSpeed = 0;
// crawl_params_record::update_crawl_transition_als_params 0x694180. The
// field meanings come from the record's producers (CrawlParamsRecord below).
// Param 6 is also written 1.0 by hero_inode::update_crawl_als_params
// (0x6A6782), so outside a transition it reads "not tight".
// Spider-Man data: 6 < 0.5 selects the tight crawl clips.
inline constexpr std::uint32_t kCrawlNotField4 = 6;       // 0x6941D0: !record+0x4 (not tight)
inline constexpr std::uint32_t kCrawlTransitionType = 7;  // 0x6941E9: record+0x0 (int)
inline constexpr std::uint32_t kCrawlField0C = 8;         // 0x69421D: record+0xC (side, deg)
inline constexpr std::uint32_t kCrawlField08 = 9;         // 0x694203: record+0x8 (corner, deg)
// jump_state::initiate_from_swing 0x44B047 / 0x44B06A: swing_inode+0x8C and
// +0x90 (radians) times 57.2957763 (0x87E734). Meaning of the fields UNKNOWN.
inline constexpr std::uint32_t kSwingExitAngleA = 10;
inline constexpr std::uint32_t kSwingExitAngleB = 11;
// 0x47DD6F (swing state, swing_state+0x80): value not traced, UNKNOWN.
inline constexpr std::uint32_t kSwingParam13 = 13;
// 0x44B024: horizontal length of the exit velocity (before the 35 clamp).
inline constexpr std::uint32_t kSwingExitSpeed = 14;
// hero_inode::frame_advance 0x6A7B3F: swing button hold time + 0.05
// (0x87EEE4) while the button is down and not flagged 0x20, else 0.
inline constexpr std::uint32_t kSwingButtonHold = 17;
// hero_inode wall-run update 0x6A68C2: see wall_run_side().
inline constexpr std::uint32_t kWallRunSide = 18;
// hero_inode::frame_advance 0x6A7B5C: hero_inode+0x238, seconds without
// controller motion force (> 1e-4 resets it). Idle fidget needs >= 3.0001.
inline constexpr std::uint32_t kIdleTime = 19;
// 20 is filtered by Spider-Man (Jump_From_Swing) but no add_param writer was
// found; UNKNOWN.
inline constexpr std::uint32_t kParam20 = 20;
// Vector params (id, id+1, id+2).
inline constexpr std::uint32_t kUp = 24;             // run activate 0x458663: (0,1,0)
inline constexpr std::uint32_t kDesiredDir = 27;     // run 0x473C03..0x473DEF, jets 0x458F36
inline constexpr std::uint32_t kMoveDir = 30;        // run 0x473DFF
inline constexpr std::uint32_t kTargetPos = 33;      // combat 0x447EFF (read by internal 126)
inline constexpr std::uint32_t kSurfaceVec = 36;     // read by internal 96/97; writer UNKNOWN
inline constexpr std::uint32_t kCrawlVecB = 39;      // 0x69423B: record+0x1C
inline constexpr std::uint32_t kCrawlVecA = 42;      // 0x69422C: record+0x10
inline constexpr std::uint32_t kWallJumpVec = 45;    // initiate_from_wall 0x44A770
inline constexpr std::uint32_t kParam48 = 48;        // read by internal 99/100; writer UNKNOWN
inline constexpr std::uint32_t kCrawlField28 = 51;   // 0x694255: record+0x28
// run_state::frame_advance 0x473917: 1.0 when the layer-0 category is
// Idle_Walk_Run AND lock_on_target is set AND a quick target is valid.
inline constexpr std::uint32_t kLockOnStrafe = 52;
// Reaction code: combat move start 0x447F24 writes 1.0 (attacker flag +0xFA);
// 0x6A4E83 writes 4.0 (subdued), 0x6AFCA7 writes 0.0. Hit-react values UNKNOWN.
inline constexpr std::uint32_t kReaction = 54;
inline constexpr std::uint32_t kCombatDirA = 55;     // combat 0x447EEF (same vector as 58)
inline constexpr std::uint32_t kCombatDirB = 58;     // combat 0x447EE3
// jump_state::apply_jets 0x458B26: jump_state+0x78 = apex_y - pos.y once the
// hero is below the apex, else -1. Spider-Man dive landing: >= 50 BigFallHF.
inline constexpr std::uint32_t kFallDistance = 69;
// hero_inode::frame_advance 0x6A7B79: hero_inode+0x244 = pos.y - hit.y of a
// ray from the position 10 units straight down (0x937F6C), 10 when it misses.
inline constexpr std::uint32_t kGroundDistance = 70;
// crawl_state::update_wallrun 0x44B98C: crawl state +0x34, a "turned or
// facing down" measure (crawl_wallrun_params). Spider-Man Wall_Run state
// (01308084) leaves on 72 > 0.5.
inline constexpr std::uint32_t kParam72 = 72;
inline constexpr std::uint32_t kWallRunDeviation = 72;
// crawl_state::update_wallrun 0x44B9A1: 1.0, or 0.7 + 0.3 * (1 - min(t/2, 1))
// while layer 0 is in the Wall_Run state.
inline constexpr std::uint32_t kWallRunBlend = 16;

// ---------------------------------------------------------------------------
// Internal parameter ids (91..129), PC 0x49CFD0.
// ---------------------------------------------------------------------------
inline constexpr std::uint32_t kClipElapsed = 91;     // controller vfunc+0x38: phase*duration
inline constexpr std::uint32_t kClipCycleTime = 92;   // vfunc+0x30: time within the cycle
inline constexpr std::uint32_t kClipPhase = 93;       // vfunc+0x40: unwrapped normalized time
inline constexpr std::uint32_t kClipCycleNorm = 94;   // 92 / duration
inline constexpr std::uint32_t kTurnAngle = 95;
inline constexpr std::uint32_t kSurfaceTilt = 96;
inline constexpr std::uint32_t kSurfaceTiltSigned = 97;
inline constexpr std::uint32_t kHeadingParam58 = 101;
inline constexpr std::uint32_t kHeadingParam58b = 102;
inline constexpr std::uint32_t kCameraAngle = 103;
inline constexpr std::uint32_t kPosX = 105;
inline constexpr std::uint32_t kPosY = 106;
inline constexpr std::uint32_t kPosYAgain = 107;
inline constexpr std::uint32_t kAxisY0 = 108;          // 108..110 actor y axis
inline constexpr std::uint32_t kAxisX0 = 111;          // 111..113 actor x axis
inline constexpr std::uint32_t kDesiredPitch = 114;
inline constexpr std::uint32_t kAxisZ0 = 115;          // 115..117 actor z axis
inline constexpr std::uint32_t kVelocity0 = 118;       // 118..120 velocity
inline constexpr std::uint32_t kAltitude = 121;
inline constexpr std::uint32_t kHeadingCombatDir = 124;
inline constexpr std::uint32_t kHeadingMoveDir = 125;
inline constexpr std::uint32_t kTargetDistance = 126;
inline constexpr std::uint32_t kHeadingDesiredDir = 127;
inline constexpr std::uint32_t kHeadingQuadrant = 128;
inline constexpr std::uint32_t kPhysicsFlag = 129;

// The animation clip as the controller reports it. The ALS machine keeps an
// unwrapped clip clock (AnimationLogicSystem clip().time, seconds since the
// clip started); the player's phase is time / duration.
struct ClipClock {
    bool valid = false;  // anim handle valid (0x4AD1A0); false -> 91..94 read 0
    float time = 0;      // unwrapped seconds
    float duration = 0;  // anim+0x38
    bool looping = false;  // anim+0x34 bit0 (0x497E64)
};

// Actor and physics state read by the internal parameters.
struct InternalInputs {
    ClipClock clip;
    // abs_po rows (0x48AC20): x +0x00, y +0x10, z +0x20; position 0x48AC00.
    Vec3 x_axis{1, 0, 0}, y_axis{0, 1, 0}, z_axis{0, 0, 1}, position{};
    // actor vfunc+0x124 has_physical_ifc. Ids 118..122, 129 read the
    // physical interface; 121/122/129 return 0 without it.
    bool has_physics = false;
    Vec3 velocity{};  // physical_interface 0x4CA0D0
    // physical_interface 0x4DF450: pos.y - 0x4BCC50() - pi+0xFC, or pi+0xF0
    // when pi+0xFC == -10000. The caller supplies the routine's result and
    // pi+0xF0 (121 falls back to it when the result is exactly -10000).
    float altitude = 0;
    float altitude_fallback = 0;  // pi+0xF0
    // 129: pi+0xC bit 0x80000 AND 0x4CF1E0() (meaning of both UNKNOWN).
    bool physics_flag_129 = false;
    // 103: game 0x514A50(0) = current view camera; its abs_po z row.
    std::optional<Vec3> camera_z;
};

// Reads an external param of the same machine (get_param: pending list,
// then 0 when absent).
using ExternalReader = std::function<float(std::uint32_t id)>;

// get_internal_param (0x49CFD0). Returns nullopt for 104 (the machine
// computes it), for ids outside 91..129, and for the UNKNOWN entries:
//   98  enters the vector math on uninitialised stack locals (0x49D43B);
//   99, 100 read params 45 and 48 through routines not ported (0x5B8DB0);
//   122 depends on 0x4BDC20 (not ported);
//   123 is the switch default (retail returns 0.0; reported as 0).
[[nodiscard]] std::optional<float> internal_param(std::uint32_t id, const InternalInputs& in,
                                                  const ExternalReader& external);

// Installs internal_param on `als.internal_param`, reading external vector
// params from the base layer (layer 0). INFERENCE: the retail switch reads
// the params of the machine it is evaluated for; the callback API carries
// only the id, so layers are answered from layer 0. `in` must outlive `als`'s
// use of the callback.
void bind_internal_params(als::AnimationLogicSystem& als, const InternalInputs* in);

// ---------------------------------------------------------------------------
// Output of one frame of feeding.
// ---------------------------------------------------------------------------
struct ParamWrite {
    std::uint32_t id = 0;
    float value = 0;
};

struct CategoryRequest {
    std::uint32_t hash = 0;
    // a6 of 0x689D80: request even when the category is already current.
    bool force = false;
    // 0x689D20 force_als_state (hash is a STATE id) instead of a category.
    bool force_state = false;
};

struct FrameOutput {
    std::vector<ParamWrite> params;          // in retail write order
    std::vector<CategoryRequest> requests;   // in retail call order
};

void add_param(FrameOutput& out, std::uint32_t id, float value);
void add_param3(FrameOutput& out, std::uint32_t id, const Vec3& v);  // 0x499690

// Hands the output to the machine: params through set_desired_param in order
// (the machine keeps the last of duplicates, as cull_duplicates_keep_last),
// then each request through 0x689D80's same-category gate.
void apply(const FrameOutput& out, als::StateMachine& layer0);

// ---------------------------------------------------------------------------
// Retail writers, one per routine. Each appends to `out`.
// ---------------------------------------------------------------------------

// hero_inode::frame_advance (0x6A7950), every frame for the hero.
struct HeroInodeInput {
    float dt = 0;
    // 0x5C4DD0 hit of the segment pos -> pos - (0,10,0): the hit point's y.
    std::optional<float> ground_hit_y;
    float position_y = 0;
    // player controller gb_swing (0x449B50): flag byte +0x32 bit0 (down),
    // bit5 (suppressed), hold time +0x1C.
    bool swing_down = false, swing_flag20 = false;
    float swing_hold = 0;
    // player controller vtable+0x4C (motion force); > 1e-4 resets 19.
    float motion_force = 0;
};
struct HeroInodeState {
    float idle_time = 0;        // hero_inode+0x238
    float ground_distance = 0;  // hero_inode+0x244
};
void hero_inode_frame(HeroInodeState& st, const HeroInodeInput& in, FrameOutput& out);

// run_state::activate (0x4584E0): YVEC into 24, then Idle_Walk_Run (a4=1,
// force 0) unless the category is Jump_Land or the layer is not interruptable.
struct RunActivateInput {
    std::uint32_t current_category = 0;  // layer 0 get_category_id
    bool interruptable = true;           // layer 0 vtable+0x14
};
void run_state_activate(const RunActivateInput& in, FrameOutput& out);

// run_state::frame_advance (0x473650) param block.
struct RunInput {
    bool loco_allow_walk_run = true;  // pb int (0x958E5C); 0 forces speed 0
    bool stick_neutral = true;        // controller vtable+0x4C(0)
    float raw_stick_x = 0, raw_stick_y = 0;  // controller vtable+0x54(0) [0],[1]
    Vec3 world_stick{};               // controller vtable+0x50(0), unnormalised
    // Input action states 0x10, 0x12, 0x13 (0x821E90); the camera branch is
    // taken when a > 0.8 && b < 0.8 && c < 0.8 (0x87E72C).
    float action_10 = 0, action_12 = 0, action_13 = 0;
    Vec3 camera_z{0, 0, 1};           // current view camera abs_po z row
    Vec3 actor_z{0, 0, 1};
    Vec3 actor_position{};
    std::uint32_t current_category = 0;
    // 52 chain: lock_on_target pb int (0x958E54) != 0, target handle
    // resolves (0x6016C0) and the controller vfunc+0x70 is true.
    bool lock_on_target = false;
    bool quick_target_valid = false;
    Vec3 target_position{};
};
struct RunState {
    // run_state +0x30 / +0x3C: the last hero / target positions used for the
    // lock-on facing (0.3 m hysteresis). Zero on activate (0x45860D).
    Vec3 last_hero{}, last_target{};
};
void run_state_frame(RunState& st, const RunInput& in, FrameOutput& out);

// jump_state::initiate (0x4599C0): the category (or forced state) the jump
// type requests. Wall family (4,5,6,8) phase one picks among four categories
// from two collision probes (0x5BF0B0) and a pb int; the caller supplies the
// probe results.
struct JumpInitiateInput {
    jump::JumpType type = jump::JumpType::Run;
    bool phase_two = false;            // hero_inode+0x7C
    bool wall_probe_hit = false;       // first 0x5BF0B0 at 0x45A168
    bool ceiling_probe_hit = false;    // second at 0x45A1B4 (only if the first hit)
    bool loco_allow_super_jump = false;  // pb int 0x95928C ("loco_allow_super_jump")
};
void jump_initiate(const JumpInitiateInput& in, FrameOutput& out);

// jump_state::apply_jets (0x458890) param block.
struct JumpJetsInput {
    Vec3 velocity{};          // physics 0x68B120
    float position_y = 0;     // physics 0x68AFF0 +4
    bool stick_neutral = true;
    Vec3 world_stick{};       // controller vtable+0x50(0)
    Vec3 actor_z{0, 0, 1};
    jump::JumpType type = jump::JumpType::Run;
    bool jets_on = false;     // jump_state+0x83
    Vec3 gravity_vec{};       // physical_interface+0x74; 24 = its negation
};
struct JumpState {
    float apex_y = -1000000.0f;   // jump_state+0x90, set by initiate (0x459A7F)
    float fall_distance = -1.0f;  // jump_state+0x78
};
void jump_apply_jets(JumpState& st, const JumpJetsInput& in, FrameOutput& out);

// jump_state::frame_advance (0x473E70): Jump_Dive_Fall once per jump.
struct DiveFallInput {
    jump::JumpType type = jump::JumpType::Fall;
    bool has_dive_fall = false;     // pb int 0x958558
    bool ground_within_15 = true;   // 0x44A150: 15-unit ray down hits
    bool blocker_24_is_2 = false;   // (hero_inode+0x34)->+0x24 == 2, UNKNOWN meaning
};
struct DiveFallState {
    bool requested = false;  // jump_state+0x81
};
void jump_dive_fall(DiveFallState& st, const DiveFallInput& in, FrameOutput& out);

// jump_state::initiate_from_swing (0x44ADA0) param block.
struct JumpFromSwingInput {
    Vec3 velocity{};
    float y_bias = 1, vel_mul = 1;  // jump_from_swing_y_bias / _vel_mul
    float swing_angle_8c = 0, swing_angle_90 = 0;  // swing_inode, radians
};
void jump_from_swing_params(const JumpFromSwingInput& in, FrameOutput& out);

// ---------------------------------------------------------------------------
// Wall crawl.
//
// crawl_params_record (hero_inode+0x20C) describes one Crawl_Transition. Its
// producers (all VERIFIED from the disassembly unless tagged):
//   type 0  hero_inode::engage_water_exit 0x6944D0, and every auto attach of
//           crawl_is_eligible_internals 0x6A6900 (from swing, web zip, jump):
//           the Spider-Man data has no rule for 0 and falls back to the last
//           unfiltered rule, usmfall2wall (994DD456).
//   type 1  check_interior_transition 0x47B1E0: a surface AHEAD (wall in
//           front, or the floor when crawling down onto it).
//   type 2  check_exterior_transition 0x47BFF0: going OVER an edge onto the
//           surface beyond it (top of a wall, ledge -> face below).
//   type 3  check_exterior_transition, "up-righted" floor result with a lip
//           (something within 0.9 below the far side): usmcrlhopfence.
//   type 4  as 3 but nothing within 1.1 below: usmcrlhop2fly. Finishing it
//           calls 0x68A7F0 and posts 0x48 (fall) instead of 0x47.
//   type 5  usmexttrn180 in the data. No writer of 5 into a hero record was
//           found in the image (UNKNOWN; possibly unused).
//   type 6  crawl_is_eligible_internals from RUN: closest corner ahead
//           (usmrun2wallcrl, 09A5424F).
//   type 7  crawl_is_eligible_internals from RUN: a successful exterior check
//           retagged 7 at 0x6A6D21 (usmexttrn, 99C9B2F0): run off an edge.
// ---------------------------------------------------------------------------
enum class CrawlTransitionType : std::int32_t {
    None = 0,
    Interior = 1,
    Exterior = 2,
    HopFence = 3,
    HopToFly = 4,
    Turn180 = 5,
    RunToWall = 6,
    RunOffEdge = 7,
};

struct CrawlParamsRecord {
    std::int32_t field_0 = 0;  // +0x0 crawl_transition_type -> param 7
    bool field_4 = false;      // +0x4 tight (narrow-gap clips) -> param 6 = !tight
    bool field_5 = false;      // +0x5 up-righted floor result; no ALS param
    // +0x8 corner angle, degrees: 135 when dot(new normal, old up) >= sin(22.5)
    // (0.3826834), else 90. Floor results and types 0/6: 90. -> param 9.
    float field_8 = 0;
    // +0xC side, degrees: +-45 when |dot(new normal, old x)| >= 0.5, else 0
    // (sign per check, see crawl_check_*). -> param 8.
    float field_c = 0;
    Vec3 field_10{};  // +0x10 new surface normal ((0,1,0) for floor results) -> 42..44
    Vec3 field_1c{};  // +0x1C surface hit position -> 39..41
    float field_28 = 0;  // +0x28 reach length (table value * render scale z) -> 51
};
void crawl_transition_params(const CrawlParamsRecord& r, FrameOutput& out);

// A collision answer for one probe segment. `noncrawlable` is
// hero_inode 0x68A9D0 on the hit (entity flags +0x4 bit 11 or +0x8 bit 15,
// entity+0x54 vf+0x2C == 1, or the material's +0x14 & 0x40); `tight` is
// 0x694A30 (developer flag 0x55 FORCE_TIGHTCRAWL, or entity +0x8 bit 19 with
// entity+0x54 vf+0x2C != 1). The caller's collision world answers them.
struct CrawlHit {
    Vec3 position{};
    Vec3 normal{0, 1, 0};
    bool noncrawlable = false;
    bool tight = false;
};
// line_info::check_collision (0x52EE20) for a segment from -> to; nullopt on
// a miss.
using CrawlRaycast = std::function<std::optional<CrawlHit>(const Vec3& from, const Vec3& to)>;

struct CrawlCheckInput {
    // Actor abs_po rows (0x48AC20) and position (0x48AC00).
    Vec3 position{}, x_axis{1, 0, 0}, y_axis{0, 1, 0}, z_axis{0, 0, 1};
    float scale_z = 1;       // actor vf+0x1D4 (render scale) .z
    float floor_offset = 0;  // physical_interface 0x4BCC50 (exterior only)
    bool spidey = true;      // hero type (0x68A050) != 2 (Venom) -> probe table
    bool force_tight = false;        // a5
    bool skip_motion_check = false;  // a6
    // !a6: actor vf+0x270 (has an animated frame delta) and |delta|^2 >= 1e-4
    // (0x8711FC), delta = (actor+0x78)->+0xC +0x30.
    bool frame_delta_valid = true;
    Vec3 frame_delta{0, 0, 1};
    // glass_house_manager::is_point_in_glass_house 0x538570; empty -> true.
    std::function<bool(const Vec3&)> in_glass_house;
};

struct CrawlCheckResult {
    bool found = false;
    CrawlParamsRecord record;  // left cleared (type 0) on failure
    // The probe's corner_info global (0x959468 interior / 0x9594C8 exterior):
    // what the crawl state hands to hero_inode::set_surface_info (0x6944C0).
    bool surface_hit = false;
    CrawlHit surface;
    // Floor results call set_abs_po (rows x, y, z; position unchanged).
    std::optional<std::array<Vec3, 3>> new_axes;
    // actor::cancel_animated_movement(dir, 0) calls, in order.
    std::vector<Vec3> cancel_motion;
};

// check_interior_transition 0x47B1E0 / check_exterior_transition 0x47BFF0.
// On success the retail routine also calls update_crawl_transition_als_params
// on the ALS: pass `out` to get those writes.
CrawlCheckResult crawl_check_interior(const CrawlCheckInput& in, const CrawlRaycast& ray,
                                      FrameOutput* out = nullptr);
CrawlCheckResult crawl_check_exterior(const CrawlCheckInput& in, const CrawlRaycast& ray,
                                      FrameOutput* out = nullptr);

// crawl_is_eligible_internals 0x6A6900, RUN branch (stick not neutral and the
// grab button down): the closest corner (get_closest_corner 0x6A5CF0, req 1)
// qualifies when dot(corner plane normal 0x6B6960, actor z) < 0 and
// corner+0x80 < 0.8 (its distance, 0x69CE66). The record becomes type 6 with
// +0x8 = 90, +0xC = 0, +0x10 = hit normal, +0x1C = hit position and
// +0x28 = 0.5 (1.3 when player_controller+0x420 == 2); +0x4/+0x5 are left
// as they were. Otherwise (pb loco_allow_crawl) the exterior check runs with
// a5 = a6 = 0 and a success is retagged type 7 (0x6A6D21).
struct RunToWallInput {
    Vec3 corner_plane_normal{};
    float corner_80 = 1;
    Vec3 actor_z{0, 0, 1};
    Vec3 hit_position{}, hit_normal{};
    bool controller_420_is_2 = false;
};
[[nodiscard]] bool crawl_run_to_wall(const RunToWallInput& in, CrawlParamsRecord& rec);

// hero_inode::update_crawl_als_params 0x6A63D0. Writes nothing unless layer 0
// is interruptable (vf+0x14).
struct CrawlFrameParamsInput {
    bool interruptable = true;
    Vec3 ground_plane_normal{};  // hero_inode+0x98; actor y when |n|^2 < 0.1
    Vec3 x_axis{1, 0, 0};        // used by crawl_transition_activate (param 18)
    Vec3 y_axis{0, 1, 0}, z_axis{0, 0, 1};
    bool stick_neutral = true;   // controller_inode vf+0x4C(0)
    Vec3 world_stick{};          // controller_inode vf+0x50(0)
    float motion_force = 0;      // player controller vf+0x4C -> param 0
    Vec3 surface_normal{};       // hero_inode+0x1D4 -> 42..44
    Vec3 surface_position{};     // hero_inode+0x1C8 -> 39..41
};
void crawl_frame_params(const CrawlFrameParamsInput& in, FrameOutput& out);

// crawl_state::update_wallrun 0x44B760 (+ 0x6A67E0, param 18).
struct CrawlWallRunState {
    float deviation = -1;  // crawl state +0x34 (activate stores -1, 0x46A0xx)
    Vec3 saved_z{};        // +0x38
};
struct CrawlWallRunInput {
    float time_in_state = 0;      // ai state +0x1C
    Vec3 x_axis{1, 0, 0}, z_axis{0, 0, 1};
    bool grab_down = false;       // controller +0x11A bit 0
    bool grab_bit5 = false;       // controller +0x11A bit 5 (suppresses)
    bool layer0_in_wall_run = false;  // layer 0 vf+0x04 == "Wall_Run" (0x9585DC)
};
void crawl_wallrun_params(CrawlWallRunState& st, const CrawlWallRunInput& in, FrameOutput& out);

// Category requests (als_inode 0x689D80, layer 0, a4 = 1, a5 = 0, not forced).
void crawl_request_crawling(FrameOutput& out);           // crawl_state 0x46A283
void crawl_request_transition(FrameOutput& out);         // crawl_transition 0x46A937

// crawl_state::activate 0x46A080 in ALS terms: request Crawling, then
// update_crawl_als_params, then update_wallrun with a fresh state.
void crawl_state_activate(CrawlWallRunState& st, const CrawlFrameParamsInput& p,
                          const CrawlWallRunInput& w, FrameOutput& out);
// crawl_transition_state::activate 0x46A340: request Crawl_Transition,
// param 18 (0x6A67E0), update_crawl_als_params, then the record
// (0x694180, which overrides 6 / 39 / 42 because it is written last).
void crawl_transition_activate(const CrawlParamsRecord& rec, const CrawlFrameParamsInput& p,
                               FrameOutput& out);

// Messages the crawl states return to the enhanced state machine. Names are
// INFERENCE from where they are posted.
inline constexpr int kCrawlMsgToGround = 0x47;    // 71: upright (y.y > 0.8)
inline constexpr int kCrawlMsgFall = 0x48;        // 72: not standing / no ground plane
inline constexpr int kCrawlMsgNotUpright = 0x49;  // 73: transition ended, not upright
inline constexpr int kCrawlMsgTransition = 0x4A;  // 74: start crawl_transition
inline constexpr int kCrawlMsgNone = 0x4B;        // 75: stay

// crawl_state::frame_advance 0x47D710 (the ALS part runs through
// crawl_frame_params / crawl_wallrun_params, which the caller also calls).
struct CrawlStateFrameInput {
    int loco_mode = 0;            // (physical_interface+0x8C)+0xC
    float time_in_state = 0;      // ai state +0x1C
    bool physics_standing = true; // physical_interface 0x4BDE00
    Vec3 y_axis{0, 1, 0};
    float idle_time = 0;          // hero_inode+0x238
    bool interior_enabled = true; // 0x91F418
    bool exterior_enabled = true; // 0x91F419
    // The two checks with a5 = a6 = 0. Empty -> not found.
    std::function<CrawlCheckResult()> check_interior, check_exterior;
    // hero_inode ground plane after compute_curr_ground_plane(1, 2.5).
    std::function<Vec3()> ground_plane_after;
};
struct CrawlStateFrameResult {
    int message = kCrawlMsgNone;
    bool loco_mode_to_2 = false;   // mode 14 and time > 1: +0x10 = 14, +0xC = 2
    std::optional<CrawlCheckResult> transition;  // set_surface_info + record
};
CrawlStateFrameResult crawl_state_frame(const CrawlStateFrameInput& in);

// crawl_transition_state::frame_advance 0x45AA40 decision, once the
// Crawl_Transition clip finished (als_inode::anim_finished 0x689E10) or the
// record type is 0. After 0x45A4C0 (actor, old y): upright when actor
// y.y > 0.8, or type != 0 and record +0x10 .y > 0.7324219. Upright: type 4
// calls 0x68A7F0(0, 0) and returns 0x48, other types 0x47. Not upright: 0x49.
// (Before the clip ends the routine returns the base state's result.)
[[nodiscard]] int crawl_transition_finished_message(const CrawlParamsRecord& rec,
                                                    const Vec3& y_axis);

// 0x6A67E0: param 18 from the actor axes.
// a = -calculate_xz_angle_relative_to_local_po(po, (0,1,0), z_axis) (radians,
// 0x4D0320), clamped to [-pi/4, pi/4]; value (a + pi/4) / (pi/2).
[[nodiscard]] float wall_run_side(const Vec3& x_axis, const Vec3& z_axis);
void wall_run_params(const Vec3& x_axis, const Vec3& z_axis, FrameOutput& out);

// Combat move start (0x4476E0, combat_inode vtable). `move_category` is the
// combo move's results category (move+0x08). When `move_kind` (move+0x30)
// is 1 no params are written; 4 replaces the target y (UNKNOWN source).
struct CombatMoveInput {
    std::uint32_t move_category = 0;
    std::int32_t move_kind = 0;
    bool request = true;          // the routine's bool argument (0x447F3F)
    Vec3 facing{0, 0, 1};         // combat_inode+0x38 -> 27
    Vec3 up{0, 1, 0};             // +0x44 -> 24
    Vec3 to_target{0, 0, 1};      // +0x5C -> 58 and 55
    Vec3 target_position{};       // -> 33
    bool reaction_flag = false;   // +0xFA -> 54 = 1.0
};
void combat_move_start(const CombatMoveInput& in, FrameOutput& out);

// ---------------------------------------------------------------------------
// A small stateful feeder for the hero: keeps the retail per-object state
// and calls the writers above in the order the hero's ai states run them.
// ---------------------------------------------------------------------------
enum class HeroMode : std::uint8_t { Run, Jump, Other };

struct HeroFrame {
    float dt = 1.0f / 30.0f;
    HeroMode mode = HeroMode::Run;
    bool mode_entered = false;  // the ai state's activate/initiate runs this frame
    // world
    Vec3 position{}, x_axis{1, 0, 0}, y_axis{0, 1, 0}, z_axis{0, 0, 1};
    Vec3 velocity{};
    std::optional<float> ground_hit_y;  // 10-unit ray (hero_inode)
    bool ground_within_15 = true;       // 15-unit ray (dive fall)
    // controller
    bool stick_neutral = true;
    float raw_stick_x = 0, raw_stick_y = 0;
    Vec3 world_stick{};
    float motion_force = 0;
    float action_10 = 0, action_12 = 0, action_13 = 0;
    Vec3 camera_z{0, 0, 1};
    bool swing_down = false, swing_flag20 = false;
    float swing_hold = 0;
    // param blocks / targets
    bool loco_allow_walk_run = true;
    bool lock_on_target = false, quick_target_valid = false;
    Vec3 target_position{};
    bool has_dive_fall = false, loco_allow_super_jump = false;
    // jump
    jump::JumpType jump_type = jump::JumpType::Run;
    bool jump_phase_two = false;
    bool jets_on = false;
    Vec3 gravity_vec{0, -1, 0};
    bool wall_probe_hit = false, ceiling_probe_hit = false;
    // ALS feedback (layer 0)
    std::uint32_t current_category = 0;
    bool interruptable = true;
};

class HeroAlsFeeder {
public:
    // One retail frame: hero_inode::frame_advance plus the active ai state.
    FrameOutput frame(const HeroFrame& f);
    // Convenience: frame() then apply() to the base layer.
    void feed(const HeroFrame& f, als::AnimationLogicSystem& als);

    const HeroInodeState& hero() const { return hero_; }
    const JumpState& jump() const { return jump_; }

private:
    HeroInodeState hero_;
    RunState run_;
    JumpState jump_;
    DiveFallState dive_;
};

// Layer-0 category of a machine (0 when it has no state).
[[nodiscard]] std::uint32_t current_category(const als::StateMachine& m);

}  // namespace openusm::world::als_params

#pragma once

// ALS meta animations that pick and blend item clips at runtime: the swing
// meta anim (class 0x1E8, als_meta_anim_swing) and the linear blend (class
// 0x1E9, als_meta_linear_blend). Ported from USM.exe (image base 0x400000).
// Evidence labels: VERIFIED = read from the disassembly (data: measured
// on the retail corpus), INFERENCE = argued, not read, UNKNOWN = not
// recovered and never defaulted here.
//
// HOW A STATE PLAYS ONE -- VERIFIED unless tagged.
//   A state's anim hash names an nal anim. The ALS meta table registers each
//   meta anim as an als_nal_meta_anim (0x493F20 create): +0x34 bit0 =
//   meta vt+0x1C (is_anim_looping), bit1 = meta vt+0x20, +0x38 = meta vt+0x24
//   (duration), +0x30 = meta vt+0x28 (skeleton), name = meta vt+0x18. The
//   player then treats it like any clip. INFERENCE: the state's anim hash is
//   the meta's name hash (+0x08); measured for Spider-Man below.
//   Instancing: meta vt+0x2C -> 0x49E310 (swing, instance 0x12C bytes, ctor
//   0x499AF0, vtable 0x880C64) / 0x49E680 (linear blend, 0x24 bytes, ctor
//   0x499C90, vtable 0x880AAC). Per frame the player calls instance vt+0x04
//   (swing 0x4A04E0, linear blend 0x4A09D0) with (n_a, n_b, out pose, ctx).
//   n_a / n_b are the clip's NORMALIZED times (a plain clip instance, 0x7946A0,
//   splits both into integer wraps and fraction, so they arrive unwrapped).
//
// SHARED LAYOUT -- VERIFIED (unmash 0x4ABFA0 / 0x4ABFD0, mVector 0x4B1700).
//   +0x28 mVector<meta_key_anim*>: +0x28 base, +0x2C count, +0x30 data
//   pointer (stale on disk, e.g. 0x3699F300 / 0x3774A6E0 in one dump -- they
//   are build-time pointers, NOT param hashes: the runtime only tests them
//   for non-null at 0x4B1708 and replaces them; the value differs between
//   copies of the same meta, measured in test_als_meta_anim).
//   meta_key_anim (0x10): +0 string_hash clip name, +4 resolved nal anim
//   (runtime), +8, +0xC (0.5f in every usmswing_a item). +8 / +0xC are not
//   read by any swing or linear-blend path examined (0x49E310, 0x499AF0,
//   0x4A04E0, 0x49E4B0, 0x49E680, 0x499C90, 0x4A09D0, 0x49E700): UNKNOWN use.
//   Swing only: +0x3C nalAnyPose* [12], the cached item poses; +0x6C pad.

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>

#include "world/als_machine.h"
#include "world/swing_state.h"

namespace openusm::world::als {

inline constexpr std::uint32_t kMetaAnimSwing = 0x1E8;        // als_meta_anim_swing
inline constexpr std::uint32_t kMetaAnimLinearBlend = 0x1E9;  // als_meta_linear_blend

// Swing driver: ALS param 10 (0x4A050B, read through get_param 0x49FB00; an
// absent external param reads 0.0, 0x49FBA2). swing_state writes it as the
// swing angle in degrees, [0, 360).
inline constexpr std::uint32_t kSwingMetaParam = 10;
// Linear blend driver: ALS param 18 (0x4A0A0B). Absent (0x493660 fails) ->
// 0.5 (0x870D44); present -> clamped to [0, 1] (0x4A0A33..0x4A0A59).
inline constexpr std::uint32_t kLinearBlendMetaParam = 18;
inline constexpr float kLinearBlendMissingParam = 0.5f;
// Swing meta clip duration, VERIFIED: meta vt+0x24 = 0x494210 returns the
// constant 5.0 (0x871BD8), independent of the items.
inline constexpr float kSwingMetaDuration = 5.0f;
// Smoothing window handed to the average, VERIFIED read of the global
// 0x91FA38 (1.0 in the image). INFERENCE: nothing writes it at runtime.
inline constexpr float kSwingMetaWindow = 1.0f;

// Duration the player sees, VERIFIED: swing 5.0 (0x494210); linear blend =
// item 0's clip duration (0x499DD0, anim +0x38). nullopt for other classes.
[[nodiscard]] std::optional<float> meta_anim_duration(const MetaAnim& meta,
                                                      float item0_clip_duration) noexcept;
// Looping, VERIFIED for both classes (0x499BA0 / 0x499D90): item 0's clip
// loop bit (anim +0x34 bit 0, see als_mocomp.h clip_loops).

// The meta anim a state's anim hash names (linear search of the table by
// name hash), or nullptr. INFERENCE: equals the retail nal anim lookup.
[[nodiscard]] const MetaAnim* find_meta_anim(const AlsResource& als,
                                             std::uint32_t anim_hash) noexcept;

// Swing bracket, VERIFIED (0x4A054B..0x4A0752). The 12 items sit at fixed
// angles; between two of them `t` is the weight of `hi` (blend(out, t, lo,
// hi), see MetaAnimBlend). Breakpoints (degrees -> item):
//   0->0, 22.5->1, 45->2, 67.5->3, 90->4, 112.5->5, 135->6, 157.5->7,
//   180->8, 225->9, 270->10, 315->11, 360->0 (wraps).
//   Step 22.5 (scale 0x881328 = 1/22.5) on [22.5, 180), 45 (0x881318 = 1/45)
//   on [180, 360). Below 22.5 retail blends item 0 -> item 2 over [0, 45)
//   with scale 1/45 (0x4A070F..0x4A0731), so item 1 only appears from 22.5
//   up and the weights jump at 22.5 (0.5/0.5 of items 0/2 just below, pure
//   item 1 at 22.5). Ported as read. Negative angles clamp to 0; values at or
//   above 360 are not clamped (t > 1).
struct SwingMetaBracket {
    std::uint32_t lo = 0;  // item index, instance +0x20
    std::uint32_t hi = 0;  // item index, instance +0x24
    float t = 0.0f;        // weight of `hi`
};
[[nodiscard]] SwingMetaBracket swing_meta_bracket(float angle_degrees) noexcept;

// Linear blend bracket, VERIFIED (0x4A0A5F..0x4A0AEF): f = (count-1) * x,
// lo = floor(f), hi = ceil(f) (imports floor 0x86F2C4 / ceil 0x86F320),
// t = f - floor(f) clamped to [0, 1] = weight of `hi`. When lo == hi the
// single item plays alone (0x49E725). `count` must be >= 1.
struct LinearBlendBracket {
    std::uint32_t lo = 0;
    std::uint32_t hi = 0;
    float t = 0.0f;
    float x = 0.0f;  // the driver after the default and the clamp
};
[[nodiscard]] LinearBlendBracket linear_blend_bracket(std::size_t count,
                                                      std::optional<float> param) noexcept;

// Per-instance state. Reset (or replace) it whenever the meta clip starts
// (the instance is created by the player at play time). INFERENCE: a loop of
// the same clip keeps the instance.
struct MetaAnimState {
    // Swing instance +0x28: sampling window (ctor 0x527010 -> 0x519F90).
    SwingSamplingWindow angle_window;
    void reset() noexcept { angle_window = SwingSamplingWindow{}; }
};

// One clip of the pose to build.
struct MetaAnimClip {
    std::uint32_t item = 0;           // meta item index
    std::uint32_t anim = 0;           // clip name hash (meta_key_anim +0)
    float normalized_time = 0.0f;     // time to sample the clip at, normalized
    float weight = 0.0f;
};

// Result: at most 2 clips. With two clips the pose is
//   out = blend(pose(clips[0]), pose(clips[1]), t), t = clips[1].weight,
// clips[0].weight = 1 - t (retail pose vt+0x34 (out, t, lo, hi)).
// INFERENCE: t weighs the second pose -- the only reading under which both
// brackets are continuous at their breakpoints. The pose interpolation is
// joint by joint, a shortest-arc slerp (0x5FD0C0): format/pose_blend.h.
struct MetaAnimBlend {
    bool valid = false;
    std::size_t count = 0;
    std::array<MetaAnimClip, 2> clips{};
    float driver = 0.0f;  // swing: smoothed angle; linear blend: clamped x
};

// Returns the external ALS param if it is present this frame.
using MetaParamGetter = std::function<std::optional<float>(std::uint32_t)>;

// One instance update, retail 0x4A04E0 / 0x4A09D0.
//   normalized_time  : the meta clip's normalized time this frame (n_a).
//   normalized_delta : |n_a - n_b|, the change of normalized time since the
//                      previous update (swing only; feeds the smoothing).
// Swing (VERIFIED): push (normalized_delta, param 10) into the window
//   (0x527040), angle = window average over 1.0 (0x51A0C0), bracket. The
//   items are STATIC poses: each item clip sampled once at normalized time 0
//   (0x49E310 calls the item instance vt+0x04 with (0, 0)) and cached in the
//   shared meta; so both clips carry normalized_time 0.
// Linear blend (VERIFIED): param 18, bracket; both item instances are driven
//   with the meta clip's own (n_a, n_b) (0x49E700), i.e. synchronised phase.
// Unknown classes, or a table without items, return valid = false.
[[nodiscard]] MetaAnimBlend evaluate_meta_anim(const MetaAnim& meta, const MetaParamGetter& param,
                                               float normalized_time, float normalized_delta,
                                               MetaAnimState& state);

}  // namespace openusm::world::als

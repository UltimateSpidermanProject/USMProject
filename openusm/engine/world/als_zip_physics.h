#pragma once

// ALS 0x210 (zip). Pure value operations on the physical_interface fields.
// This is not a layout declaration. No game pointers, pose updates or guesses
// about which actor owns the interface. Call once per activation/deactivation,
// not from post_anim_action. These are NOT the ALS state flags.

#include <cstdint>
#include <optional>

namespace openusm::world::als {

struct ZipPhysicsWords {
    std::uint32_t flags_0c;
    std::uint32_t word_a4;  // UNKNOWN semantics. Preserve all 32 bits.
};

struct ZipPhysicsSnapshot {
    bool bit_200;  // mocomp +0x44
    bool bit_004;  // +0x45
    bool bit_800;  // +0x46
};

struct ZipPhysicsActivation {
    ZipPhysicsSnapshot saved;
    ZipPhysicsWords physics;
};

namespace zip_detail {

// VERIFIED 0x4BD060. Only an actual transition of mask 4 clears +0xA4.
[[nodiscard]] constexpr ZipPhysicsWords set_bit_004(ZipPhysicsWords p, bool enabled) noexcept {
    if (((p.flags_0c & 0x004u) != 0u) != enabled) {
        p.flags_0c ^= 0x004u;
        p.word_a4 = 0u;
    }
    return p;
}

}  // namespace zip_detail

// VERIFIED 0x4A447A..0x4A44D4. Absent interface means no writes, including
// no writes to the saved fields. Keep the snapshot per mocomp instance.
[[nodiscard]] constexpr std::optional<ZipPhysicsActivation> activate_zip_physics(
    std::optional<ZipPhysicsWords> current) noexcept {
    if (!current) return std::nullopt;
    auto p = *current;
    const ZipPhysicsSnapshot saved{
        (p.flags_0c & 0x200u) != 0u, (p.flags_0c & 0x004u) != 0u, (p.flags_0c & 0x800u) != 0u};
    p.flags_0c &= ~0x200u;
    p = zip_detail::set_bit_004(p, false);
    p.flags_0c |= 0x800u;
    return ZipPhysicsActivation{saved, p};
}

// VERIFIED 0x496745. The caller must apply this BEFORE querying the current
// interface on exit, even if no interface existed on entry or exists on exit.
inline constexpr float kZipDeactivatePlaybackSpeed = 1.0f;

// VERIFIED 0x49674D..0x4967B2. Use live fields, not a saved copy of all
// flags. Provide saved only for the corresponding instance and owner.
// Port guard: if the interface appeared late and the three saved bytes are
// unknown, do not synthesize their values. A null result means no write.
[[nodiscard]] constexpr std::optional<ZipPhysicsWords> deactivate_zip_physics(
    std::optional<ZipPhysicsWords> current, std::optional<ZipPhysicsSnapshot> saved) noexcept {
    if (!current || !saved) return std::nullopt;
    auto p = *current;
    p.flags_0c = saved->bit_200 ? p.flags_0c | 0x200u : p.flags_0c & ~0x200u;
    p = zip_detail::set_bit_004(p, saved->bit_004);
    p.flags_0c = saved->bit_800 ? p.flags_0c | 0x800u : p.flags_0c & ~0x800u;
    return p;
}

}  // namespace openusm::world::als

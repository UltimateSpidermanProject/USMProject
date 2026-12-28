// ---------------------------------------------------------------------------
// openusm - entity variant tables (variant_interface) and their selection
//
// A conglomerate entity (generic resource key type 4, ENTITY) may carry a
// mashed variant_interface. Each variant names a subset of the meshes in the
// entity's mesh file; spawning an actor picks one variant at random and shows
// exactly those meshes. This is why a pedestrian must not show every piece of
// ped_male: the pieces are alternatives, not one body.
//
// Layout (VERIFIED from the retail un_mash, PC 0x4CF8B0 -> 0x4C8340/0x4C8560):
//   object (0x58 bytes, vtable placeholder 0x7ACE5BAD, field +0x04 owner,
//   +0x08 bool, +0x0C mashable_vector<variant_info> (data, u16 count,
//   u8 shared, u8 from_mash), +0x14 mashable_vector<speaker set> (same shape))
//   then, from the 4-aligned end of the object, the mash cursor holds
//     variant_info[count], 16 bytes each:
//       +0 string_hash name, +4 u16 part count, +6 u16 weight,
//       +8 parts pointer (rebased), +C frame pointer (rebased)
//     for each variant: align4, parts[part count]; align4, frames[part count]
//     align4, speaker sets[count], 12 bytes each:
//       +0 u16 part (mesh index), +2 u16 id count, +4 s16 lo, +6 s16 hi,
//       +8 ids pointer (rebased)
//     for each set: align4, ids[id count] (4-byte NUL-padded strings)
//
// Where the object sits inside the entity mash is found by a structural
// signature (INFERENCE: the conglomerate un_mash order that places it was not
// traced). The signature is a tight conjunction and the whole cursor walk must
// stay in bounds; a second hit is reported as ValidationFailed.
//
// Pure format/logic module: no I/O, no retail process, no reference source.
// ---------------------------------------------------------------------------
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "core/result.h"

namespace openusm::format {

// Generic resource_key_type of the conglomerate entity row (RESOURCE_KEY_TYPE_ENTITY).
inline constexpr std::uint32_t kEntityKeyType = 4;
inline constexpr std::size_t kVariantInterfaceSize = 0x58;
// parts[] entries: bit 7 starts a slot, bits 0..6 are the mesh index.
inline constexpr std::uint8_t kVariantSlotStart = 0x80;
inline constexpr std::uint8_t kVariantMeshMask = 0x7F;
// frames[] entry that means "use the per-apply random frame byte".
inline constexpr std::uint8_t kVariantRandomFrame = 0xFF;

struct EntityVariant {
    std::uint32_t name_hash = 0;            // +0x0 string_hash
    std::uint16_t weight = 0;               // +0x6
    std::vector<std::uint8_t> parts;        // +0x8, length +0x4
    std::vector<std::uint8_t> frames;       // +0xC, same length
};

// variant_speaker_id_set: the voice chosen for a mesh and frame range.
struct EntityVariantVoiceSet {
    std::uint16_t part = 0;                 // mesh index compared to parts[i] & 0x7F
    std::int16_t frame_lo = 0, frame_hi = 0;
    std::vector<std::string> ids;           // e.g. "MW1"
};

struct EntityVariantTable {
    std::size_t object_offset = 0;          // offset of the 0x58-byte object
    std::size_t end_offset = 0;             // first byte after the cursor walk
    std::vector<EntityVariant> variants;
    std::vector<EntityVariantVoiceSet> voices;
};

// Parses the object at object_offset and walks its mash cursor. Errors:
// TruncatedInput when the walk leaves the buffer, ValidationFailed when the
// object does not carry the variant_interface shape.
[[nodiscard]] Result<EntityVariantTable> parse_entity_variant_table(
    const std::uint8_t* data, std::size_t size, std::size_t object_offset) noexcept;

// Searches an entity payload for its variant table. nullopt: the entity has
// none. ValidationFailed: more than one candidate (ambiguous).
[[nodiscard]] Result<std::optional<EntityVariantTable>> find_entity_variant_table(
    const std::uint8_t* data, std::size_t size) noexcept;

// One slot: parts[first .. first+count) are alternatives; the first carries
// bit 7 and the rest do not (PC 0x4DB1A9..0x4DB1C2).
struct EntityVariantSlot {
    std::size_t first = 0, count = 0;
};
[[nodiscard]] std::vector<EntityVariantSlot> entity_variant_slots(const EntityVariant& variant);

// A 15-bit rand() draw (msvcr71 rand, imported through PC 0x86F2E8).
using RandDraw = std::function<std::uint32_t()>;

// variant_interface::get_random_variant, PC 0x4CAD00. Weighted by +0x6.
// Returns the variant index; 0 for an empty table (retail returns data[0]).
[[nodiscard]] std::size_t pick_entity_variant(const EntityVariantTable& table, const RandDraw& rand);

struct AppliedEntityVariant {
    // Mesh indices into the entity's mesh file, in directory order (the
    // nglMeshFile list built at PC 0x76F6F8..0x76F713), one per slot.
    std::vector<std::uint8_t> meshes;
    // Per chosen mesh: the frame byte written for every one of its sections
    // (PC 0x4BF8DA..0x4BF913): frames[part] or, when 0xFF, random_frame.
    std::vector<std::uint8_t> section_frames;
    std::uint8_t random_frame = 0;          // PC 0x4DB241..0x4DB25C, 0..126
};

// The visual half of variant_interface::apply_variant(variant_info*),
// PC 0x4DB110. The speaker-id half is pick_variant_speaker.
[[nodiscard]] AppliedEntityVariant apply_entity_variant(const EntityVariant& variant, const RandDraw& rand);

// The speaker half of the same function (0x4DB2A4..0x4DB490): the first part
// whose voice set covers its frame gives the actor's "speaker_id", one id of
// that set at random. A random frame is reduced by the highest frame of the
// part's sets + 1. Empty when no set matches (retail logs that case).
[[nodiscard]] std::string pick_variant_speaker(const EntityVariantTable& table, const EntityVariant& variant,
                                               std::uint8_t random_frame, const RandDraw& rand);

// msvcr71 rand(): holdrand = holdrand*214013 + 2531011; (holdrand>>16)&0x7FFF.
// INFERENCE: the import is "rand" (VERIFIED, name at PC 0x91A01E); the CRT
// body lives in msvcr71.dll, not in USM.exe. The retail seed is UNKNOWN.
struct MsvcRand {
    std::uint32_t state = 1;
    std::uint32_t operator()() noexcept {
        state = state * 214013u + 2531011u;
        return (state >> 16) & 0x7FFFu;
    }
};

}  // namespace openusm::format

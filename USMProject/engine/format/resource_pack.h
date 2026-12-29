// ---------------------------------------------------------------------------
// openusm - PCPACK resource pack header, MASH header and directory entry
//
// LAYOUT IS VERIFIED AGAINST THE REAL CORPUS. P1.4 measured all 618 shipped
// packs; the numbers below are not assumptions.
//
//   resource_pack_header                44 bytes (retail VALIDATE_SIZE 0x2C)
//     +0x00  versions[5]  u32 each   {14, 589, 301, 585, 277} in all 618
//     +0x14  field_14     u32
//     +0x18  directory_offset   u32   0x30 in all 618
//     +0x1C  res_dir_mash_size  u32
//     +0x20  field_20 / +0x24 / +0x28  u32, 0 in all 618
//
//   generic_mash_header at directory_offset        16 bytes
//     +0x00  safety_key   u32   must equal generate_safety_key() below
//     +0x04  field_4      u32
//     +0x08  field_8      u32   data_base = directory_offset + field_8
//     +0x0C  class_id     u16
//     +0x0E  field_E      u16
//
//   tlresource_location directory entries          12 bytes each
//     +0x00  name      u32   retail_hash(lower(pack_name))
//     +0x04  word1     u32   type = word1 & 0xFF,  size = word1 >> 8
//     +0x08  rel       u32   offset RELATIVE to data_base, not to the file
//
//   generate_safety_key() = ((field_8 + 0x7BADBA5D - (field_4 & 0x0FFFFFFF)
//                             + class_id + field_E) & 0x0FFFFFFF) | 0x70000000
//
// Two facts worth keeping in view because both cost P1.4 time to establish:
//   * the third word is RELATIVE to data_base. An earlier reading took it as
//     file-absolute and nothing resolved.
//   * the pack stores the mesh FILE at tlresource_type 2; the per-mesh (3),
//     material (7) and morph (5) locations are created by the handler at load
//     time and are therefore nearly empty on disk. PCANIM is likewise all type
//     8 with type 9 empty.
//
// THIS MODULE IS PURE FORMAT. It does no I/O and knows nothing about resources
// as a concept; engine/resource/pack.h layers indexing and lookup on top.
// ---------------------------------------------------------------------------
#pragma once

#include <cstddef>
#include <cstdint>

#include "core/byte_reader.h"
#include "core/result.h"

namespace openusm::format {

inline constexpr std::size_t kResourcePackHeaderSize = 0x2C;  // 44
inline constexpr std::size_t kGenericMashHeaderSize = 0x10;   // 16
inline constexpr std::size_t kResourceEntrySize = 0x0C;       // 12
inline constexpr std::size_t kDirectoryOffset = 0x30;

inline constexpr std::uint32_t kSafetyKeyMagic = 0x7BADBA5Du;

/// tlresource_type, src/tlresource_location.h. These are the ON-DISK values.
/// They are a different enumeration from the 70-entry RESOURCE_KEY_TYPE_*
/// descriptor table P1.1 mined, and the two must not be conflated -- PCMESH is
/// descriptor index 21/51 but on-disk type 2, and DDSMP is descriptor index 7
/// with zero instances in the corpus.
enum class ResourceType : std::uint16_t {
    kNone = 0,
    kTexture = 1,
    kMeshFile = 2,
    kMesh = 3,
    kMorphFile = 4,
    kMorph = 5,
    kMaterialFile = 6,
    kMaterial = 7,
    kAnimFile = 8,
    kAnim = 9,
    kSceneAnim = 10,
    kSkeleton = 11,
    kUnknown = 0xFFFF,
};

/// The SCANNER's type filter, and it is 1..12 -- not 0..12.
///
/// `ResourceType::kNone` (0) is a named enumerator, but no type-0 record
/// survives the corpus filter: P1.4's `iter_entries` rejects `t < 1`, and it
/// finds 19,634 entries in 618 packs. Including 0 would admit records the
/// verified predicate does not. This is a population fact about the shipped
/// directory, NOT a claim that type 0 is meaningless.
[[nodiscard]] constexpr bool is_known_resource_type(std::uint16_t raw) noexcept {
    return raw >= 1 && raw <= 12;
}

[[nodiscard]] constexpr const char* resource_type_name(std::uint16_t raw) noexcept {
    switch (static_cast<ResourceType>(raw)) {
        case ResourceType::kNone: return "none";
        case ResourceType::kTexture: return "texture";
        case ResourceType::kMeshFile: return "mesh_file";
        case ResourceType::kMesh: return "mesh";
        case ResourceType::kMorphFile: return "morph_file";
        case ResourceType::kMorph: return "morph";
        case ResourceType::kMaterialFile: return "material_file";
        case ResourceType::kMaterial: return "material";
        case ResourceType::kAnimFile: return "anim_file";
        case ResourceType::kAnim: return "anim";
        case ResourceType::kSceneAnim: return "scene_anim";
        case ResourceType::kSkeleton: return "skeleton";
        default: return "unknown";
    }
}

struct ResourcePackHeader {
    std::uint32_t versions[5] = {};
    std::uint32_t field_14 = 0;
    std::uint32_t directory_offset = 0;
    std::uint32_t res_dir_mash_size = 0;
    std::uint32_t field_20 = 0;
    std::uint32_t field_24 = 0;
    std::uint32_t field_28 = 0;
};

struct ResourceMashHeader {
    std::uint32_t safety_key = 0;
    std::uint32_t field_4 = 0;
    std::uint32_t field_8 = 0;
    std::uint16_t class_id = 0;
    std::uint16_t field_e = 0;
    /// The retail self-check: a stored key must equal the key recomputed from
    /// the other fields. VERIFIED in 618/618 shipped packs.
    [[nodiscard]] constexpr std::uint32_t compute_safety_key() const noexcept {
        return ((field_8 + kSafetyKeyMagic - (field_4 & 0x0FFFFFFFu) + class_id +
                 field_e) &
                0x0FFFFFFFu) |
               0x70000000u;
    }
    [[nodiscard]] constexpr bool safety_key_matches() const noexcept {
        return safety_key == compute_safety_key();
    }
};

/// One tlresource_location. Offsets are kept RELATIVE to data_base and only
/// combined into an absolute position by the caller, so the coordinate base is
/// never ambiguous -- the P1-FMT.1 lesson about mixing bases.
struct ResourceDirectoryEntry {
    std::uint32_t name_hash = 0;
    std::uint32_t type_and_size = 0;
    std::uint32_t rel_offset = 0;
    /// Offset of this 12-byte record within the pack file.
    std::uint32_t entry_offset = 0;

    [[nodiscard]] constexpr std::uint16_t type() const noexcept {
        return static_cast<std::uint16_t>(type_and_size & 0xFFu);
    }
    [[nodiscard]] constexpr std::uint32_t size() const noexcept {
        return type_and_size >> 8;
    }
    [[nodiscard]] constexpr bool has_known_type() const noexcept {
        return is_known_resource_type(type());
    }
};

[[nodiscard]] Result<ResourcePackHeader> parse_resource_pack_header(
    const std::uint8_t* data, std::size_t size) noexcept;

[[nodiscard]] Result<ResourceMashHeader> parse_resource_mash_header(
    const std::uint8_t* data, std::size_t size, std::size_t at) noexcept;

/// Decodes one 12-byte directory entry from `data + at`.
[[nodiscard]] Result<ResourceDirectoryEntry> parse_resource_directory_entry(
    const std::uint8_t* data, std::size_t size, std::size_t at,
    std::uint32_t entry_offset) noexcept;

/// The retail self-check over the whole directory region. P1.4 measured
/// res_dir_mash_size == directory_offset + field_8 holding in 600/618 packs; the
/// 18 exceptions are UNLOCKABLES_CONCEPT_ART_M* packs that embed a `PCM ` mesh
/// inside the directory region. Reported, not treated as a failure: retail's own
/// bounds come from the file size, not from this identity.
/// The retail self-check over the whole directory region. P1.4 measured
/// res_dir_mash_size == directory_offset + field_8 holding in 600/618 packs; the
/// 18 exceptions are UNLOCKABLES_CONCEPT_ART_M* packs that embed a `PCM ` mesh
/// inside the directory region. Reported, not treated as a failure: retail's own
/// bounds come from the file size, not from this identity.
[[nodiscard]] constexpr bool directory_end_identity_holds(
    const ResourcePackHeader& pack, const ResourceMashHeader& mash) noexcept {
    return pack.res_dir_mash_size == pack.directory_offset + mash.field_8;
}

}  // namespace openusm::format

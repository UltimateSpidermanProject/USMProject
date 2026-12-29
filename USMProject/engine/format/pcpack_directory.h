// ---------------------------------------------------------------------------
// openusm - PC PCPACK serialized directory vectors
//
// Layout provenance: resource_directory's 0x2BC object and un-mash cursor in
// the reference source, exercised by analysis/p2_n8_vector_audit.py. This API
// reads the fifteen owning vectors; it does not scan arbitrary 12-byte windows.
// Source layout is an explicit input assumption, not a conclusion of synthetic
// fixtures. Other platforms, shared vectors, and nonempty resource-pack groups
// need separate readers and are rejected rather than assigned guessed layouts.
//
// Pure format reader: no I/O, resource selection, retail process, or dependency
// on the reference source tree. Returned records own metadata, never payloads.
// ---------------------------------------------------------------------------
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "core/result.h"

namespace openusm::format {

inline constexpr std::size_t kPcPackDirectoryObjectSize = 0x2BC;
inline constexpr std::size_t kPcPackDirectoryVectorCount = 15;

struct DirectoryVectorExtent {
    std::size_t offset = 0;  // File-absolute; [offset, end) holds count records.
    std::size_t end = 0;
    std::size_t count = 0;
};

struct DirectoryByteRange {
    std::size_t begin = 0;  // File-absolute half-open range; semantics unknown.
    std::size_t end = 0;
};

// key_type is the generic resource_key_type domain, kept as its raw u32.
// It has no numeric conversion to TlDirectoryEntry::tl_type.
struct GenericDirectoryEntry {
    std::uint32_t name_hash = 0;
    std::uint32_t key_type = 0;
    std::uint32_t payload_relative = 0;
    std::uint64_t payload_offset = 0;
    std::uint32_t payload_size = 0;
    std::size_t record_offset = 0;
    std::size_t vector_index = 0;  // Ordinal within resource_locations.
};

// tl_type is the separate tlresource_type domain; it must match its vector.
struct TlDirectoryEntry {
    std::uint32_t name_hash = 0;
    std::uint8_t tl_type = 0;
    std::uint32_t payload_relative = 0;
    std::uint64_t payload_offset = 0;
    std::uint32_t payload_size = 0;
    std::size_t record_offset = 0;
    std::size_t vector_index = 0;  // Ordinal within the selected TL vector.
};

struct PcPackDirectory {
    std::vector<GenericDirectoryEntry> generic_entries;
    std::vector<TlDirectoryEntry> tl_entries;
    // Order: parents, generic locations, eleven TL vectors (types 1..11),
    // resource-pack groups, pool. Raw descriptor pointers are not followed:
    // supported from_mash=1/shared=0 vectors consume the serialized cursor.
    std::array<DirectoryVectorExtent, kPcPackDirectoryVectorCount> vectors{};
    std::vector<DirectoryByteRange> unclassified_ranges;
    std::size_t directory_offset = 0;
    std::size_t directory_end = 0;  // Pack header's res_dir_mash_size endpoint.
    std::size_t mash_end = 0;       // directory_offset + MASH field_8.
    std::size_t cursor_end = 0;     // After the last serialized vector.
};

// Preserves duplicate identities and serialized order. Positive payload sizes
// must be wholly in file; generic negative sizes are rejected. A zero-sized
// entry carries identity/offset metadata only: even an out-of-file rebased
// offset is retained as uint64_t and supplies no claim of readable bytes.
//
// Unsupported descriptor flags/group contents or a TL type/vector mismatch
// return ValidationFailed. No version, object-vtable, parent-pointer, pool, or
// unclassified-byte semantics are invented by this source-layout reader.
[[nodiscard]] Result<PcPackDirectory> parse_pcpack_directory(
    const std::uint8_t* data, std::size_t size) noexcept;

// Walk only the header and directory bytes. Payload ranges are validated
// against the caller's file extent without accessing payload data.
[[nodiscard]] Result<PcPackDirectory> parse_pcpack_directory_prefix(
    const std::uint8_t* data, std::size_t prefix_size, std::size_t file_size) noexcept;

}  // namespace openusm::format

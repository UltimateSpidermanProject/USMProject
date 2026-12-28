// ---------------------------------------------------------------------------
// openusm - PC amalgapak index metadata
//
// SOURCE_CODE provenance: resource_amalgapak_header, resource_pack_location,
// and the load_amalgapak / resource_pack_streamer prerequisite consumers.
// This reads their little-endian serialized shape, retaining versions and
// unknown values. It establishes no runtime lookup or resource precedence.
// ---------------------------------------------------------------------------
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

#include "core/result.h"

namespace openusm::format {

inline constexpr std::size_t kAmalgapakHeaderSize = 0x38;
inline constexpr std::size_t kAmalgapakLocationSize = 0x50;
inline constexpr std::size_t kAmalgapakKeySize = 8;
inline constexpr std::size_t kUnresolvedAmalgapakPrerequisite =
    static_cast<std::size_t>(-1);

struct AmalgapakHeader {
    // +00..10 are five version words. +14, +18 and +34 are preserved without
    // using them to select a platform, rebase locations, or allocate resources.
    std::array<std::uint32_t, 14> raw_words{};

    [[nodiscard]] std::uint32_t location_table_offset() const noexcept {
        return raw_words[7];
    }
    [[nodiscard]] std::uint32_t location_table_size() const noexcept {
        return raw_words[8];
    }
    [[nodiscard]] std::uint32_t memory_map_table_offset() const noexcept {
        return raw_words[9];
    }
    [[nodiscard]] std::uint32_t memory_map_table_size() const noexcept {
        return raw_words[10];
    }
    [[nodiscard]] std::uint32_t prerequisite_table_offset() const noexcept {
        return raw_words[11];
    }
    [[nodiscard]] std::uint32_t prerequisite_table_size() const noexcept {
        return raw_words[12];
    }
};

// Generic resource-key domain, distinct from packed TL type/size words.
struct AmalgapakKey {
    std::uint32_t name_hash = 0;
    std::uint32_t key_type = 0;
};

struct AmalgapakLocation {
    std::uint32_t key_hash = 0;
    std::uint32_t key_type = 0;
    // All twelve words at +00..2C, including the key and prerequisite slice.
    // +08/+0C describe a pack, not a payload inside this index file.
    std::array<std::uint32_t, 12> raw_words{};
    std::array<std::uint8_t, 32> name_bytes{};

    // Bounded byte view up to the first NUL, or all 32 bytes if there is none.
    // No character set, nonempty-name, name/hash agreement or NUL rule is
    // imposed; name_bytes retains every byte after an embedded NUL as well.
    [[nodiscard]] std::string_view name() const noexcept;
    [[nodiscard]] std::uint32_t prerequisite_offset() const noexcept {
        return raw_words[8];
    }
    [[nodiscard]] std::uint32_t prerequisite_count() const noexcept {
        return raw_words[9];
    }
};

struct Amalgapak {
    AmalgapakHeader header;
    std::vector<AmalgapakLocation> locations;
    std::vector<AmalgapakKey> prerequisites;
    // One location index per prerequisite row, resolved by hash AND key type.
    // Slice using a location's prerequisite_offset()/prerequisite_count() to
    // preserve its stored order/multiplicity without expanding shared slices.
    // Unused prerequisite rows carry kUnresolvedAmalgapakPrerequisite.
    std::vector<std::size_t> prerequisite_indices;
    // Bounded opaque bytes: no memory-map row shape or execution is inferred.
    std::vector<std::uint8_t> memory_map_bytes;
};

// Pure owning metadata reader; does no I/O and retains no input pointers.
// Table extents must fit in the supplied bytes. This native reader accepts a
// subset with nonempty tables disjoint from the header and one another; that
// disjointness policy is not claimed as a proven invariant of the format.
// Locations/prerequisites have 0x50/8-byte strides; memory maps remain opaque.
// Source-signed offsets/sizes and row
// prerequisite indices/counts must be nonnegative. Pack payload sizes are
// nonnegative but are NOT bounded by the index file's size.
//
// Only prerequisite keys used by a location must resolve to exactly one full
// typed location key. Dangling/ambiguous references return ValidationFailed.
// Duplicate unreferenced location keys, cycles, repeated prerequisites, any
// key type, raw versions, arbitrary names, and unused prerequisite rows are
// retained. No runtime winner, fallback, graph order or version policy exists.
// Storage is O(L + P + M), where L/P/M are location/prerequisite counts and
// memory-map bytes; shared location slices are resolved once over their union.
[[nodiscard]] Result<Amalgapak> parse_amalgapak(
    const std::uint8_t* data, std::size_t size) noexcept;

// Update loc.m_size (+0x0C) for a unique full typed key in a standalone index.
// The caller can select the confirmed PC hero partition to also fit its single
// slot in each map and reserve enough aggregate resource memory. The default
// edits only the read length. The caller must establish the receiving partition.
[[nodiscard]] Result<std::vector<std::uint8_t>> resize_standalone_pack_index(
    const std::uint8_t* data, std::size_t size, AmalgapakKey key,
    std::uint32_t old_size, std::uint32_t new_size, bool fit_hero_slot = false) noexcept;

}  // namespace openusm::format

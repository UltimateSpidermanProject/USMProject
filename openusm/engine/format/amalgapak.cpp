#include "format/amalgapak.h"

#include <algorithm>
#include <new>
#include <stdexcept>

namespace openusm::format {
namespace {

struct Extent {
    std::size_t begin = 0;
    std::size_t end = 0;
};

struct KeyLocation {
    std::uint64_t key = 0;
    std::size_t location = 0;
};

// Assemble bytes only after their containing extent has been bounded. This
// does not depend on the input pointer's alignment or the host byte order.
std::uint32_t read_u32(const std::uint8_t* data) noexcept {
    return static_cast<std::uint32_t>(data[0]) |
           (static_cast<std::uint32_t>(data[1]) << 8) |
           (static_cast<std::uint32_t>(data[2]) << 16) |
           (static_cast<std::uint32_t>(data[3]) << 24);
}

bool is_negative(std::uint32_t word) noexcept {
    // Source fields are signed 32-bit integers. Checking the bit avoids an
    // implementation-defined cast when a malformed value exceeds INT32_MAX.
    return (word & 0x80000000u) != 0;
}

Result<Extent> table_extent(std::uint32_t raw_offset,
                            std::uint32_t raw_size,
                            std::size_t file_size) noexcept {
    if (is_negative(raw_offset) || is_negative(raw_size)) {
        return Error::NegativeSize;
    }
    const auto offset = static_cast<std::size_t>(raw_offset);
    const auto length = static_cast<std::size_t>(raw_size);
    if (offset > file_size || length > file_size - offset) {
        return Error::OffsetOutOfRange;
    }
    if (length != 0 && offset < kAmalgapakHeaderSize) {
        return Error::OffsetOutOfRange;
    }
    return Extent{offset, offset + length};
}

bool overlaps(const Extent& left, const Extent& right) noexcept {
    return left.begin != left.end && right.begin != right.end &&
           left.begin < right.end && right.begin < left.end;
}

std::uint64_t typed_key(std::uint32_t hash, std::uint32_t type) noexcept {
    return (static_cast<std::uint64_t>(type) << 32) |
           static_cast<std::uint64_t>(hash);
}

}  // namespace

std::string_view AmalgapakLocation::name() const noexcept {
    std::size_t length = 0;
    while (length < name_bytes.size() && name_bytes[length] != 0) ++length;
    return {reinterpret_cast<const char*>(name_bytes.data()), length};
}

Result<Amalgapak> parse_amalgapak(
    const std::uint8_t* data, std::size_t size) noexcept {
    if (data == nullptr || size < kAmalgapakHeaderSize) {
        return Error::TruncatedInput;
    }

    AmalgapakHeader header;
    for (std::size_t i = 0; i < header.raw_words.size(); ++i) {
        header.raw_words[i] = read_u32(data + i * sizeof(std::uint32_t));
    }

    const auto locations = table_extent(header.location_table_offset(),
                                        header.location_table_size(), size);
    if (!locations) return locations.error();
    const auto memory_maps = table_extent(header.memory_map_table_offset(),
                                          header.memory_map_table_size(), size);
    if (!memory_maps) return memory_maps.error();
    const auto prerequisites = table_extent(header.prerequisite_table_offset(),
                                            header.prerequisite_table_size(), size);
    if (!prerequisites) return prerequisites.error();
    if (header.location_table_size() % kAmalgapakLocationSize != 0 ||
        header.prerequisite_table_size() % kAmalgapakKeySize != 0) {
        return Error::BadSize;
    }
    if (overlaps(*locations, *memory_maps) || overlaps(*locations, *prerequisites) ||
        overlaps(*memory_maps, *prerequisites)) {
        return Error::ValidationFailed;
    }

    const std::size_t location_count =
        header.location_table_size() / kAmalgapakLocationSize;
    const std::size_t prerequisite_count =
        header.prerequisite_table_size() / kAmalgapakKeySize;

    try {
        Amalgapak result;
        result.header = header;
        result.locations.reserve(location_count);
        result.prerequisites.reserve(prerequisite_count);
        result.prerequisite_indices.assign(prerequisite_count,
                                            kUnresolvedAmalgapakPrerequisite);
        result.memory_map_bytes.assign(data + memory_maps->begin,
                                        data + memory_maps->end);

        std::vector<KeyLocation> key_locations;
        key_locations.reserve(location_count);
        std::vector<Extent> used_slices;
        used_slices.reserve(location_count);
        for (std::size_t i = 0; i < location_count; ++i) {
            // The whole table is bounded and the count derives from its byte
            // extent. No product or sum here can exceed that checked extent.
            const std::size_t at = locations->begin + i * kAmalgapakLocationSize;
            AmalgapakLocation location;
            for (std::size_t word = 0; word < location.raw_words.size(); ++word) {
                location.raw_words[word] =
                    read_u32(data + at + word * sizeof(std::uint32_t));
            }
            location.key_hash = location.raw_words[0];
            location.key_type = location.raw_words[1];
            if (is_negative(location.raw_words[3]) ||
                is_negative(location.prerequisite_offset()) ||
                is_negative(location.prerequisite_count())) {
                return Error::NegativeSize;
            }
            const auto first = static_cast<std::size_t>(location.prerequisite_offset());
            const auto count = static_cast<std::size_t>(location.prerequisite_count());
            if (first > prerequisite_count || count > prerequisite_count - first) {
                return Error::OffsetOutOfRange;
            }
            if (count != 0) used_slices.push_back({first, first + count});
            std::copy_n(data + at + 0x30, location.name_bytes.size(),
                        location.name_bytes.begin());
            key_locations.push_back({typed_key(location.key_hash, location.key_type), i});
            result.locations.push_back(std::move(location));
        }

        for (std::size_t i = 0; i < prerequisite_count; ++i) {
            const std::size_t at = prerequisites->begin + i * kAmalgapakKeySize;
            result.prerequisites.push_back({read_u32(data + at), read_u32(data + at + 4)});
        }

        std::sort(key_locations.begin(), key_locations.end(),
                  [](const KeyLocation& left, const KeyLocation& right) noexcept {
                      return left.key < right.key;
                  });
        std::sort(used_slices.begin(), used_slices.end(),
                  [](const Extent& left, const Extent& right) noexcept {
                      return left.begin < right.begin;
                  });
        // Sorted intervals describe a union, not an expanded list of edges.
        // Skip a covered prefix so even L identical P-row slices visit each
        // prerequisite row once. Unused gaps retain their unresolved sentinel.
        std::size_t resolved_until = 0;
        for (const auto& slice : used_slices) {
            const auto first = std::max(slice.begin, resolved_until);
            for (std::size_t i = first; i < slice.end; ++i) {
                const auto& prerequisite = result.prerequisites[i];
                const auto key = typed_key(prerequisite.name_hash, prerequisite.key_type);
                const auto match = std::lower_bound(
                    key_locations.begin(), key_locations.end(), key,
                    [](const KeyLocation& candidate, std::uint64_t wanted) noexcept {
                        return candidate.key < wanted;
                    });
                if (match == key_locations.end() || match->key != key) {
                    return Error::ValidationFailed;
                }
                const auto next = match + 1;
                if (next != key_locations.end() && next->key == key) {
                    return Error::ValidationFailed;
                }
                result.prerequisite_indices[i] = match->location;
            }
            resolved_until = std::max(resolved_until, slice.end);
        }
        return result;
    } catch (const std::bad_alloc&) {
        return Error::OutOfMemory;
    } catch (const std::length_error&) {
        return Error::OutOfMemory;
    }
}

Result<std::vector<std::uint8_t>> resize_standalone_pack_index(
    const std::uint8_t* data, std::size_t size, AmalgapakKey key,
    std::uint32_t old_size, std::uint32_t new_size, bool fit_hero_slot) noexcept {
    if (old_size == 0 || new_size == 0 || (old_size % 2048u) != 0 ||
        (new_size % 2048u) != 0 || new_size > 0x7FFFFFFFu) return Error::BadSize;
    const auto index = parse_amalgapak(data, size);
    if (!index) return index.error();
    std::size_t found = index->locations.size();
    for (std::size_t i = 0; i < index->locations.size(); ++i) {
        const auto& location = index->locations[i];
        if (location.key_hash != key.name_hash || location.key_type != key.key_type) continue;
        if (found != index->locations.size()) return Error::ValidationFailed;
        if (location.raw_words[2] != 0 || location.raw_words[3] != old_size ||
            location.raw_words[10] != 0) return Error::ValidationFailed;
        found = i;
    }
    if (found == index->locations.size()) return Error::ValidationFailed;
    try {
        std::vector<std::uint8_t> output(data, data + size);
        const std::size_t at = index->header.location_table_offset() +
            found * kAmalgapakLocationSize + 0x0C;
        const auto put_word = [&](std::size_t offset, std::uint32_t value) {
            for (unsigned byte = 0; byte < 4; ++byte) {
                output[offset + byte] = static_cast<std::uint8_t>(value >> (8u * byte));
            }
        };
        put_word(at, new_size);
        if (fit_hero_slot) {
            // SOURCE_CODE: configure_packs_by_memory_map allocates each
            // partition as capacity * count, contiguously in table order.
            // The 2026-11-14 retail dumps confirm hero (1) borders locale (2).
            constexpr std::array<std::uint32_t, 5> pc_version{14, 589, 301, 585, 277};
            constexpr std::size_t map_bytes = 0x90;
            constexpr std::size_t partition_count = 8;
            constexpr std::size_t hero = 1;
            constexpr std::uint32_t signed_max = 0x7FFFFFFFu;
            const auto& header = index->header;
            const auto original_pool = header.raw_words[13];
            const auto& maps = index->memory_map_bytes;
            if (!std::equal(pc_version.begin(), pc_version.end(), header.raw_words.begin()) ||
                header.raw_words[6] != 0) return Error::BadVersion;
            if (maps.empty() || maps.size() % map_bytes != 0 ||
                original_pool == 0 || original_pool > signed_max) return Error::BadSize;

            // Keep the following partition page-aligned as in the PC maps.
            const auto capacity = (static_cast<std::uint64_t>(new_size) + 4095) & ~std::uint64_t{4095};
            if (capacity > signed_max) return Error::BadSize;
            auto pool = original_pool;
            for (std::size_t row = 0; row < maps.size(); row += map_bytes) {
                std::uint64_t original_total = 0;
                std::uint32_t old_capacity = 0;
                std::size_t hero_size_offset = 0;
                for (std::size_t partition = 0; partition < partition_count; ++partition) {
                    const auto entry = row + 0x10 + partition * 0x10;
                    const auto slot_size = read_u32(maps.data() + entry + 8);
                    const auto slots = read_u32(maps.data() + entry + 12);
                    if (slot_size > signed_max || slots > signed_max) return Error::BadSize;
                    original_total += static_cast<std::uint64_t>(slot_size) * slots;
                    if (original_total > original_pool) return Error::BadSize;
                    if (partition == hero) {
                        const auto id = read_u32(maps.data() + entry);
                        const auto mode = read_u32(maps.data() + entry + 4);
                        if (id != hero || mode != 1 || slots != 1 || slot_size < old_size) {
                            return Error::ValidationFailed;
                        }
                        old_capacity = slot_size;
                        hero_size_offset = header.memory_map_table_offset() + entry + 8;
                    }
                }
                if (old_capacity >= new_size) continue;
                const auto required_pool = original_total - old_capacity + capacity;
                if (required_pool > signed_max) return Error::BadSize;
                pool = std::max(pool, static_cast<std::uint32_t>(required_pool));
                put_word(hero_size_offset, static_cast<std::uint32_t>(capacity));
            }
            put_word(0x34, pool);
        }
        return output;
    } catch (const std::bad_alloc&) { return Error::OutOfMemory; }
      catch (const std::length_error&) { return Error::OutOfMemory; }
}

}  // namespace openusm::format

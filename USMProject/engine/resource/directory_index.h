// Exact-identity index over parsed PCPACK directory metadata.
// SOURCE_CODE: resource_key.h's equality includes hash and key_type;
// tlresource_location.cpp separates the TL type from its packed size.
// PCPACK_DIRECTORY: parse_pcpack_directory supplies the owning vector rows.
//
// This is an openusm candidate query, not retail's duplicate selection or
// parent traversal. It preserves every row, including zero-sized rows.
#pragma once

#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <vector>

#include "format/pcpack_directory.h"

namespace openusm::resource {

// Raw generic key_type has its full serialized width. In particular it is not
// a TL type or a validated index into a platform's descriptor-name table.
struct GenericDirectoryKey {
    std::uint32_t name_hash = 0;
    std::uint32_t key_type = 0;
};

struct TlDirectoryKey {
    std::uint32_t name_hash = 0;
    std::uint8_t tl_type = 0;
};

// Owns only keys and original vector positions, never pointers or payloads.
// The source directory may move or be copied without changing these positions.
// Reordering/changing its entries requires constructing a new index. Positions
// must be applied to the same directory snapshot used for construction.
class DirectoryIndex {
public:
    using Matches = std::vector<std::size_t>;

    DirectoryIndex() = default;

    explicit DirectoryIndex(const format::PcPackDirectory& directory)
        : generic_count_(directory.generic_entries.size()),
          tl_count_(directory.tl_entries.size()) {
        generic_.reserve(generic_count_);
        tl_.reserve(tl_count_);
        for (std::size_t i = 0; i < generic_count_; ++i) {
            const auto& row = directory.generic_entries[i];
            generic_[key(row.name_hash, row.key_type)].push_back(i);
        }
        for (std::size_t i = 0; i < tl_count_; ++i) {
            const auto& row = directory.tl_entries[i];
            tl_[key(row.name_hash, row.tl_type)].push_back(i);
        }
    }

    // All positions in generic_entries / flattened tl_entries respectively,
    // in original vector order. TL's per-type vector_index is not this position.
    // Empty means absent. References live until this index is assigned, moved
    // from, or destroyed. Concurrent const queries do not modify the index.
    [[nodiscard]] const Matches& generic_matches(GenericDirectoryKey query) const {
        return matches(generic_, key(query.name_hash, query.key_type));
    }

    [[nodiscard]] const Matches& tl_matches(TlDirectoryKey query) const {
        return matches(tl_, key(query.name_hash, query.tl_type));
    }

    [[nodiscard]] std::size_t generic_entry_count() const noexcept { return generic_count_; }
    [[nodiscard]] std::size_t tl_entry_count() const noexcept { return tl_count_; }

private:
    using Map = std::unordered_map<std::uint64_t, Matches>;

    static std::uint64_t key(std::uint32_t hash, std::uint32_t type) noexcept {
        // Widen before shifting: the complete raw type survives on i686 too.
        return (std::uint64_t{type} << 32) | std::uint64_t{hash};
    }

    static const Matches& matches(const Map& rows, std::uint64_t query) {
        const auto found = rows.find(query);
        static const Matches empty;
        return found == rows.end() ? empty : found->second;
    }

    Map generic_;
    Map tl_;
    std::size_t generic_count_ = 0;
    std::size_t tl_count_ = 0;
};

}  // namespace openusm::resource

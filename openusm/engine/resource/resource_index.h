// ---------------------------------------------------------------------------
// openusm - PCPACK resource name index
//
// WHY A MULTIMAP, MEASURED RATHER THAN ASSUMED
// ---------------------------------------------
// The obvious design is unordered_map<hash, ResourceRef>. It is wrong, and the
// corpus says so. P2.2 measured duplication across all 618 shipped packs:
//
//   packs containing a duplicated name hash   481 / 618
//   entries involved in a duplicate           3,616
//   max entries sharing ONE hash              22   (CITY_ARENA.PCPACK)
//   distinct hashes corpus-wide               8,431
//   hash 0x00000000 occurrences                1,993, spread over all 12 types
//   hashes appearing under more than one type  383
//
// So a hash maps to a LIST, not to one entry, and `find()` returning "the first
// match" is a documented convenience rather than the shape of the data. Two
// further measured facts constrain the design:
//
//   * hash 0x00000000 is NOT the empty string and NOT any pack's own name hash
//     -- it occurs in 485 packs and equals retail_hash(pack_name) in 0 of them.
//     It looks like an uninitialised or deliberately-blank name field. It is
//     NOT special-cased here, because nothing in the evidence licenses that.
//   * 472 / 618 packs contain two or more entries at the SAME absolute offset.
//     Several thousand entries share a payload. So a hash->offset shortcut is
//     not equivalent to hash->entry.
//
// DETERMINISM. The per-hash lists are built in ascending directory order, so
// `first()` returns exactly the entry a linear scan would have found. The index
// is therefore an ACCELERATION of the existing predicate, not a redefinition
// of it. That equivalence is the property the tests check, entry set for entry
// set, over the real corpus.
//
// Provenance of the name itself: P1.4 established entry +0x00 =
// retail_hash(lower(pack_name)) in 188/188 PCANIM-bounded packs. That is a
// property of a NAME, not a uniqueness guarantee, and it is recorded as such.
// ---------------------------------------------------------------------------
#pragma once

#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <vector>

#include "core/retail_string_hash.h"

namespace openusm::resource {

/// Measured facts about one pack's index. Every counter is filled from the real
/// entries; none is assumed. `duplicate_hashes` counts hashes with more than one
/// entry, NOT the number of extra entries.
struct IndexStats {
    std::size_t indexed_entries = 0;   ///< entries fed into the index
    std::size_t unique_hashes = 0;     ///< distinct name hashes
    std::size_t duplicate_hashes = 0;  ///< hashes mapping to >1 entry
    std::size_t max_collisions = 0;    ///< largest number of entries under one hash
    std::size_t hash_zero_entries = 0; ///< entries whose name hash is 0
};

/// hash -> ascending list of indices into the owning pack's entry vector.
///
/// INDICES, NOT POINTERS. A Pack is movable (it owns several vectors) and a
/// stored pointer would dangle after a move; an index stays valid. This is what
/// lets a moved or copied Pack still answer lookups correctly, and it is
/// exercised directly by the test suite rather than assumed.
class ResourceIndex {
public:
    /// Builds from a name-hash-per-entry sequence. Indices are assigned by
    /// position, so the caller's order is preserved exactly.
    void build(const std::vector<RetailStringHash>& names) {
        slots_.clear();
        stats_ = IndexStats{};
        stats_.indexed_entries = names.size();
        slots_.reserve(names.size());
        for (std::size_t i = 0; i < names.size(); ++i) {
            const auto h = names[i];
            if (h == 0) {
                ++stats_.hash_zero_entries;
            }
            slots_[h].push_back(static_cast<std::uint32_t>(i));
        }
        stats_.unique_hashes = slots_.size();
        for (const auto& kv : slots_) {
            const std::size_t n = kv.second.size();
            if (n > 1) {
                ++stats_.duplicate_hashes;
            }
            if (n > stats_.max_collisions) {
                stats_.max_collisions = n;
            }
        }
    }

    [[nodiscard]] const IndexStats& stats() const noexcept { return stats_; }
    [[nodiscard]] std::size_t unique_hashes() const noexcept { return slots_.size(); }

    /// ALL entry indices for this hash, in ascending directory order. Empty when
    /// the hash is absent. Returns a pointer to internal storage, valid while
    /// this index is alive and unmodified.
    [[nodiscard]] const std::vector<std::uint32_t>* slots(
        RetailStringHash name) const noexcept {
        const auto it = slots_.find(name);
        return it == slots_.end() ? nullptr : &it->second;
    }

    /// First entry index for this hash, or kNoIndex when absent.
    [[nodiscard]] std::uint32_t first(RetailStringHash name) const noexcept {
        const auto it = slots_.find(name);
        if (it == slots_.end() || it->second.empty()) {
            return kNoIndex;
        }
        return it->second.front();
    }

    [[nodiscard]] std::size_t count(RetailStringHash name) const noexcept {
        const auto it = slots_.find(name);
        return it == slots_.end() ? 0u : it->second.size();
    }

    [[nodiscard]] bool contains(RetailStringHash name) const noexcept {
        return slots_.find(name) != slots_.end();
    }

    /// Sentinel for "no such entry". Chosen as UINT32_MAX so it cannot collide
    /// with a real index into a vector of at most SIZE_MAX entries, and so a
    /// caller that forgets to check gets an out-of-range value rather than 0.
    static constexpr std::uint32_t kNoIndex = 0xFFFFFFFFu;

private:
    std::unordered_map<RetailStringHash, std::vector<std::uint32_t>> slots_;
    IndexStats stats_{};
};

}  // namespace openusm::resource

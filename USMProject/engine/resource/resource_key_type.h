// ---------------------------------------------------------------------------
// openusm - RESOURCE_KEY_TYPE descriptor lookup
//
// THE RULE THIS FILE EXISTS TO ENFORCE
// -------------------------------------
// A `ResourceKeyType` index is NOT a PCPACK directory-entry `type`.
//
// They are different enumerations in different spaces, and P1-FMT.1 already
// conflated them once:
//
//     RESOURCE_KEY_TYPE_MESH_FILE_STRUCT is descriptor index 51
//     a PCPACK directory entry for a mesh file is on-disk type 2
//
// Neither number means the other. 51 is an index into the 700-entry table at
// PS2 0x00666CC0; 2 is the low byte of the packed word `(size << 8) | type` in
// the 12-byte PCPACK directory record. There is no evidence in this project
// that establishes a function between them, so none is provided -- and
// `ResourceKeyType` is a distinct type from `format::ResourceType` so the
// compiler refuses the confusion rather than trusting a comment.
//
// The one relationship that IS measured is recorded in
// docs/research/pcmesh-analysis.md: the table's index 51 is `mesh_file_struct`, whose PC
// extension is `.PCMESHDEF`, and `.PCMESHDEF` was FALSIFIED in P1-FMT.1 as a
// distinct on-disk format. That is a fact about an EXTENSION NAME, not a
// mapping from index to directory type, and it is not turned into one here.
//
// AMBIGUITY IS REPORTED, NEVER RESOLVED
// ------------------------------------
// An extension does not identify a type: the DOC records `.CSV` on three types
// (terrain_types, gab_database, sound_alias_database) and `.M2V` on two (movie,
// moviewithsound). So `find_by_pc_extension` returns a LIST. There is no
// single-answer lookup, for the same reason the P2.3 registry has no
// `find_one(hash)`.
//
// CASE
// ----
// The table's own strings are exact, and nothing in the evidence says retail
// folded case when matching them. Extensions in the table are UPPER CASE and
// directories are UPPER CASE; names are lower case. Exact matching is therefore
// the default and the only mode offered: a case-insensitive variant would be a
// guess about retail's comparison, and a guess here would silently resolve
// `.pcanim` and `.PCANIM` to the same type. `matches_exactly` is the honest
// name for what this does.
// ---------------------------------------------------------------------------
#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

#include "resource/resource_key_table.h"

namespace openusm::resource {

/// Sentinel for "no such ResourceKeyType". Distinct from any real index 0..69.
inline constexpr std::uint32_t kNoResourceKeyType = 0xFFFFFFFFu;

/// A ResourceKeyType INDEX — a position in the 70-row table.
///
/// Deliberately a distinct type from format::ResourceType (the 0..12 on-disk
/// PCPACK field). The two are unrelated spaces and a descriptor index is never a
/// directory type.
struct ResourceKeyType {
    std::uint32_t index = kNoResourceKeyType;

    [[nodiscard]] constexpr bool valid() const noexcept {
        return index < kResourceKeyTypeCount;
    }
    /// Row 0 is the table's `unknown` / `none` sentinel. It is a VALID index and
    /// is deliberately not treated as "absent": the evidence has a row there.
    [[nodiscard]] constexpr bool is_sentinel_row() const noexcept { return index == 0; }
    [[nodiscard]] constexpr bool operator==(const ResourceKeyType& o) const noexcept {
        return index == o.index;
    }
    [[nodiscard]] constexpr bool operator!=(const ResourceKeyType& o) const noexcept {
        return !(*this == o);
    }
    /// Ordering by index only, and consistent with equality: two keys are equal
    /// exactly when they order equal.
    [[nodiscard]] constexpr bool operator<(const ResourceKeyType& o) const noexcept {
        return index < o.index;
    }
};

/// The row, or nullptr for an out-of-range index. Never returns a pointer to a
/// synthesised row: an out-of-range index has no descriptor, and inventing one
/// would hide the caller's bug.
[[nodiscard]] inline const ResourceKeyTypeDescriptor* descriptor(ResourceKeyType t) noexcept {
    if (!t.valid()) {
        return nullptr;
    }
    return &kResourceKeyTypes[t.index];
}

/// The row at a raw index, with the same nullptr contract.
[[nodiscard]] inline const ResourceKeyTypeDescriptor* descriptor(std::uint32_t index) noexcept {
    return descriptor(ResourceKeyType{index});
}

[[nodiscard]] inline const char* singular_name(ResourceKeyType t) noexcept {
    const auto* d = descriptor(t);
    return d != nullptr ? d->singular_name : nullptr;
}

[[nodiscard]] inline const char* plural_name(ResourceKeyType t) noexcept {
    const auto* d = descriptor(t);
    return d != nullptr ? d->plural_name : nullptr;
}

[[nodiscard]] inline const char* pc_extension(ResourceKeyType t) noexcept {
    const auto* d = descriptor(t);
    return d != nullptr ? d->pc_extension : nullptr;
}

[[nodiscard]] inline const char* pc_directory(ResourceKeyType t) noexcept {
    const auto* d = descriptor(t);
    return d != nullptr ? d->pc_directory : nullptr;
}

/// Any block of the table by name. Out-of-range blocks return nullptr.
[[nodiscard]] inline const char* block_entry(std::size_t block, std::uint32_t index) noexcept {
    if (index >= kResourceKeyTypeCount || block >= kResourceKeyTypeBlockCount) {
        return nullptr;
    }
    return kResourceKeyTypeTable[block * kResourceKeyTypeCount + index];
}

// ---- name/extension -> index. AMBIGUOUS RESULTS ARE RETURNED, NOT PICKED. --

/// EVERY ResourceKeyType whose PC extension is exactly `ext`. Returns a list
/// because `.CSV` matches three and `.M2V` matches two — measured, not
/// hypothetical. An empty result means no type carries that extension, which is
/// NOT a claim the extension is invalid.
[[nodiscard]] std::vector<ResourceKeyType> find_by_pc_extension(std::string_view ext);

/// EVERY ResourceKeyType whose PC directory is exactly `dir`. Exact match, so
/// `dir` must include the trailing backslash as the table stores it.
[[nodiscard]] std::vector<ResourceKeyType> find_by_pc_directory(std::string_view dir);

/// EVERY ResourceKeyType whose SINGULAR name is exactly `name`.
[[nodiscard]] std::vector<ResourceKeyType> find_by_singular_name(std::string_view name);

/// Convenience: the unique type for `ext`, or kNoResourceKeyType when the
/// extension is absent OR matches more than one. This CANNOT silently pick a
/// winner: a shared extension returns "not found" rather than the first
/// candidate, which is the whole point of the shared-extension measurement.
[[nodiscard]] inline ResourceKeyType unique_by_pc_extension(std::string_view ext) {
    const auto all = find_by_pc_extension(ext);
    return all.size() == 1 ? all.front() : ResourceKeyType{kNoResourceKeyType};
}

/// Measured facts about the table, recomputed rather than hard-coded, so a
/// corrupted table cannot report healthy statistics.
struct KeyTypeTableStats {
    std::size_t rows = 0;
    std::size_t blocks = 0;
    std::size_t total_entries = 0;
    std::size_t sentinel_rows = 0;        ///< rows whose singular is "unknown"
    std::size_t shared_pc_extensions = 0; ///< extensions on more than one row
    std::size_t max_rows_per_extension = 0;
    std::size_t platform_divergent_rows = 0;  ///< rows where the 4 exts differ
    std::size_t platform_divergent_dirs = 0;
};

[[nodiscard]] KeyTypeTableStats table_stats() noexcept;

}  // namespace openusm::resource

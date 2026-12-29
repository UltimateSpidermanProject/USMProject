// ---------------------------------------------------------------------------
// openusm - explicit resource identity, pack identity, and resource location
//
// WHY THIS FILE EXISTS
// --------------------
// P2.2 built an index and proved it equivalent to the scan it replaced. What it
// could not do is answer "which resource is this?" -- because a name hash does
// not identify one. P2.2 measured, and P2.3 measured again with payloads:
//
//   481 / 618 packs contain a name hash more than once
//   1,144 duplicated (pack, hash) groups, 3,616 entries
//   8,431 distinct hashes corpus-wide against 19,634 entries
//   1,613 hashes appear in more than one pack
//   128 of those carry DIFFERENT payloads across packs (hash-only grouping; N8 audit)
//   hash 0x00000000 appears in 485 packs with 488 distinct exact-slice payload digests
//
// So a hash is a NAME, not an identity. Three things must therefore be kept
// apart, and this header keeps them apart:
//
//   PackId          which pack          -- runtime-scoped, see the note below
//   ResourceId      which resource      -- (pack, name hash, occurrence)
//   ResourceLocation where the bytes are -- (pack, offset, size, type)
//
// A ResourceId answers "which one". A ResourceLocation answers "where". They
// are different questions, and collapsing them is how a resource system ends
// up caching a payload under a name that two packs both answer to.
//
// WHAT "OCCURRENCE" MEANS, MEASURED
// ---------------------------------
// Occurrence is the index of the entry among those sharing a name hash in a
// pack, in ascending directory order. It is NOT an alias and NOT a dedup key.
// The 1,144 duplicate groups classify as:
//
//   same offset, same size  445 groups  -- the same bytes, described twice
//   same offset, diff size   58 groups  -- OVERLAPPING ranges, not two resources
//   different offsets       641 groups  -- genuinely distinct data
//
// So "duplicate" is mostly NOT redundancy: 641 of 1,144 groups are disjoint
// data sharing a name, and only 445 are the same bytes twice. Collapsing them
// would discard real data. The registry therefore keeps every entry addressable
// and collapses nothing.
//
// PACK IDENTITY IS RUNTIME-SCOPED, AND THAT IS A DELIBERATE LIMITATION
// ---------------------------------------------------------------------
// A PackId is an index into one registry instance. It is stable for the life of
// that registry and meaningless outside it. This is a runtime convenience, NOT a
// claim about pack identity, and the alternatives were measured and rejected:
//
//   * absolute path -- not an identity. It changes with the install location,
//     which the corpus does not constrain.
//   * relative path -- same objection, one level up.
//   * file name     -- NOT unique. AE.PCPACK, BC.PCPACK, BD.PCPACK and 482 other
//     packs each appear under many directory names, and 1,613 hashes recur
//     across packs. Measured, not assumed.
//   * name hash     -- self-referential. The entry name IS retail_hash(pack name);
//     using it as the pack's identity makes the pack's identity a function of
//     its own contents, which cannot distinguish two packs holding the same
//     content under different names -- and 1,549 of the 1,613 cross-pack hashes
//     have IDENTICAL payloads, so content cannot distinguish them either.
//   * header fields -- the pack header is 44 bytes of which 15 are the version
//     quintuple {14,589,301,585,277} and the rest are directory geometry. It
//     carries no per-pack discriminator.
//
// A content-addressed identity would need a payload hash, which is computable
// but would collide by construction for those 1,549 groups. So: **a stable
// cross-run pack identity is UNKNOWN**, this uses a runtime-scoped id, and no
// content rule is invented to paper over the gap. Recorded as gap **N8**.
// ---------------------------------------------------------------------------
#pragma once

#include <cstddef>
#include <cstdint>

#include "core/retail_string_hash.h"
#include "format/resource_pack.h"
#include "resource/pack.h"

namespace openusm::resource {

/// Index of a pack within one registry. Runtime-scoped; see the banner.
using PackId = std::uint32_t;

/// Returned by lookups for a name that exists in no registered pack, and
/// refused by unregister for an id that is not registered. Chosen as UINT32_MAX
/// so it cannot collide with a real PackId, matching ResourceIndex::kNoIndex.
inline constexpr PackId kNoPack = 0xFFFFFFFFu;

/// A resource, identified. Deliberately NOT derivable from a hash alone.
struct ResourceId {
    PackId pack = kNoPack;
    RetailStringHash name_hash = 0;
    /// Which of the entries sharing `name_hash` in `pack`, in ascending
    /// directory order. 0 is the first. Measured range in the corpus: 0..21.
    std::uint32_t occurrence = 0;

    [[nodiscard]] constexpr bool valid() const noexcept {
        return pack != kNoPack;
    }
    // Pack is part of the identity, so equality must include it. A two-argument
    // operator== here is exactly the bug this struct exists to prevent.
    [[nodiscard]] constexpr bool operator==(const ResourceId& o) const noexcept {
        return pack == o.pack && name_hash == o.name_hash && occurrence == o.occurrence;
    }
    [[nodiscard]] constexpr bool operator!=(const ResourceId& o) const noexcept {
        return !(*this == o);
    }
    /// Total order, so a ResourceId can go in a std::set or be sorted. Ordered
    /// by the same three fields as equality, and therefore consistent with it:
    /// two ids compare equal if and only if they sort equal.
    [[nodiscard]] constexpr bool operator<(const ResourceId& o) const noexcept {
        if (pack != o.pack) return pack < o.pack;
        if (name_hash != o.name_hash) return name_hash < o.name_hash;
        return occurrence < o.occurrence;
    }
};

/// Where a resource's bytes are. NOT an identity: two ResourceIds can resolve to
/// the same location (445 duplicate groups do exactly that), and one location
/// can be reached by two different ResourceIds. Keeping the two apart is the
/// point.
struct ResourceLocation {
    PackId pack = kNoPack;
    std::uint32_t offset = 0;  ///< ABSOLUTE in the pack file, already combined
    std::uint32_t size = 0;
    std::uint16_t type = 0;

    [[nodiscard]] constexpr bool valid() const noexcept { return pack != kNoPack; }
    [[nodiscard]] constexpr bool has_known_type() const noexcept {
        return format::is_known_resource_type(type);
    }
    [[nodiscard]] const char* type_name() const noexcept {
        return format::resource_type_name(type);
    }
    /// Whether [offset, offset+size) lies inside a file of `file_size`, with the
    /// wraparound rejected rather than computed. Mirrors Pack::view's rule
    /// exactly; the registry does not get its own, laxer, arithmetic.
    [[nodiscard]] constexpr bool in_bounds(std::size_t file_size) const noexcept {
        const std::size_t start = offset;
        const std::size_t want = size;
        if (start > file_size) return false;
        return file_size - start >= want;
    }
};

}  // namespace openusm::resource

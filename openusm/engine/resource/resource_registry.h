// ---------------------------------------------------------------------------
// openusm - resource registry
//
// A registry of open packs, and the place where "which resource?" is answered
// in terms of an EXPLICIT identity rather than a bare hash.
//
// WHAT IT DELIBERATELY DOES NOT DO
// --------------------------------
// It has no `find_by_hash(name) -> something` across packs, and that omission
// is the design, not a gap left for later. P2.2/P2.3 measured: 1,613 hashes
// occur in more than one pack, 128 of them carrying DIFFERENT payloads under hash-only grouping, and
// hash 0x00000000 appears in 485 packs holding 488 distinct exact-slice digests. Any
// cross-pack-by-hash API that returned one answer would be silently choosing
// between different data, and nothing in P1's evidence says which choice retail
// made. So the only cross-pack query offered is
// `candidates(name) -> vector<ResourceId>`, which reports the ambiguity
// instead of resolving it.
//
// `find` exists for the pack-local case, which is unambiguous once the pack is
// named. `resolve` turns an id into a location. `read` turns a location into
// bytes, and delegates every bounds decision to Pack -- the registry adds no
// validation of its own, so there is exactly one implementation of "is this
// in range" in the resource layer.
//
// OWNERSHIP. The registry OWNS the packs. A ResourceLocation names a PackId,
// which is only meaningful against the registry that issued it, so handing out
// locations that outlive the registry would be handing out dangling references.
// Packs are therefore held by value and referred to by id.
// ---------------------------------------------------------------------------
#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "core/result.h"
#include "core/retail_string_hash.h"
#include "resource/pack.h"
#include "resource/resource_id.h"
#include "resource/resource_index.h"
#include "resource/resource_key_type.h"

namespace openusm::resource {

struct RegistryStats {
    std::size_t packs_registered = 0;
    std::size_t total_entries = 0;
    std::size_t unregister_calls = 0;
    std::size_t removes_that_hit_nothing = 0;

    // NOTE: there are deliberately NO per-lookup counters here. The first draft
    // had `lookups`, `lookups_missing` and `ambiguous_queries`, incremented from
    // the const lookup methods, which does not compile without `mutable` -- and
    // `mutable` would have been the wrong fix. An increment inside a const read
    // path is a data race: two threads looking up the same name would race on
    // the counter. The RESULTS would still be correct, which is exactly what
    // makes the bug dangerous, because the failure is invisible in testing and
    // only shows up under concurrency.
    //
    // So ambiguity is reported where it belongs: in the RETURN VALUE of
    // candidates(), which is a list, and whose size the caller can see. A caller
    // that wants to know how many ambiguous queries it made counts them itself.
};

class Registry {
public:
    /// Takes ownership of an already-validated pack and returns its id.
    /// Ids are assigned in registration order and are never reused within a
    /// registry instance, so a stale PackId can only be detected, never
    /// silently resolved to a different pack.
    [[nodiscard]] PackId add(Pack pack);

    /// Removes a pack. Returns false for an id that is not registered --
    /// including one already removed, so double-unregister is detected rather
    /// than tolerated.
    bool remove(PackId id);

    [[nodiscard]] bool contains(PackId id) const noexcept;
    [[nodiscard]] std::size_t pack_count() const noexcept { return owned_.size(); }
    /// Registered ids in ascending order, for enumeration.
    [[nodiscard]] std::vector<PackId> pack_ids() const;
    /// nullptr when the id is not registered.
    [[nodiscard]] const Pack* pack(PackId id) const noexcept;
    /// Registered packs in id order.
    [[nodiscard]] std::vector<const Pack*> packs() const;

    // ---- pack-local lookup: unambiguous, because the pack is named ----

    /// The ResourceIds for `name` inside `name` pack's pack. Empty when either
    /// the pack is unknown or the name is absent. Never null-dereferences an
    /// unknown pack.
    [[nodiscard]] std::vector<ResourceId> find(PackId pack,
                                                RetailStringHash name) const;

    /// The `occurrence`-th ResourceId, or an error when the occurrence is past
    /// the end. Occurrence out of range is an Error, not a silent clamp: a
    /// caller asking for the 30th of 3 entries has a bug worth surfacing.
    [[nodiscard]] Result<ResourceId> find(PackId pack, RetailStringHash name,
                                          std::uint32_t occurrence) const;

    /// Resolves an id to a location. The id must name a registered pack and an
    /// occurrence that exists in it.
    [[nodiscard]] Result<ResourceLocation> resolve(const ResourceId& id) const;

    /// Bytes at a location. Delegates to Pack::view, so the bounds rule is the
    /// one already in the library rather than a second copy.
    [[nodiscard]] Result<std::vector<std::uint8_t>> read(
        const ResourceLocation& loc) const;

    // ---- cross-pack: reports ambiguity, never resolves it ----

    /// Every ResourceId for `name` across every registered pack. This is the
    /// honest cross-pack answer. **There is deliberately no
    /// `find_one(name)`**, because 128 of the 1,613 cross-pack hashes carry
    /// different payloads and picking one would be inventing a policy.
    [[nodiscard]] std::vector<ResourceId> candidates(RetailStringHash name) const;

    /// How many registered packs answer to `name`.
    [[nodiscard]] std::size_t candidate_count(RetailStringHash name) const;

    /// Total ResourceIds the registry can address, across all packs.
    [[nodiscard]] std::size_t total_resources() const noexcept;

    // ---- optional classification (P2.4) ----
    //
    // CLASSIFICATION IS OPTIONAL AND MAY BE UNKNOWN. `ResourceKeyType` indexes
    // the 70-row table at PS2 0x00666CC0; a PCPACK entry's `type` is the low
    // byte of `(size << 8) | type`. They are different enumerations and NO
    // evidence in this project establishes a function between them -- P1-FMT.1
    // conflated them once already (index 51 vs on-disk type 2). So:
    //
    //   * `classify()` returns UNKNOWN unless a mapping is proven, and
    //   * every other entry point works on the unclassified entry regardless.
    //
    // A PCPACK whose entries cannot be classified is still a fully working
    // PCPACK. Requiring a descriptor to open a pack would be a much worse bug
    // than an unclassified entry.

    /// The ResourceKeyType for an id, or UNKNOWN. UNKNOWN is a real answer:
    /// most of the corpus is expected to land there, because no index->directory
    /// -type mapping has been established.
    [[nodiscard]] ResourceKeyType classify(const ResourceId& id) const;
    /// Same, for a location.
    [[nodiscard]] ResourceKeyType classify(const ResourceLocation& loc) const;

    /// How many of this registry's resources are classified, and how many are
    /// UNKNOWN. Printed by the corpus tool so "almost nothing maps" is a
    /// measurement rather than an impression.
    void classification_counts(std::size_t& classified, std::size_t& unknown) const;
    /// Every ResourceId, in (pack, occurrence) order. Used by the corpus check
    /// to prove every entry is addressable.
    [[nodiscard]] std::vector<ResourceId> enumerate() const;

    [[nodiscard]] const RegistryStats& stats() const noexcept { return stats_; }

private:
    [[nodiscard]] const Pack* find_pack(PackId id) const noexcept;

    /// Packs in id order; packs_[i].first is not necessarily PackId i once a
    /// pack has been removed, so the map is the authority and this is derived.
    std::vector<std::pair<PackId, Pack>> owned_;
    /// id -> index into owned_. Rebuilt on remove, so it cannot go stale.
    std::unordered_map<PackId, std::size_t> by_id_;
    PackId next_id_ = 0;
    RegistryStats stats_{};
};

}  // namespace openusm::resource

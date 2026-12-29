#include "resource/resource_registry.h"

#include <algorithm>

namespace openusm::resource {
namespace {

/// The one error vocabulary note: a missing pack and a missing name are
/// DIFFERENT failures and the API keeps them different. `find` returning an
/// empty vector covers "name absent from this pack"; `resolve`/`find` with an
/// occurrence return an Error for "that occurrence does not exist", because a
/// caller holding a ResourceId and finding it unresolvable has a real bug.
constexpr Error kNotFound = Error::OffsetOutOfRange;

}  // namespace

PackId Registry::add(Pack pack) {
    const PackId id = next_id_++;
    stats_.total_entries += pack.resources().size();
    owned_.emplace_back(id, std::move(pack));
    by_id_[id] = owned_.size() - 1;
    ++stats_.packs_registered;
    return id;
}

bool Registry::remove(PackId id) {
    const auto it = by_id_.find(id);
    if (it == by_id_.end()) {
        // Counted so a double-remove is visible in the stats rather than only
        // in a return value nobody inspects.
        ++stats_.removes_that_hit_nothing;
        return false;  // unknown, or already removed
    }
    stats_.total_entries -= owned_[it->second].second.resources().size();
    owned_.erase(owned_.begin() + static_cast<std::ptrdiff_t>(it->second));
    by_id_.erase(it);
    // Indices shifted, so the map is rebuilt rather than decremented. This is
    // O(n) and deliberately so: remove is a lifecycle operation, and a stale
    // index is a wrong-resource bug.
    by_id_.clear();
    for (std::size_t i = 0; i < owned_.size(); ++i) {
        by_id_[owned_[i].first] = i;
    }
    ++stats_.unregister_calls;
    return true;
}

bool Registry::contains(PackId id) const noexcept {
    return by_id_.find(id) != by_id_.end();
}

const Pack* Registry::find_pack(PackId id) const noexcept {
    const auto it = by_id_.find(id);
    return it == by_id_.end() ? nullptr : &owned_[it->second].second;
}

const Pack* Registry::pack(PackId id) const noexcept { return find_pack(id); }

std::vector<PackId> Registry::pack_ids() const {
    std::vector<PackId> out;
    out.reserve(owned_.size());
    for (const auto& kv : owned_) {
        out.push_back(kv.first);
    }
    std::sort(out.begin(), out.end());
    return out;
}

std::vector<const Pack*> Registry::packs() const {
    std::vector<const Pack*> out;
    out.reserve(owned_.size());
    for (const auto& kv : owned_) {
        out.push_back(&kv.second);
    }
    return out;
}

std::vector<ResourceId> Registry::find(PackId pack, RetailStringHash name) const {
    std::vector<ResourceId> out;
    const Pack* const p = find_pack(pack);
    if (p == nullptr) {
        return out;
    }
    // The pack owns the index; the registry does not keep a second one. A
    // registry-local index would have to be invalidated on every remove(), and
    // would be a second place for the entry list to go stale.
    const auto* const slots = p->index().slots(name);
    if (slots == nullptr) {
        return out;
    }
    out.reserve(slots->size());
    for (std::size_t occ = 0; occ < slots->size(); ++occ) {
        ResourceId id;
        id.pack = pack;
        id.name_hash = name;
        id.occurrence = static_cast<std::uint32_t>(occ);
        out.push_back(id);
    }
    return out;
}

Result<ResourceId> Registry::find(PackId pack, RetailStringHash name,
                                  std::uint32_t occurrence) const {
    const auto all = find(pack, name);
    if (occurrence >= all.size()) {
        // An out-of-range occurrence is an Error rather than a clamp. A caller
        // asking for the 30th of 3 has a bug, and silently returning the last
        // one would turn that bug into wrong data.
        return kNotFound;
    }
    return all[occurrence];
}

Result<ResourceLocation> Registry::resolve(const ResourceId& id) const {
    if (!id.valid()) {
        return kNotFound;
    }
    const Pack* const p = find_pack(id.pack);
    if (p == nullptr) {
        return kNotFound;
    }
    const auto* const slots = p->index().slots(id.name_hash);
    if (slots == nullptr || id.occurrence >= slots->size()) {
        return kNotFound;
    }
    const std::uint32_t idx = (*slots)[id.occurrence];
    // The index holds indices into the pack's own entry vector, so this is a
    // lookup rather than a search -- and it is range-checked, because a stale
    // ResourceId must not be able to walk off the vector.
    if (idx >= p->resources().size()) {
        return kNotFound;
    }
    const ResourceRef& ref = p->resources()[idx];
    ResourceLocation loc;
    loc.pack = id.pack;
    loc.offset = ref.offset;
    loc.size = ref.size;
    loc.type = ref.type;
    return loc;
}

Result<std::vector<std::uint8_t>> Registry::read(
    const ResourceLocation& loc) const {
    const Pack* const p = find_pack(loc.pack);
    if (p == nullptr) {
        return kNotFound;
    }
    // Delegate the bounds decision. The registry deliberately does NOT
    // re-implement `in_bounds`: two implementations of "is this in range" is
    // how one of them ends up laxer than the other.
    ResourceRef ref;
    ref.offset = loc.offset;
    ref.size = loc.size;
    ref.type = loc.type;
    return p->read(ref);
}

std::vector<ResourceId> Registry::candidates(RetailStringHash name) const {
    std::vector<ResourceId> out;
    for (const auto& kv : owned_) {
        const auto* const slots = kv.second.index().slots(name);
        if (slots == nullptr) continue;
        for (std::size_t occ = 0; occ < slots->size(); ++occ) {
            ResourceId id;
            id.pack = kv.first;
            id.name_hash = name;
            id.occurrence = static_cast<std::uint32_t>(occ);
            out.push_back(id);
        }
    }
    return out;
}

std::size_t Registry::candidate_count(RetailStringHash name) const {
    return candidates(name).size();
}

std::size_t Registry::total_resources() const noexcept {
    return stats_.total_entries;
}

std::vector<ResourceId> Registry::enumerate() const {    std::vector<ResourceId> out;
    out.reserve(stats_.total_entries);
    for (const auto& kv : owned_) {
        const Pack& p = kv.second;
        // Ascending directory order, so the enumeration matches the order the
        // pack itself lists entries in, with a per-hash running count giving
        // each entry its occurrence.
        //
        // The first draft counted occurrences by re-walking resources() for
        // every entry -- O(E^2), and on CITY_ARENA's 1,094 entries that is
        // over half a million comparisons per pack, on the very code path whose
        // whole purpose is to be cheap. A running counter makes it O(E) and
        // gives the identical answer, because resources() is already in
        // ascending directory order.
        std::unordered_map<RetailStringHash, std::uint32_t> seen;
        for (const auto& r : p.resources()) {
            ResourceId id;
            id.pack = kv.first;
            id.name_hash = r.name_hash;
            id.occurrence = seen[r.name_hash]++;
            out.push_back(id);
        }
    }
    return out;
}

// ---------------------------------------------------------------------------
// P2.4 classification. UNKNOWN is the honest answer, and it is the answer for
// essentially the whole corpus.
// ---------------------------------------------------------------------------

ResourceKeyType Registry::classify(const ResourceLocation& loc) const {
    // There is deliberately NO index->directory-type mapping here.
    //
    // The temptation is real and was written down: the table's row 21 is
    // `mesh` with PC extension `.PCMESH`, and P1-FMT.1 observed mesh files at
    // on-disk type 2, so `index 21 -> type 2` looks obvious. It is NOT
    // evidence. One coincidence between an extension name and an observed
    // on-disk type is a hypothesis, and a mapping built on it would be a 70-row
    // table of guesses wearing the costume of a lookup.
    //
    // P1-FMT.1 also established the OPPOSITE direction is a trap: descriptor
    // index 51 is `mesh_file_struct` while the mesh FILE is on-disk type 2, and
    // an earlier reading of "type 21 / type 51" as directory types was wrong.
    //
    // So the mapping is UNKNOWN, and this function says so without pretending
    // otherwise. The parameter is named `_loc` to make an unused argument
    // explicit rather than looking like an oversight.
    (void)loc;
    return ResourceKeyType{kNoResourceKeyType};
}

ResourceKeyType Registry::classify(const ResourceId& id) const {
    const auto loc = resolve(id);
    return loc ? classify(*loc) : ResourceKeyType{kNoResourceKeyType};
}

void Registry::classification_counts(std::size_t& classified,
                                    std::size_t& unknown) const {
    classified = 0;
    unknown = 0;
    for (const auto& kv : owned_) {
        const Pack& p = kv.second;
        for (const auto& r : p.resources()) {
            // Counted per ENTRY, not per distinct hash, so a hash with 22
            // occurrences contributes 22. Anything else would understate the
            // denominator and make the ratio meaningless.
            ResourceId id;
            id.pack = kv.first;
            id.name_hash = r.name_hash;
            if (classify(ResourceLocation{kv.first, r.offset, r.size, r.type}).valid()) {
                ++classified;
            } else {
                ++unknown;
            }
        }
    }
}

}  // namespace openusm::resource

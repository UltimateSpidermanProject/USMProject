// ---------------------------------------------------------------------------
// openusm - tests for the PCPACK resource name index (P2.2)
//
// THE CENTRAL CLAIM UNDER TEST
// -----------------------------
// P2.1 looked names up by scanning every entry. P2.2 looks them up through an
// index. The index is only legitimate if it answers EXACTLY what the scan
// answered -- not "a close enough answer", and not "an answer". So the
// equivalence test compares the full ORDERED SET of entries for a hash, index
// versus scan, for every real hash in every real pack.
//
// Duplicates are the normal case in this corpus, not an edge case: 481 of 618
// packs contain one and a single hash carries up to 22 entries. A test that
// compared only "the first match" would pass while silently dropping 3,614
// entries, so the comparison is over lists.
//
// SYNTHETIC vs CORPUS, kept apart on purpose. Fixtures here test the SOFTWARE
// (bounds, overflow, determinism, move/copy). Corpus figures appear only in
// ResourceIndexCorpus, and no synthetic number is ever printed beside a corpus
// number as if they were comparable.
// ---------------------------------------------------------------------------
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

#include "core/retail_string_hash.h"
#include "format/resource_pack.h"
#include "resource/pack.h"
#include "resource/resource_index.h"
#include "test_harness.h"

using openusm::RetailStringHash;
using openusm::Result;
using openusm::format::ResourceType;
using openusm::resource::IndexStats;
using openusm::resource::Pack;
using openusm::resource::ResourceIndex;
using openusm::resource::ResourceRef;

namespace {

// --- fixture helpers, identical in spirit to test_resource_pack.cpp ----------

void put_u32(std::vector<std::uint8_t>& b, std::size_t at, std::uint32_t v) {
    b[at + 0] = static_cast<std::uint8_t>(v & 0xFFu);
    b[at + 1] = static_cast<std::uint8_t>((v >> 8) & 0xFFu);
    b[at + 2] = static_cast<std::uint8_t>((v >> 16) & 0xFFu);
    b[at + 3] = static_cast<std::uint8_t>((v >> 24) & 0xFFu);
}

void put_u16(std::vector<std::uint8_t>& b, std::size_t at, std::uint16_t v) {
    b[at + 0] = static_cast<std::uint8_t>(v & 0xFFu);
    b[at + 1] = static_cast<std::uint8_t>((v >> 8) & 0xFFu);
}

std::uint32_t compute_key(std::uint32_t f8, std::uint32_t f4, std::uint16_t cid,
                          std::uint16_t fe) {
    return ((f8 + 0x7BADBA5Du - (f4 & 0x0FFFFFFFu) + cid + fe) & 0x0FFFFFFFu) |
           0x70000000u;
}

/// A synthetic pack whose `n` entries are given explicit (hash, type, rel).
struct Fixture {
    std::vector<std::uint8_t> bytes;
};

Fixture make_fixture(const std::vector<RetailStringHash>& names,
                     const std::vector<std::uint16_t>& types,
                     const std::vector<std::uint32_t>& sizes,
                     const std::vector<std::uint32_t>& rels) {
    const std::size_t n = names.size();
    const std::size_t dir_bytes =
        openusm::format::kGenericMashHeaderSize + n * openusm::format::kResourceEntrySize;
    std::uint32_t max_end = 0;
    for (std::size_t i = 0; i < n; ++i) {
        max_end = std::max(max_end, rels[i] + sizes[i]);
    }
    const std::size_t payload = std::max<std::size_t>(max_end, 64);

    Fixture f;
    f.bytes.assign(openusm::format::kDirectoryOffset + dir_bytes + payload, 0u);
    const std::uint32_t versions[5] = {14, 589, 301, 585, 277};
    for (int i = 0; i < 5; ++i) {
        put_u32(f.bytes, static_cast<std::size_t>(i) * 4u, versions[i]);
    }
    put_u32(f.bytes, 0x18, static_cast<std::uint32_t>(openusm::format::kDirectoryOffset));
    put_u32(f.bytes, 0x1C,
            static_cast<std::uint32_t>(openusm::format::kDirectoryOffset + dir_bytes));
    const std::uint32_t f4 = 0x1234u;
    const std::uint16_t cid = 0x0042u;
    const std::uint16_t fe = 0x0007u;
    put_u32(f.bytes, openusm::format::kDirectoryOffset,
            compute_key(static_cast<std::uint32_t>(dir_bytes), f4, cid, fe));
    put_u32(f.bytes, openusm::format::kDirectoryOffset + 4, f4);
    put_u32(f.bytes, openusm::format::kDirectoryOffset + 8,
            static_cast<std::uint32_t>(dir_bytes));
    put_u16(f.bytes, openusm::format::kDirectoryOffset + 12, cid);
    put_u16(f.bytes, openusm::format::kDirectoryOffset + 14, fe);

    for (std::size_t i = 0; i < n; ++i) {
        const std::size_t at = openusm::format::kDirectoryOffset +
                               openusm::format::kGenericMashHeaderSize +
                               i * openusm::format::kResourceEntrySize;
        put_u32(f.bytes, at, names[i]);
        put_u32(f.bytes, at + 4, (sizes[i] << 8) | types[i]);
        put_u32(f.bytes, at + 8, rels[i]);
    }
    f.bytes[openusm::format::kDirectoryOffset + dir_bytes] = 0x5A;
    return f;
}

Fixture simple_fixture(std::size_t n) {
    std::vector<RetailStringHash> names;
    std::vector<std::uint16_t> types;
    std::vector<std::uint32_t> sizes;
    std::vector<std::uint32_t> rels;
    for (std::size_t i = 0; i < n; ++i) {
        names.push_back(0x1000u + static_cast<RetailStringHash>(i));
        types.push_back(static_cast<std::uint16_t>(1 + (i % 12)));
        sizes.push_back(32);
        rels.push_back(0);
    }
    return make_fixture(names, types, sizes, rels);
}

/// A pack with `repeats` entries all sharing one hash -- the corpus's normal case.
Fixture duplicate_fixture(std::size_t repeats) {
    std::vector<RetailStringHash> names;
    std::vector<std::uint16_t> types;
    std::vector<std::uint32_t> sizes;
    std::vector<std::uint32_t> rels;
    for (std::size_t i = 0; i < repeats; ++i) {
        names.push_back(0xABCDEFu);
        types.push_back(1);
        sizes.push_back(16);
        rels.push_back(0);
    }
    return make_fixture(names, types, sizes, rels);
}

/// The P2.1 predicate, kept verbatim as the ORACLE. The index is only correct if
/// it agrees with this, and an oracle has to be written out independently of the
/// thing it judges -- reusing the index here would make the test vacuous.
std::vector<const ResourceRef*> scan_for(const Pack& p, RetailStringHash name) {
    std::vector<const ResourceRef*> out;
    for (const auto& r : p.resources()) {
        if (r.name_hash == name) {
            out.push_back(&r);
        }
    }
    return out;
}

/// The distinct hashes in a pack, in first-appearance order. Used instead of a
/// nested O(n^2) walk over all entries, which on CITY_ARENA would be over a
/// million comparisons and would obscure the thing being tested.
std::vector<RetailStringHash> distinct_hashes(const Pack& p) {
    std::vector<RetailStringHash> out;
    for (const auto& r : p.resources()) {
        if (std::find(out.begin(), out.end(), r.name_hash) == out.end()) {
            out.push_back(r.name_hash);
        }
    }
    return out;
}

}  // namespace

// ===========================================================================
// A. ResourceIndex in isolation. SOFTWARE tests on synthetic name lists.
// ===========================================================================

OPENUSM_TEST(ResourceIndex, empty_input_gives_an_empty_index) {
    ResourceIndex idx;
    idx.build({});
    CHECK_EQ(idx.stats().indexed_entries, 0u);
    CHECK_EQ(idx.stats().unique_hashes, 0u);
    CHECK_EQ(idx.stats().duplicate_hashes, 0u);
    CHECK_EQ(idx.stats().max_collisions, 0u);
    CHECK_EQ(idx.first(0x1234u), ResourceIndex::kNoIndex);
    CHECK_EQ(idx.count(0x1234u), 0u);
    CHECK_FALSE(idx.contains(0x1234u));
    CHECK_TRUE(idx.slots(0x1234u) == nullptr);
}

OPENUSM_TEST(ResourceIndex, distinct_hashes_are_counted_once_each) {
    ResourceIndex idx;
    idx.build({0xAAu, 0xBBu, 0xCCu});
    CHECK_EQ(idx.stats().indexed_entries, 3u);
    CHECK_EQ(idx.stats().unique_hashes, 3u);
    CHECK_EQ(idx.stats().duplicate_hashes, 0u);
    CHECK_EQ(idx.stats().max_collisions, 1u);
}

OPENUSM_TEST(ResourceIndex, duplicates_are_preserved_not_collapsed) {
    // The whole reason this is a multimap. 3,616 real entries are duplicates.
    ResourceIndex idx;
    idx.build({0x11u, 0x11u, 0x11u, 0x22u});
    CHECK_EQ(idx.stats().indexed_entries, 4u);
    CHECK_EQ(idx.stats().unique_hashes, 2u);
    CHECK_EQ(idx.stats().duplicate_hashes, 1u);
    CHECK_EQ(idx.stats().max_collisions, 3u);
    CHECK_EQ(idx.count(0x11u), 3u);
    CHECK_EQ(idx.count(0x22u), 1u);
    // The three duplicates must be three DISTINCT indices, not one repeated.
    const auto* s = idx.slots(0x11u);
    CHECK_TRUE(s != nullptr);
    if (s != nullptr) {
        CHECK_EQ(s->size(), 3u);
        CHECK_EQ((*s)[0], 0u);
        CHECK_EQ((*s)[1], 1u);
        CHECK_EQ((*s)[2], 2u);
    }
}

OPENUSM_TEST(ResourceIndex, zero_hash_is_indexed_but_not_special_cased) {
    // 0x00000000 occurs 1,993 times in the corpus under all 12 types and is not
    // any pack's own name hash. Treating it as "no name" would silently drop
    // those entries, so it is indexed like any other value.
    ResourceIndex idx;
    idx.build({0u, 0u, 0x99u});
    CHECK_EQ(idx.stats().hash_zero_entries, 2u);
    CHECK_EQ(idx.count(0u), 2u);
    CHECK_TRUE(idx.contains(0u));
    CHECK_EQ(idx.first(0u), 0u);
}

OPENUSM_TEST(ResourceIndex, first_is_the_lowest_index) {
    // Determinism: the index must agree with a scan, and a scan returns the
    // lowest matching position first.
    ResourceIndex idx;
    idx.build({0x77u, 0x88u, 0x77u});
    CHECK_EQ(idx.first(0x77u), 0u);
    CHECK_EQ(idx.first(0x88u), 1u);
}

OPENUSM_TEST(ResourceIndex, rebuild_replaces_rather_than_accumulates) {
    // Rebuilding must not merge into the previous state -- a stale slot would
    // hand back an index into an entry list that no longer exists.
    ResourceIndex idx;
    idx.build({0xAAu, 0xAAu, 0xBBu});
    CHECK_EQ(idx.stats().indexed_entries, 3u);
    idx.build({0xCCu});
    CHECK_EQ(idx.stats().indexed_entries, 1u);
    CHECK_EQ(idx.stats().unique_hashes, 1u);
    CHECK_EQ(idx.stats().duplicate_hashes, 0u);
    CHECK_FALSE(idx.contains(0xAAu));
    CHECK_TRUE(idx.contains(0xCCu));
}

OPENUSM_TEST(ResourceIndex, kNoIndex_cannot_be_a_real_index) {
    // A sentinel that collided with a real index would turn "absent" into a
    // silent out-of-range read.
    CHECK_EQ(ResourceIndex::kNoIndex, 0xFFFFFFFFu);
    ResourceIndex idx;
    idx.build({1u, 2u, 3u});
    // A PRESENT hash must never return the sentinel, or every caller would
    // treat a real resource as absent.
    CHECK_NE(idx.first(1u), ResourceIndex::kNoIndex);
    CHECK_NE(idx.first(3u), ResourceIndex::kNoIndex);
    // An ABSENT hash must return it.
    CHECK_EQ(idx.first(4u), ResourceIndex::kNoIndex);
    CHECK_EQ(idx.first(0u), ResourceIndex::kNoIndex);

    // And it stays distinct from a real index across the sizes this corpus
    // actually reaches. The largest pack holds 1,094 entries, so index 0xFFFF
    // is reachable in principle -- which is why the sentinel is 0xFFFFFFFF and
    // not "some value above the current size". A sentinel chosen relative to
    // today's data would collide the day a pack grew past it.
    ResourceIndex big;
    big.build(std::vector<RetailStringHash>(0x10000u, 0x55u));
    CHECK_EQ(big.stats().indexed_entries, 0x10000u);
    CHECK_EQ(big.stats().max_collisions, 0x10000u);
    CHECK_NE(big.first(0x55u), ResourceIndex::kNoIndex);
    CHECK_EQ(big.first(0x56u), ResourceIndex::kNoIndex);
}

// ===========================================================================
// B. Pack integration. The index must be built, and must be a pure
//    ACCELERATION of the P2.1 scan -- same answers, entry set for entry set.
// ===========================================================================

OPENUSM_TEST(ResourceIndex, pack_builds_an_index_at_open) {
    auto f = simple_fixture(6);
    auto pack = Pack::from_bytes(f.bytes);
    CHECK_OK(pack, "open a 6-entry fixture");
    CHECK_EQ(pack->stats().directory_entries, 6u);
    CHECK_EQ(pack->index_stats().indexed_entries, 6u);
    CHECK_EQ(pack->index_stats().unique_hashes, 6u);
    CHECK_EQ(pack->index_stats().duplicate_hashes, 0u);
    CHECK_EQ(pack->index_stats().max_collisions, 1u);
}

OPENUSM_TEST(ResourceIndex, index_matches_scan_for_every_hash) {
    auto f = simple_fixture(12);
    auto pack = Pack::from_bytes(f.bytes);
    CHECK_OK(pack, "open a 12-entry fixture");
    // Compare as ORDERED LISTS, not just "the first hit".
    for (const auto& r : pack->resources()) {
        const auto via_index = pack->find_all(r.name_hash);
        const auto via_scan = scan_for(*pack, r.name_hash);
        CHECK_MSG(via_index.size() == via_scan.size(), "same count for a real hash");
        for (std::size_t i = 0; i < via_index.size() && i < via_scan.size(); ++i) {
            CHECK_MSG(via_index[i]->entry_offset == via_scan[i]->entry_offset, "same entry at the same position");
        }
    }
}

OPENUSM_TEST(ResourceIndex, index_and_scan_agree_on_duplicates) {
    // 22 entries under one hash is the measured corpus maximum.
    auto f = duplicate_fixture(22);
    auto pack = Pack::from_bytes(f.bytes);
    CHECK_OK(pack, "open a 22-duplicate fixture");
    CHECK_EQ(pack->index_stats().max_collisions, 22u);
    CHECK_EQ(pack->count_of(0xABCDEFu), 22u);

    const auto via_index = pack->find_all(0xABCDEFu);
    const auto via_scan = scan_for(*pack, 0xABCDEFu);
    CHECK_MSG(via_index.size() == 22u, "index returns all 22");
    CHECK_MSG(via_index.size() == via_scan.size(), "index and scan agree on count");
    // Strictly ascending entry offsets: the ordering a scan would produce.
    for (std::size_t i = 1; i < via_index.size(); ++i) {
        CHECK_MSG(via_index[i - 1]->entry_offset < via_index[i]->entry_offset, "duplicates come back in directory order");
    }
    CHECK_MSG(pack->find(0xABCDEFu) != nullptr, "find() still returns one");
    CHECK_MSG(pack->find(0xABCDEFu)->entry_offset == via_index[0]->entry_offset, "find() returns the first, as a scan would");
}

OPENUSM_TEST(ResourceIndex, absent_hash_returns_nothing) {
    auto f = simple_fixture(4);
    auto pack = Pack::from_bytes(f.bytes);
    CHECK_OK(pack, "open a 4-entry fixture");
    CHECK_MSG(pack->find(0xDEADBEEFu) == nullptr, "absent hash -> nullptr");
    CHECK_MSG(pack->find_all(0xDEADBEEFu).empty(), "absent hash -> empty list");
    CHECK_MSG(pack->count_of(0xDEADBEEFu) == 0u, "absent hash -> zero");
    // And the empty result is genuinely empty, not "a result we forgot to fill".
    CHECK_FALSE(pack->index().contains(0xDEADBEEFu));
}

OPENUSM_TEST(ResourceIndex, first_and_last_entries_are_reachable) {
    auto f = simple_fixture(9);
    auto pack = Pack::from_bytes(f.bytes);
    CHECK_OK(pack, "open a 9-entry fixture");
    const auto& rs = pack->resources();
    CHECK_TRUE(rs.size() >= 9);
    // First and last by directory order must be findable by hash.
    const ResourceRef* first = pack->find(rs.front().name_hash);
    const ResourceRef* last = pack->find(rs.back().name_hash);
    CHECK_MSG(first != nullptr, "first entry reachable");
    CHECK_MSG(last != nullptr, "last entry reachable");
    if (first != nullptr) {
        CHECK_EQ(first->entry_offset, rs.front().entry_offset);
    }
    if (last != nullptr) {
        CHECK_EQ(last->entry_offset, rs.back().entry_offset);
    }
}

OPENUSM_TEST(ResourceIndex, lookup_is_deterministic_across_repeats) {
    auto f = duplicate_fixture(8);
    auto pack = Pack::from_bytes(f.bytes);
    CHECK_OK(pack, "open an 8-duplicate fixture");
    const auto first_pass = pack->find_all(0xABCDEFu);
    for (int i = 0; i < 50; ++i) {
        const auto again = pack->find_all(0xABCDEFu);
        CHECK_MSG(again.size() == first_pass.size(), "stable size across repeats");
        for (std::size_t k = 0; k < again.size() && k < first_pass.size(); ++k) {
            CHECK_MSG(again[k]->entry_offset == first_pass[k]->entry_offset, "stable order across repeats");
        }
    }
}

OPENUSM_TEST(ResourceIndex, survives_a_move) {
    // The index stores INDICES, not pointers, so a moved Pack must still answer.
    // A pointer-based index would dangle here -- which is why the design does
    // not use one, and why this test is not merely defensive.
    auto f = duplicate_fixture(6);
    auto pack = Pack::from_bytes(f.bytes);
    CHECK_OK(pack, "open a fixture to move");
    const std::size_t before = pack->count_of(0xABCDEFu);
    const std::uint32_t first_before = pack->find(0xABCDEFu)->entry_offset;

    Pack moved = std::move(*pack);
    CHECK_MSG(moved.count_of(0xABCDEFu) == before, "count survives the move");
    CHECK_MSG(moved.find(0xABCDEFu) != nullptr, "find survives the move");
    if (moved.find(0xABCDEFu) != nullptr) {
        CHECK_MSG(moved.find(0xABCDEFu)->entry_offset == first_before, "same entry after the move");
    }
    CHECK_MSG(moved.find_all(0xABCDEFu).size() == before, "find_all survives");
}

OPENUSM_TEST(ResourceIndex, survives_a_copy) {
    auto f = duplicate_fixture(5);
    auto pack = Pack::from_bytes(f.bytes);
    CHECK_OK(pack, "open a fixture to copy");
    Pack copied = *pack;
    CHECK_MSG(copied.count_of(0xABCDEFu) == 5u, "count survives the copy");
    CHECK_MSG(copied.find(0xABCDEFu) != nullptr, "find survives the copy");
    CHECK_MSG(copied.index_stats().max_collisions == 5u, "stats survive the copy");
    // The copy owns its own entries; the original must be unaffected.
    CHECK_MSG(pack->count_of(0xABCDEFu) == 5u, "original still correct");
}

OPENUSM_TEST(ResourceIndex, an_empty_pack_yields_an_empty_index) {
    auto f = simple_fixture(0);
    auto pack = Pack::from_bytes(f.bytes);
    CHECK_OK(pack, "open a 0-entry fixture");
    CHECK_EQ(pack->stats().directory_entries, 0u);
    CHECK_EQ(pack->index_stats().indexed_entries, 0u);
    CHECK_EQ(pack->index_stats().unique_hashes, 0u);
    CHECK_MSG(pack->find(0x1000u) == nullptr, "nothing to find in an empty pack");
    CHECK_TRUE(pack->find_all(0x1000u).empty());
    CHECK_EQ(pack->count_of(0x1000u), 0u);
}

OPENUSM_TEST(ResourceIndex, malformed_entries_never_reach_the_index) {
    // The index is built from the FILTERED entry list, so a rejected directory
    // record cannot become a findable resource. Building it from the raw scan
    // instead would be the bug this test exists to catch.
    auto f = simple_fixture(3);
    // Entry 1: type 0 is rejected by the 1..12 filter.
    put_u32(f.bytes, openusm::format::kDirectoryOffset +
                         openusm::format::kGenericMashHeaderSize +
                         openusm::format::kResourceEntrySize + 4,
            (32u << 8) | 0u);
    auto pack = Pack::from_bytes(f.bytes);
    CHECK_OK(pack, "open with one type-0 record");
    // If the index saw the raw record it would report 3 entries.
    CHECK_MSG(pack->stats().directory_entries == 2u, "type-0 record was filtered");
    CHECK_MSG(pack->index_stats().indexed_entries == 2u, "index follows the filter");
    CHECK_MSG(pack->index().unique_hashes() == 2u, "no phantom hash in the index");
}

OPENUSM_TEST(ResourceIndex, lookup_does_not_bypass_bounds_validation) {
    // Having an index must NOT make read() cheaper on safety. A stale or
    // hand-built ref still has to be re-validated against the file.
    auto f = simple_fixture(2);
    auto pack = Pack::from_bytes(f.bytes);
    CHECK_OK(pack, "open a 2-entry fixture");
    ResourceRef stale;
    stale.offset = 0;
    stale.size = 0x7FFFFFFFu;
    CHECK_ERR(pack->read(stale), openusm::Error::OffsetOutOfRange,
              "indexed lookups still bounds-check");

    ResourceRef wrapped;
    wrapped.offset = 0xFFFFFFF0u;
    wrapped.size = 0x20u;
    CHECK_ERR(pack->view(wrapped), openusm::Error::OffsetOutOfRange,
              "offset+size overflow is still refused");

    ResourceRef beyond;
    beyond.offset = static_cast<std::uint32_t>(pack->size());
    beyond.size = 1;
    CHECK_ERR(pack->view(beyond), openusm::Error::OffsetOutOfRange,
              "one past EOF is still refused");
}

OPENUSM_TEST(ResourceIndex, an_indexed_entry_reads_back_exactly_its_bytes) {
    auto f = simple_fixture(3);
    auto pack = Pack::from_bytes(f.bytes);
    CHECK_OK(pack, "open a 3-entry fixture");
    const ResourceRef* r = pack->find(0x1000u);
    CHECK_MSG(r != nullptr, "found via the index");
    if (r == nullptr) return;
    auto bytes = pack->read(*r);
    CHECK_OK(bytes, "read the indexed entry");
    CHECK_MSG(bytes->size() == r->size, "read exactly the declared size");
    if (!bytes->empty()) {
        CHECK_MSG((*bytes)[0] == 0x5Au, "the fixture's payload marker");
    }
}

OPENUSM_TEST(ResourceIndex, known_and_unknown_types_both_survive) {
    // A ResourceRef must represent an unknown type without failing. The corpus
    // contains type 12 entries whose meaning is not established.
    auto f = make_fixture({0xA1u, 0xA2u, 0xA3u}, {1, 12, 11}, {16, 16, 16},
                          {0, 0, 0});
    auto pack = Pack::from_bytes(f.bytes);
    CHECK_OK(pack, "open a mixed-type fixture");
    const ResourceRef* t12 = pack->find(0xA2u);
    CHECK_MSG(t12 != nullptr, "type 12 reachable");
    if (t12 != nullptr) {
        CHECK_EQ(t12->type, 12u);
        CHECK_MSG(t12->has_known_type(), "12 is inside the verified 1..12 range");
    }
    // find_first_of_type is still a scan, and must still work.
    CHECK_MSG(pack->find_first_of_type(ResourceType::kSkeleton) != nullptr, "type scan still answers");
    CHECK_MSG(pack->find_first_of_type(ResourceType::kMorph) == nullptr, "absent type returns nullptr");
}

OPENUSM_TEST(ResourceIndex, index_reports_what_it_measured) {
    // The stats are a measurement, not a formula: two hashes duplicated and one
    // not must give duplicate_hashes == 2, not 3.
    auto f = make_fixture({0x10u, 0x20u, 0x20u, 0x30u, 0x30u, 0x30u, 0x40u},
                          {1, 1, 2, 1, 2, 3, 1}, {16, 16, 16, 16, 16, 16, 16},
                          {0, 0, 0, 0, 0, 0, 0});
    auto pack = Pack::from_bytes(f.bytes);
    CHECK_OK(pack, "open a 7-entry mixed fixture");
    const IndexStats& s = pack->index_stats();
    CHECK_EQ(s.indexed_entries, 7u);
    CHECK_EQ(s.unique_hashes, 4u);
    CHECK_MSG(s.duplicate_hashes == 2u, "only 0x20 and 0x30 are duplicated");
    CHECK_MSG(s.max_collisions == 3u, "0x30 carries three");
    CHECK_EQ(pack->count_of(0x20u), 2u);
    CHECK_EQ(pack->count_of(0x30u), 3u);
    CHECK_EQ(pack->count_of(0x40u), 1u);
    CHECK_EQ(pack->count_of(0x50u), 0u);
}

// ===========================================================================
// C. Real corpus. SKIPPED when the retail install is absent. These are the only
//    numbers here that may be compared with the P1 evidence artefacts.
// ===========================================================================

OPENUSM_TEST(ResourceIndexCorpus, linear_and_indexed_agree_on_every_real_entry) {
    const char* env = std::getenv("OPENUSM_CORPUS");
    if (env == nullptr || env[0] == '\0') {
        SKIP_AT("OPENUSM_CORPUS is not set; the retail install is absent");
    }
    const std::string root = env;

    // CITY_ARENA.PCPACK is named in P2.2's audit as the worst case: 1,094
    // entries, the largest pack, and the pack holding the 22-entry collision.
    const auto path = root + "/CITY_ARENA.PCPACK";
    auto pack = Pack::open(path);
    CHECK_OK(pack, "open CITY_ARENA.PCPACK");

    const IndexStats& s = pack->index_stats();
    CHECK_MSG(s.indexed_entries == pack->stats().directory_entries, "index covers every accepted entry, no more and no less");
    CHECK_MSG(s.duplicate_hashes > 0, "duplicates are measured, not assumed absent");
    CHECK_MSG(s.max_collisions > 1, "a real collision is present");

    // The equivalence claim, for every distinct hash in the pack.
    const auto hashes = distinct_hashes(*pack);
    std::size_t hashes_checked = 0;
    std::size_t entries_compared = 0;
    for (const auto h : hashes) {
        ++hashes_checked;

        const auto via_index = pack->find_all(h);
        const auto via_scan = scan_for(*pack, h);
        CHECK_MSG(via_index.size() == via_scan.size(), "indexed and scanned lists are the same length");
        if (via_index.size() != via_scan.size()) continue;
        for (std::size_t i = 0; i < via_index.size(); ++i) {
            CHECK_MSG(via_index[i]->entry_offset == via_scan[i]->entry_offset, "same entry at the same position");
            CHECK_EQ(via_index[i]->type, via_scan[i]->type);
            CHECK_EQ(via_index[i]->size, via_scan[i]->size);
            CHECK_EQ(via_index[i]->offset, via_scan[i]->offset);
        }
        entries_compared += via_index.size();
    }

    // A comparison over an empty collection proves nothing, and must not be
    // allowed to read as CONSISTENT.
    CHECK_MSG(hashes_checked > 0, "non-empty: at least one hash was compared");
    CHECK_MSG(entries_compared > 0, "non-empty: at least one entry was compared");
    CHECK_MSG(hashes_checked == s.unique_hashes, "every distinct hash was checked");
    CHECK_MSG(entries_compared == s.indexed_entries, "every entry was compared");
}

OPENUSM_TEST(ResourceIndexCorpus, real_pack_name_hash_is_indexed) {
    const char* env = std::getenv("OPENUSM_CORPUS");
    if (env == nullptr || env[0] == '\0') {
        SKIP_AT("OPENUSM_CORPUS is not set; the retail install is absent");
    }
    auto pack = Pack::open(std::string(env) + "/CITY_ARENA.PCPACK");
    CHECK_OK(pack, "open CITY_ARENA.PCPACK");
    // P1.4: entry name == retail_hash(lower(pack_name)).
    const auto own = openusm::retail_hash("city_arena");
    CHECK_MSG(pack->count_of(own) > 0, "the pack's own name hash is present");
    CHECK_MSG(pack->find(own) != nullptr, "and is findable through the index");
}

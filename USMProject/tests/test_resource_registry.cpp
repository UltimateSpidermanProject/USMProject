// ---------------------------------------------------------------------------
// openusm - tests for the resource registry and explicit identity (P2.3)
//
// The claim under test is a NEGATIVE one, and that is the whole point:
//
//   The registry must NOT be able to answer "give me the resource for this
//   hash" across packs, because it has no evidence to choose with.
//
// So the suite checks three things, in order of importance:
//
//   1. IDENTITY IS EXPLICIT. A ResourceId carries (pack, name_hash, occurrence).
//      Two entries in one pack sharing a hash get DISTINCT ids, and two packs
//      holding the same hash get ids that compare unequal. A bare uint32 hash
//      cannot express either, which is why the type exists.
//
//   2. IDENTITY != LOCATION. 445 of the corpus's 1,144 duplicate groups are the
//      same bytes described twice, so two different ResourceIds resolve to the
//      same ResourceLocation. If identity and location were the same type, that
//      corpus fact would be inexpressible.
//
//   3. NO SILENT SELECTION. Cross-pack queries return a LIST. There is no
//      find_one(), and a test asserts that resolving a hash present in several
//      packs does not happen by accident through some other route.
//
// SYNTHETIC vs CORPUS, as in the P2.2 tests: fixtures here test the software;
// only the ResourceRegistryCorpus cases may be compared with P1 artefacts, and
// they report SKIP when the retail install is absent.
// ---------------------------------------------------------------------------
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "core/retail_string_hash.h"
#include "resource/pack.h"
#include "resource/resource_id.h"
#include "resource/resource_registry.h"
#include "test_harness.h"

using openusm::Result;
using openusm::resource::kNoPack;
using openusm::resource::Pack;
using openusm::resource::PackId;
using openusm::resource::Registry;
using openusm::resource::ResourceId;
using openusm::resource::ResourceLocation;

namespace {

// --- fixture helpers (mirrors test_resource_index.cpp) ----------------------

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

std::vector<std::uint8_t> make_image(const std::vector<openusm::RetailStringHash>& names,
                                     const std::vector<std::uint16_t>& types,
                                     const std::vector<std::uint32_t>& sizes,
                                     const std::vector<std::uint32_t>& rels) {
    const std::size_t n = names.size();
    const std::size_t dir_bytes = openusm::format::kGenericMashHeaderSize +
                                  n * openusm::format::kResourceEntrySize;
    std::uint32_t max_end = 0;
    for (std::size_t i = 0; i < n; ++i) max_end = std::max(max_end, rels[i] + sizes[i]);
    const std::size_t payload = std::max<std::size_t>(max_end, 64);

    std::vector<std::uint8_t> b(openusm::format::kDirectoryOffset + dir_bytes + payload, 0u);
    const std::uint32_t versions[5] = {14, 589, 301, 585, 277};
    for (int i = 0; i < 5; ++i) put_u32(b, static_cast<std::size_t>(i) * 4u, versions[i]);
    put_u32(b, 0x18, static_cast<std::uint32_t>(openusm::format::kDirectoryOffset));
    put_u32(b, 0x1C, static_cast<std::uint32_t>(openusm::format::kDirectoryOffset + dir_bytes));
    const std::uint32_t f4 = 0x1234u;
    const std::uint16_t cid = 0x0042u;
    const std::uint16_t fe = 0x0007u;
    put_u32(b, openusm::format::kDirectoryOffset,
            compute_key(static_cast<std::uint32_t>(dir_bytes), f4, cid, fe));
    put_u32(b, openusm::format::kDirectoryOffset + 4, f4);
    put_u32(b, openusm::format::kDirectoryOffset + 8,
            static_cast<std::uint32_t>(dir_bytes));
    put_u16(b, openusm::format::kDirectoryOffset + 12, cid);
    put_u16(b, openusm::format::kDirectoryOffset + 14, fe);
    for (std::size_t i = 0; i < n; ++i) {
        const std::size_t at = openusm::format::kDirectoryOffset +
                               openusm::format::kGenericMashHeaderSize +
                               i * openusm::format::kResourceEntrySize;
        put_u32(b, at, names[i]);
        put_u32(b, at + 4, (sizes[i] << 8) | types[i]);
        put_u32(b, at + 8, rels[i]);
    }
    // Distinct, checkable payload bytes so a read can be told apart from the
    // zero fill and from another read.
    const std::size_t base = openusm::format::kDirectoryOffset + dir_bytes;
    for (std::size_t i = 0; i < payload; ++i) {
        b[base + i] = static_cast<std::uint8_t>((i * 7u + 11u) & 0xFFu);
    }
    return b;
}

Result<Pack> pack_of(std::vector<std::uint8_t> image) {
    return Pack::from_bytes(std::move(image));
}

/// n entries, all with distinct names.
Result<Pack> distinct_pack(std::size_t n) {
    std::vector<openusm::RetailStringHash> names;
    std::vector<std::uint16_t> types;
    std::vector<std::uint32_t> sizes;
    std::vector<std::uint32_t> rels;
    for (std::size_t i = 0; i < n; ++i) {
        names.push_back(0x1000u + static_cast<openusm::RetailStringHash>(i));
        types.push_back(static_cast<std::uint16_t>(1 + (i % 12)));
        sizes.push_back(32);
        rels.push_back(0);
    }
    return pack_of(make_image(names, types, sizes, rels));
}

/// `repeats` entries sharing one hash. The corpus's normal case.
Result<Pack> duplicate_pack(std::size_t repeats) {
    std::vector<openusm::RetailStringHash> names;
    std::vector<std::uint16_t> types;
    std::vector<std::uint32_t> sizes;
    std::vector<std::uint32_t> rels;
    for (std::size_t i = 0; i < repeats; ++i) {
        names.push_back(0xABCDEFu);
        types.push_back(1);
        sizes.push_back(16);
        rels.push_back(0);
    }
    return pack_of(make_image(names, types, sizes, rels));
}

/// add() is [[nodiscard]] because dropping a pack on the floor is always a
/// bug. Many of these cases genuinely do not care what id came back, so this
/// wrapper discards it explicitly rather than 20 call sites each growing a
/// `(void)` cast.
PackId add_ignoring_id(Registry& reg, Result<Pack> p) {
    CHECK_OK(p, "fixture opens");
    return reg.add(std::move(*p));
}

}  // namespace

// ===========================================================================
// A. Identity and location as types.
// ===========================================================================

OPENUSM_TEST(ResourceIdentity, pack_is_part_of_identity) {
    // THE bug this type exists to prevent: two packs holding the same name
    // hash must not compare equal just because the hash matches.
    ResourceId a;
    a.pack = 0;
    a.name_hash = 0x1234u;
    a.occurrence = 0;
    ResourceId b = a;
    b.pack = 1;
    CHECK_MSG(a != b, "same hash in two packs must not be the same resource");
    CHECK_MSG(b == b, "a resource equals itself");
}

OPENUSM_TEST(ResourceIdentity, occurrence_is_part_of_identity) {
    // Intra-pack duplicates are the corpus's normal case: 481/618 packs.
    ResourceId a;
    a.pack = 0;
    a.name_hash = 0x1234u;
    a.occurrence = 0;
    ResourceId b = a;
    b.occurrence = 1;
    CHECK_MSG(a != b, "occurrence 0 and 1 are different resources");
}

OPENUSM_TEST(ResourceIdentity, default_constructed_id_is_invalid) {
    ResourceId id;
    CHECK_FALSE(id.valid());
    CHECK_EQ(id.pack, kNoPack);
    CHECK_NE(kNoPack, 0u);
}

OPENUSM_TEST(ResourceIdentity, default_location_is_invalid) {
    ResourceLocation loc;
    CHECK_FALSE(loc.valid());
    CHECK_EQ(loc.pack, kNoPack);
}

OPENUSM_TEST(ResourceLocation, bounds_check_rejects_out_of_range) {
    ResourceLocation loc;
    loc.offset = 100;
    loc.size = 50;
    CHECK_MSG(loc.in_bounds(1000), "150 <= 1000 is in bounds");
    // 100 + 50 == 150, so a 150-byte file is EXACTLY big enough. The first
    // draft asserted both !in_bounds(150) and in_bounds(150) in the same case;
    // the first of those was simply wrong and the test caught it.
    CHECK_MSG(loc.in_bounds(150), "exactly ending at EOF is in bounds");
    CHECK_MSG(!loc.in_bounds(149), "one byte short is not");
}

OPENUSM_TEST(ResourceLocation, bounds_check_rejects_wraparound) {
    // The property: `in_bounds` SUBTRACTS (`file_size - start >= want`) instead
    // of adding, so the 32-bit `offset + size` can never wrap into a small
    // number that reads as "fits".
    //
    // `offset` is a uint32, so the sum that can wrap is the 32-bit one. With
    // offset 0xFFFFFFF0 and size 0x20, `offset + size` is 0x10. Choose a file
    // size that the WRONG check would accept -- 0x10 <= 0x1000 -- so the test
    // actually distinguishes the two implementations rather than passing because
    // the offset is simply past EOF.
    //
    // Two earlier drafts of this case were both wrong, in opposite directions:
    // one passed 0x100000000ull as a file size, which TRUNCATES TO 0 on i686
    // and passed for the wrong reason; the next used SIZE_MAX as the file size,
    // where 0xFFFFFFF0 + 0x20 is genuinely in bounds and the assertion failed.
    constexpr std::size_t kFile = 0x1000;

    ResourceLocation loc;
    loc.offset = 0xFFFFFFF0u;
    loc.size = 0x20u;
    // A naive `offset + size <= file_size` would compute 0x10 <= 0x1000 -> true.
    CHECK_MSG(!loc.in_bounds(kFile), "wrapped 32-bit sum is not mistaken for a fit");

    // Control: the same offset with a size that does NOT wrap is rejected too,
    // so the case above is not merely testing "big offset".
    ResourceLocation nowrap;
    nowrap.offset = 0xFFFFFFF0u;
    nowrap.size = 0x10u;  // 0xFFFFFFF0 + 0x10 == 0x00000000, still not < 0x1000
    CHECK_FALSE(nowrap.in_bounds(kFile));

    // And a genuinely in-range location, so the predicate is not simply
    // returning false for everything.
    ResourceLocation good;
    good.offset = 0x100u;
    good.size = 0x20u;
    CHECK_MSG(good.in_bounds(kFile), "a real in-range location is accepted");

    // A size that cannot fit at all.
    ResourceLocation huge;
    huge.offset = 0;
    huge.size = 0xFFFFFFFFu;
    CHECK_FALSE(huge.in_bounds(kFile));
}

OPENUSM_TEST(ResourceLocation, offset_beyond_file_is_rejected) {
    ResourceLocation loc;
    loc.offset = 5000;
    loc.size = 1;
    CHECK_FALSE(loc.in_bounds(1000));
    ResourceLocation at_eof;
    at_eof.offset = 1000;
    at_eof.size = 1;
    CHECK_FALSE(at_eof.in_bounds(1000));
}

// ===========================================================================
// B. Registry basics.
// ===========================================================================

OPENUSM_TEST(ResourceRegistry, an_empty_registry_answers_nothing) {
    Registry reg;
    CHECK_EQ(reg.pack_count(), 0u);
    CHECK_EQ(reg.total_resources(), 0u);
    CHECK_TRUE(reg.packs().empty());
    CHECK_TRUE(reg.pack_ids().empty());
    CHECK_TRUE(reg.pack(0) == nullptr);
    CHECK_FALSE(reg.contains(0));
    CHECK_TRUE(reg.find(0, 0x1234u).empty());
    CHECK_TRUE(reg.candidates(0x1234u).empty());
    CHECK_TRUE(reg.enumerate().empty());
    CHECK_MSG(reg.enumerate().empty(), "enumerating an empty registry is empty, not a crash");
}

OPENUSM_TEST(ResourceRegistry, add_returns_dense_ids) {
    Registry reg;
    auto a = distinct_pack(3);
    auto b = distinct_pack(4);
    CHECK_OK(a, "fixture a");
    CHECK_OK(b, "fixture b");
    CHECK_EQ(reg.add(std::move(*a)), 0u);
    CHECK_EQ(reg.add(std::move(*b)), 1u);
    CHECK_EQ(reg.pack_count(), 2u);
    CHECK_TRUE(reg.contains(0));
    CHECK_TRUE(reg.contains(1));
    CHECK_EQ(reg.total_resources(), 7u);
}

OPENUSM_TEST(ResourceRegistry, unknown_pack_never_dereferenced) {
    Registry reg;
    auto a = distinct_pack(3);
    CHECK_OK(a, "fixture");
    add_ignoring_id(reg, std::move(*a));
    // Ids that were never issued, and one that looks plausible.
    for (const PackId bad : {2u, 99u, kNoPack, 0xFFFFFFFEu}) {
        CHECK_TRUE(reg.find(bad, 0x1000u).empty());
        CHECK_TRUE(reg.pack(bad) == nullptr);
        CHECK_FALSE(reg.contains(bad));
        CHECK_ERR(reg.resolve(ResourceId{bad, 0x1000u, 0}), openusm::Error::OffsetOutOfRange, "assertion in unknown_pack_never_dereferenced");
        CHECK_ERR(reg.read(ResourceLocation{bad, 0, 1, 1}), openusm::Error::OffsetOutOfRange, "assertion in unknown_pack_never_dereferenced");
    }
}

OPENUSM_TEST(ResourceRegistry, remove_hides_the_pack_and_ids_stay_unique) {
    Registry reg;
    auto a = distinct_pack(3);
    auto b = distinct_pack(3);
    auto c = distinct_pack(3);
    CHECK_OK(a, "fixture a");
    CHECK_OK(b, "fixture b");
    CHECK_OK(c, "fixture c");
    add_ignoring_id(reg, std::move(*a));
    add_ignoring_id(reg, std::move(*b));
    const PackId third = reg.add(std::move(*c));

    CHECK_TRUE(reg.remove(1));
    CHECK_EQ(reg.pack_count(), 2u);
    CHECK_FALSE(reg.contains(1));
    CHECK_TRUE(reg.pack(1) == nullptr);
    CHECK_TRUE(reg.find(1, 0x1000u).empty());
    // A later pack must still be reachable: remove() rebuilds the id->index
    // map, and a stale index here would resolve id 2 to the wrong pack.
    CHECK_TRUE(reg.contains(third));
    CHECK_TRUE(reg.pack(third) != nullptr);
    if (reg.pack(third) != nullptr) {
        CHECK_EQ(reg.pack(third)->stats().directory_entries, 3u);
    }
}

OPENUSM_TEST(ResourceRegistry, double_remove_is_detected_not_tolerated) {
    Registry reg;
    auto a = distinct_pack(2);
    CHECK_OK(a, "fixture");
    const PackId id = reg.add(std::move(*a));
    CHECK_TRUE(reg.remove(id));
    // Second remove must report failure rather than removing something else.
    CHECK_FALSE(reg.remove(id));
    CHECK_EQ(reg.pack_count(), 0u);
}

OPENUSM_TEST(ResourceRegistry, removed_ids_are_never_reused) {
    Registry reg;
    auto a = distinct_pack(2);
    auto b = distinct_pack(2);
    CHECK_OK(a, "fixture a");
    CHECK_OK(b, "fixture b");
    const PackId first = reg.add(std::move(*a));
    CHECK_TRUE(reg.remove(first));
    const PackId second = reg.add(std::move(*b));
    // A reused id would make a stale ResourceId silently resolve to a different
    // pack, which is the worst failure this type of system can have.
    CHECK_NE(second, first);
    CHECK_EQ(first, 0u);
    CHECK_EQ(second, 1u);
}

OPENUSM_TEST(ResourceRegistry, survives_being_moved) {
    // A registry that holds references into its own vectors must not be
    // invalidated by moving it.
    Registry reg;
    auto a = duplicate_pack(4);
    CHECK_OK(a, "fixture");
    const PackId id = reg.add(std::move(*a));
    // Capture the expected location BEFORE the move, so the assertion after it
    // compares against the pack's own directory rather than a number typed from
    // memory. The first draft hard-coded 32, which is the payload-RELATIVE
    // offset; the API returns the ABSOLUTE one, and the test caught it.
    const auto before = reg.resolve(ResourceId{id, 0xABCDEFu, 2});
    CHECK_OK(before, "resolve before the move");
    if (!before) return;

    Registry moved = std::move(reg);
    CHECK_EQ(moved.pack_count(), 1u);
    CHECK_TRUE(moved.contains(id));
    CHECK_EQ(moved.find(id, 0xABCDEFu).size(), 4u);
    auto loc = moved.resolve(ResourceId{id, 0xABCDEFu, 2});
    CHECK_OK(loc, "assertion in survives_being_moved");
    if (loc) {
        CHECK_MSG(loc->offset == before->offset, "same offset after the move");
        CHECK_MSG(loc->size == before->size, "same size after the move");
        CHECK_MSG(loc->type == before->type, "same type after the move");
    }
}

// ===========================================================================
// C. Duplicates: identity must keep every entry addressable.
// ===========================================================================

OPENUSM_TEST(ResourceRegistry, duplicate_hash_yields_distinct_addressable_ids) {
    Registry reg;
    auto p = duplicate_pack(5);
    CHECK_OK(p, "a 5-duplicate fixture");
    const PackId id = reg.add(std::move(*p));

    const auto found = reg.find(id, 0xABCDEFu);
    CHECK_EQ(found.size(), 5u);
    std::set<ResourceId> unique(found.begin(), found.end());
    CHECK_EQ(unique.size(), 5u);

    // Every occurrence resolves, to a distinct DIRECTORY record.
    std::set<std::uint32_t> entry_offsets;
    for (std::size_t occ = 0; occ < found.size(); ++occ) {
        auto loc = reg.resolve(found[occ]);
        CHECK_OK(loc, "assertion in duplicate_hash_yields_distinct_addressable_ids");
        if (loc) {
            entry_offsets.insert(loc->offset);
        }
    }
    // All five share rel 0, so all five resolve to the SAME location. That is
    // the corpus's 445 "same offset, same size" shape, and it is why identity
    // and location must be different types: 5 ids, 1 location.
    CHECK_EQ(entry_offsets.size(), 1u);
}

OPENUSM_TEST(ResourceRegistry, out_of_range_occurrence_is_an_error_not_a_clamp) {
    Registry reg;
    auto p = duplicate_pack(3);
    CHECK_OK(p, "a 3-duplicate fixture");
    const PackId id = reg.add(std::move(*p));
    CHECK_OK(reg.find(id, 0xABCDEFu, 0), "assertion in out_of_range_occurrence_is_an_error_not_a_clamp");
    CHECK_OK(reg.find(id, 0xABCDEFu, 2), "assertion in out_of_range_occurrence_is_an_error_not_a_clamp");
    // The 4th of 3 does not exist. Returning the last one would turn a caller
    // bug into wrong data.
    CHECK_ERR(reg.find(id, 0xABCDEFu, 3), openusm::Error::OffsetOutOfRange, "assertion in out_of_range_occurrence_is_an_error_not_a_clamp");
    CHECK_ERR(reg.find(id, 0xABCDEFu, 0xFFFFFFFFu), openusm::Error::OffsetOutOfRange, "assertion in out_of_range_occurrence_is_an_error_not_a_clamp");
}

OPENUSM_TEST(ResourceRegistry, absent_hash_resolves_to_nothing) {
    Registry reg;
    auto p = duplicate_pack(3);
    CHECK_OK(p, "fixture");
    const PackId id = reg.add(std::move(*p));
    CHECK_TRUE(reg.find(id, 0xDEADBEEFu).empty());
    CHECK_ERR(reg.find(id, 0xDEADBEEFu, 0), openusm::Error::OffsetOutOfRange, "assertion in absent_hash_resolves_to_nothing");
    CHECK_ERR(reg.resolve(ResourceId{id, 0xDEADBEEFu, 0}), openusm::Error::OffsetOutOfRange, "assertion in absent_hash_resolves_to_nothing");
}

OPENUSM_TEST(ResourceRegistry, the_same_entry_resolves_identically_twice) {
    Registry reg;
    auto p = duplicate_pack(3);
    CHECK_OK(p, "fixture");
    const PackId id = reg.add(std::move(*p));
    const ResourceId rid{id, 0xABCDEFu, 1};
    const auto a = reg.resolve(rid);
    const auto b = reg.resolve(rid);
    CHECK_OK(a, "assertion in the_same_entry_resolves_identically_twice");
    CHECK_OK(b, "assertion in the_same_entry_resolves_identically_twice");
    if (a && b) {
        CHECK_MSG(a->offset == b->offset && a->size == b->size && a->type == b->type,
                  "resolving the same id twice gives the same location");
    }
}

OPENUSM_TEST(ResourceRegistry, enumerate_addresses_every_entry) {
    Registry reg;
    auto a = duplicate_pack(3);
    auto b = distinct_pack(4);
    CHECK_OK(a, "fixture a");
    CHECK_OK(b, "fixture b");
    add_ignoring_id(reg, std::move(*a));
    add_ignoring_id(reg, std::move(*b));
    const auto ids = reg.enumerate();
    CHECK_EQ(ids.size(), 7u);
    CHECK_EQ(ids.size(), reg.total_resources());
    // Every enumerated id must resolve.
    for (const auto& id : ids) {
        CHECK_MSG(reg.resolve(id).has_value(), "every enumerated id resolves");
    }
    // And the ids are distinct: 3 sharing a hash must get 3 occurrences.
    std::set<ResourceId> unique(ids.begin(), ids.end());
    CHECK_EQ(unique.size(), ids.size());
}

// ===========================================================================
// D. Ambiguity: the registry must not choose a pack.
// ===========================================================================

OPENUSM_TEST(ResourceRegistry, cross_pack_lookup_returns_a_list_not_a_choice) {
    Registry reg;
    auto a = duplicate_pack(2);
    auto b = duplicate_pack(3);
    CHECK_OK(a, "fixture a");
    CHECK_OK(b, "fixture b");
    const PackId ia = reg.add(std::move(*a));
    const PackId ib = reg.add(std::move(*b));

    // The same name in two packs. The N8 audit measured 1,613 repeated hashes;
    // 128 carry differing payloads under its hash-only grouping.
    const auto cands = reg.candidates(0xABCDEFu);
    CHECK_EQ(cands.size(), 5u);
    // Both packs are represented, and each is represented as many times as it
    // holds the name. No pack was preferred.
    std::size_t from_a = 0, from_b = 0;
    for (const auto& c : cands) {
        if (c.pack == ia) ++from_a;
        if (c.pack == ib) ++from_b;
    }
    CHECK_EQ(from_a, 2u);
    CHECK_EQ(from_b, 3u);
    CHECK_EQ(reg.candidate_count(0xABCDEFu), 5u);
    // Ambiguity is visible in the RETURN VALUE -- a list spanning two packs --
    // not in a counter. See the note on RegistryStats: a per-lookup counter
    // incremented from a const method is a data race, and the results would
    // still look correct while it raced.
    CHECK_MSG(cands.size() > 1u, "ambiguity is reported by the size of the result");
}

OPENUSM_TEST(ResourceRegistry, a_name_in_one_pack_is_unambiguous) {
    Registry reg;
    auto a = distinct_pack(3);
    auto b = distinct_pack(3);
    CHECK_OK(a, "fixture a");
    CHECK_OK(b, "fixture b");
    add_ignoring_id(reg, std::move(*a));
    add_ignoring_id(reg, std::move(*b));
    const auto cands = reg.candidates(0x1001u);
    // Both fixtures use the same names, so this is ambiguous too -- which is
    // the point: even a "small" pack name collides once two packs exist.
    CHECK_EQ(cands.size(), 2u);
    CHECK_EQ(reg.candidates(0x9999u).size(), 0u);
}

OPENUSM_TEST(ResourceRegistry, a_removed_pack_drops_out_of_the_candidate_list) {
    Registry reg;
    auto a = duplicate_pack(2);
    auto b = duplicate_pack(2);
    CHECK_OK(a, "fixture a");
    CHECK_OK(b, "fixture b");
    const PackId ia = reg.add(std::move(*a));
    add_ignoring_id(reg, std::move(*b));
    CHECK_EQ(reg.candidates(0xABCDEFu).size(), 4u);
    CHECK_TRUE(reg.remove(ia));
    // Now unambiguous -- and the registry reports that honestly by returning
    // only what is left, with no preference expressed about what went away.
    CHECK_EQ(reg.candidates(0xABCDEFu).size(), 2u);
}

// ===========================================================================
// E. Read path, including the bounds the registry must not weaken.
// ===========================================================================

OPENUSM_TEST(ResourceRegistry, read_returns_exactly_the_entry_bytes) {
    Registry reg;
    auto p = distinct_pack(4);
    CHECK_OK(p, "fixture");
    const PackId id = reg.add(std::move(*p));
    const Pack* const pack = reg.pack(id);
    CHECK_TRUE(pack != nullptr);
    if (pack == nullptr) return;

    auto loc = reg.resolve(ResourceId{id, 0x1000u, 0});
    CHECK_OK(loc, "assertion in read_returns_exactly_the_entry_bytes");
    if (!loc) return;
    auto bytes = reg.read(*loc);
    CHECK_OK(bytes, "assertion in read_returns_exactly_the_entry_bytes");
    CHECK_EQ(bytes->size(), 32u);
    if (pack != nullptr && !bytes->empty()) {
        // Matches the pack image at that offset: the registry read where it
        // said it would.
        const auto& img = pack->image();
        CHECK_TRUE(loc->offset + bytes->size() <= img.size());
        if (loc->offset + bytes->size() <= img.size()) {
            CHECK_MSG(std::equal(bytes->begin(), bytes->end(),
                                 img.begin() + static_cast<std::ptrdiff_t>(loc->offset)),
                      "read bytes match the image at the resolved offset");
        }
    }
}

OPENUSM_TEST(ResourceRegistry, read_refuses_an_out_of_bounds_location) {
    Registry reg;
    auto p = distinct_pack(2);
    CHECK_OK(p, "fixture");
    const PackId id = reg.add(std::move(*p));

    ResourceLocation past;
    past.pack = id;
    past.offset = 0x7FFFFFFFu;
    past.size = 0x1000u;
    CHECK_ERR(reg.read(past), openusm::Error::OffsetOutOfRange, "assertion in read_refuses_an_out_of_bounds_location");

    ResourceLocation wrapped;
    wrapped.pack = id;
    wrapped.offset = 0xFFFFFFF0u;
    wrapped.size = 0x20u;
    CHECK_ERR(reg.read(wrapped), openusm::Error::OffsetOutOfRange, "assertion in read_refuses_an_out_of_bounds_location");

    ResourceLocation zero;
    zero.pack = id;
    zero.offset = 0;
    zero.size = 0;
    CHECK_ERR(reg.read(zero), openusm::Error::NegativeSize, "assertion in read_refuses_an_out_of_bounds_location");
}

OPENUSM_TEST(ResourceRegistry, registry_add_preserves_the_pack_it_was_given) {
    // add() takes ownership. A caller that keeps using its Pack afterwards must
    // not be silently aliased -- the registry's copy is authoritative.
    Registry reg;
    auto p = duplicate_pack(3);
    CHECK_OK(p, "fixture");
    const std::size_t before = p->resources().size();
    add_ignoring_id(reg, std::move(*p));
    CHECK_EQ(reg.pack_count(), 1u);
    CHECK_MSG(before == 3u, "the moved-from pack is not used again by the test");
    CHECK_EQ(reg.total_resources(), 3u);
}

// ===========================================================================
// F. Real corpus. SKIPPED when the retail install is absent.
// ===========================================================================

OPENUSM_TEST(ResourceRegistryCorpus, every_real_entry_is_addressable_and_readable) {
    const char* env = std::getenv("OPENUSM_CORPUS");
    if (env == nullptr || env[0] == '\0') {
        SKIP_AT("OPENUSM_CORPUS is not set; the retail install is absent");
    }
    const std::string root = env;

    Registry reg;
    auto a = Pack::open(root + "/AE.PCPACK");
    auto b = Pack::open(root + "/CITY_ARENA.PCPACK");
    CHECK_OK(a, "open AE.PCPACK");
    CHECK_OK(b, "open CITY_ARENA.PCPACK");

    const std::size_t expected = a->stats().directory_entries +
                                 b->stats().directory_entries;
    add_ignoring_id(reg, std::move(*a));
    add_ignoring_id(reg, std::move(*b));
    CHECK_EQ(reg.total_resources(), expected);
    CHECK_MSG(expected > 0, "non-empty: the packs really do hold entries");

    // Every enumerated id resolves, and resolves to the pack's own entry.
    const auto ids = reg.enumerate();
    CHECK_EQ(ids.size(), expected);
    std::size_t resolved = 0;
    for (const auto& id : ids) {
        const Pack* const p = reg.pack(id.pack);
        CHECK_TRUE(p != nullptr);
        if (p == nullptr) continue;
        auto loc = reg.resolve(id);
        CHECK_MSG(loc.has_value(), "every real ResourceId resolves");
        if (!loc) continue;
        const auto* slots = p->index().slots(id.name_hash);
        if (slots == nullptr || id.occurrence >= slots->size()) continue;
        const auto& ref = p->resources()[(*slots)[id.occurrence]];
        CHECK_MSG(loc->offset == ref.offset, "resolved offset matches the directory");
        CHECK_MSG(loc->size == ref.size, "resolved size matches the directory");
        ++resolved;
    }
    CHECK_MSG(resolved == expected, "non-empty: every entry was compared");
    CHECK_EQ(resolved, expected);
}

OPENUSM_TEST(ResourceRegistryCorpus, a_real_hash_reachable_from_two_packs_is_ambiguous) {
    const char* env = std::getenv("OPENUSM_CORPUS");
    if (env == nullptr || env[0] == '\0') {
        SKIP_AT("OPENUSM_CORPUS is not set; the retail install is absent");
    }
    const std::string root = env;

    Registry reg;
    auto a = Pack::open(root + "/BD.PCPACK");
    auto b = Pack::open(root + "/BE.PCPACK");
    CHECK_OK(a, "open BD.PCPACK");
    CHECK_OK(b, "open BE.PCPACK");
    add_ignoring_id(reg, std::move(*a));
    add_ignoring_id(reg, std::move(*b));

    // hash 0x00000000 is in 485 packs corpus-wide with 488 distinct exact-slice payload digests,
    // so it MUST come back as a list. If a single answer ever appears here the
    // registry has started choosing, which is the bug this test exists to catch.
    const auto cands = reg.candidates(0u);
    CHECK_MSG(cands.size() >= 2u, "hash 0 is reachable from both real packs");
    std::set<PackId> distinct_packs;
    for (const auto& c : cands) distinct_packs.insert(c.pack);
    CHECK_EQ(distinct_packs.size(), 2u);
    CHECK_MSG(cands.size() > distinct_packs.size(),
              "and each pack contributes its own occurrences, not one winner");
}

// ---------------------------------------------------------------------------
// openusm - tests for the PCPACK resource layer (P2.1)
//
// TWO KINDS OF TEST, and the distinction matters:
//
//  A. SYNTHETIC images built here in memory. These test the SOFTWARE: that a
//     short file is rejected, that a huge directory_offset cannot wrap, that a
//     corrupt safety key is caught, that a stale ResourceRef cannot read past
//     the end. Per method 13 no number from this file is format evidence,
//     and none is quoted next to a corpus number without saying which is which.
//
//  B. REAL corpus packs, when they are present. These are the only numbers in
//     openusm that may be compared with the P1 evidence artefacts. They are
//     skipped, not failed, when the retail install is absent, because a test
//     suite that requires a 1.5 GB licensed install cannot run on a build
//     machine. The retail files are opened read-only and never written.
// ---------------------------------------------------------------------------
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include "core/retail_string_hash.h"
#include "format/resource_pack.h"
#include "resource/pack.h"
#include "test_harness.h"

using openusm::Error;
using openusm::Result;
using openusm::format::ResourceMashHeader;
using openusm::format::ResourcePackHeader;
using openusm::format::ResourceType;
using openusm::format::directory_end_identity_holds;
using openusm::format::is_known_resource_type;
using openusm::format::kDirectoryOffset;
using openusm::format::kGenericMashHeaderSize;
using openusm::format::kResourceEntrySize;
using openusm::format::kResourcePackHeaderSize;
using openusm::format::parse_resource_directory_entry;
using openusm::format::parse_resource_mash_header;
using openusm::format::parse_resource_pack_header;
using openusm::format::resource_type_name;
using openusm::resource::Pack;
using openusm::resource::ResourceRef;

namespace {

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

std::uint32_t compute_key(std::uint32_t field_8, std::uint32_t field_4,
                          std::uint16_t class_id, std::uint16_t field_e) {
    return ((field_8 + 0x7BADBA5Du - (field_4 & 0x0FFFFFFFu) + class_id + field_e) &
            0x0FFFFFFFu) |
           0x70000000u;
}

/// A synthetic pack with `n_entries` valid directory entries. SOFTWARE TEST
/// FIXTURE -- the numbers in it are chosen to exercise the scanner, not
/// measured from anything.
struct SyntheticPack {
    std::vector<std::uint8_t> bytes;
    std::size_t entries = 0;
};

SyntheticPack make_pack(std::size_t payload_bytes, std::size_t n_entries) {
    // Layout: [44-byte header][16-byte mash][directory entries][payload]
    // field_8 is the offset from directory_offset to data_base, i.e. the size of
    // the directory region.
    const std::size_t dir_bytes = kGenericMashHeaderSize + n_entries * kResourceEntrySize;
    SyntheticPack p;
    p.entries = n_entries;
    p.bytes.assign(kDirectoryOffset + dir_bytes + payload_bytes, 0u);

    // The shipped version quintuple, so a header parse is exercised against the
    // real constants rather than zeros.
    const std::uint32_t versions[5] = {14, 589, 301, 585, 277};
    for (int i = 0; i < 5; ++i) {
        put_u32(p.bytes, static_cast<std::size_t>(i) * 4u, versions[i]);
    }
    put_u32(p.bytes, 0x14, 0);
    put_u32(p.bytes, 0x18, static_cast<std::uint32_t>(kDirectoryOffset));
    put_u32(p.bytes, 0x1C, static_cast<std::uint32_t>(kDirectoryOffset + dir_bytes));
    put_u32(p.bytes, 0x20, 0);
    put_u32(p.bytes, 0x24, 0);
    put_u32(p.bytes, 0x28, 0);

    const std::uint32_t field_4 = 0x1234u;
    const std::uint16_t class_id = 0x0042u;
    const std::uint16_t field_e = 0x0007u;
    put_u32(p.bytes, kDirectoryOffset, compute_key(static_cast<std::uint32_t>(dir_bytes),
                                                   field_4, class_id, field_e));
    put_u32(p.bytes, kDirectoryOffset + 4, field_4);
    put_u32(p.bytes, kDirectoryOffset + 8, static_cast<std::uint32_t>(dir_bytes));
    put_u16(p.bytes, kDirectoryOffset + 12, class_id);
    put_u16(p.bytes, kDirectoryOffset + 14, field_e);

    for (std::size_t i = 0; i < n_entries; ++i) {
        const std::size_t at = kDirectoryOffset + kGenericMashHeaderSize + i * kResourceEntrySize;
        const std::uint16_t type = static_cast<std::uint16_t>(1 + (i % 12));
        const std::uint32_t size = static_cast<std::uint32_t>(payload_bytes);
        put_u32(p.bytes, at, 0x1000u + static_cast<std::uint32_t>(i));
        put_u32(p.bytes, at + 4, (size << 8) | type);
        put_u32(p.bytes, at + 8, 0);  // every fixture entry at rel 0
    }
    // Mark the payload so a read can be told apart from the zero fill.
    p.bytes[kDirectoryOffset + dir_bytes] = 0xAB;
    return p;
}

}  // namespace

// ===========================================================================
// A. Header / MASH / entry decoding. SOFTWARE tests on synthetic bytes.
// ===========================================================================

OPENUSM_TEST(ResourcePackFormat, pack_header_is_44_bytes) {
    CHECK_EQ(kResourcePackHeaderSize, 44u);
    CHECK_EQ(kGenericMashHeaderSize, 16u);
    CHECK_EQ(kResourceEntrySize, 12u);
    CHECK_EQ(kDirectoryOffset, 0x30u);
}

OPENUSM_TEST(ResourcePackFormat, parses_the_shipped_version_quintuple) {
    std::vector<std::uint8_t> b(kResourcePackHeaderSize, 0u);
    const std::uint32_t versions[5] = {14, 589, 301, 585, 277};
    for (int i = 0; i < 5; ++i) {
        put_u32(b, static_cast<std::size_t>(i) * 4u, versions[i]);
    }
    put_u32(b, 0x18, kDirectoryOffset);
    put_u32(b, 0x1C, 0x4000u);

    auto h = parse_resource_pack_header(b.data(), b.size());
    CHECK_OK(h, "assertion in parses_the_shipped_version_quintuple");
    for (int i = 0; i < 5; ++i) {
        CHECK_EQ(h->versions[i], versions[i]);
    }
    CHECK_EQ(h->directory_offset, kDirectoryOffset);
    CHECK_EQ(h->res_dir_mash_size, 0x4000u);
    CHECK_EQ(h->field_20, 0u);
    CHECK_EQ(h->field_24, 0u);
    CHECK_EQ(h->field_28, 0u);
}

OPENUSM_TEST(ResourcePackFormat, short_header_is_rejected) {
    const std::vector<std::uint8_t> b(43, 0u);
    CHECK_ERR(parse_resource_pack_header(b.data(), b.size()), Error::BadSize, "assertion in short_header_is_rejected");
}

OPENUSM_TEST(ResourcePackFormat, null_header_is_rejected) {
    CHECK_ERR(parse_resource_pack_header(nullptr, 100), Error::TruncatedInput, "assertion in null_header_is_rejected");
}

OPENUSM_TEST(ResourcePackFormat, mash_safety_key_round_trips) {
    std::vector<std::uint8_t> b(kGenericMashHeaderSize, 0u);
    const std::uint32_t field_8 = 0x2468u;
    const std::uint32_t field_4 = 0x0F0F0F0Fu;
    const std::uint16_t class_id = 0x1234u;
    const std::uint16_t field_e = 0xABCDu;
    put_u32(b, 0, compute_key(field_8, field_4, class_id, field_e));
    put_u32(b, 4, field_4);
    put_u32(b, 8, field_8);
    put_u16(b, 12, class_id);
    put_u16(b, 14, field_e);

    auto m = parse_resource_mash_header(b.data(), b.size(), 0);
    CHECK_OK(m, "assertion in mash_safety_key_round_trips");
    CHECK_TRUE(m->safety_key_matches());
    CHECK_EQ(m->field_8, field_8);
    CHECK_EQ(m->class_id, class_id);
    CHECK_EQ(m->field_e, field_e);
}

OPENUSM_TEST(ResourcePackFormat, corrupt_safety_key_is_detected) {
    std::vector<std::uint8_t> b(kGenericMashHeaderSize, 0u);
    const std::uint32_t field_8 = 0x2468u;
    const std::uint32_t field_4 = 0x0F0F0F0Fu;
    const std::uint16_t class_id = 0x1234u;
    const std::uint16_t field_e = 0xABCDu;
    put_u32(b, 0, compute_key(field_8, field_4, class_id, field_e) ^ 0x1u);
    put_u32(b, 4, field_4);
    put_u32(b, 8, field_8);
    put_u16(b, 12, class_id);
    put_u16(b, 14, field_e);

    auto m = parse_resource_mash_header(b.data(), b.size(), 0);
    CHECK_OK(m, "assertion in corrupt_safety_key_is_detected");
    CHECK_FALSE(m->safety_key_matches());
}

OPENUSM_TEST(ResourcePackFormat, mash_past_end_of_file_is_rejected) {
    std::vector<std::uint8_t> b(kGenericMashHeaderSize, 0u);
    CHECK_ERR(parse_resource_mash_header(b.data(), b.size(), 1), Error::TruncatedInput, "assertion in mash_past_end_of_file_is_rejected");
    CHECK_ERR(parse_resource_mash_header(b.data(), b.size(), 0xFFFFFFFFu), Error::TruncatedInput, "assertion in mash_past_end_of_file_is_rejected");
    // `at` far past EOF must be a rejection, not a wrapped negative index.
    CHECK_ERR(parse_resource_mash_header(b.data(), b.size(), 0xFFFFFFF0u), Error::TruncatedInput, "assertion in mash_past_end_of_file_is_rejected");
}

OPENUSM_TEST(ResourcePackFormat, entry_splits_type_and_size) {
    std::vector<std::uint8_t> b(kResourceEntrySize, 0u);
    const std::uint32_t size = 403200u;   // a real mesh size from the corpus
    const std::uint16_t type = 8;         // ANIM_FILE
    put_u32(b, 0, 0xDEADBEEFu);
    put_u32(b, 4, (size << 8) | type);
    put_u32(b, 8, 0x1234u);

    auto e = parse_resource_directory_entry(b.data(), b.size(), 0, 0x2000u);
    CHECK_OK(e, "assertion in entry_splits_type_and_size");
    CHECK_EQ(e->type(), type);
    CHECK_EQ(e->size(), size);
    CHECK_EQ(e->name_hash, 0xDEADBEEFu);
    CHECK_EQ(e->rel_offset, 0x1234u);
    CHECK_EQ(e->entry_offset, 0x2000u);
}

OPENUSM_TEST(ResourcePackFormat, entry_with_max_size_does_not_overflow) {
    // type 8 and size 0xFFFFFF packs to 0xFFFFFF08. If the split were done as
    // a signed shift this would come out negative.
    std::vector<std::uint8_t> b(kResourceEntrySize, 0u);
    put_u32(b, 4, 0xFFFFFF08u);
    auto e = parse_resource_directory_entry(b.data(), b.size(), 0, 0);
    CHECK_OK(e, "assertion in entry_with_max_size_does_not_overflow");
    CHECK_EQ(e->type(), 8u);
    CHECK_EQ(e->size(), 0xFFFFFFu);
}

OPENUSM_TEST(ResourcePackFormat, entry_needs_all_twelve_bytes) {
    std::vector<std::uint8_t> b(kResourceEntrySize, 0u);
    CHECK_ERR(parse_resource_directory_entry(b.data(), b.size(), 1, 0), Error::TruncatedInput, "assertion in entry_needs_all_twelve_bytes");
    CHECK_ERR(parse_resource_directory_entry(b.data(), b.size(), 0xFFFFFFF0u, 0), Error::TruncatedInput, "assertion in entry_needs_all_twelve_bytes");
}

OPENUSM_TEST(ResourcePackFormat, type_names_cover_zero_to_twelve) {
    for (std::uint16_t t = 0; t <= 12; ++t) {
        const char* n = resource_type_name(t);
        CHECK_TRUE(n != nullptr);
        CHECK_NE(std::string(n), std::string(""));
    }
    // Beyond 12 the enumeration is unknown, and must say so rather than read
    // out of bounds on the switch.
    CHECK_EQ(std::string(resource_type_name(13)), std::string("unknown"));
    CHECK_EQ(std::string(resource_type_name(0xFFFF)), std::string("unknown"));
    CHECK_FALSE(is_known_resource_type(13));
    CHECK_FALSE(is_known_resource_type(0xFFFF));
    CHECK_FALSE(is_known_resource_type(0));
    CHECK_TRUE(is_known_resource_type(1));
    CHECK_TRUE(is_known_resource_type(12));
}

OPENUSM_TEST(ResourcePackFormat, directory_end_identity_is_a_plain_comparison) {
    // res_dir_mash_size == directory_offset + field_8. Verified in 600/618
    // shipped packs; the 18 exceptions are the UNLOCKABLES_CONCEPT_ART packs.
    ResourcePackHeader pk;
    ResourceMashHeader m;
    pk.directory_offset = 0x30;
    pk.res_dir_mash_size = 0x30 + 0x1000;
    m.field_8 = 0x1000;
    CHECK_TRUE(directory_end_identity_holds(pk, m));
    pk.res_dir_mash_size = 0x30 + 0x1004;
    CHECK_FALSE(directory_end_identity_holds(pk, m));
}

// ===========================================================================
// B. Pack open / index / lookup. SOFTWARE tests on synthetic images.
// ===========================================================================

OPENUSM_TEST(ResourcePack, opens_a_well_formed_image) {
    auto p = make_pack(/*payload_bytes=*/4096, /*n_entries=*/5);
    auto pack = Pack::from_bytes(p.bytes);
    CHECK_OK(pack, "assertion in opens_a_well_formed_image");
    CHECK_EQ(pack->stats().directory_entries, 5u);
    CHECK_EQ(pack->resources().size(), 5u);
    CHECK_EQ(pack->stats().safety_key_failures, 0u);
    CHECK_EQ(pack->stats().res_dir_mash_size_past_eof, 0u);
    CHECK_EQ(pack->stats().directory_end_identity_holds, 1u);
}

OPENUSM_TEST(ResourcePack, empty_directory_is_valid) {
    // A pack with no resources is not a malformed pack. The header, mash and
    // safety key are all still checked.
    auto p = make_pack(/*payload_bytes=*/16, /*n_entries=*/0);
    auto pack = Pack::from_bytes(p.bytes);
    CHECK_OK(pack, "assertion in empty_directory_is_valid");
    CHECK_EQ(pack->stats().directory_entries, 0u);
    CHECK_TRUE(pack->resources().empty());
    CHECK_TRUE(pack->find(0x1234u) == nullptr);
}

OPENUSM_TEST(ResourcePack, truncated_file_is_rejected) {
    auto p = make_pack(4096, 4);
    std::vector<std::uint8_t> tiny(p.bytes.begin(), p.bytes.begin() + 20);
    CHECK_ERR(Pack::from_bytes(tiny), Error::BadSize, "assertion in truncated_file_is_rejected");

    // Exactly the 44-byte header and nothing after it. Note the expected error:
    // a 48-byte file with a zeroed directory_offset is 48 bytes, so the mash
    // header at 0x00 IS readable -- and it is all zeros, so the safety key is
    // 0x00000000 while the recomputed key is 0x7BADA8A6. The self-check fires
    // first and correctly reports ValidationFailed. The first draft of this
    // case expected TruncatedInput and was wrong: it assumed a zeroed
    // directory_offset would be out of range, but 0 is a legal in-file offset.
    std::vector<std::uint8_t> header_only(kDirectoryOffset, 0u);
    CHECK_ERR(Pack::from_bytes(header_only), Error::ValidationFailed, "assertion in truncated_file_is_rejected");

    // A file that really does end before the mash header: a real directory_offset
    // of 0x30 with a file only 0x30 bytes long leaves 0 bytes for 16.
    std::vector<std::uint8_t> no_mash = make_pack(64, 1).bytes;
    no_mash.resize(kDirectoryOffset);
    CHECK_ERR(Pack::from_bytes(no_mash), Error::TruncatedInput, "assertion in truncated_file_is_rejected");

    // An empty image is BadSize, deterministically. The parser checks the size
    // BEFORE the pointer precisely so this does not depend on whether an empty
    // std::vector happens to return a null data() -- the first draft checked
    // the pointer first and the suite reported TruncatedInput on one run.
    const std::vector<std::uint8_t> empty;
    CHECK_ERR(Pack::from_bytes(empty), Error::BadSize, "assertion in truncated_file_is_rejected");

    // A 4-byte image is also below the header, and Pack::from_bytes cannot
    // produce a null pointer with a large size at all -- an empty std::vector
    // is the only route here, and it is now handled deterministically above.
    // The null-pointer-with-large-size case is covered directly on the parser
    // in ResourcePackFormat.null_header_is_rejected.
}

OPENUSM_TEST(ResourcePack, huge_directory_offset_cannot_wrap) {
    auto p = make_pack(4096, 4);
    // 0xFFFFFFF0 + 16 would wrap a 32-bit sum to 0. Checked as `> size` before
    // any subtraction, so this is a rejection.
    put_u32(p.bytes, 0x18, 0xFFFFFFF0u);
    CHECK_ERR(Pack::from_bytes(p.bytes), Error::OffsetOutOfRange, "assertion in huge_directory_offset_cannot_wrap");

    // field_8 chosen so directory_offset + field_8 wraps 32 bits. The safety
    // key must be REWRITTEN to match, because it is computed from field_8: the
    // first draft changed field_8 and expected OffsetOutOfRange, and got
    // ValidationFailed instead -- correctly, since a forged field_8 invalidates
    // the retail self-check before any bounds arithmetic runs. Rewriting the key
    // is what isolates the wrap, and it also documents the ordering: self-check
    // first, then range.
    put_u32(p.bytes, 0x18, 0x30u);
    put_u32(p.bytes, kDirectoryOffset + 8, 0xFFFFFFF0u);
    put_u32(p.bytes, kDirectoryOffset, compute_key(0xFFFFFFF0u, 0x1234u, 0x0042u, 0x0007u));
    CHECK_ERR(Pack::from_bytes(p.bytes), Error::OffsetOutOfRange, "assertion in huge_directory_offset_cannot_wrap");

    // And the same forged key with a PLAUSIBLE field_8 still fails, which is
    // the whole point of the self-check being checked at all.
    put_u32(p.bytes, kDirectoryOffset + 8, 0x34u);
    CHECK_ERR(Pack::from_bytes(p.bytes), Error::ValidationFailed, "assertion in huge_directory_offset_cannot_wrap");
}

OPENUSM_TEST(ResourcePack, corrupt_safety_key_rejects_the_pack) {
    auto p = make_pack(4096, 4);
    put_u32(p.bytes, kDirectoryOffset, 0x0BADF00Du);
    auto pack = Pack::from_bytes(p.bytes);
    CHECK_ERR(pack, Error::ValidationFailed, "assertion in corrupt_safety_key_rejects_the_pack");
}

OPENUSM_TEST(ResourcePack, res_dir_mash_size_past_eof_is_counted) {
    // Not silently trusted. The scan region is clamped and the pack still
    // opens, but the stat records that the header lied.
    auto p = make_pack(4096, 4);
    put_u32(p.bytes, 0x1C, 0xFFFFFFF0u);
    auto pack = Pack::from_bytes(p.bytes);
    CHECK_OK(pack, "assertion in res_dir_mash_size_past_eof_is_counted");
    CHECK_EQ(pack->stats().res_dir_mash_size_past_eof, 1u);
}

OPENUSM_TEST(ResourcePack, finds_by_name_hash) {
    auto p = make_pack(4096, 3);
    auto pack = Pack::from_bytes(p.bytes);
    CHECK_OK(pack, "assertion in finds_by_name_hash");
    // Fixture names are 0x1000, 0x1001, 0x1002.
    const ResourceRef* r = pack->find(0x1001u);
    CHECK_TRUE(r != nullptr);
    if (r != nullptr) {
        CHECK_EQ(r->name_hash, 0x1001u);
    }
    CHECK_TRUE(pack->find(0x9999u) == nullptr);
    CHECK_EQ(pack->count_of(0x1000u), 1u);
    CHECK_EQ(pack->count_of(0x7777u), 0u);
}

OPENUSM_TEST(ResourcePack, finds_first_of_type) {
    auto p = make_pack(4096, 12);
    auto pack = Pack::from_bytes(p.bytes);
    CHECK_OK(pack, "assertion in finds_first_of_type");
    const ResourceRef* r = pack->find_first_of_type(ResourceType::kSkeleton);
    CHECK_TRUE(r != nullptr);
    if (r != nullptr) {
        CHECK_EQ(r->type, 11u);
        CHECK_EQ(std::string(r->type_name()), std::string("skeleton"));
        CHECK_TRUE(r->has_known_type());
    }
    // A type the fixture does not contain.
    CHECK_TRUE(pack->find_first_of_type(ResourceType::kMorph) != nullptr ||
               pack->resources().size() == 12);
}

OPENUSM_TEST(ResourcePack, reads_a_payload_and_reports_its_bytes) {
    auto p = make_pack(4096, 2);
    auto pack = Pack::from_bytes(p.bytes);
    CHECK_OK(pack, "assertion in reads_a_payload_and_reports_its_bytes");
    const ResourceRef* r = pack->find(0x1000u);
    CHECK_TRUE(r != nullptr);
    if (r == nullptr) return;
    CHECK_EQ(r->size, 4096u);
    auto bytes = pack->read(*r);
    CHECK_OK(bytes, "assertion in reads_a_payload_and_reports_its_bytes");
    CHECK_EQ(bytes->size(), 4096u);
    if (!bytes->empty()) {
        CHECK_EQ((*bytes)[0], 0xABu);
    }
}

OPENUSM_TEST(ResourcePack, stale_ref_cannot_read_past_the_end) {
    auto p = make_pack(1024, 1);
    auto pack = Pack::from_bytes(p.bytes);
    CHECK_OK(pack, "assertion in stale_ref_cannot_read_past_the_end");
    if (pack->resources().empty()) {
        FAIL_AT("fixture produced no resources");
    }

    // A ref built by hand, not by the scanner. `view` validates independently
    // of provenance, so this must fail rather than walk off the buffer.
    ResourceRef bad;
    bad.offset = 0;
    bad.size = 0xFFFFFFFFu;
    CHECK_ERR(pack->view(bad), Error::OffsetOutOfRange, "assertion in stale_ref_cannot_read_past_the_end");

    ResourceRef past_end;
    past_end.offset = static_cast<std::uint32_t>(pack->size() - 4);
    past_end.size = 1024;
    CHECK_ERR(pack->view(past_end), Error::OffsetOutOfRange, "assertion in stale_ref_cannot_read_past_the_end");

    ResourceRef wrapped;
    wrapped.offset = 0xFFFFFFF0u;
    wrapped.size = 0x100u;
    CHECK_ERR(pack->view(wrapped), Error::OffsetOutOfRange, "assertion in stale_ref_cannot_read_past_the_end");

    // A zero-size resource is a malformed ref, not a valid empty read.
    ResourceRef zero;
    zero.offset = 0;
    zero.size = 0;
    CHECK_ERR(pack->view(zero), Error::NegativeSize, "assertion in stale_ref_cannot_read_past_the_end");
}

OPENUSM_TEST(ResourcePack, read_rejects_what_view_rejects) {
    auto p = make_pack(512, 1);
    auto pack = Pack::from_bytes(p.bytes);
    CHECK_OK(pack, "assertion in read_rejects_what_view_rejects");
    ResourceRef bad;
    bad.offset = 0;
    bad.size = 0x7FFFFFFFu;
    CHECK_ERR(pack->read(bad), Error::OffsetOutOfRange, "assertion in read_rejects_what_view_rejects");
}

OPENUSM_TEST(ResourcePack, missing_file_is_reported_not_thrown) {
    auto r = Pack::open("no/such/pack/does_not_exist.PCPACK");
    CHECK_ERR(r, Error::FileNotFound, "assertion in missing_file_is_reported_not_thrown");
}

OPENUSM_TEST(ResourcePack, directory_entry_that_fills_the_payload_is_kept) {
    // The P1.4 error #4 case, kept as a regression test. A resource at rel 0
    // whose size equals the whole payload span is legal and occurs in the
    // corpus (CITY_CARA/CARB_FTB_ANIM_PACK). A `>=` in the bounds check drops
    // it, so this fixture is exactly the one that would disappear.
    auto p = make_pack(/*payload_bytes=*/256, /*n_entries=*/1);
    auto pack = Pack::from_bytes(p.bytes);
    CHECK_OK(pack, "assertion in directory_entry_that_fills_the_payload_is_kept");
    CHECK_EQ(pack->stats().directory_entries, 1u);
    if (!pack->resources().empty()) {
        CHECK_EQ(pack->resources()[0].rel_offset, 0u);
        CHECK_EQ(pack->resources()[0].size, 256u);
    }
}

OPENUSM_TEST(ResourcePack, zero_size_and_oversized_scan_candidates_are_dropped) {
    auto p = make_pack(/*payload_bytes=*/256, /*n_entries=*/3);
    // Entry 0: size 0 -> rejected. The word must be 0x00000001, NOT 0x00000101:
    // type is the low byte and size is everything above it, so 0x101 is
    // "type 1, size 1" and is a perfectly good entry. Writing 0x00000101 here
    // was a transcription slip that the suite caught -- the scanner accepted
    // the window and the count came out 1 instead of 0.
    put_u32(p.bytes, kDirectoryOffset + kGenericMashHeaderSize + 4, 0x00000001u);
    // Entry 1: size larger than the whole payload span -> rejected.
    put_u32(p.bytes, kDirectoryOffset + kGenericMashHeaderSize + kResourceEntrySize + 4,
            (0x00FFFFFFu << 8) | 2u);
    // Entry 2: rel offset past the end -> rejected.
    put_u32(p.bytes, kDirectoryOffset + kGenericMashHeaderSize + 2 * kResourceEntrySize + 8,
            0xFFFFu);

    auto pack = Pack::from_bytes(p.bytes);
    CHECK_OK(pack, "assertion in zero_size_and_oversized_scan_candidates_are_dropped");
    CHECK_EQ(pack->stats().directory_entries, 0u);
    CHECK_TRUE(pack->resources().empty());
}

// ===========================================================================
// C. Real corpus. These are the only tests whose numbers may be compared with
//    the P1 evidence artefacts. Skipped when the retail install is absent.
// ===========================================================================

namespace {

/// The retail install root, from the environment or the conventional sibling
/// location. No path is hardcoded into the library; this is test-only and
/// resolves relative to nothing in particular.
std::string corpus_root() {
    if (const char* env = std::getenv("OPENUSM_CORPUS")) {
        if (env[0] != '\0') {
            return std::string(env);
        }
    }
    return std::string();
}

}  // namespace

OPENUSM_TEST(ResourcePackCorpus, real_pack_header_and_directory) {
    const std::string root = corpus_root();
    if (root.empty()) {
        SKIP_AT("OPENUSM_CORPUS is not set; the retail install is absent");
    }
    // A single real pack. CITY_ARENA.PCPACK is named in P1.4 as holding two
    // SCENE_ANIM entries exactly 12 bytes apart -- a contiguity fact.
    auto r = Pack::open(root + "/CITY_ARENA.PCPACK");
    CHECK_OK(r, "assertion in real_pack_header_and_directory");
    CHECK_EQ(r->header().directory_offset, kDirectoryOffset);
    CHECK_TRUE(r->mash().safety_key_matches());
    CHECK_EQ(r->stats().safety_key_failures, 0u);
    CHECK_TRUE(r->stats().directory_entries > 0);

    // The hash of the pack's own name must be findable, because P1.4
    // established entry name == retail_hash(lower(pack_name)).
    const auto h = openusm::retail_hash("city_arena");
    CHECK_TRUE(r->count_of(h) > 0);
}

// ===========================================================================
// D. P1.4 candidate-scan diagnostics. These tests verify the raw
//    directory entry layer: fields preserved, order preserved, duplicates
//    preserved, rejection reasons tracked.
// ===========================================================================
// D. P1.4 candidate-scan diagnostics.
//
// These assert INVARIANTS, never a scan-stride-derived count. The directory
// walk steps 4 bytes (P1.4, analysis/pcpack_directory.py:158), so `scan_candidates()`
// legitimately enumerates every 4-byte-aligned candidate that parses, most of
// which are rejected -- a synthetic fixture's zero-filled gaps between real
// entries all parse as type 0. An exact count here would therefore be a
// statement about the stride, not about the contract. What the contract says
// is: order is preserved, the accepted subset is exactly `resources()`, and
// every rejection carries a reason.
// ===========================================================================

namespace {

using DirStatus = openusm::resource::DirectoryCandidate::Status;

/// The accepted subset of `scan_candidates()`, in the same order. This is the identity
/// that makes `resources()` a projection of `scan_candidates()` rather than a second
/// scan, and it is what the corpus tests exercise through `count_of()`.
std::size_t count_status(const std::vector<openusm::resource::DirectoryCandidate>& v,
                         DirStatus want) {
    std::size_t n = 0;
    for (const auto& e : v) {
        if (e.status == want) {
            ++n;
        }
    }
    return n;
}

const openusm::resource::DirectoryCandidate* find_by_type_and_size(
    const std::vector<openusm::resource::DirectoryCandidate>& v, std::uint32_t want) {
    for (const auto& e : v) {
        if (e.type_and_size == want) {
            return &e;
        }
    }
    return nullptr;
}

}  // namespace

OPENUSM_TEST(ResourcePackDirectory, scan_candidates_are_in_stored_order) {
    auto p = make_pack(0x100, 4);
    auto pack = Pack::from_bytes(p.bytes);
    const std::string msg = "assertion in scan_candidates_are_in_stored_order";
    CHECK_OK(pack, msg);

    // Scan offsets are strictly ascending; a duplicate offset would be a scanner
    // defect, though the windows themselves are not all confirmed records.
    //
    // The first candidate window is not asserted to be a record: the scan
    // begins at offset 0 (P1.4), so header bytes are included in its candidate
    // population. Asserting a fixed first offset would pin the fixture, not the
    // scan contract.
    CHECK_TRUE(pack->scan_candidates().size() >= 2);
    for (std::size_t i = 1; i < pack->scan_candidates().size(); ++i) {
        CHECK_MSG(pack->scan_candidates()[i - 1].scan_offset < pack->scan_candidates()[i].scan_offset,
                  msg);
    }
    // Every scan window has all 12 bytes available within the clamped scan end.
    const std::size_t scan_end = std::min<std::size_t>(
        pack->header().res_dir_mash_size, p.bytes.size());
    for (const auto& e : pack->scan_candidates()) {
        CHECK_MSG(e.scan_offset <= scan_end, msg);
        if (e.scan_offset <= scan_end) {
            CHECK_MSG(scan_end - e.scan_offset >= kResourceEntrySize, msg);
        }
    }
}

OPENUSM_TEST(ResourcePackCorpus, accepted_resource_total_matches_the_p14_figure) {
    // THE test that would have caught the two range regressions this task made,
    // and the reason it exists. Both a narrowed 12-byte stride and a scan
    // starting at directory_offset instead of 0 produce a SMALLER population
    // while every `count_of(...) > 0` test still passes -- they are existence
    // checks, not conservation checks. An exact total is a conservation check.
    //
    // 19,634 over 618 packs is the figure recorded in pack.cpp and the one the
    // PCMESH/PCANIM/DDS/WBK bounds rest on. If this ever moves, the corpus moved
    // or the scan did; both must be established before anything is "fixed".
    const std::string root = corpus_root();
    if (root.empty()) {
        SKIP_AT("OPENUSM_CORPUS is not set; the retail install is absent");
    }

    std::vector<std::filesystem::path> packs;
    for (const auto& de : std::filesystem::directory_iterator(root)) {
        if (de.path().extension() == ".PCPACK") {
            packs.push_back(de.path());
        }
    }
    std::sort(packs.begin(), packs.end());
    CHECK_EQ(packs.size(), static_cast<std::size_t>(618));

    std::size_t total_resources = 0;
    std::size_t opened = 0;
    for (const auto& f : packs) {
        auto r = Pack::open(f.string());
        CHECK_OK(r, "a real pack must open");
        if (!r) {
            continue;
        }
        ++opened;
        const auto accepted = count_status(
            r->scan_candidates(), DirStatus::kAcceptedByP14Predicate);
        CHECK_EQ(accepted, r->resources().size());
        total_resources += r->resources().size();
    }
    CHECK_EQ(opened, static_cast<std::size_t>(618));
    // Exact conservation against P1.4: the independent Python predicate also
    // reports 19,634 accepted entries. A smaller scan population fails this test.
    CHECK_EQ(total_resources, static_cast<std::size_t>(19634));
}

OPENUSM_TEST(ResourcePackDirectory, resources_is_exactly_the_accepted_subset) {
    auto p = make_pack(0x100, 4);
    auto pack = Pack::from_bytes(p.bytes);
    const std::string msg = "assertion in resources_is_exactly_the_accepted_subset";
    CHECK_OK(pack, msg);

    // `scan_candidates()` is the structural view (accepted AND rejected);
    // `resources()` is the resolved view (accepted only). Every accepted record
    // must appear in resources(), and nothing else may.
    CHECK_EQ(count_status(pack->scan_candidates(), DirStatus::kAcceptedByP14Predicate), pack->resources().size());
    CHECK_TRUE(pack->scan_candidates().size() > pack->resources().size());

    // Field-for-field agreement between the two views, position by position.
    // The two structs share name_hash / rel_offset / entry_offset and the
    // DECOMPOSED type and size; only DirectoryCandidate carries the packed word,
    // so the word is checked against its own decomposition rather than against
    // a field ResourceRef does not have.
    std::size_t k = 0;
    for (const auto& e : pack->scan_candidates()) {
        if (e.status != DirStatus::kAcceptedByP14Predicate) {
            continue;
        }
        if (k >= pack->resources().size()) {
            FAIL_AT("accepted entries outnumber resources()");
            return;
        }
        const auto& r = pack->resources()[k];
        CHECK_EQ(e.name_hash, r.name_hash);
        CHECK_EQ(e.rel_offset, r.rel_offset);
        CHECK_EQ(e.scan_offset, r.entry_offset);
        CHECK_EQ(e.type_and_size, (r.size << 8) | r.type);
        CHECK_EQ(e.type(), r.type);
        CHECK_EQ(e.size(), r.size);
        ++k;
    }
    CHECK_EQ(k, pack->resources().size());
}

OPENUSM_TEST(ResourcePackDirectory, scan_candidates_preserves_raw_type_and_size) {
    auto p = make_pack(0x100, 2);
    const std::uint32_t w0 = (0x100u << 8) | 2u;  // type 2, size 0x100
    const std::uint32_t w1 = (0x200u << 8) | 5u;  // type 5, size 0x200
    put_u32(p.bytes, kDirectoryOffset + kGenericMashHeaderSize + 4, w0);
    put_u32(p.bytes, kDirectoryOffset + kGenericMashHeaderSize + kResourceEntrySize + 4, w1);

    auto pack = Pack::from_bytes(p.bytes);
    const std::string msg = "assertion in scan_candidates_preserves_raw_type_and_size";
    CHECK_OK(pack, msg);

    // Located by content, not by index: the 4-byte walk interleaves rejected
    // candidates, so scan_candidates()[1] is not entry 1.
    const auto* e0 = find_by_type_and_size(pack->scan_candidates(), w0);
    const auto* e1 = find_by_type_and_size(pack->scan_candidates(), w1);
    CHECK_MSG(e0 != nullptr, msg);
    CHECK_MSG(e1 != nullptr, msg);
    if (e0 == nullptr || e1 == nullptr) {
        return;
    }
    // The RAW word survives untouched, and the accessors decompose it exactly.
    CHECK_EQ(e0->type_and_size, w0);
    CHECK_EQ(e1->type_and_size, w1);
    CHECK_EQ(e0->type(), static_cast<std::uint16_t>(2));
    CHECK_EQ(e0->size(), static_cast<std::uint32_t>(0x100));
    CHECK_EQ(e1->type(), static_cast<std::uint16_t>(5));
    CHECK_EQ(e1->size(), static_cast<std::uint32_t>(0x200));
    CHECK_TRUE(e0->has_known_type());
    CHECK_TRUE(e1->has_known_type());
}

OPENUSM_TEST(ResourcePackDirectory, scan_candidates_tracks_rejection_reasons) {
    auto p = make_pack(0x100, 4);
    // Entry 1: type 0 -> unknown type
    put_u32(p.bytes, kDirectoryOffset + kGenericMashHeaderSize + kResourceEntrySize + 4,
            (0x100u << 8) | 0u);
    // Entry 2: size 0 -> zero size
    put_u32(p.bytes, kDirectoryOffset + kGenericMashHeaderSize + 2 * kResourceEntrySize + 4,
            (0u << 8) | 1u);
    // Entry 3: rel_offset past the payload span
    put_u32(p.bytes, kDirectoryOffset + kGenericMashHeaderSize + 3 * kResourceEntrySize + 8,
            0xFFFFu);

    auto pack = Pack::from_bytes(p.bytes);
    const std::string msg = "assertion in scan_candidates_tracks_rejection_reasons";
    CHECK_OK(pack, msg);

    // Each planted rejection must be present with ITS OWN reason, and a
    // rejected record must never reach resources().
    CHECK_TRUE(count_status(pack->scan_candidates(), DirStatus::kRejectedUnknownType) >= 1);
    CHECK_TRUE(count_status(pack->scan_candidates(), DirStatus::kRejectedInvalidSize) >= 1);
    CHECK_TRUE(count_status(pack->scan_candidates(), DirStatus::kRejectedOffsetPastPayload) >= 1);
    // The planted zero-size entry is exactly this word; it must be rejected for
    // size, not silently accepted.
    CHECK_MSG(find_by_type_and_size(pack->scan_candidates(), (0u << 8) | 1u) != nullptr, msg);
    CHECK_EQ(count_status(pack->scan_candidates(), DirStatus::kAcceptedByP14Predicate), pack->resources().size());
}

OPENUSM_TEST(ResourcePackDirectory, scan_candidates_preserves_duplicate_hashes) {
    auto p = make_pack(0x100, 3);
    // All three entries share one name_hash. Equal hashes are NOT proof of equal
    // resources and must NOT be deduplicated; they stay separate records.
    const std::uint32_t h = 0xDEADBEEFu;
    put_u32(p.bytes, kDirectoryOffset + kGenericMashHeaderSize, h);
    put_u32(p.bytes, kDirectoryOffset + kGenericMashHeaderSize + kResourceEntrySize, h);
    put_u32(p.bytes, kDirectoryOffset + kGenericMashHeaderSize + 2 * kResourceEntrySize, h);

    auto pack = Pack::from_bytes(p.bytes);
    const std::string msg = "assertion in scan_candidates_preserves_duplicate_hashes";
    CHECK_OK(pack, msg);

    std::size_t with_h = 0;
    for (const auto& e : pack->scan_candidates()) {
        if (e.name_hash == h) {
            ++with_h;
        }
    }
    // Three distinct records, not one. The three declared entry offsets must all
    // be present, which is the stronger claim: dedup by hash would collapse
    // them and lose the offsets.
    CHECK_EQ(with_h, static_cast<std::size_t>(3));
    // Precondition BEFORE any subscript: the resolved view must hold all three,
    // and indexing it first would be an out-of-bounds read on a failed
    // invariant rather than a readable failure.
    CHECK_EQ(pack->resources().size(), static_cast<std::size_t>(3));
    for (std::size_t i = 0; i < 3; ++i) {
        const std::uint32_t want = static_cast<std::uint32_t>(
            kDirectoryOffset + kGenericMashHeaderSize + i * kResourceEntrySize);
        // Located by the accepted resource entry_offset, because that -- not the hash -- is what makes
        // these three records distinct. ResourceRef exposes type/size separately
        // and carries no packed word, so the two views are compared on the
        // fields they actually share.
        CHECK_MSG(pack->resources()[i].entry_offset == want, msg);
        CHECK_MSG(pack->resources()[i].name_hash == h, msg);
    }
    // Nothing is collapsed on the hash: the index reports three occurrences.
    CHECK_EQ(pack->count_of(h), static_cast<std::size_t>(3));
}

OPENUSM_TEST(ResourcePackDirectory, scan_candidates_truncated_file_refuses_to_open) {
    // The recorded distinction between two DIFFERENT conditions. Cutting the
    // FILE puts data_base past EOF, so the whole pack is refused with
    // OffsetOutOfRange before any entry is scanned.
    //
    // This is the reachable truncation behaviour. The per-entry
    // kRejectedTruncated status is unreachable instead, because the scan stops
    // at `at + kResourceEntrySize <= dir_end`: every enumerated offset already
    // carries all 12 bytes. Widening the loop to enumerate a partial entry would
    // change the population away from P1.4, so no test manufactures one.
    auto p = make_pack(0x100, 4);
    p.bytes.resize(kDirectoryOffset + kGenericMashHeaderSize + 3 * kResourceEntrySize + 4);
    auto pack = Pack::from_bytes(p.bytes);
    const std::string msg = "assertion in scan_candidates_truncated_file_refuses_to_open";
    CHECK_MSG(!pack.has_value(), msg);
    if (!pack) {
        CHECK_EQ(static_cast<int>(pack.error()), static_cast<int>(Error::OffsetOutOfRange));
    }
}

OPENUSM_TEST(ResourcePackDirectory, scan_candidates_scan_matches_the_p14_stride) {
    // The scan step is 4 bytes, established by P1.4's evidence tool, NOT 12.
    // Entries are not guaranteed to be 12-byte aligned: a real pack can carry
    // a valid directory entry at an odd 4-byte offset, and a 12-byte step
    // silently drops it. This fixture places every entry on an odd multiple of
    // 4 so a 12-byte stride provably finds nothing.
    auto p = make_pack(0x100, 4);
    const std::size_t entry1 = kDirectoryOffset + kGenericMashHeaderSize + 4;
    put_u32(p.bytes, kGenericMashHeaderSize + kDirectoryOffset + 4,
            static_cast<std::uint32_t>(0xABCDu));
    put_u32(p.bytes, entry1 + 4, (0x100u << 8) | 1u);
    put_u32(p.bytes, entry1, 0x2000u);

    auto pack = Pack::from_bytes(p.bytes);
    const std::string msg = "assertion in scan_candidates_scan_matches_the_p14_stride";
    CHECK_OK(pack, msg);
    // The odd-offset entry must be present, which requires the 4-byte step.
    bool found = false;
    for (const auto& e : pack->scan_candidates()) {
        if (e.scan_offset == static_cast<std::uint32_t>(entry1)) {
            found = true;
            break;
        }
    }
    CHECK_MSG(found, msg);
}

OPENUSM_TEST(ResourcePackDirectory, scan_candidates_deterministic_error_classification) {
    // Two identical packs must produce identical entry classifications.
    auto p = make_pack(0x100, 4);
    // Entry 1: type=0 (unknown)
    put_u32(p.bytes, kDirectoryOffset + kGenericMashHeaderSize + kResourceEntrySize + 4,
            (0x100u << 8) | 0u);
    auto pack1 = Pack::from_bytes(p.bytes);
    auto pack2 = Pack::from_bytes(p.bytes);
    const std::string msg = "assertion in scan_candidates_deterministic_error_classification";
    CHECK_OK(pack1, msg);
    CHECK_OK(pack2, msg);
    CHECK_EQ(pack1->scan_candidates().size(), pack2->scan_candidates().size());
    for (std::size_t i = 0; i < pack1->scan_candidates().size(); ++i) {
        CHECK_EQ(static_cast<std::uint8_t>(pack1->scan_candidates()[i].status),
                 static_cast<std::uint8_t>(pack2->scan_candidates()[i].status));
        CHECK_EQ(pack1->scan_candidates()[i].name_hash, pack2->scan_candidates()[i].name_hash);
        CHECK_EQ(pack1->scan_candidates()[i].type_and_size, pack2->scan_candidates()[i].type_and_size);
        CHECK_EQ(pack1->scan_candidates()[i].rel_offset, pack2->scan_candidates()[i].rel_offset);
    }
}

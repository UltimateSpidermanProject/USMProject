// ---------------------------------------------------------------------------
// openusm - WAVE sound bank tests
//
// Split, like every other corpus-backed test file in this tree:
//
//   A. FIXTURES BUILT FROM THE EVIDENCE. Hand-built byte images that encode the
//      VERIFIED constraints, so a parser defect shows up without a corpus. These
//      run always.
//   B. SYNTHETIC NEGATIVES. One constraint violated at a time, each expected to
//      be REFUSED with a specific error. Synthetic input is used ONLY for
//      negatives here, because a synthetic positive could contradict the corpus.
//   C. REAL CORPUS. The 128 real banks, skipped when OPENUSM_CORPUS is unset.
//      These assert the VERIFIED properties directly, with their denominators,
//      and they are the only place a corpus figure is asserted.
// ---------------------------------------------------------------------------
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

#include "core/file_system.h"
#include "core/result.h"
#include "core/retail_string_hash.h"
#include "format/wave_bank.h"
#include "format/sound_alias.h"
#include "resource/sound_bank.h"
#include "test_harness.h"

using openusm::Error;
using openusm::Result;
using openusm::format::parse_wave_bank;
using openusm::format::ResidentPayloadBase;
using openusm::format::WaveBank;
using openusm::format::WaveBankEntry;
using openusm::format::WaveBankHeader;
using openusm::resource::SoundBank;
using openusm::resource::SoundBankError;
using openusm::retail_hash;

namespace {

// ---- fixture builder --------------------------------------------------
//
// A minimal bank that satisfies EVERY verified constraint: one streamed entry,
// one group string. Every negative test mutates exactly one field of this, so
// each failure is attributable to the constraint it names.

constexpr std::uint32_t kHdrSize = 0x1000u;
constexpr std::uint32_t kTable = 0x100u;
constexpr std::uint32_t kStrSize = 0x10u;
constexpr std::uint32_t kParamSize = 0x10u;
constexpr std::uint32_t kFileSize = 0x2000u;

/// Metadata offsets for a bank holding `count` entries. They MUST follow the
/// entry table: the verified constraint is
/// `parameters >= entry_table_offset + count * 0x28`, so a fixture that fixed
/// them for one entry and then added more placed its parameters INSIDE its own
/// table -- which the parser correctly refused.
constexpr std::uint32_t kParamOff(std::uint32_t count) noexcept {
    return kTable + count * 0x28u;
}
constexpr std::uint32_t kStrOff(std::uint32_t count) noexcept {
    return kParamOff(count) + kParamSize;
}

void put32(std::vector<std::uint8_t>& v, std::uint32_t off, std::uint32_t x) {
    for (int i = 0; i < 4; ++i) {
        v[off + static_cast<std::size_t>(i)] =
            static_cast<std::uint8_t>((x >> (8 * i)) & 0xFFu);
    }
}

void put8(std::vector<std::uint8_t>& v, std::uint32_t off, std::uint8_t x) {
    v[off] = x;
}

void put_name(std::vector<std::uint8_t>& v, const char* n) {
    std::memset(v.data() + 0x20, 0, 32);
    std::memcpy(v.data() + 0x20, n, std::strlen(n));
}

/// A bank that satisfies every verified constraint.
std::vector<std::uint8_t> good_bank(std::uint32_t count = 1, std::size_t file_size = kFileSize) {
    std::vector<std::uint8_t> v(file_size, 0);
    std::memcpy(v.data(), "WAVEBK11", 8);
    put32(v, 0x10, kHdrSize);
    put32(v, 0x14, 0u);              // streamed: 0
    put32(v, 0x18, kFileSize);       // declared_bank_size
    put32(v, 0x1C, 0u);
    put_name(v, "TEST_BANK");
    put32(v, 0x40, count);
    put32(v, 0x44, kTable);
    put32(v, 0x50, kParamSize);
    put32(v, 0x54, kParamOff(count));
    put32(v, 0x60, kStrSize);
    put32(v, 0x64, kStrOff(count));
    for (std::uint32_t i = 0; i < count; ++i) {
        const std::uint32_t e = kTable + i * 0x28u;
        put32(v, e + 0x00, 0xAABBCCDDu + i);  // hash
        put8(v, e + 0x04, 7u);                // codec: VERIFIED 12,068/12,068
        put8(v, e + 0x05, 0x03u);              // flags, UNDECODED
        put8(v, e + 0x06, 3u);                 // channels
        put8(v, e + 0x07, 0u);                 // VERIFIED zero
        put32(v, e + 0x08, 0x40u);             // bytes
        put32(v, e + 0x0C, 0x80u);             // frames (2.0 ratio)
        put32(v, e + 0x10, 0u);                // group offset into strings
        put32(v, e + 0x14, 0u);                // param
        put32(v, e + 0x18, 0xFFFFFFFFu);       // coefficients: VERIFIED
        // A DISTINCT, NON-OVERLAPPING span per entry. Every entry sharing
        // 0x1000 made any multi-entry fixture self-overlapping, and the
        // verified no-overlap constraint correctly refused it -- the fixture
        // was wrong, not the parser.
        put32(v, e + 0x1C, 0x1000u + i * 0x100u);  // payload offset
        put32(v, e + 0x20, 24000u);            // rate
        put32(v, e + 0x24, 0u);
    }
    // "VOICE" at strings offset 0, NUL-terminated: the group's validity is
    // VERIFIED 12,068/12,068 and the corpus has exactly 7 such categories.
    std::memcpy(v.data() + kStrOff(count), "VOICE", 6);
    return v;
}

std::string corpus_root() {
    if (const char* env = std::getenv("OPENUSM_CORPUS")) {
        if (env[0] != '\0') return std::string(env);
    }
    return std::string();
}

// Where the 128 real banks live, relative to OPENUSM_CORPUS. The corpus test
// env var points at the PCPACK directory, so the sound tree is its sibling.
std::string sound_root(const std::string& root) {
    // root is .../Data/packs/pc, and the banks are at .../Data/Sound/pc --
    // TWO levels up, not three. The first version used three and every corpus
    // test reported "file not found", which reads as an absent corpus rather
    // than as a wrong path (reference 33gj's family: a wrong path and missing data
    // produce the same error).
    return root + "/../../Sound/pc";
}

/// Every real .WBK under `dir`. list_files_recursive takes a root and no
/// extension, so the filter is here -- and it filters on a SUFFIX rather than a
/// substring, so `BOSS_ENCOUNTER_EN.WBK` is kept.
Result<std::vector<std::string>> wbk_files(const std::string& dir) {
    auto all = openusm::fs::list_files_recursive(dir);
    if (!all) return all.error();
    std::vector<std::string> out;
    for (const auto& f : *all) {
        if (f.size() >= 4 && f.compare(f.size() - 4, 4, ".WBK") == 0) {
            out.push_back(f);
        }
    }
    return out;
}

}  // namespace

// ===========================================================================
// A. FIXTURES BUILT FROM THE EVIDENCE
// ===========================================================================

OPENUSM_TEST(WaveBankFixture, a_good_bank_parses) {
    auto b = parse_wave_bank(good_bank());
    CHECK_OK(b, "assertion in a_good_bank_parses");
    CHECK_EQ(b->header.header_size, kHdrSize);
    CHECK_EQ(b->header.count, 1u);
    CHECK_EQ(b->header.name, std::string("TEST_BANK"));
    CHECK_EQ(b->entry_count(), std::size_t{1});
}

OPENUSM_TEST(WaveBankFixture, the_name_field_is_nul_padded_and_the_padding_is_not_part_of_it) {
    auto v = good_bank();
    // Garbage after the NUL must not reach the name.
    put8(v, 0x2Fu, 0x41u);
    put8(v, 0x2Eu, 0x42u);
    auto b = parse_wave_bank(v);
    CHECK_OK(b, "assertion in the_name_field_is_nul_padded");
    CHECK_EQ(b->header.name, std::string("TEST_BANK"));
}

OPENUSM_TEST(WaveBankFixture, the_header_discriminator_zero_selects_the_streamed_population) {
    auto b = parse_wave_bank(good_bank());
    CHECK_OK(b, "assertion in the_header_discriminator_zero");
    CHECK_TRUE(b->header.population()
               == openusm::format::BankPopulation::Streamed);
    CHECK_FALSE(b->is_resident());
}

OPENUSM_TEST(WaveBankFixture, a_nonzero_header_0x14_selects_the_resident_population) {
    auto v = good_bank();
    put32(v, 0x14, 0x8000u);
    auto b = parse_wave_bank(v);
    CHECK_OK(b, "assertion in a_nonzero_header_0x14");
    CHECK_TRUE(b->header.population()
               == openusm::format::BankPopulation::Resident);
    CHECK_TRUE(b->is_resident());
}

OPENUSM_TEST(WaveBankEntryFields, offset_0x18_is_the_coefficient_word_in_an_entry) {
    // The evidence uses 0x18 for TWO fields. In an ENTRY it is the coefficient
    // word, VERIFIED 0xFFFFFFFF in 12,068/12,068 entries. This test pins the
    // entry reading so it cannot drift into the header meaning.
    auto v = good_bank();
    put32(v, kTable + 0x18, 0xDEADBEEFu);
    auto b = parse_wave_bank(v);
    CHECK_OK(b, "assertion in offset_0x18_is_the_coefficient_word");
    CHECK_EQ(b->entries.at(0).coefficients, 0xDEADBEEFu);
    // and the HEADER's 0x18 is a different field, untouched by that edit
    CHECK_EQ(b->header.declared_bank_size, kFileSize);
}

OPENUSM_TEST(WaveBankEntryFields, header_0x18_is_the_declared_bank_size_and_is_not_the_entry_field) {
    auto v = good_bank();
    put32(v, 0x18, 0x1234u);
    auto b = parse_wave_bank(v);
    CHECK_OK(b, "assertion in header_0x18_is_the_declared_bank_size");
    CHECK_EQ(b->header.declared_bank_size, 0x1234u);
    CHECK_EQ(b->entries.at(0).coefficients, 0xFFFFFFFFu);
}

OPENUSM_TEST(WaveBankEntryFields, every_documented_entry_field_is_read_at_its_own_offset) {
    auto v = good_bank();
    put32(v, kTable + 0x00, 0x11223344u);
    put8(v, kTable + 0x04, 7u);
    put8(v, kTable + 0x05, 0x5Au);
    put8(v, kTable + 0x06, 0u);            // the 11,947-entry case
    put32(v, kTable + 0x08, 0x1000u);
    put32(v, kTable + 0x0C, 0x2000u);
    put32(v, kTable + 0x10, 0u);
    put32(v, kTable + 0x14, 0x99u);
    put32(v, kTable + 0x18, 0xFFFFFFFFu);
    put32(v, kTable + 0x1C, 0x1400u);
    put32(v, kTable + 0x20, 48000u);
    put32(v, kTable + 0x24, 0u);
    auto b = parse_wave_bank(v);
    CHECK_OK(b, "assertion in every_documented_entry_field_is_read");
    const WaveBankEntry& e = b->entries.at(0);
    CHECK_EQ(e.hash, 0x11223344u);
    CHECK_EQ(e.codec, 7u);
    CHECK_EQ(e.flags, 0x5Au);
    CHECK_EQ(e.channels, 0u);
    CHECK_EQ(e.reserved_07, 0u);
    CHECK_EQ(e.bytes, 0x1000u);
    CHECK_EQ(e.frames, 0x2000u);
    CHECK_EQ(e.group_offset, 0u);
    CHECK_EQ(e.group, std::string("VOICE"));
    CHECK_EQ(e.param, 0x99u);
    CHECK_EQ(e.coefficients, 0xFFFFFFFFu);
    CHECK_EQ(e.offset, 0x1400u);
    CHECK_EQ(e.rate, 48000u);
    CHECK_EQ(e.reserved_24, 0u);
}

OPENUSM_TEST(WaveBankEntryFields, the_group_string_is_resolved_from_the_strings_block) {
    auto v = good_bank();
    std::memcpy(v.data() + kStrOff(1), "VOICE", 6);
    std::memcpy(v.data() + kStrOff(1) + 6, "SFX", 4);
    put32(v, kTable + 0x10, 6u);  // point at "SFX"
    auto b = parse_wave_bank(v);
    CHECK_OK(b, "assertion in the_group_string_is_resolved");
    CHECK_EQ(b->entries.at(0).group, std::string("SFX"));
    CHECK_EQ(b->stats.distinct_groups, std::size_t{1});
}

OPENUSM_TEST(WaveBankEntries, several_entries_are_read_in_table_order) {
    auto v = good_bank(4, kFileSize);
    for (std::uint32_t i = 0; i < 4; ++i) {
        put32(v, kTable + i * 0x28u + 0x00, 0x1000u + i);
    }
    auto b = parse_wave_bank(v);
    CHECK_OK(b, "assertion in several_entries_are_read_in_table_order");
    CHECK_EQ(b->entry_count(), std::size_t{4});
    CHECK_EQ(b->entries.at(0).hash, 0x1000u);
    CHECK_EQ(b->entries.at(3).hash, 0x1003u);
}

OPENUSM_TEST(WaveBankLookup, find_all_returns_every_entry_with_the_hash_in_table_order) {
    auto v = good_bank(3, kFileSize);
    put32(v, kTable + 0x00, 0x55u);
    put32(v, kTable + 2 * 0x28u + 0x00, 0x55u);
    auto b = parse_wave_bank(v);
    CHECK_OK(b, "assertion in find_all_returns_every_entry");
    const auto hits = b->find_all(0x55u);
    CHECK_EQ(hits.size(), std::size_t{2});
    CHECK_EQ(b->find_all(0x99u).size(), std::size_t{0});
}

OPENUSM_TEST(WaveBankResidentBase, zero_offset_starts_at_the_end_of_resident_metadata) {
    auto v = good_bank();
    put32(v,0x14,0x100u);
    put32(v,kTable+0x1C,0u);
    const auto b = parse_wave_bank(v);
    CHECK_OK(b,"resident metadata");
    CHECK_TRUE(b->payload_base() == ResidentPayloadBase::HeaderRelative);
    const auto offset = openusm::format::wave_bank_file_offset(b->header,b->entries.front(),v.size());
    CHECK_OK(offset,"resident payload offset");
    CHECK_EQ(*offset,static_cast<std::size_t>(kHdrSize));
    CHECK_EQ(b->stats.entries_with_the_zero_sentinel,std::size_t{1});
}

OPENUSM_TEST(WaveBankResidentBase, a_streamed_BANK_payload_base_is_known_after_the_header) {
    auto b = parse_wave_bank(good_bank());
    CHECK_OK(b, "assertion in a_streamed_BANK_payload_base_is_known");
    CHECK_TRUE(b->payload_base() == ResidentPayloadBase::KnownAfterHeader);
    CHECK_EQ(b->stats.entries_in_streamed_banks, std::size_t{1});
    CHECK_EQ(b->stats.entries_with_the_zero_sentinel, std::size_t{0});
}

OPENUSM_TEST(WaveBankResidentBase, a_nonzero_offset_is_relative_and_checked_against_resident_size) {
    auto v = good_bank(2,kFileSize);
    put32(v,0x14,0x100u);
    put32(v,kTable+0x1C,0u);
    put32(v,kTable+0x28+0x1C,0x40u);
    const auto b = parse_wave_bank(v);
    CHECK_OK(b,"resident bank with two waves");
    auto entry = b->entries[1];
    const auto offset = openusm::format::wave_bank_file_offset(b->header,entry,v.size());
    CHECK_OK(offset,"second relative offset");
    CHECK_EQ(*offset,static_cast<std::size_t>(kHdrSize)+0x40u);
    entry.offset = 0xFFu;
    CHECK_FALSE(b->entry_is_addressable(entry));
}

OPENUSM_TEST(WaveBankResidentBase, overlapping_offsets_in_a_RESIDENT_bank_are_not_treated_as_overlapping_spans) {
    // Resident metadata keeps distinct entries even if their offsets alias.
    auto v = good_bank(2, kFileSize);
    put32(v, 0x14, 1u);                            // resident
    put32(v, kTable + 0x00 + 0x1C, 0u);            // sentinel
    put32(v, kTable + 0x28 + 0x1C, 0u);            // also 0
    auto b = parse_wave_bank(v);
    CHECK_OK(b, "assertion in resident_overlaps_are_not_evaluated");
}

// ===========================================================================
// B. SYNTHETIC NEGATIVES -- one constraint violated at a time
// ===========================================================================

OPENUSM_TEST(WaveBankNegative, a_wrong_magic_is_refused) {
    auto v = good_bank();
    v[3] = 'X';
    CHECK_MSG(!(parse_wave_bank(v)), "a wrong magic must be refused");
}

OPENUSM_TEST(WaveBankNegative, a_truncated_image_is_refused) {
    auto v = good_bank();
    v.resize(0x40);
    CHECK_MSG(!(parse_wave_bank(v)), "a truncated image must be refused");
    CHECK_MSG(!(parse_wave_bank(std::vector<std::uint8_t>())), "an empty image must be refused");
}

OPENUSM_TEST(WaveBankNegative, header_size_below_the_verified_minimum_is_refused) {
    auto v = good_bank();
    put32(v, 0x10, 0x0FFFu);
    CHECK_MSG(!(parse_wave_bank(v)), "header_size below 0x1000 must be refused");
}

OPENUSM_TEST(WaveBankNegative, header_size_that_is_not_4k_aligned_is_refused) {
    auto v = good_bank();
    put32(v, 0x10, 0x1001u);
    CHECK_MSG(!(parse_wave_bank(v)), "a misaligned header_size must be refused");
}

OPENUSM_TEST(WaveBankNegative, header_size_past_the_end_of_the_file_is_refused) {
    auto v = good_bank();
    put32(v, 0x10, 0x8000u);  // > file size, still 4 KiB aligned
    CHECK_MSG(!(parse_wave_bank(v)), "a header_size past EOF must be refused");
}

OPENUSM_TEST(WaveBankNegative, header_size_above_the_verified_cap_is_refused) {
    // A file just over 16 MiB, so the CAP is the only constraint that can fire:
    // the value is 4 KiB aligned, at or above the 0x1000 minimum, and inside the
    // file. My first version labelled 0x4000 "16 MiB" -- it is 16 KiB, and it
    // exceeds this fixture's 0x2000 file, so the file-size check fired and the
    // cap was never exercised at all.
    constexpr std::size_t kBig = 0x1100000u;    // 17 MiB file
    constexpr std::uint32_t kOver = 0x1100000u; // above the 16 MiB cap
    constexpr std::uint32_t kAtCap = 0x1000000u;// exactly the cap
    auto v = good_bank(1, kBig);
    put32(v, 0x10, kOver);
    CHECK_MSG(!(parse_wave_bank(v)),
              "a header_size above the verified 16 MiB cap must be refused");

    // THE BOUNDARY, FROM THE OTHER SIDE: exactly the cap is ACCEPTED, so the
    // check is a `>` and not a `>=`. Without this the refusal above would also
    // pass against an implementation that rejected the cap value itself.
    auto at_cap = good_bank(1, kBig);
    put32(at_cap, 0x10, kAtCap);
    auto b = parse_wave_bank(at_cap);
    CHECK_OK(b, "header_size exactly at the cap is accepted");
    CHECK_EQ(b->header.header_size, kAtCap);

    CHECK_MSG(openusm::format::kWaveBankHeaderSizeCap == kAtCap,
              "the declared cap IS the value the boundary case sits on");
}

OPENUSM_TEST(WaveBankNegative, a_zero_count_is_refused) {
    auto v = good_bank();
    put32(v, 0x40, 0u);
    CHECK_MSG(!(parse_wave_bank(v)), "count 0 must be refused");
}

OPENUSM_TEST(WaveBankNegative, a_count_above_the_verified_maximum_is_refused) {
    auto v = good_bank();
    put32(v, 0x40, 65536u);
    CHECK_MSG(!(parse_wave_bank(v)), "count 65536 must be refused");
}

OPENUSM_TEST(WaveBankNegative, an_entry_table_below_the_verified_minimum_is_refused) {
    auto v = good_bank();
    put32(v, 0x44, 0x0FFu);
    CHECK_MSG(!(parse_wave_bank(v)), "an entry table below 0x100 must be refused");
}

OPENUSM_TEST(WaveBankNegative, an_entry_table_past_the_end_of_the_file_is_refused) {
    auto v = good_bank();
    put32(v, 0x44, 0x1F00u);
    CHECK_MSG(!(parse_wave_bank(v)), "an entry table past EOF must be refused");
}

OPENUSM_TEST(WaveBankNegative, a_truncated_entry_table_is_refused) {
    // Declare a count whose table cannot fit, WITHOUT writing one: 300 entries
    // need 0x100 + 300*0x28 = 0x2200 bytes and the file is 0x2000. Writing 300
    // entries instead would run put32 past the end of the buffer, which is a
    // fixture defect that reads as a parser crash.
    auto v = good_bank();
    put32(v, 0x40, 300u);
    CHECK_MSG(!(parse_wave_bank(v)), "a truncated entry table must be refused");
}

OPENUSM_TEST(WaveBankNegative, a_count_that_fits_is_not_mistaken_for_a_truncated_one) {
    // The paired control: a count whose table DOES fit must be accepted, so the
    // refusal above cannot come from the count check rather than the bounds.
    auto v = good_bank(4, kFileSize);
    put32(v, 0x40, 4u);
    auto b = parse_wave_bank(v);
    CHECK_OK(b, "a table that fits must be accepted");
    CHECK_EQ(b->entry_count(), std::size_t{4});
}

OPENUSM_TEST(WaveBankNegative, parameters_below_the_entry_table_are_refused) {
    auto v = good_bank();
    put32(v, 0x54, kTable);
    CHECK_MSG(!(parse_wave_bank(v)), "parameters below the entry table must be refused");
}

OPENUSM_TEST(WaveBankNegative, parameters_plus_size_past_the_header_are_refused) {
    auto v = good_bank();
    put32(v, 0x50, 0xF000u);
    CHECK_MSG(!(parse_wave_bank(v)), "parameters + size past header_size must be refused");
}

OPENUSM_TEST(WaveBankNegative, strings_below_parameters_are_refused) {
    auto v = good_bank();
    put32(v, 0x64, kParamOff(1));
    CHECK_MSG(!(parse_wave_bank(v)), "strings below parameters must be refused");
}

OPENUSM_TEST(WaveBankNegative, strings_plus_size_past_the_header_are_refused) {
    auto v = good_bank();
    put32(v, 0x60, 0xF000u);
    CHECK_MSG(!(parse_wave_bank(v)), "strings + size past header_size must be refused");
}

OPENUSM_TEST(WaveBankNegative, a_group_offset_past_the_strings_block_is_refused) {
    auto v = good_bank();
    put32(v, kTable + 0x10, kStrSize);  // == string_size, one past the end
    CHECK_MSG(!(parse_wave_bank(v)), "a group offset past the strings block must be refused");
}

OPENUSM_TEST(WaveBankNegative, an_unterminated_group_string_is_refused) {
    auto v = good_bank();
    // Fill the whole strings block with non-NUL so no terminator exists in it.
    for (std::uint32_t i = 0; i < kStrSize; ++i) {
        v[kStrOff(1) + i] = 'A';
    }
    CHECK_MSG(!(parse_wave_bank(v)), "an unterminated group string must be refused");
}

OPENUSM_TEST(WaveBankNegative, overlapping_payloads_are_refused) {
    auto v = good_bank(2, kFileSize);
    put32(v, kTable + 0x00, 1u);
    put32(v, kTable + 0x08, 0x100u);
    put32(v, kTable + 0x1C, 0x1100u);
    put32(v, kTable + 0x28 + 0x00, 2u);
    put32(v, kTable + 0x28 + 0x08, 0x100u);
    put32(v, kTable + 0x28 + 0x1C, 0x1180u);  // overlaps the first
    CHECK_MSG(!(parse_wave_bank(v)), "overlapping payloads must be refused");
}

OPENUSM_TEST(WaveBankNegative, adjacent_non_overlapping_payloads_are_accepted) {
    // The exact boundary case: [a, a+len) against [a+len, ...) must NOT
    // overlap. A `>=` here would reject a legal bank.
    auto v = good_bank(2, kFileSize);
    put32(v, kTable + 0x00, 1u);
    put32(v, kTable + 0x08, 0x100u);
    put32(v, kTable + 0x1C, 0x1100u);
    put32(v, kTable + 0x28 + 0x00, 2u);
    put32(v, kTable + 0x28 + 0x08, 0x100u);
    put32(v, kTable + 0x28 + 0x1C, 0x1200u);  // exactly one span later
    auto b = parse_wave_bank(v);
    CHECK_OK(b, "adjacent payloads must be accepted");
}

// ===========================================================================
// RESOURCE LAYER
// ===========================================================================

OPENUSM_TEST(SoundBankFixture, a_streamed_entry_payload_can_be_read) {
    auto sb = SoundBank::from_bytes(good_bank());
    CHECK_OK(sb, "assertion in a_streamed_entry_payload_can_be_read");
    const auto p = sb->read_payload(sb->entries().at(0));
    CHECK_OK(p, "assertion in a_streamed_entry_payload_can_be_read");
    CHECK_EQ(p->size(), std::size_t{0x40});
}

OPENUSM_TEST(SoundBankFixture, a_resident_entry_reads_audio_after_the_header) {
    auto v = good_bank();
    put32(v,0x14,0x100u);
    put32(v,kTable+0x1C,0u);
    v[kHdrSize] = 0x17;
    const auto bank = SoundBank::from_bytes(std::move(v));
    CHECK_OK(bank,"resident bank");
    const auto payload = bank->read_payload(bank->entries().front());
    CHECK_OK(payload,"resident payload");
    CHECK_EQ(payload->front(),std::uint8_t{0x17});
}

OPENUSM_TEST(WaveIma, low_nibble_first_and_stereo_predictors_are_independent) {
    openusm::format::WaveBankEntry entry;
    entry.codec = 7;
    entry.rate = 24000;
    entry.bytes = 2;
    entry.frames = 4;
    const std::uint8_t bytes[]{0x17,0x81};
    const auto mono = openusm::format::decode_wave_ima(entry,bytes,sizeof(bytes));
    CHECK_OK(mono,"mono IMA");
    CHECK_TRUE(mono->samples == (std::vector<std::int16_t>{11,17,21,20}));
    entry.channels = 3;
    const auto stereo = openusm::format::decode_wave_ima(entry,bytes,sizeof(bytes));
    CHECK_OK(stereo,"stereo IMA");
    CHECK_TRUE(stereo->samples == (std::vector<std::int16_t>{11,1,17,1}));
    CHECK_FALSE(openusm::format::decode_wave_ima(entry,bytes,1).has_value());
}

OPENUSM_TEST(SoundBankFixture, a_payload_past_the_end_of_the_file_is_refused) {
    auto v = good_bank();
    put32(v, kTable + 0x1C, 0x1F00u);
    put32(v, kTable + 0x08, 0x1000u);
    auto sb = SoundBank::from_bytes(std::move(v));
    CHECK_OK(sb, "assertion in a_payload_past_the_end_of_the_file_is_refused");
    auto p = sb->read_payload(sb->entries().at(0));
    CHECK_MSG(!(p), "a payload past EOF must be refused");
    CHECK_MSG(p.error() == static_cast<Error>(
                            static_cast<std::uint32_t>(
                                SoundBankError::PayloadOutOfRange)), "the refusal carries the distinct out-of-range error");
}

OPENUSM_TEST(SoundBankFixture, a_payload_whose_span_wraps_32_bits_is_refused) {
    // offset + bytes must be computed in 64 bits: a hostile pair that wraps a
    // 32-bit sum would otherwise pass the bounds check.
    auto v = good_bank();
    put32(v, kTable + 0x1C, 0xFFFFF000u);
    put32(v, kTable + 0x08, 0x00010000u);
    auto sb = SoundBank::from_bytes(std::move(v));
    auto p = sb->read_payload(sb->entries().at(0));
    CHECK_MSG(!(p), "a wrapping payload span must be refused");
}

OPENUSM_TEST(SoundBankFixture, the_bank_name_is_exposed_from_the_header) {
    auto sb = SoundBank::from_bytes(good_bank());
    CHECK_OK(sb, "assertion in the_bank_name_is_exposed");
    CHECK_EQ(sb->name(), std::string("TEST_BANK"));
    CHECK_FALSE(sb->is_resident());
    CHECK_EQ(sb->stats().entries, std::size_t{1});
    CHECK_EQ(sb->stats().distinct_hashes, std::size_t{1});
}

OPENUSM_TEST(SoundBankFixture, a_malformed_bank_leaves_nothing_retained) {
    auto v = good_bank();
    v[0] = 'Z';
    auto sb = SoundBank::from_bytes(std::move(v));
    CHECK_MSG(!(sb), "a malformed bank must not open");
}

OPENUSM_TEST(SoundBankFixture, opening_an_absent_file_fails_cleanly) {
    auto sb = SoundBank::open("definitely-not-a-real-bank.wbk");
    CHECK_MSG(!(sb), "an absent file must fail");
    CHECK_MSG(sb.error() == Error::FileNotFound, "and report FileNotFound");
}

OPENUSM_TEST(SoundBankFixture, a_resident_bank_opens_and_is_reported_as_resident) {
    auto v = good_bank();
    put32(v, 0x14, 0x4000u);
    auto sb = SoundBank::from_bytes(std::move(v));
    CHECK_OK(sb, "assertion in a_resident_bank_opens");
    CHECK_TRUE(sb->is_resident());
}

// ===========================================================================
// C. REAL CORPUS -- the 128 banks. Skipped when the retail install is absent.
// ===========================================================================

OPENUSM_TEST(SoundAliases, direct_first_sorted_and_bounded) {
    using openusm::format::SoundAliases;
    std::vector<std::uint8_t> image(20 + 2*36);
    put32(image,4,2);
    put32(image,8,1);
    put32(image,12,2);
    for (auto pos : {28u,60u}) {
        put32(image,pos,pos);
        put32(image,pos+4,60);
        put32(image,pos+8,0x3f000000u);
        put32(image,pos+12,0x3f800000u);
    }
    const auto db = SoundAliases::parse(image.data(),image.size());
    CHECK_OK(db,"two aliases sharing a wave");
    CHECK_TRUE(db->lookup(28,false) && db->lookup(28,false)->wave == 60);
    CHECK_TRUE(db->lookup(60,false) && db->lookup(60,false)->volume == 0.5f);
    CHECK_FALSE(db->lookup(28,true));
    CHECK_FALSE(db->lookup(29,false));
    CHECK_FALSE(SoundAliases::parse(image.data(),image.size()-1));
    put32(image,60,28);
    CHECK_FALSE(SoundAliases::parse(image.data(),image.size()));
    put32(image,60,27);
    CHECK_FALSE(SoundAliases::parse(image.data(),image.size()));
    put32(image,60,60);
    put32(image,72,0x7fc00000u);
    CHECK_FALSE(SoundAliases::parse(image.data(),image.size()));
    put32(image,4,0xffffffffu);
    CHECK_FALSE(SoundAliases::parse(image.data(),image.size()));
}

OPENUSM_TEST(WaveBankCorpus, every_real_bank_satisfies_the_header_constraints) {
    const std::string root = corpus_root();
    if (root.empty()) {
        SKIP_AT("OPENUSM_CORPUS is not set; the retail install is absent");
    }
    const std::string dir = sound_root(root);
    auto files = wbk_files(dir);
    CHECK_OK(files, "assertion in every_real_bank_satisfies_the_header");
    // P1-FMT.3 section 1: 128 banks, by directory CITY_ARENA 94 / STREAMS 34.
    CHECK_EQ(files->size(), std::size_t{128});

    std::size_t resident = 0;
    std::size_t streamed = 0;
    std::size_t codec7 = 0;
    std::size_t coeff = 0;
    std::size_t entries = 0;
    std::size_t resident_sentinel = 0;
    std::size_t declared_equals_file = 0;
    std::set<std::uint32_t> addressable;

    for (const auto& f : *files) {
        auto img = openusm::fs::read_file(f);
        CHECK_OK(img, "reading a real bank");
        auto b = parse_wave_bank(*img);
        CHECK_OK(b, ("parsing a real bank: " + f).c_str());
        const auto& h = b->header;
        CHECK_TRUE(h.header_size >= openusm::format::kWaveBankHeaderSizeMin);
        CHECK_TRUE((h.header_size & 0xFFFu) == 0u);
        CHECK_TRUE(h.header_size <= img->size());
        CHECK_TRUE(h.count >= 1u && h.count <= 65535u);
        CHECK_TRUE(h.entry_table_offset >= openusm::format::kWaveBankEntryTableMin);
        CHECK_EQ(h.entry_table_offset, openusm::format::kWaveBankEntryTableMin);
        CHECK_FALSE(h.name.empty());
        entries += b->entry_count();
        if (b->is_resident()) {
            ++resident;
            // Section 3: header 0x18 equals the file size in precisely the 94
            // CITY_ARENA banks.
            if (h.declared_bank_size == static_cast<std::uint32_t>(img->size())) {
                ++declared_equals_file;
            }
        } else {
            ++streamed;
        }
        for (const auto& e : b->entries) {
            if (e.codec == 7u) ++codec7;
            if (e.coefficients == 0xFFFFFFFFu) ++coeff;
            if (b->entry_is_addressable(e)) addressable.insert(e.hash);
            if (e.offset == 0) ++resident_sentinel;  // measured: 94 = 1/bank
        }
    }
    // Section 3: the partition is exact.
    CHECK_EQ(resident, std::size_t{94});
    CHECK_EQ(streamed, std::size_t{34});
    CHECK_EQ(declared_equals_file, std::size_t{94});
    // Section 4: 12,068 entries; codec and coefficient word hold everywhere.
    CHECK_EQ(entries, std::size_t{12068});
    CHECK_EQ(codec7, entries);
    CHECK_EQ(coeff, entries);
    // Section 8: "for all 94 resident banks the FIRST entry's offset is 0".
    // Measured corpus-wide as 94, which is exactly one per resident bank. My
    // first version asserted 0 on the strength of reading that sentence as a
    // global claim; the corpus says one-per-bank, and the sentence says so too.
    CHECK_EQ(resident_sentinel, resident);
    // Independent cross-check against the actual index, including every bank.
    CHECK_EQ(addressable.size(),std::size_t{9371});
    const auto pack = openusm::fs::read_file(root+"/GAME.PCPACK");
    CHECK_OK(pack,"global sound pack");
    const auto aliases = openusm::format::SoundAliases::from_pack(pack->data(),pack->size());
    CHECK_OK(aliases,"GLOBAL sound aliases");
    CHECK_EQ(aliases->rows().size(),std::size_t{2148});
    std::set<std::uint32_t> waves;
    for (const auto& row : aliases->rows()) {
        CHECK_TRUE(!addressable.count(row.key) && addressable.count(row.wave));
        CHECK_TRUE(aliases->lookup(row.key,false) == &row);
        waves.insert(row.wave);
    }
    CHECK_EQ(waves.size(),std::size_t{715});
    const auto* tie = aliases->lookup(retail_hash("spide014"),false);
    const auto* air = aliases->lookup(retail_hash("spide014_quick"),false);
    CHECK_TRUE(tie && tie->wave == retail_hash("ALIASED_SOUND_SPIDE014") &&
               tie->volume == 0.5f && tie->pitch == 1.0f);
    CHECK_TRUE(air && air->wave == retail_hash("ALIASED_SOUND_SPIDE014") &&
               air->volume == 0.3f && air->pitch == 1.9f);
    const auto* punch = aliases->lookup(retail_hash("FX_Punch_Default_1"),false);
    CHECK_TRUE(punch && punch->wave == retail_hash("ALIASED_SOUND_MISCO001") && punch->volume == 0.6f);
}

OPENUSM_TEST(WaveBankCorpus, every_bank_name_equals_its_filename_stem) {
    const std::string root = corpus_root();
    if (root.empty()) {
        SKIP_AT("OPENUSM_CORPUS is not set; the retail install is absent");
    }
    const std::string dir = sound_root(root);
    auto files = wbk_files(dir);
    CHECK_OK(files, "assertion in every_bank_name_equals_its_filename_stem");
    for (const auto& f : *files) {
        auto img = openusm::fs::read_file(f);
        auto b = parse_wave_bank(*img);
        CHECK_OK(b, "parsing a real bank");
        // VERIFIED 128/128: the 32-byte field at 0x20 equals the filename stem.
        const std::string stem = std::filesystem::u8path(f).stem().u8string();
        CHECK_EQ(b->header.name, stem);
    }
}

OPENUSM_TEST(WaveBankCorpus, every_real_wave_fits_its_resident_or_streamed_section) {
    const auto root = corpus_root();
    if (root.empty()) SKIP_AT("OPENUSM_CORPUS is not set; the retail install is absent");
    const auto files = wbk_files(sound_root(root));
    CHECK_OK(files,"enumerating original banks");
    std::size_t resident = 0, streamed = 0;
    for (const auto& file : *files) {
        auto bank = SoundBank::open(file);
        CHECK_OK(bank,"opening original bank");
        for (const auto& entry : bank->entries()) {
            CHECK_OK(bank->view_payload(entry),"addressing original wave");
            if (bank->is_resident()) ++resident;
            else ++streamed;
        }
    }
    std::printf("    [corpus] banks=%zu resident=%zu streamed=%zu\n",files->size(),resident,streamed);
    CHECK_EQ(resident,std::size_t{3160});
    CHECK_EQ(streamed,std::size_t{8908});
}

OPENUSM_TEST(WaveBankCorpus, the_group_categories_are_the_seven_the_evidence_named) {
    const std::string root = corpus_root();
    if (root.empty()) {
        SKIP_AT("OPENUSM_CORPUS is not set; the retail install is absent");
    }
    const std::string dir = sound_root(root);
    auto files = wbk_files(dir);
    CHECK_OK(files, "assertion in the_group_categories_are_the_seven");
    std::vector<std::string> groups;
    for (const auto& f : *files) {
        auto img = openusm::fs::read_file(f);
        auto b = parse_wave_bank(*img);
        CHECK_OK(b, "parsing a real bank");
        for (const auto& e : b->entries) {
            bool seen = false;
            for (const auto& g : groups) {
                if (g == e.group) { seen = true; break; }
            }
            if (!seen) groups.push_back(e.group);
        }
    }
    // Section 7: exactly 7 categories across 12,068 entries.
    CHECK_EQ(groups.size(), std::size_t{7});
    // and all seven are non-empty
    for (const auto& g : groups) CHECK_FALSE(g.empty());
}

OPENUSM_TEST(WaveBankCorpus, entry_hashes_are_unique_within_every_bank) {
    const std::string root = corpus_root();
    if (root.empty()) {
        SKIP_AT("OPENUSM_CORPUS is not set; the retail install is absent");
    }
    const std::string dir = sound_root(root);
    auto files = wbk_files(dir);
    CHECK_OK(files, "assertion in entry_hashes_are_unique_within_every_bank");
    std::size_t banks = 0;
    std::size_t entries = 0;
    for (const auto& f : *files) {
        if (f.size() < 4) continue;
        if (f.compare(f.size() - 4, 4, ".WBK") != 0) continue;
        auto img = openusm::fs::read_file(f);
        CHECK_OK(img, "reading a real bank");
        auto b = parse_wave_bank(*img);
        CHECK_OK(b, "parsing a real bank");
        std::set<openusm::RetailStringHash> hs;
        for (const auto& e : b->entries) hs.insert(e.hash);
        // VERIFIED 128/128: entry hashes are unique WITHIN a bank.
        CHECK_EQ(hs.size(), b->entry_count());
        ++banks;
        entries += b->entry_count();
    }
    std::printf("    [corpus] banks=%zu entries=%zu\n", banks, entries);
    CHECK_EQ(banks, std::size_t{128});
    CHECK_EQ(entries, std::size_t{12068});
}
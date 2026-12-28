// Byte fixtures below test software only. The separately named Corpus case
// compares a complete read-only population with the vector-aware audit.
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <string>
#include <vector>

#include "core/file_system.h"
#include "format/pcpack_directory.h"
#include "test_harness.h"

using openusm::format::parse_pcpack_directory;

namespace {

constexpr std::size_t kFixtureDirectory = 0x30;
constexpr std::size_t kFixtureObject = kFixtureDirectory + 0x10;
constexpr std::size_t kFixtureObjectEnd = kFixtureObject + 0x2BC;
constexpr std::uint32_t kFixtureName = 0xA17C3492u;
constexpr std::array<std::size_t, 15> kWidths{{4, 16, 12, 12, 12, 12, 12, 12,
                                            12, 12, 12, 12, 12, 32, 12}};
constexpr std::array<std::size_t, 15> kAlignments{{4, 8, 8, 8, 8, 8, 8, 8,
                                                8, 8, 8, 8, 8, 8, 4}};

void put16(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint16_t value) {
    bytes[offset] = static_cast<std::uint8_t>(value & 0xFFu);
    bytes[offset + 1] = static_cast<std::uint8_t>(value >> 8);
}

void put32(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint32_t value) {
    for (std::size_t byte = 0; byte < 4; ++byte) {
        bytes[offset + byte] = static_cast<std::uint8_t>((value >> (byte * 8u)) & 0xFFu);
    }
}

std::uint32_t get32(const std::vector<std::uint8_t>& bytes, std::size_t offset) {
    return std::uint32_t{bytes[offset]} |
           (std::uint32_t{bytes[offset + 1]} << 8) |
           (std::uint32_t{bytes[offset + 2]} << 16) |
           (std::uint32_t{bytes[offset + 3]} << 24);
}

std::size_t round_up(std::size_t position, std::size_t alignment) {
    while (position % alignment != 0) ++position;
    return position;
}

std::array<std::uint16_t, 15> one_generic_one_texture() {
    std::array<std::uint16_t, 15> counts{};
    counts[1] = 1;
    counts[2] = 1;
    return counts;
}

struct Fixture {
    std::vector<std::uint8_t> bytes;
    std::array<std::size_t, 15> start{};
    std::array<std::size_t, 15> end{};
    std::array<std::uint16_t, 15> count{};
    std::size_t cursor_end = 0;
    std::size_t mash_end = 0;
    std::size_t directory_end = 0;
};

// Independent checksum expression; no production builder or parser helper.
void set_mash_end(Fixture& fixture, std::size_t end) {
    const auto relative = static_cast<std::uint32_t>(end - kFixtureDirectory);
    const std::uint32_t flags = 0x00000123u;
    const std::uint16_t class_id = 0x0071u;
    const std::uint16_t field_e = 0x0023u;
    std::uint32_t mixed = relative;
    mixed += 0x7BADBA5Du;
    mixed -= flags & 0x0FFFFFFFu;
    mixed += class_id;
    mixed += field_e;
    put32(fixture.bytes, kFixtureDirectory, (mixed & 0x0FFFFFFFu) | 0x70000000u);
    put32(fixture.bytes, kFixtureDirectory + 4, flags);
    put32(fixture.bytes, kFixtureDirectory + 8, relative);
    put16(fixture.bytes, kFixtureDirectory + 12, class_id);
    put16(fixture.bytes, kFixtureDirectory + 14, field_e);
    fixture.mash_end = end;
}

Fixture make_fixture(const std::array<std::uint16_t, 15>& counts = one_generic_one_texture(),
                     std::size_t mash_tail = 0, std::size_t post_mash_padding = 0) {
    Fixture fixture;
    fixture.count = counts;
    std::size_t cursor = round_up(kFixtureObjectEnd, 8);
    for (std::size_t vector = 0; vector < counts.size(); ++vector) {
        fixture.start[vector] = round_up(cursor, kAlignments[vector]);
        fixture.end[vector] = fixture.start[vector] +
            std::size_t{counts[vector]} * kWidths[vector];
        cursor = round_up(fixture.end[vector], 4);
    }
    fixture.cursor_end = cursor;
    fixture.directory_end = cursor + mash_tail + post_mash_padding;
    fixture.bytes.assign(fixture.directory_end + 32, 0);
    const std::array<std::uint32_t, 5> versions{{14, 589, 301, 585, 277}};
    for (std::size_t i = 0; i < versions.size(); ++i) put32(fixture.bytes, i * 4, versions[i]);
    put32(fixture.bytes, 0x18, static_cast<std::uint32_t>(kFixtureDirectory));
    put32(fixture.bytes, 0x1C, static_cast<std::uint32_t>(fixture.directory_end));
    set_mash_end(fixture, cursor + mash_tail);
    for (std::size_t vector = 0; vector < counts.size(); ++vector) {
        const std::size_t descriptor = kFixtureObject + vector * 8;
        // The serialized pointer is deliberately meaningless: the owning
        // stream cursor, not this word, identifies the vector's file bytes.
        put32(fixture.bytes, descriptor, 0xDEADBEEFu);
        put16(fixture.bytes, descriptor + 4, counts[vector]);
        fixture.bytes[descriptor + 6] = 0;
        fixture.bytes[descriptor + 7] = 1;
        if (vector == 1) {
            for (std::size_t i = 0; i < counts[vector]; ++i) {
                const std::size_t offset = fixture.start[vector] + i * 16;
                put32(fixture.bytes, offset, kFixtureName);
                put32(fixture.bytes, offset + 4, 56);
                put32(fixture.bytes, offset + 8, 0);
                put32(fixture.bytes, offset + 12, 4);
            }
        } else if (vector >= 2 && vector <= 12) {
            for (std::size_t i = 0; i < counts[vector]; ++i) {
                const std::size_t offset = fixture.start[vector] + i * 12;
                put32(fixture.bytes, offset, kFixtureName);
                put32(fixture.bytes, offset + 4,
                      (4u << 8) | static_cast<std::uint32_t>(vector - 1));
                put32(fixture.bytes, offset + 8, 8);
            }
        }
    }
    fixture.bytes[fixture.directory_end] = 0xAB;
    return fixture;
}

bool rejected(const Fixture& fixture) {
    return !parse_pcpack_directory(fixture.bytes.data(), fixture.bytes.size());
}

}  // namespace

OPENUSM_TEST(PcPackDirectory, synthetic_generic_and_tl_domains_remain_distinct) {
    const auto fixture = make_fixture();
    const auto parsed = parse_pcpack_directory(fixture.bytes.data(), fixture.bytes.size());
    CHECK_OK(parsed, "independently assembled directory fixture");
    CHECK_EQ(parsed->generic_entries.size(), std::size_t{1});
    CHECK_EQ(parsed->tl_entries.size(), std::size_t{1});
    const auto& generic = parsed->generic_entries[0];
    const auto& tl = parsed->tl_entries[0];
    CHECK_EQ(generic.name_hash, kFixtureName);
    CHECK_EQ(tl.name_hash, generic.name_hash);
    CHECK_EQ(generic.key_type, 56u);
    CHECK_EQ(tl.tl_type, 1u);
    CHECK_EQ(generic.record_offset, fixture.start[1]);
    CHECK_EQ(tl.record_offset, fixture.start[2]);
    CHECK_EQ(generic.payload_relative, 0u);
    CHECK_EQ(generic.payload_offset, std::uint64_t{fixture.directory_end});
    CHECK_EQ(tl.payload_offset, std::uint64_t{fixture.directory_end} + 8);
    CHECK_EQ(generic.payload_size, 4u);
    CHECK_EQ(tl.payload_size, 4u);
    CHECK_EQ(parsed->directory_offset, kFixtureDirectory);
    CHECK_EQ(parsed->directory_end, fixture.directory_end);
    CHECK_EQ(parsed->mash_end, fixture.mash_end);
    CHECK_EQ(parsed->cursor_end, fixture.cursor_end);
}

OPENUSM_TEST(PcPackDirectory, synthetic_duplicate_identities_keep_every_row_and_ordinal) {
    auto counts = one_generic_one_texture();
    counts[1] = 3;
    counts[2] = 2;
    const auto fixture = make_fixture(counts);
    const auto parsed = parse_pcpack_directory(fixture.bytes.data(), fixture.bytes.size());
    CHECK_OK(parsed, "duplicates are valid rows");
    CHECK_EQ(parsed->generic_entries.size(), std::size_t{3});
    CHECK_EQ(parsed->tl_entries.size(), std::size_t{2});
    for (std::size_t i = 0; i < 3; ++i) {
        CHECK_EQ(parsed->generic_entries[i].name_hash, kFixtureName);
        CHECK_EQ(parsed->generic_entries[i].vector_index, i);
        CHECK_EQ(parsed->generic_entries[i].record_offset, fixture.start[1] + 16 * i);
    }
    for (std::size_t i = 0; i < 2; ++i) {
        CHECK_EQ(parsed->tl_entries[i].name_hash, kFixtureName);
        CHECK_EQ(parsed->tl_entries[i].vector_index, i);
        CHECK_EQ(parsed->tl_entries[i].record_offset, fixture.start[2] + 12 * i);
    }
}

OPENUSM_TEST(PcPackDirectory, synthetic_generic_type_is_not_constrained_to_tl_domain) {
    auto fixture = make_fixture();
    put32(fixture.bytes, fixture.start[1] + 4, 0xFFFFFFFFu);
    const auto parsed = parse_pcpack_directory(fixture.bytes.data(), fixture.bytes.size());
    CHECK_OK(parsed, "generic resource-key identity is a distinct uint32 field");
    CHECK_EQ(parsed->generic_entries[0].key_type, 0xFFFFFFFFu);
    CHECK_EQ(parsed->tl_entries[0].tl_type, 1u);
}

OPENUSM_TEST(PcPackDirectory, synthetic_zero_size_tl_retains_wide_rebase_without_bytes_claim) {
    auto fixture = make_fixture();
    put32(fixture.bytes, fixture.start[2] + 4, 1u);
    put32(fixture.bytes, fixture.start[2] + 8, 0xFFFFFFFFu);
    const auto parsed = parse_pcpack_directory(fixture.bytes.data(), fixture.bytes.size());
    CHECK_OK(parsed, "zero-sized TL references retain identity without requiring payload bytes");
    CHECK_EQ(parsed->tl_entries.size(), std::size_t{1});
    CHECK_EQ(parsed->tl_entries[0].payload_size, 0u);
    CHECK_EQ(parsed->tl_entries[0].payload_relative, 0xFFFFFFFFu);
    CHECK_EQ(parsed->tl_entries[0].payload_offset,
             std::uint64_t{fixture.directory_end} + std::uint64_t{0xFFFFFFFFu});
    CHECK_TRUE(parsed->tl_entries[0].payload_offset > std::uint64_t{0xFFFFFFFFu});
}

OPENUSM_TEST(PcPackDirectory, synthetic_negative_generic_size_is_rejected) {
    for (const std::uint32_t negative : {0x80000000u, 0xFFFFFFFFu}) {
        auto fixture = make_fixture();
        put32(fixture.bytes, fixture.start[1] + 12, negative);
        CHECK_TRUE(rejected(fixture));
    }
}

OPENUSM_TEST(PcPackDirectory, synthetic_positive_payload_bounds_use_subtraction_and_wide_rebase) {
    auto generic = make_fixture();
    put32(generic.bytes, generic.start[1] + 8, 0xFFFFFFF0u);
    CHECK_TRUE(rejected(generic));
    auto tl = make_fixture();
    put32(tl.bytes, tl.start[2] + 8, 0xFFFFFFF0u);
    CHECK_TRUE(rejected(tl));
    auto too_large = make_fixture();
    put32(too_large.bytes, too_large.start[1] + 12, 33);
    CHECK_TRUE(rejected(too_large));
}

OPENUSM_TEST(PcPackDirectory, synthetic_exact_payload_end_is_accepted_one_byte_short_is_rejected) {
    const auto fixture = make_fixture();
    const std::size_t required = fixture.directory_end + 12;
    CHECK_OK(parse_pcpack_directory(fixture.bytes.data(), required), "last TL byte exactly in file");
    CHECK_FALSE(parse_pcpack_directory(fixture.bytes.data(), required - 1));
}

OPENUSM_TEST(PcPackDirectory, directory_prefix_checks_payloads_against_the_file_extent) {
    const auto fixture = make_fixture();
    const auto required = fixture.directory_end+12;
    const std::vector<std::uint8_t> prefix(fixture.bytes.begin(),
        fixture.bytes.begin()+static_cast<std::ptrdiff_t>(fixture.directory_end));
    const auto parsed = openusm::format::parse_pcpack_directory_prefix(prefix.data(),prefix.size(),required);
    CHECK_OK(parsed,"full directory with no payload bytes in memory");
    CHECK_EQ(parsed->tl_entries.size(),std::size_t{1});
    CHECK_EQ(parsed->tl_entries.front().payload_offset,std::uint64_t{fixture.directory_end}+8u);
    CHECK_FALSE(openusm::format::parse_pcpack_directory_prefix(prefix.data(),prefix.size(),required-1));
    CHECK_FALSE(openusm::format::parse_pcpack_directory_prefix(prefix.data(),prefix.size()-1,required));
}

OPENUSM_TEST(PcPackDirectory, synthetic_tl_type_must_match_owning_vector) {
    auto fixture = make_fixture();
    put32(fixture.bytes, fixture.start[2] + 4, (4u << 8) | 2u);
    CHECK_TRUE(rejected(fixture));
    put32(fixture.bytes, fixture.start[2] + 4, (4u << 8) | 0u);
    CHECK_TRUE(rejected(fixture));
}

OPENUSM_TEST(PcPackDirectory, synthetic_all_tl_vectors_are_decoded_with_their_own_types) {
    auto counts = one_generic_one_texture();
    for (std::size_t vector = 2; vector <= 12; ++vector) counts[vector] = 1;
    const auto fixture = make_fixture(counts);
    const auto parsed = parse_pcpack_directory(fixture.bytes.data(), fixture.bytes.size());
    CHECK_OK(parsed, "eleven TL vectors, not an untyped scan window");
    CHECK_EQ(parsed->tl_entries.size(), std::size_t{11});
    for (std::size_t i = 0; i < parsed->tl_entries.size(); ++i) {
        CHECK_EQ(parsed->tl_entries[i].tl_type, i + 1);
        CHECK_EQ(parsed->tl_entries[i].record_offset, fixture.start[i + 2]);
        CHECK_EQ(parsed->tl_entries[i].vector_index, std::size_t{0});
    }
}

OPENUSM_TEST(PcPackDirectory, synthetic_alignment_follows_preceding_parent_extent) {
    auto counts = one_generic_one_texture();
    counts[0] = 1;
    const auto fixture = make_fixture(counts);
    const auto parsed = parse_pcpack_directory(fixture.bytes.data(), fixture.bytes.size());
    CHECK_OK(parsed, "parent occupies four bytes before an eight-aligned generic vector");
    CHECK_EQ(parsed->vectors[0].end - parsed->vectors[0].offset, std::size_t{4});
    CHECK_EQ(parsed->generic_entries[0].record_offset, std::size_t{0x308});
    for (std::size_t i = 0; i < fixture.count.size(); ++i) {
        CHECK_EQ(parsed->vectors[i].offset, fixture.start[i]);
        CHECK_EQ(parsed->vectors[i].end, fixture.end[i]);
        CHECK_EQ(parsed->vectors[i].count, fixture.count[i]);
    }
}

OPENUSM_TEST(PcPackDirectory, synthetic_empty_vectors_are_valid_and_keep_descriptors) {
    const auto fixture = make_fixture(std::array<std::uint16_t, 15>{});
    const auto parsed = parse_pcpack_directory(fixture.bytes.data(), fixture.bytes.size());
    CHECK_OK(parsed, "empty resource population is valid software input");
    CHECK_TRUE(parsed->generic_entries.empty());
    CHECK_TRUE(parsed->tl_entries.empty());
    CHECK_EQ(parsed->vectors.size(), std::size_t{15});
    CHECK_EQ(parsed->cursor_end, std::size_t{0x300});
}

OPENUSM_TEST(PcPackDirectory, synthetic_nonempty_pool_is_bounded_without_invented_resources) {
    auto counts = one_generic_one_texture();
    counts[14] = 1;
    const auto fixture = make_fixture(counts);
    const auto parsed = parse_pcpack_directory(fixture.bytes.data(), fixture.bytes.size());
    CHECK_OK(parsed, "pool extent is supported independently of resource identities");
    CHECK_EQ(parsed->vectors[14].end - parsed->vectors[14].offset, std::size_t{12});
    CHECK_EQ(parsed->generic_entries.size(), std::size_t{1});
    CHECK_EQ(parsed->tl_entries.size(), std::size_t{1});
}

OPENUSM_TEST(PcPackDirectory, synthetic_unsupported_or_invalid_flags_are_rejected_even_when_empty) {
    for (std::size_t vector = 0; vector < 15; ++vector) {
        const std::size_t descriptor = kFixtureObject + vector * 8;
        auto shared = make_fixture(std::array<std::uint16_t, 15>{});
        shared.bytes[descriptor + 6] = 1;
        CHECK_MSG(rejected(shared), "shared vector " + std::to_string(vector));
        shared.bytes[descriptor + 6] = 2;
        CHECK_MSG(rejected(shared), "invalid shared flag " + std::to_string(vector));
        auto not_mashed = make_fixture(std::array<std::uint16_t, 15>{});
        not_mashed.bytes[descriptor + 7] = 0;
        CHECK_MSG(rejected(not_mashed), "nonserialized vector " + std::to_string(vector));
        not_mashed.bytes[descriptor + 7] = 2;
        CHECK_MSG(rejected(not_mashed), "invalid mash flag " + std::to_string(vector));
    }
}

OPENUSM_TEST(PcPackDirectory, synthetic_nonempty_nested_group_is_refused) {
    auto counts = one_generic_one_texture();
    counts[13] = 1;
    CHECK_TRUE(rejected(make_fixture(counts)));
}

OPENUSM_TEST(PcPackDirectory, synthetic_bad_checksum_and_directory_header_bounds_are_rejected) {
    auto bad_key = make_fixture();
    bad_key.bytes[kFixtureDirectory] ^= 1u;
    CHECK_TRUE(rejected(bad_key));
    auto huge_offset = make_fixture();
    put32(huge_offset.bytes, 0x18, 0xFFFFFFFFu);
    CHECK_TRUE(rejected(huge_offset));
    auto header_overlap = make_fixture();
    put32(header_overlap.bytes, 0x18, 0x2Bu);
    CHECK_TRUE(rejected(header_overlap));
}

OPENUSM_TEST(PcPackDirectory, synthetic_object_and_mash_extent_must_fit_owning_directory) {
    auto short_object = make_fixture();
    set_mash_end(short_object, kFixtureObjectEnd - 1);
    CHECK_TRUE(rejected(short_object));
    auto outside_directory = make_fixture();
    set_mash_end(outside_directory, outside_directory.directory_end + 1);
    CHECK_TRUE(rejected(outside_directory));
    auto short_directory = make_fixture();
    put32(short_directory.bytes, 0x1C, static_cast<std::uint32_t>(kFixtureObjectEnd - 1));
    CHECK_TRUE(rejected(short_directory));
}

OPENUSM_TEST(PcPackDirectory, synthetic_count_times_stride_is_contained_in_mash_not_just_file) {
    auto fixture = make_fixture();
    fixture.bytes.resize(fixture.bytes.size() + 1024, 0);
    put16(fixture.bytes, kFixtureObject + 8 + 4, 0xFFFFu);
    CHECK_TRUE(rejected(fixture));
    auto ends_after_mash = make_fixture();
    set_mash_end(ends_after_mash, ends_after_mash.end[2] - 1);
    CHECK_TRUE(rejected(ends_after_mash));
}

OPENUSM_TEST(PcPackDirectory, synthetic_required_structural_truncations_and_null_are_rejected) {
    const auto fixture = make_fixture();
    CHECK_FALSE(parse_pcpack_directory(nullptr, fixture.bytes.size()));
    for (const std::size_t length : {std::size_t{0}, std::size_t{43},
                                    kFixtureObject - 1, kFixtureObjectEnd - 1,
                                    fixture.directory_end - 1}) {
        CHECK_FALSE(parse_pcpack_directory(fixture.bytes.data(), length));
    }
}

OPENUSM_TEST(PcPackDirectory, synthetic_unclassified_ranges_preserve_alignment_and_both_tails) {
    const auto fixture = make_fixture(one_generic_one_texture(), 8, 8);
    const auto before = fixture.bytes;
    const auto parsed = parse_pcpack_directory(fixture.bytes.data(), fixture.bytes.size());
    CHECK_OK(parsed, "uninterpreted bytes are reported without invented semantics");
    CHECK_TRUE(fixture.bytes == before);
    CHECK_EQ(parsed->unclassified_ranges.size(), std::size_t{4});
    const std::array<std::size_t, 4> starts{{0x2FC, 0x31C, 0x320, 0x328}};
    const std::array<std::size_t, 4> ends{{0x300, 0x320, 0x328, 0x330}};
    std::size_t bytes = 0;
    for (std::size_t i = 0; i < starts.size(); ++i) {
        CHECK_EQ(parsed->unclassified_ranges[i].begin, starts[i]);
        CHECK_EQ(parsed->unclassified_ranges[i].end, ends[i]);
        bytes += parsed->unclassified_ranges[i].end - parsed->unclassified_ranges[i].begin;
    }
    CHECK_EQ(bytes, std::size_t{24});
}

OPENUSM_TEST(PcPackDirectoryCorpus, complete_vector_population_is_conserved) {
    const char* environment = std::getenv("OPENUSM_CORPUS");
    if (environment == nullptr || environment[0] == '\0') {
        SKIP_AT("OPENUSM_CORPUS is not set; no retail evidence was exercised");
    }
    const auto files = openusm::fs::list_directory(environment);
    if (!files) {
        std::printf("PCPACK vector corpus: packs=0 parsed=0 generic=0 tl=0 (enumeration failed)\n");
        CHECK_OK(files, "explicit corpus directory must enumerate");
    }
    std::size_t packs = 0, parsed_packs = 0, read_errors = 0, parse_errors = 0;
    std::size_t generic = 0, tl = 0, zero_tl = 0, unclassified = 0, ranges = 0;
    std::size_t violations = 0;
    for (const auto& file : *files) {
        if (file.is_directory || openusm::fs::extension_of(file.path) != ".PCPACK") continue;
        ++packs;
        const auto image = openusm::fs::read_file(file.path);
        if (!image) { ++read_errors; continue; }
        const auto parsed = parse_pcpack_directory(image->data(), image->size());
        if (!parsed) { ++parse_errors; continue; }
        ++parsed_packs;
        const auto& bytes = *image;
        const auto& directory = *parsed;
        if (bytes.size() < 44 || directory.directory_offset > bytes.size() ||
            bytes.size() - directory.directory_offset < 16) {
            ++violations;
        } else if (directory.directory_offset != get32(bytes, 0x18) ||
                   directory.directory_end != get32(bytes, 0x1C) ||
                   std::uint64_t{directory.mash_end} != std::uint64_t{directory.directory_offset} +
                       get32(bytes, directory.directory_offset + 8) ||
                   directory.cursor_end > directory.mash_end ||
                   directory.mash_end > directory.directory_end ||
                   directory.directory_end > bytes.size()) {
            ++violations;
        }
        generic += directory.generic_entries.size();
        tl += directory.tl_entries.size();
        for (const auto& entry : directory.generic_entries) {
            const auto& owner = directory.vectors[1];
            if (entry.record_offset > bytes.size() || bytes.size() - entry.record_offset < 16) {
                ++violations;
                continue;
            }
            if (entry.name_hash != get32(bytes, entry.record_offset) ||
                entry.key_type != get32(bytes, entry.record_offset + 4) ||
                entry.payload_relative != get32(bytes, entry.record_offset + 8) ||
                entry.payload_size != get32(bytes, entry.record_offset + 12) ||
                entry.vector_index >= owner.count ||
                entry.record_offset != owner.offset + entry.vector_index * 16 ||
                entry.record_offset > owner.end || owner.end - entry.record_offset < 16 ||
                entry.payload_offset != std::uint64_t{directory.directory_end} + entry.payload_relative) {
                ++violations;
            }
            if (entry.payload_size != 0 &&
                (entry.payload_offset > bytes.size() ||
                 entry.payload_size > std::uint64_t{bytes.size()} - entry.payload_offset)) ++violations;
        }
        for (const auto& entry : directory.tl_entries) {
            if (entry.tl_type < 1 || entry.tl_type > 11 ||
                entry.record_offset > bytes.size() || bytes.size() - entry.record_offset < 12) {
                ++violations;
                continue;
            }
            const auto& owner = directory.vectors[std::size_t{entry.tl_type} + 1];
            const std::uint32_t packed = get32(bytes, entry.record_offset + 4);
            if (entry.name_hash != get32(bytes, entry.record_offset) ||
                entry.tl_type != (packed & 0xFFu) || entry.payload_size != (packed >> 8) ||
                entry.payload_relative != get32(bytes, entry.record_offset + 8) ||
                entry.vector_index >= owner.count ||
                entry.record_offset != owner.offset + entry.vector_index * 12 ||
                entry.record_offset > owner.end || owner.end - entry.record_offset < 12 ||
                entry.payload_offset != std::uint64_t{directory.directory_end} + entry.payload_relative) {
                ++violations;
            }
            if (entry.payload_size == 0) {
                ++zero_tl;
            } else if (entry.payload_offset > bytes.size() ||
                       entry.payload_size > std::uint64_t{bytes.size()} - entry.payload_offset) {
                ++violations;
            }
        }
        for (std::size_t i = 0; i < directory.vectors.size(); ++i) {
            const auto& vector = directory.vectors[i];
            if (vector.offset > vector.end || vector.end > directory.mash_end ||
                vector.end - vector.offset != std::size_t{vector.count} * kWidths[i]) ++violations;
        }
        for (const auto& range : directory.unclassified_ranges) {
            ++ranges;
            if (range.begin > range.end || range.end > directory.directory_end) {
                ++violations;
            } else {
                unclassified += range.end - range.begin;
            }
        }
    }
    // Denominators precede the first population assertion. A zero walk cannot
    // masquerade as a conservation result or a successful negative search.
    std::printf("PCPACK vector corpus: packs=%zu parsed=%zu generic=%zu tl=%zu total=%zu "
                "zero_tl=%zu unclassified_bytes=%zu ranges=%zu read_errors=%zu "
                "parse_errors=%zu violations=%zu\n", packs, parsed_packs, generic, tl,
                generic + tl, zero_tl, unclassified, ranges, read_errors, parse_errors, violations);
    CHECK_EQ(read_errors, std::size_t{0});
    CHECK_EQ(parse_errors, std::size_t{0});
    CHECK_EQ(violations, std::size_t{0});
    CHECK_EQ(packs, std::size_t{618});
    CHECK_EQ(parsed_packs, packs);
    CHECK_EQ(generic, std::size_t{30501});
    CHECK_EQ(tl, std::size_t{87841});
    CHECK_EQ(generic + tl, std::size_t{118342});
    CHECK_EQ(zero_tl, std::size_t{71287});
    CHECK_EQ(unclassified, std::size_t{15616});
    CHECK_EQ(ranges, std::size_t{3365});
}

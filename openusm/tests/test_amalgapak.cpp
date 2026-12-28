// Fixtures exercise parser software. The separate Corpus test checks retail
// population conservation and a filename/hash join, without selecting resources.
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/amalgapak.h"
#include "test_harness.h"

namespace {
constexpr std::size_t kLocations = 0x50;
constexpr std::size_t kMemoryMap = 0x150;
constexpr std::size_t kPrerequisites = 0x168;

void put32(std::vector<std::uint8_t>& b, std::size_t off, std::uint32_t v) {
    for (std::size_t i = 0; i < 4; ++i)
        b[off + i] = static_cast<std::uint8_t>((v >> (8u * i)) & 0xFFu);
}

std::string folded(std::string value) {
    for (char& c : value) c = openusm::retail_ascii_lower(c);
    return value;
}

std::vector<std::uint8_t> fixture() {
    std::vector<std::uint8_t> b(0x180, 0);
    put32(b, 0, 14);
    put32(b, 4, 589);
    put32(b, 8, 301);
    put32(b, 12, 585);
    put32(b, 16, 277);
    put32(b, 0x14, 0x10203040);
    put32(b, 0x1C, static_cast<std::uint32_t>(kLocations));
    put32(b, 0x20, 3 * 0x50);
    put32(b, 0x24, static_cast<std::uint32_t>(kMemoryMap));
    put32(b, 0x28, 7);
    put32(b, 0x2C, static_cast<std::uint32_t>(kPrerequisites));
    put32(b, 0x30, 3 * 8);
    put32(b, 0x34, 0xFFFFFFFFu);  // Unknown raw field, not a table extent.
    constexpr std::array<const char*, 3> names{{"ROOT", "LEAF", "OTHER"}};
    for (std::size_t i = 0; i < names.size(); ++i) {
        const std::size_t off = kLocations + i * 0x50;
        put32(b, off, openusm::retail_hash(names[i]));
        put32(b, off + 4, 25);
        put32(b, off + 8, 0xFFFFFFF0u);  // Standalone pack offset: never index-local.
        put32(b, off + 12, 0x1000);
        put32(b, off + 0x10, 0xFEDCBA98u);
        put32(b, off + 0x20, i == 2 ? 2u : 0u);
        put32(b, off + 0x24, i == 0 ? 0u : (i == 1 ? 2u : 1u));
        put32(b, off + 0x2C, 0x12345678u);
        const std::string name(names[i]);
        std::copy(name.begin(), name.end(), b.begin() + static_cast<std::ptrdiff_t>(off + 0x30));
    }
    for (std::size_t i = 0; i < 7; ++i)
        b[kMemoryMap + i] = static_cast<std::uint8_t>(0xA0u + i);
    for (std::size_t i = 0; i < 3; ++i) {
        put32(b, kPrerequisites + i * 8, openusm::retail_hash(i == 0 ? "OTHER" : "ROOT"));
        put32(b, kPrerequisites + i * 8 + 4, 25);
    }
    return b;
}

openusm::Result<openusm::format::Amalgapak> parse(const std::vector<std::uint8_t>& b) {
    return openusm::format::parse_amalgapak(b.data(), b.size());
}
}  // namespace

OPENUSM_TEST(AmalgapakFixture, preserves_fields_and_parent_order) {
    auto b = fixture();
    const auto r = parse(b);
    CHECK_TRUE(r.has_value());
    CHECK_EQ(r->locations.size(), std::size_t{3});
    CHECK_EQ(r->prerequisites.size(), std::size_t{3});
    CHECK_EQ(r->header.raw_words[5], 0x10203040u);
    CHECK_EQ(r->header.raw_words[13], 0xFFFFFFFFu);
    CHECK_EQ(r->header.location_table_offset(), kLocations);
    CHECK_EQ(r->memory_map_bytes.size(), std::size_t{7});
    CHECK_EQ(r->memory_map_bytes[6], 0xA6u);
    const auto& leaf = r->locations[1];
    CHECK_EQ(leaf.name(), "LEAF");
    CHECK_EQ(leaf.key_hash, openusm::retail_hash("LEAF"));
    CHECK_EQ(leaf.key_type, 25u);
    CHECK_EQ(leaf.raw_words[2], 0xFFFFFFF0u);
    CHECK_EQ(leaf.raw_words[4], 0xFEDCBA98u);
    CHECK_EQ(leaf.raw_words[11], 0x12345678u);
    CHECK_EQ(leaf.prerequisite_count(), std::size_t{2});
    CHECK_EQ(r->prerequisite_indices[leaf.prerequisite_offset()], std::size_t{2});
    CHECK_EQ(r->prerequisite_indices[leaf.prerequisite_offset() + 1], std::size_t{0});
    // The returned object owns names and opaque map bytes.
    std::fill(b.begin(), b.end(), 0);
    CHECK_EQ(leaf.name(), "LEAF");
    CHECK_EQ(r->memory_map_bytes[0], 0xA0u);
}

OPENUSM_TEST(AmalgapakFixture, version_words_are_preserved_without_a_guessed_gate) {
    auto b = fixture();
    put32(b, 0, 17);
    const auto r = parse(b);
    CHECK_TRUE(r.has_value());
    CHECK_EQ(r->header.raw_words[0], 17u);
}

OPENUSM_TEST(AmalgapakFixture, full_width_and_empty_names_are_bounded_raw_fields) {
    auto b = fixture();
    std::fill_n(b.begin() + static_cast<std::ptrdiff_t>(kLocations + 0x30), 32, 'X');
    b[kLocations + 0x50 + 0x30] = 0;
    const auto r = parse(b);
    CHECK_TRUE(r.has_value());
    CHECK_EQ(r->locations[0].name().size(), std::size_t{32});
    CHECK_TRUE(r->locations[1].name().empty());
}

OPENUSM_TEST(AmalgapakFixture, duplicate_hashes_resolve_by_the_full_typed_key) {
    auto b = fixture();
    put32(b, kLocations + 2 * 0x50, openusm::retail_hash("ROOT"));
    put32(b, kLocations + 2 * 0x50 + 4, 26);
    put32(b, kPrerequisites, openusm::retail_hash("ROOT"));
    put32(b, kPrerequisites + 4, 26);
    const auto r = parse(b);
    CHECK_TRUE(r.has_value());
    CHECK_EQ(r->prerequisite_indices[r->locations[1].prerequisite_offset()], std::size_t{2});
    CHECK_EQ(r->prerequisite_indices[r->locations[1].prerequisite_offset() + 1], std::size_t{0});
}

OPENUSM_TEST(AmalgapakFixture, cycles_are_preserved_without_inventing_traversal_semantics) {
    auto b = fixture();
    put32(b, kLocations + 0x24, 1);  // ROOT -> OTHER -> ROOT.
    const auto r = parse(b);
    CHECK_TRUE(r.has_value());
    CHECK_EQ(r->prerequisite_indices[r->locations[0].prerequisite_offset()], std::size_t{2});
    CHECK_EQ(r->prerequisite_indices[r->locations[2].prerequisite_offset()], std::size_t{0});
}

OPENUSM_TEST(AmalgapakFixture, an_empty_slice_may_start_at_the_end) {
    auto b = fixture();
    put32(b, kLocations + 0x20, 3);
    const auto r = parse(b);
    CHECK_TRUE(r.has_value());
    CHECK_TRUE(r->locations[0].prerequisite_count() == 0);
}

OPENUSM_TEST(AmalgapakFixture, shared_slices_resolve_once_and_keep_repeated_edges) {
    auto b = fixture();
    for (std::size_t i = 0; i < 3; ++i) {
        put32(b, kLocations + i * 0x50 + 0x20, 0);
        put32(b, kLocations + i * 0x50 + 0x24, 3);
    }
    const auto r = parse(b);
    CHECK_TRUE(r.has_value());
    CHECK_EQ(r->prerequisite_indices.size(), r->prerequisites.size());
    CHECK_EQ(r->prerequisite_indices.size(), std::size_t{3});
    CHECK_EQ(r->prerequisite_indices[0], std::size_t{2});
    CHECK_EQ(r->prerequisite_indices[1], std::size_t{0});
    CHECK_EQ(r->prerequisite_indices[2], std::size_t{0});
    for (const auto& row : r->locations) {
        CHECK_EQ(row.prerequisite_offset(), 0u);
        CHECK_EQ(row.prerequisite_count(), 3u);
    }
}

OPENUSM_TEST(AmalgapakFixture, unused_prerequisites_and_unreferenced_duplicate_keys_stay_raw) {
    auto b = fixture();
    for (std::size_t i = 0; i < 3; ++i)
        put32(b, kLocations + i * 0x50 + 0x24, 0);
    put32(b, kLocations + 2 * 0x50, openusm::retail_hash("ROOT"));
    put32(b, kPrerequisites, 0x12345678u);
    const auto r = parse(b);
    CHECK_TRUE(r.has_value());
    CHECK_EQ(r->prerequisites[0].name_hash, 0x12345678u);
    CHECK_EQ(r->locations[0].key_hash, r->locations[2].key_hash);
    for (const auto index : r->prerequisite_indices)
        CHECK_EQ(index, openusm::format::kUnresolvedAmalgapakPrerequisite);
}

OPENUSM_TEST(AmalgapakFixture, an_unused_gap_between_used_slices_remains_unresolved) {
    auto b = fixture();
    put32(b, kLocations + 0x50 + 0x24, 1);  // LEAF uses [0,1); OTHER uses [2,3).
    put32(b, kPrerequisites + 8, 0x87654321u);
    const auto r = parse(b);
    CHECK_TRUE(r.has_value());
    CHECK_EQ(r->prerequisite_indices[0], std::size_t{2});
    CHECK_EQ(r->prerequisite_indices[1], openusm::format::kUnresolvedAmalgapakPrerequisite);
    CHECK_EQ(r->prerequisite_indices[2], std::size_t{0});
}

OPENUSM_TEST(AmalgapakNegative, null_and_truncated_headers_are_refused) {
    CHECK_FALSE(openusm::format::parse_amalgapak(nullptr, 0x38).has_value());
    const auto b = fixture();
    for (std::size_t size = 0; size < 0x38; ++size)
        CHECK_FALSE(openusm::format::parse_amalgapak(b.data(), size).has_value());
}

OPENUSM_TEST(AmalgapakNegative, every_nonempty_table_must_fit) {
    for (const auto word : {std::size_t{7}, std::size_t{9}, std::size_t{11}}) {
        auto b = fixture();
        put32(b, word * 4, 0x7FFFFFF0u);
        CHECK_FALSE(parse(b).has_value());
    }
    auto b = fixture();
    b.resize(b.size() - 1);
    CHECK_FALSE(parse(b).has_value());
}

OPENUSM_TEST(AmalgapakNegative, partial_rows_and_negative_extents_are_refused) {
    for (const auto word : {std::size_t{8}, std::size_t{12}}) {
        auto b = fixture();
        put32(b, word * 4, 1);
        CHECK_FALSE(parse(b).has_value());
    }
    for (std::size_t word = 7; word <= 12; ++word) {
        auto b = fixture();
        put32(b, word * 4, 0xFFFFFFFFu);
        CHECK_FALSE(parse(b).has_value());
    }
    for (const auto off : {std::size_t{0x0C}, std::size_t{0x20}, std::size_t{0x24}}) {
        auto b = fixture();
        put32(b, kLocations + off, 0xFFFFFFFFu);
        CHECK_FALSE(parse(b).has_value());
    }
}

OPENUSM_TEST(AmalgapakNegative, tables_cannot_overlap_each_other_or_the_header) {
    for (const auto off : {std::size_t{0x1C}, std::size_t{0x24}, std::size_t{0x2C}}) {
        auto b = fixture();
        put32(b, off, 0x10);
        CHECK_FALSE(parse(b).has_value());
    }
    auto b = fixture();
    put32(b, 0x24, static_cast<std::uint32_t>(kLocations + 8));
    CHECK_FALSE(parse(b).has_value());
}

OPENUSM_TEST(AmalgapakNegative, prerequisite_range_is_checked_before_indexing) {
    for (const auto off : {std::size_t{0x20}, std::size_t{0x24}}) {
        auto b = fixture();
        put32(b, kLocations + 0x50 + off, 0x7FFFFFFFu);
        CHECK_FALSE(parse(b).has_value());
    }
    auto b = fixture();
    put32(b, kLocations + 0x20, 4);  // Even an empty slice starts out of bounds.
    CHECK_FALSE(parse(b).has_value());
}

OPENUSM_TEST(AmalgapakNegative, dangling_or_ambiguous_prerequisites_are_refused) {
    auto b = fixture();
    put32(b, kPrerequisites + 4, 26);  // Same hash, absent full key.
    CHECK_FALSE(parse(b).has_value());
    b = fixture();
    put32(b, kLocations + 2 * 0x50, openusm::retail_hash("ROOT"));
    CHECK_FALSE(parse(b).has_value());
}

OPENUSM_TEST(AmalgapakCorpus, conserves_the_index_and_independently_joins_all_pcpack_names) {
    const char* index_path = std::getenv("OPENUSM_AMALGAPAK");
    const char* pack_root = std::getenv("OPENUSM_CORPUS");
    if (index_path == nullptr || pack_root == nullptr)
        SKIP_AT("set OPENUSM_AMALGAPAK and OPENUSM_CORPUS for the retail join");
    const auto image = openusm::fs::read_file(index_path);
    CHECK_TRUE(image.has_value());
    const auto r = openusm::format::parse_amalgapak(image->data(), image->size());
    CHECK_TRUE(r.has_value());
    const auto files = openusm::fs::list_files_recursive(pack_root);
    CHECK_TRUE(files.has_value());
    std::set<std::string> disk_names, index_names;
    std::size_t packs = 0, edges = 0, roots = 0, bad_keys = 0;
    std::array<std::size_t, 3> parent_counts{};
    for (const auto& file : *files) {
        if (openusm::fs::extension_of(file) != ".PCPACK") continue;
        ++packs;
        disk_names.insert(folded(std::filesystem::u8path(file).stem().u8string()));
    }
    for (const auto& row : r->locations) {
        index_names.insert(folded(std::string(row.name())));
        if (row.key_type != 25 || row.key_hash != openusm::retail_hash(row.name())) ++bad_keys;
        if (row.prerequisite_count() == 0) ++roots;
        for (std::size_t j = 0; j < row.prerequisite_count(); ++j) {
            const auto parent = r->prerequisite_indices[row.prerequisite_offset() + j];
            ++edges;
            const auto name = r->locations[parent].name();
            if (name == "CITY_STRIP") ++parent_counts[0];
            if (name == "CITY_ARENA") ++parent_counts[1];
            if (name == "GAME") ++parent_counts[2];
        }
    }
    std::printf("amalgapak corpus: locations=%zu prerequisite_rows=%zu edges=%zu roots=%zu "
                "disk_packs=%zu unique_disk_names=%zu unique_index_names=%zu bad_keys=%zu\n",
                r->locations.size(), r->prerequisites.size(), edges, roots, packs,
                disk_names.size(), index_names.size(), bad_keys);
    CHECK_EQ(r->locations.size(), std::size_t{618});
    CHECK_EQ(r->prerequisites.size(), std::size_t{617});
    CHECK_EQ(edges, std::size_t{617});
    CHECK_EQ(roots, std::size_t{1});
    CHECK_EQ(packs, std::size_t{618});
    CHECK_EQ(disk_names.size(), packs);
    CHECK_EQ(index_names.size(), packs);
    CHECK_TRUE(disk_names == index_names);
    CHECK_EQ(bad_keys, std::size_t{0});
    CHECK_EQ(parent_counts[0], std::size_t{245});
    CHECK_EQ(parent_counts[1], std::size_t{324});
    CHECK_EQ(parent_counts[2], std::size_t{48});
}

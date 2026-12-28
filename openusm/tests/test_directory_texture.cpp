// Synthetic DDS and dictionary cases exercise the adapter software only.
// The separately named corpus case measures real vector-defined TL rows.
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <type_traits>
#include <vector>

#include "core/file_system.h"
#include "resource/directory_texture.h"
#include "test_harness.h"

using openusm::Error;
using openusm::resource::DirectoryTextureNameStatus;
using openusm::resource::DirectoryTextureView;
using openusm::resource::TextureDictionary;
using openusm::resource::parse_directory_texture;

static_assert(!std::is_invocable_v<decltype(&parse_directory_texture),
    const std::uint8_t*, std::size_t, const openusm::format::GenericDirectoryEntry&,
    const TextureDictionary*>);

namespace {

struct Fixture {
    std::vector<std::uint8_t> image;
    openusm::format::TlDirectoryEntry row;
};

void put32(std::vector<std::uint8_t>& bytes, std::size_t at, std::uint32_t value) {
    CHECK_TRUE(at <= bytes.size() && bytes.size() - at >= 4);
    for (std::size_t i = 0; i < 4; ++i) {
        bytes[at + i] = static_cast<std::uint8_t>((value >> (8 * i)) & 0xFFu);
    }
}

Fixture fixture() {
    Fixture result;
    result.image.assign(16 + 136 + 32, 0);
    result.row.name_hash = openusm::retail_hash("synthetic_texture");
    result.row.tl_type = 1;
    result.row.payload_offset = 16;
    result.row.payload_relative = 0xFFFFFFFFu;  // Absolute field is authoritative.
    result.row.payload_size = 136;  // Hand-chosen 4x4 DXT1: header128 + block8.
    const std::size_t base = 16;
    result.image[base] = 'D'; result.image[base + 1] = 'D';
    result.image[base + 2] = 'S'; result.image[base + 3] = ' ';
    put32(result.image, base + 4, 124);
    put32(result.image, base + 12, 4);
    put32(result.image, base + 16, 4);
    put32(result.image, base + 20, 8);
    put32(result.image, base + 0x4C, 32);
    put32(result.image, base + 0x50, 4);
    put32(result.image, base + 0x54, 0x31545844u);  // DXT1.
    return result;
}

void check_error(const openusm::Result<DirectoryTextureView>& result, Error expected) {
    CHECK_FALSE(result);
    CHECK_EQ(result.error(), expected);
}

}  // namespace

OPENUSM_TEST(DirectoryTexture, synthetic_explicit_tl_row_borrows_payload_and_copies_metadata) {
    auto input = fixture();
    const auto parsed = parse_directory_texture(input.image.data(), input.image.size(), input.row);
    CHECK_OK(parsed, "synthetic DDS adapter");
    CHECK_EQ(parsed->width(), 4u);
    CHECK_EQ(parsed->height(), 4u);
    CHECK_EQ(parsed->dds.image_bytes, std::size_t{8});
    CHECK_EQ(parsed->payload.data, input.image.data() + 16);
    CHECK_EQ(parsed->payload.size, std::size_t{136});
    CHECK_FALSE(parsed->named());
    CHECK_EQ(parsed->name_status, DirectoryTextureNameStatus::kNotProvided);
    input.row.name_hash = 0;
    CHECK_NE(parsed->row.name_hash, input.row.name_hash);
}

OPENUSM_TEST(DirectoryTexture, synthetic_wrong_type_empty_row_and_bounds_are_distinct_failures) {
    auto input = fixture();
    input.row.tl_type = 2;
    check_error(parse_directory_texture(input.image.data(), input.image.size(), input.row),
                Error::ValidationFailed);
    input.row.tl_type = 1;
    input.row.payload_size = 0;
    input.row.payload_offset = 0xFFFFFFFFFFFFFFFFull;
    check_error(parse_directory_texture(nullptr, 0, input.row), Error::TruncatedInput);
    input.row.payload_size = 136;
    check_error(parse_directory_texture(input.image.data(), input.image.size(), input.row),
                Error::OffsetOutOfRange);
    input.row.payload_offset = 16;
    check_error(parse_directory_texture(nullptr, input.image.size(), input.row), Error::TruncatedInput);
}

OPENUSM_TEST(DirectoryTexture, synthetic_dds_errors_use_only_the_rows_exact_outer_bound) {
    auto input = fixture();
    input.row.payload_size = 128;  // Image still holds the block: row does not.
    check_error(parse_directory_texture(input.image.data(), input.image.size(), input.row),
                Error::TruncatedInput);
    input.row.payload_size = 136;
    input.image[16] = 'X';
    check_error(parse_directory_texture(input.image.data(), input.image.size(), input.row), Error::BadMagic);
    input.image[16] = 'D';
    put32(input.image, 16 + 4, 123);
    check_error(parse_directory_texture(input.image.data(), input.image.size(), input.row), Error::BadSize);
}

OPENUSM_TEST(DirectoryTexture, synthetic_missing_names_preserve_valid_dds_without_placeholders) {
    const auto input = fixture();
    const auto dictionary = TextureDictionary::from_rows({{9, "unrelated"}});
    CHECK_OK(dictionary, "synthetic dictionary");
    const auto parsed = parse_directory_texture(input.image.data(), input.image.size(), input.row, &*dictionary);
    CHECK_OK(parsed, "missing name is not a DDS failure");
    CHECK_FALSE(parsed->named());
    CHECK_EQ(parsed->name_status, DirectoryTextureNameStatus::kMissing);
    CHECK_EQ(parsed->width(), 4u);
}

OPENUSM_TEST(DirectoryTexture, synthetic_resolved_name_survives_dictionary_lifetime) {
    const auto input = fixture();
    openusm::Result<DirectoryTextureView> parsed = Error::ReadFailed;
    {
        const auto dictionary = TextureDictionary::from_rows({
            {input.row.name_hash, "synthetic_texture"},
            {input.row.name_hash, "synthetic_texture"}});
        CHECK_OK(dictionary, "identical repeated dictionary rows are not conflicts");
        CHECK_EQ(dictionary->conflict_count(), std::size_t{0});
        parsed = parse_directory_texture(input.image.data(), input.image.size(), input.row, &*dictionary);
    }
    CHECK_OK(parsed, "resolved name is owned independently");
    CHECK_TRUE(parsed->named());
    CHECK_EQ(parsed->name, "synthetic_texture");
    CHECK_EQ(parsed->name_status, DirectoryTextureNameStatus::kResolved);
}

OPENUSM_TEST(DirectoryTexture, synthetic_global_dictionary_conflicts_suppress_names_not_dds) {
    const auto input = fixture();
    for (const auto conflicting_hash : {input.row.name_hash, std::uint32_t{9}}) {
        const auto dictionary = TextureDictionary::from_rows({
            {conflicting_hash, "first"}, {conflicting_hash, "second"}});
        CHECK_OK(dictionary, "old dictionary reports conflicts globally");
        CHECK_EQ(dictionary->conflict_count(), std::size_t{1});
        const auto parsed = parse_directory_texture(input.image.data(), input.image.size(), input.row, &*dictionary);
        CHECK_OK(parsed, "conflict at requested OR unrelated hash leaves DDS valid");
        CHECK_FALSE(parsed->named());
        CHECK_EQ(parsed->name_status, DirectoryTextureNameStatus::kDictionaryHasConflicts);
        CHECK_EQ(parsed->dds.image_bytes, std::size_t{8});
    }
}

OPENUSM_TEST(DirectoryTextureCorpus, vector_tl1_population_preserves_dds_and_reports_non_dds) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (root == nullptr || *root == '\0') SKIP_AT("set OPENUSM_CORPUS for vector TL texture census");
    const auto paths = openusm::fs::list_files_recursive(root);
    CHECK_OK(paths, "explicit corpus path");
    const auto path_to_names = std::filesystem::u8path(root) / "string_hash_dictionary.txt";
    const auto dictionary = TextureDictionary::load(path_to_names.u8string());
    if (std::filesystem::exists(path_to_names)) {
        CHECK_OK(dictionary, "load the installed dictionary");
        if (!dictionary) return;
        CHECK_EQ(dictionary->conflict_count(), std::size_t{0});
        // PC copies differ in the number of names. All DDS rows must still resolve.
        CHECK_EQ(dictionary->count_round_trip_failures(), std::size_t{0});
    }
    std::size_t packs = 0, parsed_packs = 0, generic = 0, tl = 0, type1 = 0;
    std::size_t accepted = 0, bad_magic = 0, other_errors = 0, named = 0, mismatches = 0;
    std::size_t dxt1 = 0, dxt3 = 0, dxt5 = 0, raw = 0;
    for (const auto& path : *paths) {
        if (openusm::fs::extension_of(path) != ".PCPACK") continue;
        ++packs;
        const auto image = openusm::fs::read_file(path);
        if (!image) { ++other_errors; continue; }
        const auto directory = openusm::format::parse_pcpack_directory(image->data(), image->size());
        if (!directory) { ++other_errors; continue; }
        ++parsed_packs;
        generic += directory->generic_entries.size();
        tl += directory->tl_entries.size();
        for (const auto& row : directory->tl_entries) {
            if (row.tl_type != 1) continue;
            ++type1;
            const auto texture = parse_directory_texture(image->data(), image->size(), row,
                                                         dictionary ? &*dictionary : nullptr);
            if (!texture) {
                if (texture.error() == Error::BadMagic) ++bad_magic;
                else ++other_errors;
                continue;
            }
            ++accepted;
            if (texture->named() && texture->name_status == DirectoryTextureNameStatus::kResolved) ++named;
            if (texture->row.name_hash != row.name_hash || texture->payload.size != row.payload_size ||
                row.payload_offset > image->size() ||
                texture->payload.data != image->data() + static_cast<std::size_t>(row.payload_offset)) ++mismatches;
            switch (texture->dds.header.block_format()) {
                case openusm::format::DdsBlockFormat::kDxt1: ++dxt1; break;
                case openusm::format::DdsBlockFormat::kDxt3: ++dxt3; break;
                case openusm::format::DdsBlockFormat::kDxt5: ++dxt5; break;
                case openusm::format::DdsBlockFormat::kNone: ++raw; break;
                default: ++mismatches; break;
            }
        }
    }
    std::printf("Vector TL textures: packs=%zu parsed=%zu generic=%zu tl=%zu type1=%zu "
                "dds=%zu non_dds=%zu named=%zu dxt1=%zu dxt3=%zu dxt5=%zu raw=%zu "
                "errors=%zu mismatches=%zu\n", packs, parsed_packs, generic, tl, type1,
                accepted, bad_magic, named, dxt1, dxt3, dxt5, raw, other_errors, mismatches);
    CHECK_EQ(packs, std::size_t{618});
    CHECK_EQ(parsed_packs, packs);
    CHECK_EQ(generic, std::size_t{30501});
    CHECK_EQ(tl, std::size_t{87841});
    CHECK_EQ(type1, std::size_t{11470});
    CHECK_EQ(accepted, std::size_t{10888});
    CHECK_EQ(bad_magic, std::size_t{582});
    CHECK_EQ(accepted + bad_magic, type1);
    CHECK_EQ(named, dictionary ? accepted : std::size_t{0});
    CHECK_EQ(dxt1, std::size_t{8399});
    CHECK_EQ(dxt3, std::size_t{1539});
    CHECK_EQ(dxt5, std::size_t{592});
    CHECK_EQ(raw, std::size_t{358});
    CHECK_EQ(other_errors, std::size_t{0});
    CHECK_EQ(mismatches, std::size_t{0});
}

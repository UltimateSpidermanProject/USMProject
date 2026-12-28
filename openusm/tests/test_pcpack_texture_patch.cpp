// Synthetic fixtures test the editor, not the retail format. In particular,
// equal hashes at distinct extents must not silently select the first texture.
#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "format/dds_image.h"
#include "format/amalgapak.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_texture_patch.h"
#include "test_harness.h"

namespace {
using Bytes = std::vector<std::uint8_t>;

void put(Bytes& bytes, std::size_t at, std::uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) bytes[at + i] = static_cast<std::uint8_t>(value >> (8u * i));
}

Bytes dds(std::uint32_t fourcc = 0x31545844u, std::uint32_t levels = 0) {
    const std::size_t block = fourcc == 0x31545844u ? 8u : 16u;
    Bytes bytes(128 + block * (levels == 0 ? 1u : levels), 0);
    put(bytes, 0, 0x20534444u); put(bytes, 4, 124);
    put(bytes, 8, 0x81007); put(bytes, 12, 4); put(bytes, 16, 4);
    put(bytes, 20, static_cast<std::uint32_t>(block)); put(bytes, 28, levels);
    put(bytes, 76, 32); put(bytes, 80, 4); put(bytes, 84, fourcc);
    // RGB565 red at index 0, all other bytes deliberately distinguishable.
    for (std::size_t at = 128; at < bytes.size(); at += block) {
        const auto color = at + (block == 8 ? 0u : 8u);
        if (block == 16) std::fill_n(bytes.data() + at, 8, std::uint8_t{0xFF});
        bytes[color] = 0; bytes[color + 1] = 0xF8;
    }
    return bytes;
}

struct Fixture {
    Bytes pack;
    std::size_t directory_end = 0;
    std::size_t generic_record = 0;
    std::size_t texture_records = 0;
    std::size_t first = 0;
    std::size_t second = 0;
};

Fixture fixture(std::uint32_t fourcc = 0x31545844u, std::uint32_t levels = 0) {
    Fixture f;
    constexpr std::size_t object = 0x40;
    constexpr std::array<std::size_t, 15> widths{{4,16,12,12,12,12,12,12,12,12,12,12,12,32,12}};
    constexpr std::array<std::size_t, 15> alignments{{4,8,8,8,8,8,8,8,8,8,8,8,8,8,4}};
    std::array<std::size_t, 15> positions{};
    std::size_t cursor = (object + 0x2BC + 7) & ~std::size_t{7};
    for (std::size_t i = 0; i < 15; ++i) {
        cursor = (cursor + alignments[i] - 1) & ~(alignments[i] - 1);
        positions[i] = cursor;
        cursor += widths[i] * (i == 1 ? 1u : i == 2 ? 2u : 0u);
        cursor = (cursor + 3) & ~std::size_t{3};
    }
    f.directory_end = cursor; f.generic_record = positions[1]; f.texture_records = positions[2];
    const auto image = dds(fourcc, levels);
    f.first = cursor + 16; f.second = f.first + image.size() + 16;
    f.pack.assign(f.second + image.size() + 32, 0xA1);
    std::fill_n(f.pack.data(), cursor, std::uint8_t{0});
    constexpr std::array<std::uint32_t, 5> versions{{14,589,301,585,277}};
    for (std::size_t i = 0; i < 5; ++i) put(f.pack, i * 4, versions[i]);
    put(f.pack, 0x18, 0x30); put(f.pack, 0x1C, static_cast<std::uint32_t>(cursor));
    const auto relative = static_cast<std::uint32_t>(cursor - 0x30);
    put(f.pack, 0x30, ((relative + 0x7BADBA5Du) & 0x0FFFFFFFu) | 0x70000000u);
    put(f.pack, 0x38, relative);
    for (std::size_t i = 0; i < 15; ++i) {
        f.pack[object + i * 8 + 4] = static_cast<std::uint8_t>(i == 1 ? 1 : i == 2 ? 2 : 0);
        f.pack[object + i * 8 + 7] = 1;
    }
    put(f.pack, f.generic_record, 0xAABBCCDD); put(f.pack, f.generic_record + 4, 56);
    put(f.pack, f.generic_record + 8, 0); put(f.pack, f.generic_record + 12, 4);
    for (std::size_t i = 0; i < 2; ++i) {
        const auto at = f.texture_records + i * 12;
        put(f.pack, at, 0x12345678);  // Deliberately duplicated hash.
        put(f.pack, at + 4, (static_cast<std::uint32_t>(image.size()) << 8) | 1u);
        const auto position = i == 0 ? f.first : f.second;
        put(f.pack, at + 8, static_cast<std::uint32_t>(position - cursor));
        std::copy(image.begin(), image.end(), f.pack.begin() + static_cast<std::ptrdiff_t>(position));
    }
    return f;
}

Bytes green(std::uint32_t fourcc = 0x31545844u, std::uint32_t levels = 0) {
    auto bytes = dds(fourcc, levels);
    const auto block = fourcc == 0x31545844u ? 8u : 16u;
    for (std::size_t at = 128; at < bytes.size(); at += block) {
        const auto color = at + (block == 8 ? 0u : 8u);
        bytes[color] = 0xE0; bytes[color + 1] = 0x07;
    }
    return bytes;
}

void rejected_unchanged(Fixture f, const Bytes& replacement) {
    const auto before = f.pack;
    std::string reason;
    const auto result = openusm::format::replace_pcpack_texture(f.pack.data(), f.pack.size(), 0,
        replacement.data(), replacement.size(), &reason);
    CHECK_TRUE(!result);
    CHECK_TRUE(!reason.empty());
    CHECK_TRUE(before == f.pack);
}
}  // namespace

OPENUSM_TEST(PcPackTexturePatch, edits_explicit_duplicate_row_and_decodes_in_openusm) {
    for (const auto cc : {0x31545844u, 0x33545844u, 0x35545844u}) {
        auto f = fixture(cc);
        const auto original = f.pack;
        auto replacement = green(cc);
        // DDS editors may set conventional caps: never copy these over USM's
        // header. A 0/1 mip declaration also represents the same single level.
        put(replacement, 108, 0x1000); put(replacement, 28, 1);
        const auto patch = openusm::format::replace_pcpack_texture(f.pack.data(), f.pack.size(), 1,
            replacement.data(), replacement.size());
        CHECK_OK(patch, "same-shape edited DDS");
        CHECK_EQ(patch->payload_offset, f.second);
        CHECK_TRUE(std::equal(original.begin(), original.begin() + static_cast<std::ptrdiff_t>(f.second + 128), f.pack.begin()));
        const auto verified = openusm::format::verify_pcpack_texture_patch(original.data(), original.size(),
            f.pack.data(), f.pack.size(), 1);
        CHECK_OK(verified, "outside image interval is byte-identical");
        CHECK_EQ(*verified, std::size_t{2});
        const auto decoded = openusm::format::decode_dds_image(f.pack.data() + f.second, patch->payload_size);
        CHECK_OK(decoded, "edited resource uses the existing USMProject decoder");
        CHECK_EQ(decoded->rgba[0], 0); CHECK_EQ(decoded->rgba[1], 255);
        CHECK_EQ(decoded->rgba[2], 0); CHECK_EQ(decoded->rgba[3], 255);
    }
}

OPENUSM_TEST(PcPackTexturePatch, rejects_mismatched_or_malformed_replacement_before_mutation) {
    auto wrong_dimensions = green(); put(wrong_dimensions, 16, 8);
    rejected_unchanged(fixture(), wrong_dimensions);
    rejected_unchanged(fixture(), green(0x35545844u));
    rejected_unchanged(fixture(), green(0x31545844u, 2));
    auto wrong_mips = green(); put(wrong_mips, 28, 0xFFFFFFFFu);
    rejected_unchanged(fixture(), wrong_mips);
    auto cube = green(); put(cube, 112, 0x200);
    rejected_unchanged(fixture(), cube);
    auto short_image = green(); short_image.pop_back();
    rejected_unchanged(fixture(), short_image);
    auto tail = green(); tail.push_back(0);
    rejected_unchanged(fixture(), tail);
    auto dx10 = green(); put(dx10, 84, 0x30315844);
    rejected_unchanged(fixture(), dx10);
    rejected_unchanged(fixture(), Bytes{});
}

OPENUSM_TEST(PcPackTexturePatch, rejects_aliases_overlaps_and_directory_payloads) {
    auto alias = fixture();
    put(alias.pack, alias.texture_records + 20, static_cast<std::uint32_t>(alias.first - alias.directory_end));
    rejected_unchanged(alias, green());
    auto overlap = fixture();
    put(overlap.pack, overlap.texture_records + 20, static_cast<std::uint32_t>(overlap.first - overlap.directory_end + 128));
    rejected_unchanged(overlap, green());
    auto generic = fixture();
    put(generic.pack, generic.generic_record + 8, static_cast<std::uint32_t>(generic.first - generic.directory_end + 128));
    rejected_unchanged(generic, green());
    // Offset 0 points at directory_end; a valid texture there is allowed, not
    // mistaken for a null pointer. Directory-relative wrap is bounded instead.
    auto outside = fixture(); put(outside.pack, outside.texture_records + 8, 0xFFFFFFFFu);
    rejected_unchanged(outside, green());
    auto empty = fixture(); put(empty.pack, empty.texture_records + 4, 1);
    rejected_unchanged(empty, green());
}

OPENUSM_TEST(PcPackTexturePatch, verifier_detects_header_directory_other_resource_and_trailer_edits) {
    const auto f = fixture();
    for (const auto at : {std::size_t{0}, f.texture_records, f.first, f.second + 128, f.pack.size() - 1}) {
        auto changed = f.pack; changed[at] ^= 1;
        CHECK_TRUE(!openusm::format::verify_pcpack_texture_patch(f.pack.data(), f.pack.size(),
            changed.data(), changed.size(), 0));
    }
    auto shorter = f.pack; shorter.pop_back();
    CHECK_TRUE(!openusm::format::verify_pcpack_texture_patch(f.pack.data(), f.pack.size(),
        shorter.data(), shorter.size(), 0));
    CHECK_TRUE(!openusm::format::inspect_pcpack_texture_patch(f.pack.data(), f.pack.size(), 2));
    const auto noop = openusm::format::verify_pcpack_texture_patch(f.pack.data(), f.pack.size(),
        f.pack.data(), f.pack.size(), 0);
    CHECK_OK(noop, "no-op must report zero, not claim a visible modification");
    CHECK_EQ(*noop, std::size_t{0});
}

OPENUSM_TEST(PcPackTexturePatch, preserves_and_decodes_all_declared_mips) {
    auto f = fixture(0x31545844u, 3);  // 4x4, 2x2, 1x1: three distinct blocks.
    const auto replacement = green(0x31545844u, 3);
    const auto patch = openusm::format::replace_pcpack_texture(f.pack.data(), f.pack.size(), 0,
        replacement.data(), replacement.size());
    CHECK_OK(patch, "full standard mip tail remains supported");
    for (std::uint32_t mip = 0; mip < 3; ++mip) {
        const auto decoded = openusm::format::decode_dds_image(f.pack.data() + f.first, patch->payload_size, mip);
        CHECK_OK(decoded, "each changed mip decodes in USMProject");
        CHECK_EQ(decoded->rgba[1], 255);
    }
}

OPENUSM_TEST(PcPackTexturePatch, allows_only_the_exact_same_name_generic_texture_view) {
    auto f = fixture();
    put(f.pack, f.generic_record, 0x12345678);
    put(f.pack, f.generic_record + 4, 6);
    put(f.pack, f.generic_record + 8, static_cast<std::uint32_t>(f.first - f.directory_end));
    put(f.pack, f.generic_record + 12, 136);
    const auto good = openusm::format::inspect_pcpack_texture_patch(f.pack.data(), f.pack.size(), 0);
    CHECK_OK(good, "generic and TL directories can describe the same texture");
    CHECK_EQ(good->generic_texture_aliases, std::size_t{1});
    auto wrong_type = f; put(wrong_type.pack, wrong_type.generic_record + 4, 8);
    rejected_unchanged(wrong_type, green());
    auto wrong_name = f; put(wrong_name.pack, wrong_name.generic_record, 0x99999999);
    rejected_unchanged(wrong_name, green());
    auto wrong_size = f; put(wrong_size.pack, wrong_size.generic_record + 12, 132);
    rejected_unchanged(wrong_size, green());
    const auto replacement = green();
    const auto original = f.pack;
    CHECK_OK(openusm::format::replace_pcpack_texture(f.pack.data(), f.pack.size(), 0,
        replacement.data(), replacement.size()), "patch the shared bytes once");
    CHECK_OK(openusm::format::verify_pcpack_texture_patch(original.data(), original.size(),
        f.pack.data(), f.pack.size(), 0), "both directory records remain unchanged");
}

namespace {
Bytes larger_green() {
    auto bytes = green();
    bytes.resize(160, 0);
    put(bytes, 12, 8); put(bytes, 16, 8); put(bytes, 20, 32);
    for (std::size_t at = 128; at < bytes.size(); at += 8) {
        bytes[at] = 0xE0; bytes[at + 1] = 0x07;
    }
    put(bytes, 108, 0x1000);  // Editor caps are deliberately not installed.
    return bytes;
}
}

OPENUSM_TEST(PcPackTexturePatch, relocation_preserves_old_bytes_except_explicit_alias_records) {
    auto f = fixture();
    put(f.pack, f.generic_record, 0x12345678); put(f.pack, f.generic_record + 4, 6);
    put(f.pack, f.generic_record + 8, static_cast<std::uint32_t>(f.first - f.directory_end));
    put(f.pack, f.generic_record + 12, 136);
    const auto replacement = larger_green();
    const auto output = openusm::format::relocate_pcpack_texture(f.pack.data(), f.pack.size(), 0,
        replacement.data(), replacement.size());
    CHECK_OK(output, "append larger DDS and redirect both declared views");
    CHECK_EQ(output->size(), std::size_t{4096});
    for (std::size_t i = 0; i < f.pack.size(); ++i) {
        const bool tl_fields = i >= f.texture_records + 4 && i < f.texture_records + 12;
        const bool generic_fields = i >= f.generic_record + 8 && i < f.generic_record + 16;
        if (!tl_fields && !generic_fields) CHECK_EQ((*output)[i], f.pack[i]);
    }
    CHECK_TRUE(std::equal(f.pack.begin() + static_cast<std::ptrdiff_t>(f.first),
        f.pack.begin() + static_cast<std::ptrdiff_t>(f.first + 136),
        output->begin() + static_cast<std::ptrdiff_t>(f.first)));
    const auto index = openusm::format::parse_pcpack_directory(output->data(), output->size());
    CHECK_OK(index, "shared directory parser accepts relocated file");
    CHECK_EQ(index->generic_entries[0].payload_offset, std::uint64_t{2048});
    CHECK_EQ(index->generic_entries[0].payload_size, 160u);
    CHECK_EQ(index->tl_entries[0].payload_offset, std::uint64_t{2048});
    CHECK_EQ(index->tl_entries[0].payload_size, 160u);
    CHECK_EQ(index->tl_entries[1].payload_offset, static_cast<std::uint64_t>(f.second));
    CHECK_EQ((*output)[2048 + 108], 0); // Original caps/reserved word preserved.
    const auto decoded = openusm::format::decode_dds_image(output->data() + 2048, 160);
    CHECK_OK(decoded, "USMProject decodes relocated geometry-sized texture");
    CHECK_EQ(decoded->width, 8u); CHECK_EQ(decoded->height, 8u);
    for (std::size_t pixel = 0; pixel < 64; ++pixel) {
        CHECK_EQ(decoded->rgba[pixel * 4 + 1], 255);
    }
    CHECK_OK(openusm::format::verify_pcpack_texture_relocation(f.pack.data(), f.pack.size(),
        output->data(), output->size(), 0), "exact recomposition matches output");
}

OPENUSM_TEST(PcPackTexturePatch, relocation_verifier_refuses_collateral_edits_and_padding_changes) {
    const auto f = fixture(); const auto replacement = larger_green();
    const auto output = openusm::format::relocate_pcpack_texture(f.pack.data(), f.pack.size(), 0,
        replacement.data(), replacement.size());
    CHECK_OK(output, "valid starting relocation");
    for (const auto at : {std::size_t{0}, f.first + 128, f.texture_records + 12,
                         f.pack.size() + 1, std::size_t{2048 + 108}, output->size() - 1}) {
        auto bad = *output; bad[at] ^= 1;
        CHECK_TRUE(!openusm::format::verify_pcpack_texture_relocation(f.pack.data(), f.pack.size(),
            bad.data(), bad.size(), 0));
    }
    auto shorter = *output; shorter.pop_back();
    CHECK_TRUE(!openusm::format::verify_pcpack_texture_relocation(f.pack.data(), f.pack.size(),
        shorter.data(), shorter.size(), 0));
    const auto wrong_compression = green(0x35545844u);
    CHECK_TRUE(!openusm::format::relocate_pcpack_texture(f.pack.data(), f.pack.size(), 0,
        wrong_compression.data(), wrong_compression.size()));
    const auto wrong_mips = green(0x31545844u, 2);
    CHECK_TRUE(!openusm::format::relocate_pcpack_texture(f.pack.data(), f.pack.size(), 0,
        wrong_mips.data(), wrong_mips.size()));
}

OPENUSM_TEST(PcPackTexturePatch, index_resize_changes_only_matching_standalone_read_size) {
    Bytes bytes(56 + 80, 0);
    put(bytes, 0x1C, 56); put(bytes, 0x20, 80);
    put(bytes, 0x24, 136); put(bytes, 0x2C, 136);
    put(bytes, 56, 0x12345678); put(bytes, 60, 25); put(bytes, 68, 2048);
    const openusm::format::AmalgapakKey key{0x12345678, 25};
    const auto updated = openusm::format::resize_standalone_pack_index(bytes.data(), bytes.size(), key, 2048, 4096);
    CHECK_OK(updated, "same typed key, standalone extent, known old size");
    CHECK_EQ(updated->size(), bytes.size());
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        if (i < 68 || i >= 72) CHECK_EQ((*updated)[i], bytes[i]);
    }
    const auto parsed = openusm::format::parse_amalgapak(updated->data(), updated->size());
    CHECK_OK(parsed, "index keeps every prerequisite/table intact");
    CHECK_EQ(parsed->locations[0].raw_words[3], 4096u);
    CHECK_TRUE(!openusm::format::resize_standalone_pack_index(bytes.data(), bytes.size(), key, 4096, 8192));
    CHECK_TRUE(!openusm::format::resize_standalone_pack_index(bytes.data(), bytes.size(), key, 2048, 4097));
    CHECK_TRUE(!openusm::format::resize_standalone_pack_index(bytes.data(), bytes.size(), key, 2048, 0x80000000u));
    CHECK_TRUE(!openusm::format::resize_standalone_pack_index(bytes.data(), bytes.size(), {0x12345678, 26}, 2048, 4096));
    auto embedded = bytes; put(embedded, 64, 2048);
    CHECK_TRUE(!openusm::format::resize_standalone_pack_index(embedded.data(), embedded.size(), key, 2048, 4096));
    auto skipped = bytes; put(skipped, 56 + 40, 16);
    CHECK_TRUE(!openusm::format::resize_standalone_pack_index(skipped.data(), skipped.size(), key, 2048, 4096));
    auto ambiguous = bytes; ambiguous.resize(216, 0);
    std::copy_n(bytes.data() + 56, 80, ambiguous.data() + 136); put(ambiguous, 0x20, 160);
    CHECK_TRUE(!openusm::format::resize_standalone_pack_index(ambiguous.data(), ambiguous.size(), key, 2048, 4096));
}

OPENUSM_TEST(PcPackTexturePatch, hero_index_growth_reserves_contiguous_partition_capacity) {
    constexpr std::size_t maps = 56 + 80;
    constexpr std::size_t hero_capacity = maps + 0x28;
    constexpr std::size_t locale_capacity = maps + 0x38;
    Bytes bytes(maps + 0x90, 0);
    const std::array<std::uint32_t, 5> versions{14, 589, 301, 585, 277};
    for (std::size_t i = 0; i < versions.size(); ++i) put(bytes, i * 4, versions[i]);
    put(bytes, 0x1C, 56); put(bytes, 0x20, 80);
    put(bytes, 0x24, maps); put(bytes, 0x28, 0x90); put(bytes, 0x34, 8192);
    put(bytes, 56, 0x12345678); put(bytes, 60, 25); put(bytes, 68, 2048);
    put(bytes, hero_capacity - 8, 1); put(bytes, hero_capacity - 4, 1);
    put(bytes, hero_capacity, 4096); put(bytes, hero_capacity + 4, 1);
    put(bytes, locale_capacity - 8, 2); put(bytes, locale_capacity - 4, 1);
    put(bytes, locale_capacity, 4096); put(bytes, locale_capacity + 4, 1);
    const openusm::format::AmalgapakKey key{0x12345678, 25};
    const auto output = openusm::format::resize_standalone_pack_index(bytes.data(), bytes.size(), key, 2048, 6144, true);
    CHECK_OK(output, "grow the hero slot and preserve the following locale partition");
    auto expected = bytes;
    put(expected, 68, 6144); put(expected, hero_capacity, 8192); put(expected, 0x34, 12288);
    CHECK_TRUE(*output == expected);
    put(bytes, hero_capacity + 4, 2);
    CHECK_TRUE(!openusm::format::resize_standalone_pack_index(bytes.data(), bytes.size(), key, 2048, 6144, true));
}

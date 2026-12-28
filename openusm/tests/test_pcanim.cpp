// Synthetic fixtures test the reader and index software only. The separately
// named Corpus case reads explicit TL ANIM_FILE=8 directory rows; compressed
// bytes remain opaque and no fixture is evidence of a retail format rule.
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "core/file_system.h"
#include "format/pcanim.h"
#include "format/pcpack_directory.h"
#include "test_harness.h"

using openusm::Error;
using openusm::format::PcanimBank;
using openusm::format::PcanimClipForm;
using openusm::format::PcanimClipIndex;
using openusm::format::parse_pcanim;

namespace {

constexpr std::size_t kFirstClip = 0x90;
constexpr std::size_t kCharacterSize = 0xD0;

void put32(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint32_t value) {
    for (std::size_t i = 0; i < 4; ++i) {
        bytes.at(offset + i) = static_cast<std::uint8_t>((value >> (i * 8u)) & 0xFFu);
    }
}

std::uint32_t get32(const std::uint8_t* bytes, std::size_t offset) {
    return std::uint32_t{bytes[offset]} |
           (std::uint32_t{bytes[offset + 1]} << 8) |
           (std::uint32_t{bytes[offset + 2]} << 16) |
           (std::uint32_t{bytes[offset + 3]} << 24);
}

void put_name(std::vector<std::uint8_t>& bytes, std::size_t offset,
              std::uint32_t hash, const std::string& text) {
    put32(bytes, offset, hash);
    std::fill_n(bytes.begin() + static_cast<std::ptrdiff_t>(offset + 4), 28, 0);
    std::copy(text.begin(), text.end(),
              bytes.begin() + static_cast<std::ptrdiff_t>(offset + 4));
}

struct ClipFixture {
    std::uint32_t version = 0x10003u;
    std::size_t size = kCharacterSize;
    std::uint32_t hash = 0x11223344u;
    std::string name = "idle";
};

// Hand-specified table geometry: neither the production parser nor an evidence
// generator is used to construct these software fixtures.
std::vector<std::uint8_t> fixture(const std::vector<ClipFixture>& clips = {{}}) {
    std::size_t size = kFirstClip;
    for (const auto& clip : clips) size += clip.size;
    std::vector<std::uint8_t> bytes(size, 0);
    put32(bytes, 0, 0x00010101u);
    put32(bytes, 8, 64);
    put32(bytes, 12, 2);
    put_name(bytes, 0x10, 0x12345678u, "test_bank");
    put32(bytes, 0x30, 1);
    put32(bytes, 0x34, static_cast<std::uint32_t>(kFirstClip));
    put_name(bytes, 0x48, 0x11111111u, "rig_a");
    put_name(bytes, 0x68, 0x22222222u, "rig_b");
    std::size_t cursor = kFirstClip;
    for (std::size_t i = 0; i < clips.size(); ++i) {
        const auto& clip = clips[i];
        put32(bytes, cursor, 0xA0B0C0D0u);
        put32(bytes, cursor + 4, i + 1 == clips.size() ? 0u
            : static_cast<std::uint32_t>(clip.size));
        put_name(bytes, cursor + 8, clip.hash, clip.name);
        put32(bytes, cursor + 0x28, 1);
        put32(bytes, cursor + 0x2C, clip.version);
        put32(bytes, cursor + 0x30, 0xABCDEF12u);
        put32(bytes, cursor + 0x38, 0x3FC00000u);  // binary32 1.5
        if (clip.version == 0x10003u) {
            put32(bytes, cursor + 0x40, 0x58);
            put32(bytes, cursor + 0x44, 0x60);
            put32(bytes, cursor + 0x48, 0x90);
            put32(bytes, cursor + 0x60, 3);
            put32(bytes, cursor + 0x64, 0x39);
            put32(bytes, cursor + 0x68, 0x15);
            put32(bytes, cursor + 0x6C, 0x15);  // alias, serialized out of order
            put32(bytes, cursor + 0x90, 2);
            put32(bytes, cursor + 0x94, 0x0D);
            put32(bytes, cursor + 0x98, 0x1B);
        }
        cursor += clip.size;
    }
    return bytes;
}

bool contains(std::size_t size, std::size_t offset, std::size_t length) {
    return offset <= size && length <= size - offset;
}

bool same_name(const openusm::format::PcanimName& name,
               const std::uint8_t* bytes, std::size_t offset) {
    return name.hash == get32(bytes, offset) &&
        std::equal(name.raw_text.begin(), name.raw_text.end(), bytes + offset + 4);
}

}  // namespace

OPENUSM_TEST(PcanimSynthetic, exact_ranges_and_metadata_survive_unaligned_input) {
    auto source = fixture({{}, {0x10003u, 0xD3, 0x55667788u, "walk"}});
    // Input address alignment is independent of serialized offset alignment.
    std::vector<std::uint8_t> unaligned(source.size() + 1, 0xEE);
    std::copy(source.begin(), source.end(), unaligned.begin() + 1);
    auto parsed = parse_pcanim(unaligned.data() + 1, source.size());
    CHECK_OK(parsed, "an unaligned input base must be readable");
    CHECK_EQ(parsed->payload_size, source.size());
    CHECK_EQ(parsed->skeletons.size(), std::size_t{2});
    CHECK_EQ(parsed->clips.size(), std::size_t{2});
    CHECK_EQ(parsed->name.text(), "test_bank");
    CHECK_EQ(parsed->skeletons[1].text(), "rig_b");
    CHECK_EQ(parsed->clips[0].range.offset, std::size_t{0x90});
    CHECK_EQ(parsed->clips[0].range.size, std::size_t{0xD0});
    CHECK_EQ(parsed->clips[0].next_relative, 0xD0u);
    CHECK_EQ(parsed->clips[1].range.offset, std::size_t{0x160});
    CHECK_EQ(parsed->clips[1].range.size, std::size_t{0xD3});
    CHECK_EQ(parsed->clips[1].next_relative, 0u);
    CHECK_EQ(parsed->clips[1].opaque_payload.offset, std::size_t{0x1A0});
    CHECK_EQ(parsed->clips[1].opaque_payload.size, std::size_t{0x93});
    CHECK_EQ(parsed->clips[1].skeleton_index, 1u);
    CHECK_EQ(parsed->clips[1].duration, 1.5f);
    CHECK_EQ(parsed->clips[1].header_words[0], 0xA0B0C0D0u);
    CHECK_EQ(parsed->clips[1].header_words[12], 0xABCDEF12u);
    // The last component's conservative bound includes the exact trailing
    // three bytes supplied by the selected TL payload, without rounding.
    CHECK_EQ(parsed->clips[1].directories[1].components[1].bounds.offset,
             std::size_t{0x20B});
    CHECK_EQ(parsed->clips[1].directories[1].components[1].bounds.size,
             std::size_t{0x28});
}

OPENUSM_TEST(PcanimSynthetic, aliases_and_serialized_order_have_strictly_greater_bounds) {
    const auto bytes = fixture();
    const auto parsed = parse_pcanim(bytes.data(), bytes.size());
    CHECK_OK(parsed, "unsorted starts, aliases and non-word-aligned starts are legal");
    const auto& clip = parsed->clips[0];
    const auto& animation = clip.directories[0];
    CHECK_EQ(animation.relative_offset, 0x60u);
    CHECK_EQ(animation.table.offset, std::size_t{0xF0});
    CHECK_EQ(animation.table.size, std::size_t{16});
    CHECK_EQ(animation.components.size(), std::size_t{3});
    CHECK_EQ(animation.components[0].relative_offset, 0x39u);
    CHECK_EQ(animation.components[1].relative_offset, 0x15u);
    CHECK_EQ(animation.components[2].relative_offset, 0x15u);
    CHECK_EQ(animation.components[0].address_rank, std::size_t{2});
    CHECK_EQ(animation.components[1].address_rank, std::size_t{0});
    CHECK_EQ(animation.components[2].address_rank, std::size_t{0});
    CHECK_EQ(animation.components[0].bounds.offset, std::size_t{0x129});
    CHECK_EQ(animation.components[0].bounds.size, std::size_t{0x37});
    CHECK_EQ(animation.components[1].bounds.offset, std::size_t{0x105});
    CHECK_EQ(animation.components[1].bounds.size, std::size_t{0x24});
    CHECK_EQ(animation.components[2].bounds.offset, std::size_t{0x105});
    CHECK_EQ(animation.components[2].bounds.size, std::size_t{0x24});
    const auto& pose = clip.directories[1];
    CHECK_EQ(pose.table.offset, std::size_t{0x120});
    CHECK_EQ(pose.components[0].bounds.offset, std::size_t{0x12D});
    CHECK_EQ(pose.components[0].bounds.size, std::size_t{0x0E});
    CHECK_EQ(pose.components[1].bounds.offset, std::size_t{0x13B});
    CHECK_EQ(pose.components[1].bounds.size, std::size_t{0x25});
    // Animation's final upper bound extends across pose starts. These are
    // independent directory bounds, not disjoint codec payload partitions.
    CHECK_TRUE(animation.components[0].bounds.offset < pose.components[0].bounds.offset);
    CHECK_TRUE(animation.components[0].bounds.size > pose.components[0].bounds.size);
}

OPENUSM_TEST(PcanimSynthetic, empty_directories_keep_their_count_words) {
    auto bytes = fixture();
    put32(bytes, kFirstClip + 0x60, 0);
    put32(bytes, kFirstClip + 0x90, 0);
    put32(bytes, kFirstClip + 0x50, 0xffffffffu);
    const auto parsed = parse_pcanim(bytes.data(), bytes.size());
    CHECK_OK(parsed, "zero components do not invalidate a populated skeleton table");
    CHECK_EQ(parsed->clips[0].directories[0].table.size, std::size_t{4});
    CHECK_EQ(parsed->clips[0].directories[1].table.size, std::size_t{4});
    CHECK_TRUE(parsed->clips[0].directories[0].components.empty());
    CHECK_TRUE(parsed->clips[0].directories[1].components.empty());
    CHECK_EQ(parsed->clips[0].frame_count, 0xffffffffu);
    CHECK_TRUE(parsed->clips[0].has_no_pose_samples());
    put32(bytes, kFirstClip + 0x50, 1);
    const auto counted = parse_pcanim(bytes.data(), bytes.size());
    CHECK_OK(counted, "empty directories and an ordinary frame count");
    CHECK_FALSE(counted->clips[0].has_no_pose_samples());
}

OPENUSM_TEST(PcanimSynthetic, generic_and_pedestrian_expose_only_common_prefix_and_opaque_bytes) {
    auto bytes = fixture({{0x10200u, 0x90, 9, "generic"},
                          {0x500u, 0x70, 10, "pedestrian"}});
    // Impossible-looking version-specific values must remain opaque here.
    // In particular these are not character-directory offsets or grammars.
    std::fill(bytes.begin() + static_cast<std::ptrdiff_t>(kFirstClip + 0x40),
              bytes.begin() + static_cast<std::ptrdiff_t>(kFirstClip + 0x90), 0xFF);
    std::fill(bytes.begin() + static_cast<std::ptrdiff_t>(kFirstClip + 0x90 + 0x40),
              bytes.end(), 0xFF);
    put32(bytes, kFirstClip + 0x44, 12);
    put32(bytes, kFirstClip + 0x90 + 0x60, 36);
    const auto parsed = parse_pcanim(bytes.data(), bytes.size());
    CHECK_OK(parsed, "generic/pedestrian block grammars are outside this parser");
    CHECK_EQ(parsed->clips.size(), std::size_t{2});
    CHECK_EQ(parsed->clips[0].form, PcanimClipForm::kGeneric);
    CHECK_EQ(parsed->clips[1].form, PcanimClipForm::kPedestrian);
    CHECK_EQ(parsed->clips[0].frame_count, 12u);
    CHECK_EQ(parsed->clips[1].frame_count, 36u);
    CHECK_EQ(parsed->clips[0].opaque_payload.offset, std::size_t{0xD0});
    CHECK_EQ(parsed->clips[0].opaque_payload.size, std::size_t{0x50});
    CHECK_EQ(parsed->clips[1].opaque_payload.offset, std::size_t{0x160});
    CHECK_EQ(parsed->clips[1].opaque_payload.size, std::size_t{0x30});
    for (const auto& clip : parsed->clips) {
        CHECK_EQ(clip.flags_relative_offset, 0u);
        for (const auto& directory : clip.directories) {
            CHECK_EQ(directory.table.size, std::size_t{0});
            CHECK_TRUE(directory.components.empty());
        }
    }
}

OPENUSM_TEST(PcanimSynthetic, names_preserve_raw_tails_and_allow_independent_hashes) {
    auto bytes = fixture({{0x10003u, kCharacterSize, 7, "abcdefghijklmnopqrstuvwxyz!"}});
    // Bytes after the first NUL are metadata too, even if not printable text.
    bytes[0x10 + 4 + 10] = 0xFE;
    bytes[0x48 + 4 + 6] = 0xFF;
    const auto parsed = parse_pcanim(bytes.data(), bytes.size());
    CHECK_OK(parsed, "27 printable characters plus NUL and arbitrary post-NUL tails");
    CHECK_EQ(parsed->name.text(), "test_bank");
    CHECK_EQ(parsed->name.raw_text[10], 0xFEu);
    CHECK_EQ(parsed->skeletons[0].text(), "rig_a");
    CHECK_EQ(parsed->skeletons[0].raw_text[6], 0xFFu);
    CHECK_EQ(parsed->clips[0].name.text(), "abcdefghijklmnopqrstuvwxyz!");
    CHECK_EQ(parsed->clips[0].name.raw_text[27], 0u);
    CHECK_EQ(parsed->clips[0].name.hash, 7u);
}

OPENUSM_TEST(PcanimSynthetic, metadata_owns_names_after_buffer_destruction_and_bank_move) {
    PcanimBank retained;
    {
        auto bytes = fixture();
        auto parsed = parse_pcanim(bytes.data(), bytes.size());
        CHECK_OK(parsed, "fixture parses before destruction");
        PcanimBank moved(std::move(*parsed));
        std::fill(bytes.begin(), bytes.end(), 0xFF);
        retained = std::move(moved);
    }
    CHECK_EQ(retained.name.text(), "test_bank");
    CHECK_EQ(retained.skeletons[0].text(), "rig_a");
    CHECK_EQ(retained.clips[0].name.text(), "idle");
    CHECK_EQ(retained.clips[0].directories[0].components[1].bounds.offset,
             std::size_t{0x105});
}

OPENUSM_TEST(PcanimSynthetic, clip_index_preserves_every_match_and_owns_its_snapshot) {
    PcanimClipIndex index;
    {
        auto bytes = fixture({{0x10003u, kCharacterSize, 11, "same"},
                              {0x10003u, kCharacterSize, 22, "other"},
                              {0x10003u, kCharacterSize, 11, "same"},
                              {0x10003u, kCharacterSize, 11, "other"}});
        auto parsed = parse_pcanim(bytes.data(), bytes.size());
        CHECK_OK(parsed, "duplicate clip identities survive parsing");
        CHECK_EQ(parsed->clips.size(), std::size_t{4});
        index = PcanimClipIndex(*parsed);
        // A snapshot owns its keys, and survives bank mutation and destruction.
        parsed->clips[0].name.hash = 99;
        parsed->clips[0].name.raw_text.fill('X');
        parsed->clips.clear();
        std::fill(bytes.begin(), bytes.end(), 0);
    }
    const PcanimClipIndex::Matches hash11{0, 2, 3};
    const PcanimClipIndex::Matches hash22{1};
    const PcanimClipIndex::Matches same{0, 2};
    const PcanimClipIndex::Matches other{1, 3};
    CHECK_TRUE(index.by_hash(11) == hash11);
    CHECK_TRUE(index.by_hash(22) == hash22);
    CHECK_TRUE(index.by_name("same") == same);
    CHECK_TRUE(index.by_name("other") == other);
    CHECK_TRUE(index.by_name("SAME").empty());
    CHECK_TRUE(index.by_name("missing").empty());
    CHECK_TRUE(index.by_hash(0).empty());
    CHECK_TRUE(index.by_hash(99).empty());
    const PcanimClipIndex empty;
    CHECK_TRUE(empty.by_hash(11).empty());
    CHECK_TRUE(empty.by_name("same").empty());
}

OPENUSM_TEST(PcanimSynthetic, rejects_null_truncation_bad_magic_and_rebased_banks) {
    auto bytes = fixture();
    CHECK_ERR(parse_pcanim(nullptr, 0), Error::ReadFailed, "null input");
    CHECK_ERR(parse_pcanim(bytes.data(), 0x6F), Error::TruncatedInput, "short bank header");
    CHECK_ERR(parse_pcanim(bytes.data(), kFirstClip + 0x3F), Error::TruncatedInput,
              "incomplete first clip header");
    CHECK_ERR(parse_pcanim(bytes.data(), std::size_t{512} * 1024 * 1024 + 1),
              Error::FileTooLarge, "resource limit rejects before reading the small fixture");
    put32(bytes, 0, 0xDEADBEEFu);
    CHECK_ERR(parse_pcanim(bytes.data(), bytes.size()), Error::BadMagic, "wrong bank magic");
    bytes = fixture();
    put32(bytes, 4, 8);
    CHECK_ERR(parse_pcanim(bytes.data(), bytes.size()), Error::ValidationFailed,
              "rebased memory images are not pristine payloads");
}

OPENUSM_TEST(PcanimSynthetic, skeleton_controls_exclude_camera_like_empty_tables) {
    auto bytes = fixture();
    put32(bytes, 8, 0);
    put32(bytes, 12, 0);
    CHECK_ERR(parse_pcanim(bytes.data(), bytes.size()), Error::ValidationFailed,
              "a camera-like zero-skeleton image is not a bank");
    bytes = fixture();
    put32(bytes, 0x68, 0x11111111u);
    CHECK_ERR(parse_pcanim(bytes.data(), bytes.size()), Error::ValidationFailed,
              "duplicate skeleton hashes are rejected, unlike clip hashes");
    bytes = fixture();
    put32(bytes, 8, 32);
    CHECK_ERR(parse_pcanim(bytes.data(), bytes.size()), Error::ValidationFailed,
              "skeleton count and byte length must agree");
    bytes = fixture();
    put32(bytes, 8, 129 * 32);
    put32(bytes, 12, 129);
    CHECK_ERR(parse_pcanim(bytes.data(), bytes.size()), Error::ValidationFailed,
              "reader skeleton-count limit");
    bytes = fixture();
    put32(bytes, kFirstClip + 0x28, 2);
    CHECK_ERR(parse_pcanim(bytes.data(), bytes.size()), Error::ValidationFailed,
              "clip skeleton index is bounded by populated names");
}

OPENUSM_TEST(PcanimSynthetic, first_clip_has_one_exact_boundary_after_skeleton_names) {
    auto bytes = fixture();
    for (const std::uint32_t first : {0x80u, 0x94u, 0xA0u, 0xFFFFFFF0u}) {
        put32(bytes, 0x34, first);
        CHECK_ERR(parse_pcanim(bytes.data(), bytes.size()), Error::ValidationFailed,
                  "first clip is the aligned endpoint of the skeleton table");
    }
}

OPENUSM_TEST(PcanimSynthetic, rejects_invalid_name_prefixes_without_inspecting_post_nul_tails) {
    for (const std::size_t offset : {std::size_t{0x10}, std::size_t{0x48},
                                     kFirstClip + 8}) {
        auto bytes = fixture();
        put32(bytes, offset, 0);
        CHECK_ERR(parse_pcanim(bytes.data(), bytes.size()), Error::ValidationFailed,
                  "zero name hash");
        bytes = fixture();
        bytes[offset + 4] = 0;
        CHECK_ERR(parse_pcanim(bytes.data(), bytes.size()), Error::ValidationFailed,
                  "empty text");
        bytes = fixture();
        bytes[offset + 4] = 0x1F;
        CHECK_ERR(parse_pcanim(bytes.data(), bytes.size()), Error::ValidationFailed,
                  "nonprintable text before terminator");
        bytes = fixture();
        std::fill_n(bytes.begin() + static_cast<std::ptrdiff_t>(offset + 4), 28, 'A');
        CHECK_ERR(parse_pcanim(bytes.data(), bytes.size()), Error::ValidationFailed,
                  "28 printable bytes still require a terminator");
    }
}

OPENUSM_TEST(PcanimSynthetic, next_links_are_checked_before_i686_addition_can_wrap) {
    auto bytes = fixture();
    put32(bytes, kFirstClip + 4, 0x20);
    CHECK_ERR(parse_pcanim(bytes.data(), bytes.size()), Error::ValidationFailed,
              "a link cannot overlap the common header");
    put32(bytes, kFirstClip + 4, 0xD1);
    CHECK_ERR(parse_pcanim(bytes.data(), bytes.size()), Error::MisalignedOffset,
              "next clip start must retain serialized alignment");
    put32(bytes, kFirstClip + 4, 0xD0);
    CHECK_ERR(parse_pcanim(bytes.data(), bytes.size()), Error::OffsetOutOfRange,
              "a next link needs another complete common header, not only an endpoint");
    // This u32 offset plus the real nonzero cursor wraps on i686. The supplied
    // buffer size remains real and representable on both architectures.
    put32(bytes, kFirstClip + 4, 0xFFFFFFF0u);
    CHECK_ERR(parse_pcanim(bytes.data(), bytes.size()), Error::OffsetOutOfRange,
              "subtraction bounds reject a wrapping next offset");
}

OPENUSM_TEST(PcanimSynthetic, zero_next_uses_the_supplied_end_without_inventing_a_clip_count) {
    auto bytes = fixture({{}, {}});
    put32(bytes, kFirstClip + 4, 0);
    const auto parsed = parse_pcanim(bytes.data(), bytes.size());
    CHECK_OK(parsed, "the bank has no independent clip count or total-size word");
    CHECK_EQ(parsed->clips.size(), std::size_t{1});
    CHECK_EQ(parsed->clips[0].range.size, std::size_t{0x1A0});
    // A larger input cannot be distinguished from a larger final opaque span.
    // This pins why callers must supply the exact selected TL payload size.
    CHECK_EQ(parsed->clips[0].directories[1].components[1].bounds.size,
             std::size_t{0xF5});
}

OPENUSM_TEST(PcanimSynthetic, version_minima_and_duration_failures_are_explicit) {
    for (const auto& item : std::array<std::pair<std::uint32_t, std::size_t>, 3>{{
             {0x10003u, 0x57}, {0x10200u, 0x83}, {0x500u, 0x6F}}}) {
        auto bytes = fixture({{item.first, 0xD0, 7, "short"}});
        CHECK_ERR(parse_pcanim(bytes.data(), kFirstClip + item.second), Error::TruncatedInput,
                  "observed version's minimum prefix is required");
    }
    auto bytes = fixture();
    put32(bytes, kFirstClip + 0x2C, 0x10002);
    CHECK_ERR(parse_pcanim(bytes.data(), bytes.size()), Error::BadVersion,
              "source-only version is not silently accepted as measured corpus support");
    for (const std::uint32_t version : {0u, 0xDEADBEEFu}) {
        put32(bytes, kFirstClip + 0x2C, version);
        CHECK_ERR(parse_pcanim(bytes.data(), bytes.size()), Error::BadVersion,
                  "unknown version");
    }
    bytes = fixture();
    for (const std::uint32_t duration : {0u, 0xBF800000u, 0x7F800000u, 0x7FC00000u}) {
        put32(bytes, kFirstClip + 0x38, duration);
        CHECK_ERR(parse_pcanim(bytes.data(), bytes.size()), Error::ValidationFailed,
                  "duration must be finite and positive");
    }
}

OPENUSM_TEST(PcanimSynthetic, character_flags_offsets_are_metadata_with_checked_bounds) {
    for (const std::uint32_t flags : {0x54u, 0x64u, 0xD0u, 0xFFFFFFFCu}) {
        auto bytes = fixture();
        put32(bytes, kFirstClip + 0x40, flags);
        CHECK_ERR(parse_pcanim(bytes.data(), bytes.size()), Error::OffsetOutOfRange,
                  "flags must be in payload and no later than animation directory");
    }
    auto bytes = fixture();
    put32(bytes, kFirstClip + 0x40, 0x5A);
    CHECK_ERR(parse_pcanim(bytes.data(), bytes.size()), Error::MisalignedOffset,
              "flags offset alignment");
}

OPENUSM_TEST(PcanimSynthetic, directory_tables_and_components_are_bounded_without_word_alignment) {
    for (const std::size_t field : {std::size_t{0x44}, std::size_t{0x48}}) {
        auto bytes = fixture();
        put32(bytes, kFirstClip + field, 0x54);
        CHECK_ERR(parse_pcanim(bytes.data(), bytes.size()), Error::OffsetOutOfRange,
                  "directory begins after the character prefix");
        bytes = fixture();
        put32(bytes, kFirstClip + field, 0x62);
        CHECK_ERR(parse_pcanim(bytes.data(), bytes.size()), Error::MisalignedOffset,
                  "directory table alignment, independently of component start alignment");
        for (const std::uint32_t relative : {0xD0u, 0xFFFFFFFCu}) {
            bytes = fixture();
            put32(bytes, kFirstClip + field, relative);
            CHECK_ERR(parse_pcanim(bytes.data(), bytes.size()), Error::TruncatedInput,
                      "directory count word must fit, even for wrapping offsets on i686");
        }
    }
    auto bytes = fixture();
    put32(bytes, kFirstClip + 0x60, 4097);
    CHECK_ERR(parse_pcanim(bytes.data(), bytes.size()), Error::BadSize,
              "reader directory-count limit is 4096");
    put32(bytes, kFirstClip + 0x60, 4096);
    CHECK_ERR(parse_pcanim(bytes.data(), bytes.size()), Error::TruncatedInput,
              "an admitted count still needs its entire offset table");
    bytes = fixture();
    put32(bytes, kFirstClip + 0x44, 0xCC);
    put32(bytes, kFirstClip + 0xCC, 2);
    CHECK_ERR(parse_pcanim(bytes.data(), bytes.size()), Error::TruncatedInput,
              "a count word alone does not admit a truncated table");
    for (const std::uint32_t component : {0u, 0x0Fu, 0x70u, 0xFFFFFFFFu}) {
        bytes = fixture();
        put32(bytes, kFirstClip + 0x64, component);
        CHECK_ERR(parse_pcanim(bytes.data(), bytes.size()), Error::OffsetOutOfRange,
                  "component cannot start inside its table or at/after clip end");
    }
}

OPENUSM_TEST(PcanimCorpus, vector_selected_banks_preserve_population_and_stay_in_payloads) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (root == nullptr || *root == '\0') {
        SKIP_AT("OPENUSM_CORPUS is not set; no retail PCANIM evidence was exercised");
    }
    std::size_t packs = 0, parsed_packs = 0, rows = 0, zero_rows = 0, banks = 0;
    std::size_t clips = 0, character = 0, generic = 0, pedestrian = 0, no_pose = 0;
    std::size_t directories = 0, components = 0, recovered = 0;
    std::size_t read_errors = 0, pack_errors = 0, bank_errors = 0;
    std::size_t bounds_errors = 0, metadata_errors = 0, index_errors = 0;
    std::string first_error;
    const auto files = openusm::fs::list_directory(root);
    if (!files) {
        std::printf("PCANIM TL8 corpus: packs=0 parsed_packs=0 rows=0 zero_rows=0 banks=0 "
                    "clips=0 character=0 generic=0 pedestrian=0 directories=0 components=0 "
                    "recovered=0 read_errors=1 pack_errors=0 bank_errors=0 bounds_errors=0 "
                    "metadata_errors=0 index_errors=0 (enumeration failed)\n");
        CHECK_OK(files, "explicit corpus directory must enumerate");
    }
    for (const auto& file : *files) {
        if (file.is_directory || openusm::fs::extension_of(file.path) != ".PCPACK") continue;
        ++packs;
        const auto image = openusm::fs::read_file(file.path);
        if (!image) { ++read_errors; continue; }
        const auto directory = openusm::format::parse_pcpack_directory(image->data(), image->size());
        if (!directory) { ++pack_errors; continue; }
        ++parsed_packs;
        for (const auto& row : directory->tl_entries) {
            if (row.tl_type != 8) continue;
            ++rows;
            if (row.payload_size == 0) { ++zero_rows; continue; }
            if (row.payload_offset > image->size() ||
                row.payload_size > std::uint64_t{image->size()} - row.payload_offset) {
                ++bounds_errors;
                continue;
            }
            const std::size_t size = row.payload_size;
            const auto* payload = image->data() + static_cast<std::size_t>(row.payload_offset);
            const auto bank = parse_pcanim(payload, size);
            if (!bank) {
                ++bank_errors;
                if (first_error.empty()) {
                    first_error = file.path + " TL8 row " + std::to_string(row.vector_index) +
                        ": " + openusm::to_string(bank.error());
                }
                continue;
            }
            ++banks;
            clips += bank->clips.size();
            if (bank->payload_size != size || !same_name(bank->name, payload, 0x10)) {
                ++metadata_errors;
            }
            for (std::size_t i = 0; i < bank->skeletons.size(); ++i) {
                if (!same_name(bank->skeletons[i], payload, 0x48 + i * 32)) ++metadata_errors;
            }
            std::map<std::uint32_t, PcanimClipIndex::Matches> hashes;
            std::map<std::string, PcanimClipIndex::Matches> names;
            std::size_t expected_start = get32(payload, 0x34);
            for (std::size_t i = 0; i < bank->clips.size(); ++i) {
                const auto& clip = bank->clips[i];
                hashes[clip.name.hash].push_back(i);
                names[std::string(clip.name.text())].push_back(i);
                if (!contains(size, clip.range.offset, clip.range.size) ||
                    !contains(size, clip.opaque_payload.offset, clip.opaque_payload.size) ||
                    clip.range.size < 0x40) {
                    ++bounds_errors;
                    continue;
                }
                const std::size_t start = clip.range.offset;
                const std::size_t end = start + clip.range.size;
                if (start != expected_start || !same_name(clip.name, payload, start + 8) ||
                    clip.opaque_payload.offset != start + 0x40 ||
                    clip.opaque_payload.size != clip.range.size - 0x40 ||
                    clip.next_relative != get32(payload, start + 4) ||
                    clip.version != get32(payload, start + 0x2C) ||
                    clip.skeleton_index != get32(payload, start + 0x28)) ++metadata_errors;
                expected_start = end;
                if (i + 1 == bank->clips.size()) {
                    if (end != size || clip.next_relative != 0) ++bounds_errors;
                } else if (clip.next_relative != clip.range.size) {
                    ++bounds_errors;
                }
                switch (clip.form) {
                case PcanimClipForm::kCharacter: ++character; break;
                case PcanimClipForm::kGeneric: ++generic; break;
                case PcanimClipForm::kPedestrian: ++pedestrian; break;
                }
                if (clip.has_no_pose_samples()) {
                    ++no_pose;
                    if (clip.name.text() != "gss_webblindloop" ||
                        bank->skeletons[clip.skeleton_index].text() != "gang_ss") ++metadata_errors;
                }
                for (const auto& table : clip.directories) {
                    if (clip.form != PcanimClipForm::kCharacter) {
                        if (table.table.size != 0 || !table.components.empty()) ++metadata_errors;
                        continue;
                    }
                    ++directories;
                    components += table.components.size();
                    if (table.table.offset < start || table.table.offset > end ||
                        table.table.size > end - table.table.offset || table.table.size < 4) {
                        ++bounds_errors;
                        continue;
                    }
                    if (table.table.offset != start + table.relative_offset ||
                        table.components.size() != get32(payload, table.table.offset) ||
                        table.table.size != (table.components.size() + 1) * 4) ++metadata_errors;
                    for (std::size_t j = 0; j < table.components.size(); ++j) {
                        const auto& component = table.components[j];
                        if (component.bounds.offset < table.table.offset + table.table.size ||
                            component.bounds.offset >= end || component.bounds.size == 0 ||
                            component.bounds.size > end - component.bounds.offset) ++bounds_errors;
                        if (component.relative_offset != get32(payload, table.table.offset + 4 + j * 4) ||
                            component.bounds.offset != table.table.offset + component.relative_offset) {
                            ++metadata_errors;
                        }
                    }
                }
            }
            const PcanimClipIndex index(*bank);
            for (const auto& pair : hashes) {
                const auto& found = index.by_hash(pair.first);
                if (found != pair.second) ++index_errors;
                recovered += found.size();
            }
            for (const auto& pair : names) {
                if (index.by_name(pair.first) != pair.second) ++index_errors;
            }
        }
    }
    // Every stage's denominator and failures are printed before assertions.
    // TL8 selection is vector-derived, without a signature prefilter or scan.
    std::printf("PCANIM TL8 corpus: packs=%zu parsed_packs=%zu rows=%zu zero_rows=%zu banks=%zu "
                "clips=%zu character=%zu generic=%zu pedestrian=%zu directories=%zu components=%zu "
                "recovered=%zu read_errors=%zu pack_errors=%zu bank_errors=%zu bounds_errors=%zu "
                "metadata_errors=%zu index_errors=%zu\n", packs, parsed_packs, rows, zero_rows,
                banks, clips, character, generic, pedestrian, directories, components, recovered,
                read_errors, pack_errors, bank_errors, bounds_errors, metadata_errors, index_errors);
    if (!first_error.empty()) std::printf("PCANIM first parse failure: %s\n", first_error.c_str());
    CHECK_EQ(packs, std::size_t{618});
    CHECK_EQ(parsed_packs, packs);
    CHECK_EQ(read_errors, std::size_t{0});
    CHECK_EQ(pack_errors, std::size_t{0});
    CHECK_EQ(bank_errors, std::size_t{0});
    CHECK_EQ(bounds_errors, std::size_t{0});
    CHECK_EQ(metadata_errors, std::size_t{0});
    CHECK_EQ(index_errors, std::size_t{0});
    CHECK_EQ(rows, std::size_t{188});
    CHECK_EQ(zero_rows, std::size_t{0});
    CHECK_EQ(banks, std::size_t{188});
    CHECK_EQ(rows - zero_rows, banks);
    CHECK_EQ(clips, std::size_t{10997});
    CHECK_EQ(character, std::size_t{10546});
    CHECK_EQ(generic, std::size_t{418});
    CHECK_EQ(pedestrian, std::size_t{33});
    CHECK_EQ(no_pose, std::size_t{17});
    CHECK_EQ(directories, character * 2);
    CHECK_EQ(components, std::size_t{124512});
    CHECK_EQ(recovered, clips);
}

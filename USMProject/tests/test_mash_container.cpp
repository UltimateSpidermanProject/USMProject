// ---------------------------------------------------------------------------
// Byte-level tests for MashContainer.
//
// Every expectation here is derived from the retail definition, not from a
// previously observed value, so a behaviour change shows up as a test failure
// rather than as a silently-re-baselined number.
//
// UNPARSED is not UNSUPPORTED: the payload bytes are preserved exactly and
// are reachable through payload() / slice() so a future decoder can consume
// them without reparsing. UNKNOWN is not INVALID: unknown header bits are
// accepted and reported, never silently discarded.
// ---------------------------------------------------------------------------
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "core/byte_reader.h"
#include "core/file_system.h"
#include "format/mash_container.h"
#include "format/resource_pack.h"
#include "test_harness.h"

using namespace openusm;
using openusm::mash::GenericMashHeader;
using openusm::mash::MashContainer;
using openusm::mash::kGenericMashHeaderSize;
using openusm::mash::kFlagInUse;
using openusm::mash::kFlagClassed;
using openusm::format::kDirectoryOffset;

namespace {

// Independent transcription of the retail formula, deliberately written out
// longhand instead of reusing the production expression.
std::uint32_t retail_safety_key(std::uint32_t field_8, std::uint32_t field_4,
                                 std::uint16_t class_id,
                                 std::uint16_t field_E) {
    const std::uint32_t mixed =
        field_8 + 0x7BADBA5Du - (field_4 & 0x0FFFFFFFu) +
        static_cast<std::uint32_t>(class_id) +
        static_cast<std::uint32_t>(field_E);
    return (mixed & 0x0FFFFFFFu) | 0x70000000u;
}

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

// Deterministic ramp pattern so exact byte preservation is checkable.
std::uint8_t ramp_at(std::size_t rel) {
    return static_cast<std::uint8_t>((rel * 7 + 0x31) & 0xFF);
}

std::uint32_t ramp_word(std::size_t base) {
    std::uint32_t w = 0;
    w |= static_cast<std::uint32_t>(ramp_at(base + 0));
    w |= static_cast<std::uint32_t>(ramp_at(base + 1)) << 8;
    w |= static_cast<std::uint32_t>(ramp_at(base + 2)) << 16;
    w |= static_cast<std::uint32_t>(ramp_at(base + 3)) << 24;
    return w;
}

struct ImageSpec {
    std::size_t image_size = 0;
    std::size_t header_offset = 0;
    std::size_t payload_len = 0;
    bool has_field_8 = false;
    std::uint32_t field_8 = 0;
    bool key_ok = true;
    std::uint32_t field_4 = 0;
    std::uint16_t class_id = 0;
    std::uint16_t field_E = 0;
};

// A well-formed image: header at header_offset, payload_len bytes of ramp,
// then tail bytes of 0xA1 fill.
ImageSpec good_spec(std::size_t payload_len, std::size_t header_offset,
                    std::size_t tail, bool key_ok = true) {
    ImageSpec spec;
    spec.image_size =
        header_offset + kGenericMashHeaderSize + payload_len + tail;
    spec.header_offset = header_offset;
    spec.payload_len = payload_len;
    spec.has_field_8 = false;
    spec.field_8 =
        static_cast<std::uint32_t>(kGenericMashHeaderSize + payload_len);
    spec.key_ok = key_ok;
    spec.field_4 = 0;
    spec.class_id = 0;
    spec.field_E = 0;
    return spec;
}

// An image with an explicit field_8 override (for extent / negative-size
// tests). header_offset is always 0.
ImageSpec override_spec(std::size_t image_size, std::uint32_t field_8,
                        bool key_ok) {
    ImageSpec spec;
    spec.image_size = image_size;
    spec.header_offset = 0;
    spec.has_field_8 = true;
    spec.field_8 = field_8;
    spec.key_ok = key_ok;
    spec.field_4 = 0;
    spec.class_id = 0;
    spec.field_E = 0;
    if (field_8 >= kGenericMashHeaderSize) {
        spec.payload_len = field_8 - kGenericMashHeaderSize;
    } else {
        spec.payload_len = 0;
    }
    return spec;
}

std::vector<std::uint8_t> make_image(const ImageSpec& spec) {
    std::vector<std::uint8_t> img(spec.image_size, 0xA1);
    const std::size_t hdr_end = spec.header_offset + kGenericMashHeaderSize;
    if (hdr_end <= spec.image_size) {
        std::uint32_t key = retail_safety_key(
            spec.field_8, spec.field_4, spec.class_id, spec.field_E);
        if (!spec.key_ok) key ^= 1u;
        put_u32(img, spec.header_offset + 0x00, key);
        put_u32(img, spec.header_offset + 0x04, spec.field_4);
        put_u32(img, spec.header_offset + 0x08, spec.field_8);
        put_u16(img, spec.header_offset + 0x0C, spec.class_id);
        put_u16(img, spec.header_offset + 0x0E, spec.field_E);
        const std::size_t room = spec.image_size - hdr_end;
        const std::size_t fill =
            spec.payload_len < room ? spec.payload_len : room;
        for (std::size_t i = 0; i < fill; ++i) {
            img[hdr_end + i] = ramp_at(i);
        }
    }
    return img;
}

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

// ===========================================================================
// A. Synthetic tests. Every case builds its own image from a spec.
// ===========================================================================

OPENUSM_TEST(MashContainer, opens_at_every_valid_header_offset) {
    for (std::size_t h : {0u, 8u, 0x10u, 0x18u, 0x20u}) {
        const std::size_t tail = 0x30 - h - 0x10;
        auto spec = good_spec(0, h, tail);
        auto image = make_image(spec);
        auto r = MashContainer::open(image.data(), image.size(), h);
        const std::string msg = "assertion in opens_at_every_valid_header_offset";
        CHECK_OK(r, msg);
        CHECK_EQ(r->payload_size(), static_cast<std::size_t>(0));
        CHECK_EQ(r->header_offset(), h);
        CHECK_EQ(r->payload_offset(), h + 0x10);
        CHECK_EQ(r->extent_end(), h + 0x10);
    }
}

OPENUSM_TEST(MashContainer, smallest_legal_container_is_parsable) {
    auto spec = override_spec(0x10, 0x10, true);
    auto image = make_image(spec);
    auto r = MashContainer::open(image.data(), image.size(), 0);
    const std::string msg = "assertion in smallest_legal_container_is_parsable";
    CHECK_OK(r, msg);
    CHECK_EQ(r->payload_size(), static_cast<std::size_t>(0));
    auto slice_r = r->slice(0, 0);
    CHECK_OK(slice_r, msg);
    CHECK_EQ(slice_r->size(), static_cast<std::size_t>(0));
}

OPENUSM_TEST(MashContainer, extent_ending_exactly_at_image_end) {
    auto spec = good_spec(0x20, 0, 0);
    auto image = make_image(spec);
    auto r = MashContainer::open(image.data(), image.size(), 0);
    const std::string msg = "assertion in extent_ending_exactly_at_image_end";
    CHECK_OK(r, msg);
    CHECK_EQ(r->payload_size(), static_cast<std::size_t>(0x20));
    CHECK_EQ(r->extent_end(), static_cast<std::size_t>(0x30));
    auto s1 = r->slice(0x20, 0);
    CHECK_OK(s1, msg);
    auto s2 = r->slice(0x20, 1);
    CHECK_ERR(s2, Error::TruncatedInput, msg);
}

OPENUSM_TEST(MashContainer, unknown_header_bits_are_accepted_and_preserved) {
    auto spec = good_spec(0x10, 0, 0);
    spec.field_4 = 0xC1234030u;
    spec.class_id = static_cast<std::uint16_t>(0x1234);
    spec.field_E = static_cast<std::uint16_t>(0x0040);
    auto image = make_image(spec);
    auto r = MashContainer::open(image.data(), image.size(), 0);
    const std::string msg = "assertion in unknown_header_bits_are_accepted_and_preserved";
    CHECK_OK(r, msg);
    CHECK_EQ(r->header().field_4, 0xC1234030u);
    CHECK_EQ(r->header().class_id, static_cast<std::uint16_t>(0x1234));
    CHECK_EQ(r->header().field_E, static_cast<std::uint16_t>(0x0040));
    CHECK_TRUE(r->header().is_flagged(kFlagInUse));
    CHECK_TRUE(r->header().is_flagged(kFlagClassed));
    const std::string key_msg = "safety_key must match generate_safety_key";
    CHECK_MSG(r->header().safety_key == r->header().generate_safety_key(), key_msg);
}

OPENUSM_TEST(MashContainer, payload_bytes_are_preserved_exactly) {
    auto spec = good_spec(0x40, 0, 0);
    auto image = make_image(spec);
    auto r = MashContainer::open(image.data(), image.size(), 0);
    const std::string msg = "assertion in payload_bytes_are_preserved_exactly";
    CHECK_OK(r, msg);
    std::vector<std::uint8_t> ref(r->payload_size());
    for (std::size_t i = 0; i < ref.size(); ++i) {
        ref[i] = ramp_at(i);
    }
    CHECK_BYTES_EQ_PTR(r->payload().data(), ref.data(), ref.size());
    auto slice_r = r->slice(0, r->payload_size());
    CHECK_OK(slice_r, msg);
    CHECK_BYTES_EQ_PTR(slice_r->data(), ref.data(), ref.size());
}

OPENUSM_TEST(MashContainer, views_are_zero_copy_over_the_image) {
    auto spec = good_spec(0x40, 0, 0);
    auto image = make_image(spec);
    auto r = MashContainer::open(image.data(), image.size(), 0);
    const std::string msg = "assertion in views_are_zero_copy_over_the_image";
    CHECK_OK(r, msg);
    CHECK_EQ(r->header_bytes(), image.data());
    CHECK_EQ(r->payload().data(), image.data() + 0x10);
    auto slice_r = r->slice(16, 16);
    CHECK_OK(slice_r, msg);
    CHECK_EQ(slice_r->data(), image.data() + 0x20);
}

OPENUSM_TEST(MashContainer, slices_are_exact_and_bounded) {
    auto spec = good_spec(0x40, 0, 0);
    auto image = make_image(spec);
    auto r = MashContainer::open(image.data(), image.size(), 0);
    const std::string msg = "assertion in slices_are_exact_and_bounded";
    CHECK_OK(r, msg);
    const std::size_t n = r->payload_size();
    auto s1 = r->slice(0, n);
    CHECK_OK(s1, msg);
    CHECK_EQ(s1->size(), n);
    CHECK_EQ(s1->offset(), static_cast<std::size_t>(0));
    CHECK_EQ(s1->remaining(), n);
    auto s2 = r->slice(0, 0);
    CHECK_OK(s2, msg);
    CHECK_EQ(s2->size(), static_cast<std::size_t>(0));
    CHECK_EQ(s2->remaining(), static_cast<std::size_t>(0));
    auto s3 = r->slice(n, 0);
    CHECK_OK(s3, msg);
    CHECK_EQ(s3->size(), static_cast<std::size_t>(0));
    CHECK_TRUE(s3->at_end());
    auto s4 = r->slice(n / 2, n / 2);
    CHECK_OK(s4, msg);
    CHECK_EQ(s4->size(), n / 2);
    CHECK_EQ(s4->offset(), static_cast<std::size_t>(0));
    CHECK_EQ(s4->remaining(), n / 2);
}

OPENUSM_TEST(MashContainer, sequential_iteration_is_bounded_by_payload) {
    auto spec = good_spec(16, 0, 0);
    auto image = make_image(spec);
    auto r = MashContainer::open(image.data(), image.size(), 0);
    const std::string msg = "assertion in sequential_iteration_is_bounded_by_payload";
    CHECK_OK(r, msg);
    auto reader = r->payload();
    for (std::size_t i = 0; i < 4; ++i) {
        auto word = reader.u32();
        CHECK_OK(word, msg);
        CHECK_EQ(word.value(), ramp_word(i * 4));
    }
    CHECK_TRUE(reader.at_end());
    CHECK_EQ(reader.remaining(), static_cast<std::size_t>(0));
    CHECK_EQ(reader.offset(), static_cast<std::size_t>(16));
    auto fifth = reader.u32();
    CHECK_ERR(fifth, Error::TruncatedInput, msg);
    CHECK_EQ(reader.offset(), static_cast<std::size_t>(16));
}

OPENUSM_TEST(MashContainer, container_is_nothrow_movable) {
    static_assert(std::is_nothrow_move_constructible<MashContainer>::value,
                  "MashContainer must be nothrow move constructible");
    static_assert(std::is_nothrow_move_assignable<MashContainer>::value,
                  "MashContainer must be nothrow move assignable");
    auto spec = good_spec(0x20, 0, 0);
    auto image = make_image(spec);
    auto r1 = MashContainer::open(image.data(), image.size(), 0);
    const std::string msg = "assertion in container_is_nothrow_movable";
    CHECK_OK(r1, msg);
    MashContainer c1 = std::move(r1).value();
    CHECK_EQ(c1.payload_size(), static_cast<std::size_t>(0x20));
    auto r2 = MashContainer::open(image.data(), image.size(), 0);
    CHECK_OK(r2, msg);
    MashContainer c2 = std::move(r2).value();
    c2 = std::move(c1);
    CHECK_EQ(c2.payload_size(), static_cast<std::size_t>(0x20));
}

OPENUSM_TEST(MashContainer, rejects_null_image) {
    const std::string msg = "assertion in rejects_null_image";
    auto r1 = MashContainer::open(nullptr, 0, 0);
    CHECK_ERR(r1, Error::ReadFailed, msg);
    auto r2 = MashContainer::open(nullptr, 0x100, 0x10);
    CHECK_ERR(r2, Error::ReadFailed, msg);
}

OPENUSM_TEST(MashContainer, rejects_header_offset_past_image) {
    std::vector<std::uint8_t> img(0x11, 0xA1);
    const std::string msg = "assertion in rejects_header_offset_past_image";
    auto r1 = MashContainer::open(img.data(), img.size(), 0x20);
    CHECK_ERR(r1, Error::OffsetOutOfRange, msg);
    auto r2 = MashContainer::open(img.data(), img.size(), 0x11);
    CHECK_ERR(r2, Error::TruncatedInput, msg);
}

OPENUSM_TEST(MashContainer, rejects_truncated_header) {
    auto spec = good_spec(0x10, 0, 0);
    auto image = make_image(spec);
    std::vector<std::uint8_t> trunc(image.begin(), image.begin() + 0x0F);
    const std::string msg = "assertion in rejects_truncated_header";
    auto r1 = MashContainer::open(trunc.data(), trunc.size(), 0);
    CHECK_ERR(r1, Error::TruncatedInput, msg);
    auto r2 = MashContainer::open(image.data(), 0x18, 0x10);
    CHECK_ERR(r2, Error::TruncatedInput, msg);
}

OPENUSM_TEST(MashContainer, rejects_non_positive_payload_extent) {
    const std::uint32_t bad_field_8[] = {0u, 8u, 15u, static_cast<std::uint32_t>(-4)};
    const std::string msg = "assertion in rejects_non_positive_payload_extent";
    for (std::uint32_t f8 : bad_field_8) {
        for (bool key_ok : {true, false}) {
            auto spec = override_spec(0x20, f8, key_ok);
            auto image = make_image(spec);
            auto r = MashContainer::open(image.data(), image.size(), 0);
            CHECK_ERR(r, Error::NegativeSize, msg);
        }
    }
}

OPENUSM_TEST(MashContainer, rejects_extent_past_image_end) {
    auto spec = override_spec(0x2F, 0x30, true);
    auto image = make_image(spec);
    GenericMashHeader probe;
    std::memcpy(&probe, image.data(), kGenericMashHeaderSize);
    const std::string key_msg = "stored key must match computed key (extent must fire first)";
    CHECK_MSG(probe.safety_key == probe.generate_safety_key(), key_msg);
    const std::string msg = "assertion in rejects_extent_past_image_end";
    auto r = MashContainer::open(image.data(), image.size(), 0);
    CHECK_ERR(r, Error::OffsetOutOfRange, msg);
}

OPENUSM_TEST(MashContainer, rejects_bad_safety_key_last) {
    const std::string msg = "assertion in rejects_bad_safety_key_last";
    auto spec1 = override_spec(0x20, 0x10, false);
    auto img1 = make_image(spec1);
    auto r1 = MashContainer::open(img1.data(), img1.size(), 0);
    CHECK_ERR(r1, Error::ValidationFailed, msg);
    auto spec2 = override_spec(0x2F, 0x30, false);
    auto img2 = make_image(spec2);
    auto r2 = MashContainer::open(img2.data(), img2.size(), 0);
    CHECK_ERR(r2, Error::OffsetOutOfRange, msg);
    auto spec3 = override_spec(0x20, 0, false);
    auto img3 = make_image(spec3);
    auto r3 = MashContainer::open(img3.data(), img3.size(), 0);
    CHECK_ERR(r3, Error::NegativeSize, msg);
}

OPENUSM_TEST(MashContainer, validation_order_is_deterministic) {
    auto spec = override_spec(0x2F, 0x30, false);
    auto img_a = make_image(spec);
    auto img_b = make_image(spec);
    const std::string msg = "assertion in validation_order_is_deterministic";
    auto r1 = MashContainer::open(img_a.data(), img_a.size(), 0);
    auto r2 = MashContainer::open(img_b.data(), img_b.size(), 0);
    CHECK_ERR(r1, Error::OffsetOutOfRange, msg);
    CHECK_ERR(r2, Error::OffsetOutOfRange, msg);
    CHECK_EQ(r1.error(), r2.error());
    auto r3 = MashContainer::open(nullptr, 0, 0x100);
    CHECK_ERR(r3, Error::ReadFailed, msg);
}

OPENUSM_TEST(MashContainer, rejects_slice_outside_payload) {
    auto spec = good_spec(0x20, 0, 0);
    auto image = make_image(spec);
    auto r = MashContainer::open(image.data(), image.size(), 0);
    const std::string msg = "assertion in rejects_slice_outside_payload";
    CHECK_OK(r, msg);
    auto s1 = r->slice(0x21, 0);
    CHECK_ERR(s1, Error::OffsetOutOfRange, msg);
    auto s2 = r->slice(std::numeric_limits<std::size_t>::max(), 0);
    CHECK_ERR(s2, Error::OffsetOutOfRange, msg);
    auto s3 = r->slice(0x20, 0);
    CHECK_OK(s3, msg);
}

OPENUSM_TEST(MashContainer, rejects_slice_length_overflow) {
    auto spec = good_spec(0x20, 0, 0);
    auto image = make_image(spec);
    auto r = MashContainer::open(image.data(), image.size(), 0);
    const std::string msg = "assertion in rejects_slice_length_overflow";
    CHECK_OK(r, msg);
    const std::size_t max = std::numeric_limits<std::size_t>::max();
    auto s1 = r->slice(1, max);
    CHECK_ERR(s1, Error::TruncatedInput, msg);
    auto s2 = r->slice(0, max);
    CHECK_ERR(s2, Error::TruncatedInput, msg);
    auto s3 = r->slice(0x10, max);
    CHECK_ERR(s3, Error::TruncatedInput, msg);
}

OPENUSM_TEST(MashContainer, unparsed_payload_is_not_unsupported) {
    auto spec = good_spec(0x24, 0, 0);
    auto image = make_image(spec);
    auto r = MashContainer::open(image.data(), image.size(), 0);
    const std::string msg = "UNPARSED is not UNSUPPORTED; UNKNOWN is not INVALID";
    CHECK_OK(r, msg);
    CHECK_EQ(r->payload_size(), static_cast<std::size_t>(0x24));
    CHECK_EQ(r->extent_end(), static_cast<std::size_t>(0x34));
    auto s = r->slice(0, r->payload_size());
    CHECK_OK(s, msg);
    CHECK_EQ(s->size(), static_cast<std::size_t>(0x24));
}

// ===========================================================================
// B. Real corpus. Skipped when the retail install is absent.
// ===========================================================================

OPENUSM_TEST(MashContainerCorpus, corpus_directory_mash_streams_end_to_end) {
    const std::string root = corpus_root();
    if (root.empty()) {
        SKIP_AT("OPENUSM_CORPUS is not set; the retail install is absent");
    }
    auto files = fs::list_files_recursive(root);
    if (!files) {
        SKIP_AT(std::string("could not list corpus files: ") + openusm::to_string(files.error()));
    }
    std::vector<std::string> packs;
    for (const auto& f : files.value()) {
        if (f.size() >= 7 && f.compare(f.size() - 7, 7, ".PCPACK") == 0) {
            packs.push_back(f);
        }
    }
    std::string arena_path;
    bool found = false;
    for (const auto& p : packs) {
        if (p.size() >= 17 && p.compare(p.size() - 17, 17, "CITY_ARENA.PCPACK") == 0) {
            arena_path = p;
            found = true;
            break;
        }
    }
    if (!found) {
        SKIP_AT("CITY_ARENA.PCPACK not found in corpus");
    }
    auto bytes = fs::read_file(arena_path);
    const std::string msg = "assertion in corpus_directory_mash_streams_end_to_end";
    CHECK_OK(bytes, msg);
    const std::vector<std::uint8_t>& img = bytes.value();
    ByteReader pack_reader(img.data(), img.size());
    auto dir_offset_word = pack_reader.u32_at(0x18);
    CHECK_OK(dir_offset_word, msg);
    CHECK_MSG(dir_offset_word.value() == static_cast<std::uint32_t>(kDirectoryOffset),
              "pack directory_offset field must equal kDirectoryOffset");
    auto r = MashContainer::open(img.data(), img.size(), kDirectoryOffset);
    CHECK_OK(r, msg);
    CHECK_MSG(r->header().safety_key == r->header().generate_safety_key(),
              "directory mash safety key must match");
    auto reader = r->payload();
    std::size_t words = 0;
    std::size_t failed_reads = 0;
    std::size_t violations = 0;
    std::size_t last_offset = 0;
    while (true) {
        auto word = reader.u32();
        if (!word) {
            ++failed_reads;
            break;
        }
        if (reader.offset() != last_offset + 4) {
            ++violations;
        }
        last_offset = reader.offset();
        ++words;
    }
    const std::size_t expected_words = r->payload_size() / 4;
    const std::string denominator =
        "payload_size=" + std::to_string(r->payload_size()) +
        " words=" + std::to_string(words) +
        " expected_words=" + std::to_string(expected_words) +
        " failed_reads=" + std::to_string(failed_reads) +
        " violations=" + std::to_string(violations);
    CHECK_MSG(r->payload_size() > 0, "payload must be non-empty -- " + denominator);
    CHECK_MSG(words == expected_words, "word count must equal payload_size/4 -- " + denominator);
    CHECK_MSG(failed_reads == 1, "exactly one failed read expected -- " + denominator);
    CHECK_MSG(violations == 0, "offset must advance by exactly 4 per word -- " + denominator);
}

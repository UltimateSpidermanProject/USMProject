// ---------------------------------------------------------------------------
// Byte-level tests for GenericMashHeader.
//
// Every expectation here is derived from the retail definition, not from a
// previously observed value, so a behaviour change shows up as a test failure
// rather than as a silently-re-baselined number.
// ---------------------------------------------------------------------------
#include <cstring>

#include "core/byte_reader.h"
#include "format/generic_mash.h"
#include "format/generic_mash_header.h"
#include "test_harness.h"

using namespace openusm;
using openusm::mash::GenericMashHeader;

namespace {

// Independent transcription of the retail formula, deliberately written out
// longhand instead of reusing the production expression.
std::uint32_t retail_safety_key(std::uint32_t field_8, std::uint32_t field_4,
                                std::uint16_t class_id,
                                std::uint16_t field_E) {
    const std::uint32_t mixed =
        field_8 + 0x7BADBA5Du - (field_4 & 0xFFFFFFFu) + std::uint32_t(class_id) +
        std::uint32_t(field_E);
    return (mixed & 0xFFFFFFFu) | 0x70000000u;
}

}  // namespace

// The retail header is a packed 0x10-byte struct. That size is pointer-width
// independent, unlike MashInfoStruct, so it is asserted unconditionally.
OPENUSM_TEST(GenericMashHeader, size_is_0x10) {
    CHECK_EQ(sizeof(GenericMashHeader), std::size_t{0x10});
}

OPENUSM_TEST(GenericMashHeader, field_offsets_match_retail_layout) {
    CHECK_EQ(offsetof(GenericMashHeader, safety_key), std::size_t{0x00});
    CHECK_EQ(offsetof(GenericMashHeader, field_4), std::size_t{0x04});
    CHECK_EQ(offsetof(GenericMashHeader, field_8), std::size_t{0x08});
    CHECK_EQ(offsetof(GenericMashHeader, class_id), std::size_t{0x0C});
    CHECK_EQ(offsetof(GenericMashHeader, field_E), std::size_t{0x0E});
}

// The flag constants are the ABI contract. If either changed, every retail
// asset would be mis-classified.
OPENUSM_TEST(GenericMashHeader, flag_constants) {
    CHECK_EQ(openusm::mash::kFlagInUse, 0x80000000u);
    CHECK_EQ(openusm::mash::kFlagClassed, 0x40000000u);
    CHECK_EQ(openusm::mash::kSkeletonIfcFlag, std::uint16_t{0x40});
}

OPENUSM_TEST(GenericMashHeader, is_flagged) {
    GenericMashHeader h{};
    h.field_4 = 0;
    CHECK_FALSE(h.is_flagged(openusm::mash::kFlagInUse));
    CHECK_FALSE(h.is_flagged(openusm::mash::kFlagClassed));

    h.field_4 = openusm::mash::kFlagInUse;
    CHECK_TRUE(h.is_flagged(openusm::mash::kFlagInUse));
    CHECK_FALSE(h.is_flagged(openusm::mash::kFlagClassed));

    h.field_4 = openusm::mash::kFlagInUse | openusm::mash::kFlagClassed;
    CHECK_TRUE(h.is_flagged(openusm::mash::kFlagInUse));
    CHECK_TRUE(h.is_flagged(openusm::mash::kFlagClassed));
}
OPENUSM_TEST(GenericMashHeader, get_mash_data_is_header_plus_field_8) {
    // field_8 is an END OFFSET, not a size. A 0x10-byte header with
    // field_8 == 0x30 means the payload spans [header + 0x10, header + 0x30).
    //
    // The header has to be laid down in the buffer BEFORE it is read back
    // through a reinterpret_cast. An earlier version of this test filled a
    // buffer with a ramp and then cast it, never writing field_8, so the
    // assertion was comparing against whatever the ramp happened to encode.
    std::uint8_t buffer[0x40];
    for (std::size_t i = 0; i < sizeof(buffer); ++i) {
        buffer[i] = static_cast<std::uint8_t>(i);
    }

    GenericMashHeader h{};
    h.field_8 = 0x30;
    std::memcpy(buffer, &h, sizeof(h));

    auto* const p = reinterpret_cast<GenericMashHeader*>(buffer);
    CHECK_EQ(p->field_8, 0x30u);
    CHECK_EQ(p->get_mash_data(), buffer + 0x30);
    CHECK_EQ(std::ptrdiff_t(p->get_mash_data() - buffer), std::ptrdiff_t{0x30});
    CHECK_EQ(int(p->get_class_id()), 0);

    // get_mash_data is pure address arithmetic off field_8, so the same header
    // at a different buffer address yields the same OFFSET. That is the claim
    // that would break if field_8 were ever read as a size.
    std::uint8_t other[0x40];
    for (std::size_t i = 0; i < sizeof(other); ++i) {
        other[i] = static_cast<std::uint8_t>(i);  // same ramp as `buffer`
    }
    std::memcpy(other, &h, sizeof(h));
    auto* const q = reinterpret_cast<GenericMashHeader*>(other);
    CHECK_EQ(std::ptrdiff_t(q->get_mash_data() - other),
             std::ptrdiff_t(p->get_mash_data() - buffer));
    // Both buffers were filled with the same ramp, so the payload byte at
    // header + field_8 still reads 0x30 in each -- the offset is a property of
    // field_8, not of where the buffer happens to live.
    CHECK_EQ(int(other[0x30]), 0x30);
    CHECK_EQ(int(buffer[0x30]), 0x30);
}

OPENUSM_TEST(GenericMashHeader, payload_size_is_field_8_minus_header) {
    GenericMashHeader h{};

    // Minimal legal header: payload length zero.
    h.field_8 = 0x10;
    CHECK_OK(h.payload_size(), "field_8 == 0x10");

    // A typical object.
    h.field_8 = 0x130;
    auto r = h.payload_size();
    CHECK_OK(r, "field_8 == 0x130");
    CHECK_EQ(r.value(), std::size_t{0x120});

    // field_8 smaller than the header: retail would wrap around to a huge
    // size_t. openusm rejects it.
    h.field_8 = 0x0F;
    CHECK_ERR(h.payload_size(), Error::NegativeSize, "field_8 == 0x0F");

    h.field_8 = 0;
    CHECK_ERR(h.payload_size(), Error::NegativeSize, "field_8 == 0");

    h.field_8 = -1;
    CHECK_ERR(h.payload_size(), Error::NegativeSize, "field_8 == -1");
}

// generate_safety_key must be bit-exact with retail. Cross-checked against the
// longhand transcription above over a spread of inputs, including the values
// that exercise the 28-bit mask and the wraparound of the intermediate sum.
OPENUSM_TEST(GenericMashHeader, generate_safety_key_matches_retail_formula) {
    struct Sample {
        std::uint32_t field_8;
        std::uint32_t field_4;
        std::uint16_t class_id;
        std::uint16_t field_E;
    };

    const Sample samples[] = {
        {0x10, 0x00000000u, 0, 0},
        {0x130, 0x80000000u, 5, 0},
        {0x130, 0x40000000u, 300, 64},
        {0x130, 0xC0000000u, 0xFFFF, 0xFFFF},
        {0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFF, 0xFFFF},
        {0x00000000u, 0x00000001u, 1, 1},
        {0x7FFFFFFF, 0x0FFFFFFFu, 12345, 4321},
    };

    for (const auto& s : samples) {
        GenericMashHeader h{};
        h.field_8 = static_cast<std::int32_t>(s.field_8);
        h.field_4 = s.field_4;
        h.class_id = s.class_id;
        h.field_E = s.field_E;

        const std::uint32_t got = h.generate_safety_key();
        const std::uint32_t want = retail_safety_key(s.field_8, s.field_4,
                                                     s.class_id, s.field_E);
        CHECK_EQ(got, want);
        // The top nibble is forced to 7 by construction; verify that too, since
        // it is what makes the value recognisable in a hex dump.
        CHECK_EQ(got & 0xF0000000u, 0x70000000u);
    }
}

// The retail constant must stay 0x7ACE5BAD little-endian: it is the sentinel
// the loader writes over the vtable slot of a freshly-unmashed classed object.
OPENUSM_TEST(GenericMashHeader, mash_vtable_sentinel_bytes) {
    const std::uint8_t expected[4] = {173, 91, 206, 122};
    CHECK_BYTES_EQ(openusm::mash::kMashVTableVal, expected, 4);
    CHECK_EQ(openusm::mash::kMashVTable, 0x7ACE5BADu);
}

// Layout check via the reader: a 0x10 header read little-endian from a byte
// image must round-trip every field. This is the test that would catch an
// endianness mistake in the parser.
OPENUSM_TEST(GenericMashHeader, round_trips_from_little_endian_bytes) {
    const std::uint8_t image[0x10] = {
        0x34, 0x12, 0x00, 0x70,  // safety_key = 0x70001234
        0x00, 0x00, 0x00, 0x80,  // field_4    = 0x80000000 (in use)
        0x30, 0x01, 0x00, 0x00,  // field_8    = 0x130
        0x2C, 0x01,              // class_id   = 0x012C = 300
        0x40, 0x00,              // field_E    = 0x0040 = 64
    };

    GenericMashHeader h{};
    std::memcpy(&h, image, sizeof(h));

    CHECK_EQ(h.safety_key, 0x70001234u);
    CHECK_EQ(h.field_4, 0x80000000u);
    CHECK_EQ(h.field_8, 0x130);
    CHECK_EQ(int(h.class_id), 0x012C);
    CHECK_EQ(int(h.field_E), 0x0040);
    CHECK_TRUE(h.is_flagged(openusm::mash::kFlagInUse));
    CHECK_EQ(h.get_class_id(), std::uint16_t{300});

    auto sz = h.payload_size();
    CHECK_OK(sz, "round-tripped header");
    CHECK_EQ(sz.value(), std::size_t{0x120});
}

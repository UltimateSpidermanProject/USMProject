// Synthetic DDS pixel-decode fixtures exercise software only (reference #13).
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "format/dds_image.h"
#include "test_harness.h"

using openusm::Error;
using openusm::format::decode_dds_image;

namespace {

void put32(std::vector<std::uint8_t>& bytes, std::size_t at, std::uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) {
        bytes[at + i] = static_cast<std::uint8_t>((value >> (8u * i)) & 0xFFu);
    }
}

std::vector<std::uint8_t> block_header(std::uint32_t width, std::uint32_t height,
                                       std::uint32_t fourcc, std::uint32_t levels,
                                       std::size_t image_bytes) {
    std::vector<std::uint8_t> bytes(128 + image_bytes, 0);
    bytes[0] = 'D';
    bytes[1] = 'D';
    bytes[2] = 'S';
    bytes[3] = ' ';
    put32(bytes, 0x04, 124);
    put32(bytes, 0x0C, height);
    put32(bytes, 0x10, width);
    put32(bytes, 0x1C, levels);
    put32(bytes, 0x4C, 32);
    put32(bytes, 0x50, 4);  // DDPF_FOURCC
    put32(bytes, 0x54, fourcc);
    return bytes;
}

}  // namespace

OPENUSM_TEST(DdsImage, synthetic_dxt1_solid_endpoint_decodes_to_rgba) {
    // color0 = 0xF800 (red), color1 = 0x0000, all selectors 0 → palette[0].
    auto bytes = block_header(4, 4, 0x31545844u, 1, 8);
    bytes[128] = 0x00;
    bytes[129] = 0xF8;
    bytes[130] = 0x00;
    bytes[131] = 0x00;
    const auto image = decode_dds_image(bytes.data(), bytes.size(), 0);
    CHECK_OK(image, "one DXT1 block decodes");
    CHECK_EQ(image->width, 4u);
    CHECK_EQ(image->height, 4u);
    CHECK_EQ(image->row_stride, std::size_t{16});
    CHECK_EQ(image->rgba.size(), std::size_t{64});
    for (std::size_t i = 0; i < 16; ++i) {
        const std::size_t at = i * 4u;
        CHECK_EQ(image->rgba[at + 0], static_cast<std::uint8_t>(255));
        CHECK_EQ(image->rgba[at + 1], static_cast<std::uint8_t>(0));
        CHECK_EQ(image->rgba[at + 2], static_cast<std::uint8_t>(0));
        CHECK_EQ(image->rgba[at + 3], static_cast<std::uint8_t>(255));
    }
}

OPENUSM_TEST(DdsImage, synthetic_dxt3_and_dxt5_accept_one_block) {
    {
        auto bytes = block_header(4, 4, 0x33545844u, 1, 16);
        // Opaque alpha nibbles 0xF and solid red color block.
        for (std::size_t i = 0; i < 8; ++i) bytes[128 + i] = 0xFF;
        bytes[136] = 0x00;
        bytes[137] = 0xF8;
        const auto image = decode_dds_image(bytes.data(), bytes.size(), 0);
        CHECK_OK(image, "one DXT3 block decodes");
        CHECK_EQ(image->rgba.size(), std::size_t{64});
        CHECK_EQ(image->rgba[3], static_cast<std::uint8_t>(255));
    }
    {
        auto bytes = block_header(4, 4, 0x35545844u, 1, 16);
        bytes[128] = 255;  // alpha0
        bytes[129] = 0;    // alpha1 < alpha0 → 8-entry table
        bytes[136] = 0x00;
        bytes[137] = 0xF8;
        const auto image = decode_dds_image(bytes.data(), bytes.size(), 0);
        CHECK_OK(image, "one DXT5 block decodes");
        CHECK_EQ(image->rgba[0], static_cast<std::uint8_t>(255));
        CHECK_EQ(image->rgba[3], static_cast<std::uint8_t>(255));
    }
}

OPENUSM_TEST(DdsImage, synthetic_palette_precedes_indices_for_each_mip) {
    auto bytes = block_header(2, 2, 0, 2, 1024+5);
    put32(bytes, 0x50, 0x20);
    put32(bytes, 0x58, 8);
    put32(bytes, 128+17*4, 0x44332211);
    bytes[128+1024+4] = 17;
    const auto image = decode_dds_image(bytes.data(), bytes.size(), 1);
    CHECK_OK(image, "palette is shared by the mip levels");
    CHECK_TRUE(image->rgba == (std::vector<std::uint8_t>{0x11,0x22,0x33,0x44}));
    CHECK_ERR(decode_dds_image(bytes.data(), bytes.size()-1, 1), Error::TruncatedInput,
              "the indexed mip cannot run past the payload");
}

OPENUSM_TEST(DdsImage, synthetic_packed_argb_preserves_channel_order) {
    auto bytes = block_header(1, 1, 0, 1, 2);
    put32(bytes, 0x50, 0x41);
    put32(bytes, 0x58, 16);
    put32(bytes, 0x5c, 0xf00);
    put32(bytes, 0x60, 0xf0);
    put32(bytes, 0x64, 0xf);
    put32(bytes, 0x68, 0xf000);
    bytes[128] = 0x23;
    bytes[129] = 0xa1;
    const auto image = decode_dds_image(bytes.data(), bytes.size(), 0);
    CHECK_OK(image, "PC A4R4G4B4 texture");
    CHECK_TRUE(image->rgba == (std::vector<std::uint8_t>{0x11,0x22,0x33,0xaa}));
}

OPENUSM_TEST(DdsImage, synthetic_rejects_unknown_raw_and_impossible_mip_requests) {
    auto raw = block_header(4, 4, 0, 1, 16);
    put32(raw, 0x50, 0x40);  // RGB, not FOURCC
    put32(raw, 0x54, 0);
    put32(raw, 0x58, 8);
    CHECK_ERR(decode_dds_image(raw.data(), raw.size(), 0), Error::UnknownClassId,
              "8-bit RGB has no recognized channel layout");

    auto dxt1 = block_header(4, 4, 0x31545844u, 1, 8);
    CHECK_ERR(decode_dds_image(dxt1.data(), dxt1.size(), 1), Error::OffsetOutOfRange,
              "mip 1 does not exist on a one-level image");

    auto huge = block_header(4, 4, 0x31545844u, 34, 8);
    CHECK_ERR(decode_dds_image(huge.data(), huge.size(), 0), Error::BadSize,
              "declared mip count above 33 is rejected before parse");
}

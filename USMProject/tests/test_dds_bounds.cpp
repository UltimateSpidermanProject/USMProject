// Software arithmetic tests only: synthetic headers are not corpus evidence.
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>

#include "format/dds.h"
#include "test_harness.h"

using openusm::Error;
using openusm::format::DdsBlockFormat;
using openusm::format::expected_block_image_bytes;
using openusm::format::parse_dds;

namespace {

template <std::size_t N>
void put32(std::array<std::uint8_t, N>& bytes, std::size_t at,
           std::uint32_t value) {
    for (unsigned byte = 0; byte < 4; ++byte) {
        bytes[at + byte] = static_cast<std::uint8_t>(value >> (byte * 8u));
    }
}

template <std::size_t N = 128>
std::array<std::uint8_t, N> header(std::uint32_t width, std::uint32_t height,
                                   std::uint32_t fourcc = 0x35545844u,
                                   std::uint32_t levels = 0,
                                   std::uint32_t bits_per_pixel = 8) {
    std::array<std::uint8_t, N> bytes{};
    bytes[0] = 'D'; bytes[1] = 'D'; bytes[2] = 'S'; bytes[3] = ' ';
    put32(bytes, 0x04, 124);
    put32(bytes, 0x0C, height);
    put32(bytes, 0x10, width);
    put32(bytes, 0x1C, levels);
    put32(bytes, 0x4C, 32);
    put32(bytes, 0x50, fourcc == 0 ? 0x40u : 4u);
    put32(bytes, 0x54, fourcc);
    put32(bytes, 0x58, bits_per_pixel);
    return bytes;
}

constexpr bool kSizeTCanHold4GiB = std::numeric_limits<std::size_t>::max() >
                                 std::uint64_t{0xFFFFFFFFu};

}  // namespace

OPENUSM_TEST(DdsBounds, synthetic_positive_controls_and_header_only_mode_remain_valid) {
    const auto block = header<144>(4, 4);
    const auto parsed = parse_dds(block.data(), block.size(), block.size());
    CHECK_OK(parsed, "one DXT5 block fits its exact outer bound");
    CHECK_EQ(parsed->image_bytes, std::size_t{16});
    CHECK_EQ(parsed->validation.residual, std::int64_t{0});
    CHECK_ERR(parse_dds(block.data(), 128, 128), Error::TruncatedInput,
              "the same header without its block is incomplete");
    const auto unbounded = parse_dds(block.data(), 128);
    CHECK_OK(unbounded, "declared_size zero retains header-only metadata mode");
    CHECK_EQ(unbounded->image_bytes, std::size_t{16});
    CHECK_FALSE(unbounded->validation.residual_known);
    const auto raw = header<144>(4, 4, 0);
    const auto raw_parsed = parse_dds(raw.data(), raw.size(), raw.size());
    CHECK_OK(raw_parsed, "sixteen raw 8-bit pixels fit exactly");
    CHECK_EQ(raw_parsed->image_bytes, std::size_t{16});
}

OPENUSM_TEST(DdsBounds, synthetic_block_image_bytes_do_not_narrow_to_zero_on_i686) {
    const auto bytes = header(65536, 65536);
    const auto parsed = parse_dds(bytes.data(), bytes.size(), bytes.size());
    CHECK_ERR(parsed, kSizeTCanHold4GiB ? Error::TruncatedInput : Error::BadSize,
              "DXT5 image is exactly 2^32 bytes, never zero bytes");
    const auto unbounded = parse_dds(bytes.data(), bytes.size());
    if constexpr (kSizeTCanHold4GiB) {
        CHECK_OK(unbounded, "representable large metadata needs no image without an outer bound");
        CHECK_EQ(std::uint64_t{unbounded->image_bytes}, std::uint64_t{0x100000000ull});
        CHECK_EQ(std::uint64_t{expected_block_image_bytes(65536, 65536, 1,
                     DdsBlockFormat::kDxt5)}, std::uint64_t{0x100000000ull});
    } else {
        CHECK_ERR(unbounded, Error::BadSize, "unrepresentable metadata is rejected even without an outer bound");
        CHECK_EQ(expected_block_image_bytes(65536, 65536, 1, DdsBlockFormat::kDxt5),
                 std::size_t{0});
    }
}

OPENUSM_TEST(DdsBounds, synthetic_raw_image_bytes_do_not_narrow_to_zero_on_i686) {
    const auto bytes = header(65536, 65536, 0);
    CHECK_ERR(parse_dds(bytes.data(), bytes.size(), bytes.size()),
              kSizeTCanHold4GiB ? Error::TruncatedInput : Error::BadSize,
              "raw 8-bit image is exactly 2^32 bytes");
    const auto unbounded = parse_dds(bytes.data(), bytes.size());
    if constexpr (kSizeTCanHold4GiB) {
        CHECK_OK(unbounded, "large raw metadata remains available in header-only mode");
        CHECK_EQ(std::uint64_t{unbounded->image_bytes}, std::uint64_t{0x100000000ull});
    } else {
        CHECK_ERR(unbounded, Error::BadSize, "raw image size must fit size_t");
    }
}

OPENUSM_TEST(DdsBounds, synthetic_uint64_products_are_checked_before_multiplying) {
    for (const auto format : {DdsBlockFormat::kDxt3, DdsBlockFormat::kDxt5}) {
        CHECK_EQ(expected_block_image_bytes(0xFFFFFFFDu, 0xFFFFFFFFu, 1, format),
                 std::size_t{0});
        const auto bytes = header(0xFFFFFFFDu, 0xFFFFFFFFu,
            format == DdsBlockFormat::kDxt3 ? 0x33545844u : 0x35545844u);
        CHECK_ERR(parse_dds(bytes.data(), bytes.size(), bytes.size()), Error::BadSize,
                  "2^60 blocks times sixteen bytes must not wrap to zero");
    }
    const auto raw = header(0x80000000u, 0x80000000u, 0, 0, 32);
    CHECK_ERR(parse_dds(raw.data(), raw.size(), raw.size()), Error::BadSize,
              "2^62 pixels times four bytes must not wrap to zero");
}

OPENUSM_TEST(DdsBounds, synthetic_odd_uint32_max_dimensions_are_halved_without_wrapping) {
    const auto maximum = std::numeric_limits<std::uint32_t>::max();
    const auto block_bytes = expected_block_image_bytes(maximum, 4, 2,
                                                       DdsBlockFormat::kDxt1);
    const auto raw = header(maximum, 1, 0, 2);
    const auto raw_parsed = parse_dds(raw.data(), raw.size());
    if constexpr (kSizeTCanHold4GiB) {
        // Block widths are 2^30 then 2^29; raw widths are 2^32-1 then 2^31.
        CHECK_EQ(std::uint64_t{block_bytes}, std::uint64_t{0x300000000ull});
        CHECK_OK(raw_parsed, "rounding UINT32_MAX up before halving cannot produce zero");
        CHECK_EQ(std::uint64_t{raw_parsed->image_bytes}, std::uint64_t{0x17FFFFFFFull});
    } else {
        CHECK_EQ(block_bytes, std::size_t{0});
        CHECK_ERR(raw_parsed, Error::BadSize, "the two-level raw sum exceeds size_t");
    }
}

OPENUSM_TEST(DdsBounds, synthetic_header_plus_representable_image_cannot_wrap_outer_bound) {
    // (65532/4) * (65540/4) * 16 == 0xFFFFFFF0, representable on i686.
    // Adding the 128-byte header there used to wrap to 112 and accept 128.
    const auto bytes = header(65532, 65540);
    CHECK_EQ(std::uint64_t{expected_block_image_bytes(65532, 65540, 1,
                 DdsBlockFormat::kDxt5)}, std::uint64_t{0xFFFFFFF0u});
    CHECK_ERR(parse_dds(bytes.data(), bytes.size(), bytes.size()), Error::TruncatedInput,
              "outer bound includes both header and image without size_t addition");
}

OPENUSM_TEST(DdsBounds, synthetic_existing_image_ceiling_still_refuses_larger_images) {
    CHECK_EQ(expected_block_image_bytes(0x200000u, 0x100000u, 1,
                                       DdsBlockFormat::kDxt5), std::size_t{0});
    const auto bytes = header(0x200000u, 0x100000u);
    CHECK_ERR(parse_dds(bytes.data(), bytes.size()), Error::BadSize,
              "the existing 1 TiB byte ceiling remains enforced without an outer bound");
}

OPENUSM_TEST(DdsBounds, synthetic_residual_must_fit_its_signed_metadata_field) {
    const auto bytes = header<160>(4, 4);
    const auto normal = parse_dds(bytes.data(), bytes.size(), bytes.size());
    CHECK_OK(normal, "ordinary positive residual remains available on every target");
    CHECK_EQ(normal->validation.residual, std::int64_t{16});
    if constexpr (std::numeric_limits<std::size_t>::max() >
                  std::uint64_t{std::numeric_limits<std::int64_t>::max()}) {
        const auto signed_edge = parse_dds(bytes.data(), bytes.size(),
            static_cast<std::size_t>(std::uint64_t{1} << 63));
        CHECK_OK(signed_edge, "declared size 2^63 still has a representable residual");
        CHECK_EQ(signed_edge->validation.residual,
                 std::numeric_limits<std::int64_t>::max() - std::int64_t{143});
        const std::uint64_t largest =
            std::uint64_t{std::numeric_limits<std::int64_t>::max()} + 144u;
        const auto exact = parse_dds(bytes.data(), bytes.size(),
                                     static_cast<std::size_t>(largest));
        CHECK_OK(exact, "largest representable residual remains valid metadata");
        CHECK_EQ(exact->validation.residual, std::numeric_limits<std::int64_t>::max());
        CHECK_ERR(parse_dds(bytes.data(), bytes.size(),
                  static_cast<std::size_t>(largest + 1u)), Error::BadSize,
                  "one larger residual cannot be narrowed into int64_t");
    }
}

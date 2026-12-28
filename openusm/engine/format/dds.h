// ---------------------------------------------------------------------------
// openusm - DDS header parsing and validation
//
// EVIDENCE, NOT SPEC. Every field offset and every accepted format below comes
// from P1-FMT.2 (`docs/research/dds-analysis.md`), measured over 10,587 real payloads.
// Nothing is implemented because the published DDS specification permits it.
//
//   dwSize == 124            10,587 / 10,587
//   ddspf.dwSize == 32       10,587 / 10,587
//   dwDepth == 0             10,587 / 10,587
//   The historical dwCaps/dwCaps2 census read reserved words at 0x24/0x28.
//   The actual caps words are at 0x6C/0x70. Do not use that census for caps.
//   FOURCC: DXT1 8,098 | DXT3 1,539 | DXT5 592 | 0x00000000 358
//   pfFlags: FOURCC 10,229 | YUV 329 | ALPHAPIXELS|RGB 29
//
// DELIBERATELY ABSENT, because the corpus does not contain them:
//   * DX10 / `DDS_HEADER_DXT10` -- searched for explicitly, ABSENT
//   * BC7, ATI2                      -- searched for explicitly, ABSENT
//   * cubemaps                        -- dwCaps2 == 0 in 10,587/10,587
//   * DDSM (`ngl.cpp:5874` accepts 0x4D534444) -- ZERO payloads in the corpus
//
// The offsets were CORRECTED in P1-FMT.2, and the correction matters: the first
// pass read the pixel format's `dwSize` at 0x50, which is where the spec's
// `dwFlags` sits. The real `DDS_PIXELFORMAT.dwSize` is at 0x4C and the format
// occupies 0x4C..0x67. Using the published-but-wrong offsets would parse 10,587
// headers into nonsense while looking entirely healthy.
//
// NO WRAPPER. P1-FMT.2's residual analysis (resource_size - 128 - expected
// image bytes) is 0 for 10,245 payloads and takes only three values corpus-wide
// (0, +1024, -128). So the payload IS a bare standard-layout DDS. This parser
// therefore starts at the resource's first byte and there is nothing to skip.
// ---------------------------------------------------------------------------
#pragma once

#include <cstddef>
#include <cstdint>

#include "core/result.h"

namespace openusm::format {

/// Offsets verified in 10,587 / 10,587 real payloads (P1-FMT.2).
inline constexpr std::size_t kDdsMagicSize = 4;          // "DDS "
inline constexpr std::size_t kDdsHeaderSizeField = 0x04;  // dwSize, == 124
inline constexpr std::uint32_t kDdsHeaderSizeValue = 124;
inline constexpr std::size_t kDdsPixelFormatOffset = 0x4C;  // CORRECTED, not 0x50
inline constexpr std::size_t kDdsPixelFormatSize = 32;
inline constexpr std::uint32_t kDdsPixelFormatSizeValue = 32;
/// Total bytes a DDS header occupies, magic included.
inline constexpr std::size_t kDdsHeaderTotal = 4 + 124;

/// DDS_HEADER.dwFlags, standard values. Which of these the corpus actually sets
/// is measured at parse time and reported, not assumed.
inline constexpr std::uint32_t kDdsFlagCaps = 0x00000001u;
inline constexpr std::uint32_t kDdsFlagHeight = 0x00000002u;
inline constexpr std::uint32_t kDdsFlagWidth = 0x00000004u;
inline constexpr std::uint32_t kDdsFlagPitch = 0x00000008u;
inline constexpr std::uint32_t kDdsFlagPixelFormat = 0x00001000u;
inline constexpr std::uint32_t kDdsFlagMipMapCount = 0x00020000u;
inline constexpr std::uint32_t kDdsFlagLinearsize = 0x00008000u;
inline constexpr std::uint32_t kDdsFlagDepth = 0x00800000u;

/// DDS_PIXELFORMAT.dwFlags.
inline constexpr std::uint32_t kPfFlagAlphaPixels = 0x00000001u;
inline constexpr std::uint32_t kPfFlagAlpha = 0x00000002u;
inline constexpr std::uint32_t kPfFlagFourCC = 0x00000004u;
inline constexpr std::uint32_t kPfFlagRgb = 0x00000040u;
inline constexpr std::uint32_t kPfFlagYuv = 0x00000200u;

/// The block formats the corpus contains, and ONLY those. BC7/ATI2/DX10 are
/// absent from 10,587 payloads, so they are absent here; a payload declaring one
/// is REJECTED rather than accepted on the strength of the DDS spec.
enum class DdsBlockFormat : std::uint8_t {
    kNone = 0,  ///< dwFourCC == 0: not a block format. 358 payloads.
    kDxt1,      ///< BC1. 8,098 payloads.
    kDxt3,      ///< BC2. 1,539 payloads.
    kDxt5,      ///< BC3. 592 payloads.
    kUnsupported,  ///< a FOURCC the corpus never contains
};

[[nodiscard]] const char* dds_block_format_name(DdsBlockFormat f) noexcept;
/// Bytes per 4x4 block: 8 for DXT1, 16 for DXT3/DXT5. Returns 0 for kNone,
/// which has no block arithmetic and must be handled by its own path.
[[nodiscard]] constexpr std::uint32_t dds_bytes_per_block(DdsBlockFormat f) noexcept {
    switch (f) {
        case DdsBlockFormat::kDxt1: return 8;
        case DdsBlockFormat::kDxt3: return 16;
        case DdsBlockFormat::kDxt5: return 16;
        case DdsBlockFormat::kNone:
        case DdsBlockFormat::kUnsupported: return 0;
    }
    return 0;
}

struct DdsPixelFormat {
    std::uint32_t dwSize = 0;
    std::uint32_t dwFlags = 0;
    /// Recorded RAW, as P1-FMT.2 did, before any standard label is applied.
    std::uint32_t dwFourCC = 0;
    std::uint32_t dwRGBBitCount = 0;
    std::uint32_t dwRBitMask = 0;
    std::uint32_t dwGBitMask = 0;
    std::uint32_t dwBBitMask = 0;
    std::uint32_t dwABitMask = 0;

    [[nodiscard]] DdsBlockFormat block_format() const noexcept;
    [[nodiscard]] bool has_flag(std::uint32_t f) const noexcept {
        return (dwFlags & f) == f;
    }
};

struct DdsHeader {
    std::uint32_t dwSize = 0;
    std::uint32_t dwFlags = 0;
    std::uint32_t dwHeight = 0;
    std::uint32_t dwWidth = 0;
    std::uint32_t dwPitchOrLinearSize = 0;
    std::uint32_t dwDepth = 0;
    std::uint32_t dwMipMapCount = 0;
    std::uint32_t dwCaps = 0;
    std::uint32_t dwCaps2 = 0;
    DdsPixelFormat pixel_format{};

    [[nodiscard]] DdsBlockFormat block_format() const noexcept {
        return pixel_format.block_format();
    }
    /// Effective level count. A declared 0 means one level, which is what the
    /// corpus means: 4,135 of 10,587 payloads declare 0 and none declares 1.
    [[nodiscard]] constexpr std::uint32_t mip_levels() const noexcept {
        return dwMipMapCount == 0 ? 1u : dwMipMapCount;
    }
    [[nodiscard]] constexpr bool has_flag(std::uint32_t f) const noexcept {
        return (dwFlags & f) == f;
    }
    [[nodiscard]] constexpr bool is_cubemap() const noexcept {
        return (dwCaps2 & 0x00000200u) != 0;
    }
};

/// What a parse learned about the payload, beyond the header fields. Reported so
/// a caller can distinguish "parsed" from "parsed AND self-consistent".
struct DdsValidation {
    /// From format x dims x mips, in the host's size_t (32 bits on i686).
    /// Byte arithmetic is checked in 64 bits against SIZE_MAX before narrowing;
    /// otherwise large image metadata could wrap and pass the outer bound.
    /// Parsing reads the header, not the image pixels described by this count.
    std::size_t expected_image_bytes = 0;
    /// resource_size - 128 - expected_image_bytes. P1-FMT.2 measured exactly
    /// three values corpus-wide: 0 (10,245), +1024 (329), -128 (13).
    /// `resource_size` is 0 when the caller had no outer bound to subtract.
    std::int64_t residual = 0;
    bool residual_known = false;
    /// False only when the declared level count is LARGER than the dimensions
    /// can supply, i.e. the chain had to be clamped at the 4x4 floor and levels
    /// remained. Such a header claims levels that cannot exist.
    ///
    /// It is deliberately NOT the other direction. A chain that ends above 4x4
    /// (64x64 with dwMipMapCount 4 is 64->32->16->8) is a real, common payload:
    /// 2,429 of them in the corpus. Concluding "the count must reach 4x4"
    /// rejected them, and the corpus tool reported 350 failures, which is what
    /// exposed the error. How many levels an author stores is their choice; only
    /// an impossible count is a defect.
    bool mip_chain_consistent = true;
    /// True when dwPitchOrLinearSize equals the computed top-mip size. Holds in
    /// 10,228 of 10,229 block payloads in the corpus; the one exception is a
    /// non-block texture where the field means something else, so this is only
    /// checked for block formats.
    bool pitch_matches_top_mip = false;
    /// Every dimension a power of two -- 10,587/10,587 in the corpus.
    bool dimensions_power_of_two = false;
};

struct ParsedDds {
    DdsHeader header{};
    DdsValidation validation{};
    /// Offset of the first image byte, i.e. 128. There is no wrapper, so this is
    /// a constant of the format rather than a discovered value.
    std::size_t image_offset = kDdsHeaderTotal;
    /// How many payload bytes this DDS actually occupies: header + image bytes.
    /// NOT the resource size -- the three measured residuals mean those differ.
    std::size_t image_bytes = 0;
};

/// Parses a DDS header from `data[0 .. size)`.
///
/// `declared_size` is the OUTER bound the caller has (a ResourceLocation size).
/// It is not trusted: a header claiming a size larger than the bound is a
/// rejection, not a truncation. Pass 0 to mean "no outer bound known" -- the
/// tests do that, and the real loader never does.
[[nodiscard]] Result<ParsedDds> parse_dds(const std::uint8_t* data,
                                          std::size_t size,
                                          std::size_t declared_size = 0);

/// Computes the image bytes for a block format over a mip chain. Public because
/// the corpus tool uses it as an independent check of the parser rather than
/// trusting the parser to validate itself.
[[nodiscard]] std::size_t expected_block_image_bytes(std::uint32_t width,
                                                     std::uint32_t height,
                                                     std::uint32_t mip_levels,
                                                     DdsBlockFormat format) noexcept;

[[nodiscard]] constexpr bool is_power_of_two(std::uint32_t v) noexcept {
    return v != 0 && (v & (v - 1)) == 0;
}

}  // namespace openusm::format

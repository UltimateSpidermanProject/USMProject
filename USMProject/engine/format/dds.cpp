#include "format/dds.h"

#include <cstring>
#include <limits>

namespace openusm::format {
namespace {

/// Bounded little-endian reads. Every accessor takes the buffer size and returns
/// false rather than reading past the end, so a 3-byte file cannot produce a
/// plausible header. The checks are `at + n <= size` with `at <= size` first, so
/// a huge `at` cannot wrap the addition.
bool rd32(const std::uint8_t* d, std::size_t size, std::size_t at, std::uint32_t& out) noexcept {
    if (d == nullptr || at > size || size - at < 4) {
        return false;
    }
    out = static_cast<std::uint32_t>(d[at]) |
          (static_cast<std::uint32_t>(d[at + 1]) << 8) |
          (static_cast<std::uint32_t>(d[at + 2]) << 16) |
          (static_cast<std::uint32_t>(d[at + 3]) << 24);
    return true;
}

/// The single byte where a FOURCC lives, compared against "DXT1" etc. Returns
/// kUnsupported for a FOURCC the corpus does not contain. This is where the
/// absence of BC7/ATI2/DX10 is enforced rather than merely documented.
DdsBlockFormat classify_fourcc(std::uint32_t cc) noexcept {
    if (cc == 0) {
        return DdsBlockFormat::kNone;
    }
    char f[5] = {static_cast<char>(cc & 0xFFu), static_cast<char>((cc >> 8) & 0xFFu),
                 static_cast<char>((cc >> 16) & 0xFFu),
                 static_cast<char>((cc >> 24) & 0xFFu), '\0'};
    // Compared as a 4-byte pattern, NOT with isalpha(): `isalpha` rejects
    // "DXT1" outright because `1` is not a letter. That mistake cost P1-FMT.2 a
    // whole pass and is called out in dds-analysis.md, so it is not repeated.
    if (std::memcmp(f, "DXT1", 4) == 0) return DdsBlockFormat::kDxt1;
    if (std::memcmp(f, "DXT3", 4) == 0) return DdsBlockFormat::kDxt3;
    if (std::memcmp(f, "DXT5", 4) == 0) return DdsBlockFormat::kDxt5;
    return DdsBlockFormat::kUnsupported;
}

/// One mip level's block count: ceil(w/4) * ceil(h/4). A DXT1/DXT3/DXT5 level
/// is a grid of 4x4 blocks, and the smallest legal level is 4x4, so dimensions
/// clamp at 4 rather than at 1. Returns 0 on overflow.
std::uint64_t level_blocks(std::uint32_t w, std::uint32_t h) noexcept {
    const std::uint64_t bw = (static_cast<std::uint64_t>(w) + 3u) / 4u;
    const std::uint64_t bh = (static_cast<std::uint64_t>(h) + 3u) / 4u;
    return bw * bh;
}

// Keep the existing 1 TiB refusal and also require a representable size_t.
// Check before multiplication/addition, including raw pixels whose bit depth
// can make an otherwise valid uint64_t pixel count overflow when multiplied.
bool accumulate_image_bytes(std::uint64_t units, std::uint64_t bytes_per_unit,
                            std::uint64_t& total) noexcept {
    constexpr std::uint64_t byte_ceiling = 1ull << 40;
    constexpr std::uint64_t size_limit = std::numeric_limits<std::size_t>::max();
    constexpr std::uint64_t limit = size_limit < byte_ceiling ? size_limit : byte_ceiling;
    if (bytes_per_unit == 0 || total > limit ||
        units > (limit - total) / bytes_per_unit) {
        return false;
    }
    total += units * bytes_per_unit;
    return true;
}

std::uint32_t half_rounded_up(std::uint32_t value) noexcept {
    // Unlike (value + 1) / 2, this remains valid for UINT32_MAX.
    return value / 2u + value % 2u;
}

/// The mip chain, walked level by level. Kept separate from the parser so a
/// test can check the arithmetic directly.
std::size_t block_image_bytes(std::uint32_t w, std::uint32_t h, std::uint32_t levels,
                              std::uint32_t bytes_per_block, bool& consistent) noexcept {
    std::uint64_t total = 0;
    std::uint32_t cw = w;
    std::uint32_t ch = h;
    bool clamped = false;
    for (std::uint32_t i = 0; i < levels; ++i) {
        const std::uint64_t blocks = level_blocks(cw, ch);
        if (!accumulate_image_bytes(blocks, bytes_per_block, total)) {
            consistent = false;
            return 0;
        }
        if (i + 1 < levels) {
            // Each level halves, floored at 4 -- below that a block level is the
            // minimum, so 4x4 is where a chain legitimately stops.
            // `(w+1)/2` rounds UP so an odd dimension does not lose a block row
            // between levels: 9 -> 5 -> 3, where `w/2` would give 9 -> 4 and the
            // chain would stop halving one level early.
            if (cw <= 4 || ch <= 4) {
                clamped = true;  // the declared count outran the dimensions
            }
            cw = cw > 4 ? half_rounded_up(cw) : 4;
            ch = ch > 4 ? half_rounded_up(ch) : 4;
        }
    }
    // ONLY "too many levels" is an inconsistency. "The count ran out above 4x4"
    // is NOT, and treating it as one rejected real corpus payloads: 64x64 with
    // dwMipMapCount 4 is a four-level chain 64->32->16->8, ending at 8x8 rather
    // than 4x4, and texture_verify measured 2,429 such payloads parsing. A
    // declared count is the author's choice of how many levels to store; only a
    // count that cannot exist is a lie.
    consistent = !clamped;
    return static_cast<std::size_t>(total);
}

}  // namespace

const char* dds_block_format_name(DdsBlockFormat f) noexcept {
    switch (f) {
        case DdsBlockFormat::kNone: return "none";
        case DdsBlockFormat::kDxt1: return "DXT1";
        case DdsBlockFormat::kDxt3: return "DXT3";
        case DdsBlockFormat::kDxt5: return "DXT5";
        case DdsBlockFormat::kUnsupported: return "unsupported";
    }
    return "unknown";
}

DdsBlockFormat DdsPixelFormat::block_format() const noexcept {
    if (!has_flag(kPfFlagFourCC)) {
        return DdsBlockFormat::kNone;
    }
    return classify_fourcc(dwFourCC);
}

std::size_t expected_block_image_bytes(std::uint32_t width, std::uint32_t height,
                                       std::uint32_t mip_levels,
                                       DdsBlockFormat format) noexcept {
    const std::uint32_t bpb = dds_bytes_per_block(format);
    if (bpb == 0) {
        return 0;  // kNone has no block arithmetic; its path is the raw path
    }
    bool consistent = false;
    return block_image_bytes(width, height, mip_levels == 0 ? 1u : mip_levels,
                             bpb, consistent);
}

Result<ParsedDds> parse_dds(const std::uint8_t* data, std::size_t size,
                             std::size_t declared_size) {
    if (data == nullptr) {
        return Error::ReadFailed;
    }
    if (size < 4) {
        return Error::TruncatedInput;
    }
    // "DDS " -- recorded before anything else so a non-DDS payload is rejected
    // as a non-DDS payload and not parsed as a broken header.
    if (!(data[0] == 'D' && data[1] == 'D' && data[2] == 'S' && data[3] == ' ')) {
        return Error::BadMagic;
    }
    if (size < kDdsHeaderTotal) {
        return Error::TruncatedInput;
    }

    ParsedDds out;
    DdsHeader& h = out.header;

    if (!rd32(data, size, 0x04, h.dwSize)) return Error::TruncatedInput;
    if (h.dwSize != kDdsHeaderSizeValue) {
        return Error::BadSize;
    }
    if (!rd32(data, size, 0x08, h.dwFlags)) return Error::TruncatedInput;
    if (!rd32(data, size, 0x0C, h.dwHeight)) return Error::TruncatedInput;
    if (!rd32(data, size, 0x10, h.dwWidth)) return Error::TruncatedInput;
    if (!rd32(data, size, 0x14, h.dwPitchOrLinearSize)) return Error::TruncatedInput;
    if (!rd32(data, size, 0x18, h.dwDepth)) return Error::TruncatedInput;
    if (!rd32(data, size, 0x1C, h.dwMipMapCount)) return Error::TruncatedInput;
    if (!rd32(data, size, 0x6C, h.dwCaps)) return Error::TruncatedInput;
    if (!rd32(data, size, 0x70, h.dwCaps2)) return Error::TruncatedInput;

    // Pixel format at 0x4C, the CORRECTED offset. Reading `dwSize` at 0x50
    // (the spec's dwFlags position) is the mistake P1-FMT.2 made first.
    DdsPixelFormat& pf = h.pixel_format;
    if (!rd32(data, size, kDdsPixelFormatOffset + 0x00, pf.dwSize)) return Error::TruncatedInput;
    if (!rd32(data, size, kDdsPixelFormatOffset + 0x04, pf.dwFlags)) return Error::TruncatedInput;
    if (!rd32(data, size, kDdsPixelFormatOffset + 0x08, pf.dwFourCC)) return Error::TruncatedInput;
    if (!rd32(data, size, kDdsPixelFormatOffset + 0x0C, pf.dwRGBBitCount)) return Error::TruncatedInput;
    if (!rd32(data, size, kDdsPixelFormatOffset + 0x10, pf.dwRBitMask)) return Error::TruncatedInput;
    if (!rd32(data, size, kDdsPixelFormatOffset + 0x14, pf.dwGBitMask)) return Error::TruncatedInput;
    if (!rd32(data, size, kDdsPixelFormatOffset + 0x18, pf.dwBBitMask)) return Error::TruncatedInput;
    if (!rd32(data, size, kDdsPixelFormatOffset + 0x1C, pf.dwABitMask)) return Error::TruncatedInput;
    if (pf.dwSize != kDdsPixelFormatSizeValue) {
        return Error::BadSize;
    }

    // --- structural rejections ---
    if (h.dwWidth == 0 || h.dwHeight == 0) {
        return Error::BadSize;
    }
    // A cubemap or a 3D volume is not a thing this corpus contains. Rejecting
    // is stronger than accepting-and-ignoring, because a payload with dwDepth
    // set is a shape this parser has no correct handling for.
    if (h.is_cubemap()) {
        return Error::UnknownClassId;
    }
    // DirectXTex emits depth=1 with neither volume flag set for legacy 2D DDS.
    if (h.dwDepth > 1 || h.has_flag(kDdsFlagDepth) || (h.dwCaps2 & 0x00200000u) != 0) {
        return Error::UnknownClassId;
    }
    const DdsBlockFormat fmt = h.block_format();
    if (fmt == DdsBlockFormat::kUnsupported) {
        // A FOURCC outside {DXT1, DXT3, DXT5, 0}. DX10/BC7/ATI2 would land here.
        return Error::UnknownClassId;
    }

    // --- image size, and the bound the CALLER gave us ---
    const std::size_t avail = size - kDdsHeaderTotal;
    if (fmt == DdsBlockFormat::kNone) {
        // 358 corpus payloads are not block formats: the FOURCC flag is clear.
        // They split into exactly two classes, measured:
        //
        //   dwRGBBitCount 8,  pfFlags YUV (0x20)             329 payloads
        //   dwRGBBitCount 32, pfFlags ALPHAPIXELS|RGB (0x41)  26 payloads
        //   dwRGBBitCount 16, pfFlags ALPHAPIXELS|RGB (0x41)   3 payloads
        //
        // and their byte size is the UNCOMPRESSED one: sum over mip levels of
        // `w * h * dwRGBBitCount / 8`, with levels halving down to 1x1 (a pixel
        // level, so the floor is 1, not the block floor of 4).
        //
        // This was MEASURED, and the first attempt at it was wrong. An earlier
        // draft used `dwPitchOrLinearSize` as the top-mip size and halved the
        // line count per level. That formula agreed with the resource size for
        // 8 of 358 payloads and rejected 350 -- and the 8 it accepted were a
        // coincidence of the arithmetic, not evidence, because
        // `dwPitchOrLinearSize == w * bitcount / 8` holds for exactly those 8 and
        // for none of the other 350. A rule fitted to the 8 payloads that agreed
        // and rejected the rest is the shape of an overfitted guess.
        //
        // With `sum(w*h*bitcount/8)` the residual is 0 for all 29 ALPHAPIXELS|RGB
        // payloads and +1024 for all 329 YUV payloads -- the SAME two values the
        // block class produces. 358/358 accounted for, no residue.
        const std::uint32_t bpp8 = h.pixel_format.dwRGBBitCount;
        if (bpp8 == 0 || (bpp8 % 8u) != 0) {
            // A sub-byte or zero bit depth has no byte arithmetic defined here.
            return Error::BadSize;
        }
        const std::uint64_t bytes_per_pixel = bpp8 / 8u;
        std::uint64_t total = 0;
        std::uint32_t cw = h.dwWidth;
        std::uint32_t ch = h.dwHeight;
        const std::uint32_t levels = h.mip_levels();
        bool clamped = false;
        for (std::uint32_t i = 0; i < levels; ++i) {
            const std::uint64_t pixels = static_cast<std::uint64_t>(cw) * ch;
            if (!accumulate_image_bytes(pixels, bytes_per_pixel, total)) {
                return Error::BadSize;
            }
            if (i + 1 < levels) {
                if (cw <= 1u || ch <= 1u) {
                    clamped = true;
                }
                cw = cw > 1 ? half_rounded_up(cw) : 1u;
                ch = ch > 1 ? half_rounded_up(ch) : 1u;
            }
        }
        // The chain is consistent when the declared count actually reaches 1x1.
        // The corpus's uncompressed payloads all declare 0 (one level) or a real
        // chain, and 1 never occurs -- the same fact P1-FMT.2 recorded for the
        // block class.
        out.validation.expected_image_bytes = static_cast<std::size_t>(total);
        // Same rule as the block class, and for the same reason: only a count
        // larger than the dimensions can supply is inconsistent. A pixel chain
        // floors at 1x1 rather than 4x4, so `clamped` is the single test.
        out.validation.mip_chain_consistent = !clamped;
        // NOT measured to mean the top-mip size for this class: see above. Left
        // false rather than asserted, because claiming a match the data does not
        // carry is worse than reporting nothing.
        out.validation.pitch_matches_top_mip = false;
    } else {
        bool consistent = false;
        const std::size_t bytes = block_image_bytes(
            h.dwWidth, h.dwHeight, h.mip_levels(),
            dds_bytes_per_block(fmt), consistent);
        if (bytes == 0 && !consistent) {
            return Error::BadSize;
        }
        out.validation.expected_image_bytes = bytes;
        out.validation.mip_chain_consistent = consistent;
        // dwPitchOrLinearSize == computed top-mip, 10,228/10,229 in the corpus.
        // A successful chain already bounded this first level, so this wide
        // product is representable and never narrows before the comparison.
        const std::uint64_t top = level_blocks(h.dwWidth, h.dwHeight) *
                                 std::uint64_t{dds_bytes_per_block(fmt)};
        out.validation.pitch_matches_top_mip = (h.dwPitchOrLinearSize == top);
    }
    out.validation.dimensions_power_of_two =
        is_power_of_two(h.dwWidth) && is_power_of_two(h.dwHeight);

    out.image_bytes = out.validation.expected_image_bytes;

    // The outer bound. The caller's declared size must actually CONTAIN the
    // header plus the image; a header claiming more than the resource holds is a
    // rejection, never a silent truncation.
    if (declared_size != 0) {
        if (declared_size < kDdsHeaderTotal) {
            return Error::TruncatedInput;
        }
        if (out.image_bytes > declared_size - kDdsHeaderTotal) {
            return Error::TruncatedInput;
        }
        // The residual, reported and NOT enforced. P1-FMT.2 measured exactly
        // three values corpus-wide: 0 (10,245), +1024 (329), -128 (13). The
        // -128 class is the 13 concept-art outliers, and turning any of the
        // three into a parser rule would be inventing a constraint the data
        // does not impose.
        const std::uint64_t residual = declared_size - kDdsHeaderTotal - out.image_bytes;
        if (residual > std::uint64_t{std::numeric_limits<std::int64_t>::max()}) {
            return Error::BadSize;
        }
        out.validation.residual = static_cast<std::int64_t>(residual);
        out.validation.residual_known = true;
    }
    (void)avail;
    return out;
}

}  // namespace openusm::format

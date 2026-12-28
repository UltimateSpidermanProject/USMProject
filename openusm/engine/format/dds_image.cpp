#include "format/dds_image.h"

#include <algorithm>
#include <array>
#include <limits>
#include <new>
#include <stdexcept>

#include "format/dds.h"

namespace openusm::format {
namespace {

using Pixel = std::array<std::uint8_t, 4>;
using Palette = std::array<Pixel, 4>;

std::uint16_t le16(const std::uint8_t* data) noexcept {
    return static_cast<std::uint16_t>(std::uint32_t{data[0]} |
                                     (std::uint32_t{data[1]} << 8));
}

std::uint32_t le32(const std::uint8_t* data) noexcept {
    return std::uint32_t{data[0]} | (std::uint32_t{data[1]} << 8) |
           (std::uint32_t{data[2]} << 16) | (std::uint32_t{data[3]} << 24);
}

std::uint32_t half_dimension(std::uint32_t value) noexcept {
    // Match the existing DDS parser's rounded-up halving, with logical pixels
    // allowed below four while the compressed block still occupies 4x4 texels.
    return value > 1 ? value / 2u + value % 2u : 1u;
}

Pixel rgb565(std::uint16_t word) noexcept {
    const std::uint32_t r = word >> 11;
    const std::uint32_t g = (word >> 5) & 63u;
    const std::uint32_t b = word & 31u;
    return {{static_cast<std::uint8_t>((r << 3) | (r >> 2)),
             static_cast<std::uint8_t>((g << 2) | (g >> 4)),
             static_cast<std::uint8_t>((b << 3) | (b >> 2)), 255}};
}

Palette colors(const std::uint8_t* block, bool force_four) noexcept {
    const std::uint16_t first = le16(block);
    const std::uint16_t second = le16(block + 2);
    Palette palette{};
    palette[0] = rgb565(first);
    palette[1] = rgb565(second);
    for (std::size_t channel = 0; channel < 3; ++channel) {
        const std::uint32_t a = palette[0][channel];
        const std::uint32_t b = palette[1][channel];
        if (force_four || first > second) {
            palette[2][channel] = static_cast<std::uint8_t>((2u * a + b + 1u) / 3u);
            palette[3][channel] = static_cast<std::uint8_t>((a + 2u * b + 1u) / 3u);
        } else {
            palette[2][channel] = static_cast<std::uint8_t>((a + b) / 2u);
        }
    }
    palette[2][3] = 255;
    if (force_four || first > second) palette[3][3] = 255;
    // Otherwise palette[3] stays RGBA zero, including when endpoints are equal.
    return palette;
}

std::array<std::uint8_t, 8> alphas(const std::uint8_t* block) noexcept {
    std::array<std::uint8_t, 8> palette{};
    const std::uint32_t a = block[0];
    const std::uint32_t b = block[1];
    palette[0] = block[0];
    palette[1] = block[1];
    if (a > b) {
        for (std::uint32_t i = 2; i < 8; ++i) {
            palette[i] = static_cast<std::uint8_t>(((8u - i) * a + (i - 1u) * b + 3u) / 7u);
        }
    } else {
        for (std::uint32_t i = 2; i < 6; ++i) {
            palette[i] = static_cast<std::uint8_t>(((6u - i) * a + (i - 1u) * b + 2u) / 5u);
        }
        palette[6] = 0;
        palette[7] = 255;
    }
    return palette;
}

void decode_block(const std::uint8_t* block, DdsBlockFormat format,
                  std::array<Pixel, 16>& output) noexcept {
    const bool bc1 = format == DdsBlockFormat::kDxt1;
    const std::uint8_t* color_block = block + (bc1 ? 0 : 8);
    const Palette palette = colors(color_block, !bc1);
    const std::uint32_t selectors = le32(color_block + 4);
    std::array<std::uint8_t, 8> alpha{};
    std::uint64_t alpha_selectors = 0;
    if (format == DdsBlockFormat::kDxt5) {
        alpha = alphas(block);
        for (std::size_t byte = 0; byte < 6; ++byte) {
            alpha_selectors |= std::uint64_t{block[byte + 2]} << (8u * byte);
        }
    }
    for (std::size_t pixel = 0; pixel < 16; ++pixel) {
        output[pixel] = palette[(selectors >> (2u * pixel)) & 3u];
        if (format == DdsBlockFormat::kDxt3) {
            const unsigned shift = static_cast<unsigned>(4u * (pixel % 2u));
            const unsigned nibble = (block[pixel / 2u] >> shift) & 15u;
            output[pixel][3] = static_cast<std::uint8_t>(nibble * 17u);
        } else if (format == DdsBlockFormat::kDxt5) {
            output[pixel][3] = alpha[(alpha_selectors >> (3u * pixel)) & 7u];
        }
    }
}

}  // namespace

namespace {
enum class RawFormat { kNone, kP8, kArgb4444, kArgb8888 };

RawFormat raw_format(const DdsPixelFormat& pf) noexcept {
    if (pf.dwFourCC != 0) return RawFormat::kNone;
    if (pf.dwFlags == 0x20 && pf.dwRGBBitCount == 8 &&
        !(pf.dwRBitMask | pf.dwGBitMask | pf.dwBBitMask | pf.dwABitMask)) return RawFormat::kP8;
    if (pf.dwFlags != 0x41) return RawFormat::kNone;
    if (pf.dwRGBBitCount == 16 && pf.dwRBitMask == 0xf00 && pf.dwGBitMask == 0xf0 &&
        pf.dwBBitMask == 0xf && pf.dwABitMask == 0xf000) return RawFormat::kArgb4444;
    if (pf.dwRGBBitCount == 32 && pf.dwRBitMask == 0xff0000 && pf.dwGBitMask == 0xff00 &&
        pf.dwBBitMask == 0xff && pf.dwABitMask == 0xff000000) return RawFormat::kArgb8888;
    return RawFormat::kNone;
}
}

bool dds_image_format_supported(const DdsPixelFormat& pf) noexcept {
    return dds_bytes_per_block(pf.block_format()) != 0 || raw_format(pf) != RawFormat::kNone;
}

Result<DdsImage> decode_dds_image(const std::uint8_t* data, std::size_t size,
                                std::uint32_t mip_level) {
    // This diagnostic decoder accepts at most a logical u32 ceil-half chain.
    // Preflight only the known header field to bound the existing parser's
    // loop on a deliberately huge count; all other validation remains there.
    if (data != nullptr && size >= kDdsHeaderTotal &&
        data[0] == 'D' && data[1] == 'D' && data[2] == 'S' && data[3] == ' ' &&
        le32(data + 0x1C) > 33u) {
        return Error::BadSize;
    }
    const auto parsed = parse_dds(data, size, size);
    if (!parsed) return parsed.error();
    const DdsBlockFormat format = parsed->header.block_format();
    const std::uint32_t block_bytes = dds_bytes_per_block(format);
    const auto raw = raw_format(parsed->header.pixel_format);
    if (!dds_image_format_supported(parsed->header.pixel_format)) return Error::UnknownClassId;
    const auto raw_pixel_bytes = parsed->header.pixel_format.dwRGBBitCount/8;

    const std::uint32_t levels = parsed->header.mip_levels();
    if (mip_level >= levels) return Error::OffsetOutOfRange;
    std::uint32_t logical_levels = 1;
    std::uint32_t width = parsed->header.dwWidth;
    std::uint32_t height = parsed->header.dwHeight;
    while (width > 1 || height > 1) {
        width = half_dimension(width);
        height = half_dimension(height);
        ++logical_levels;
    }
    if (levels > logical_levels) return Error::ValidationFailed;

    width = parsed->header.dwWidth;
    height = parsed->header.dwHeight;
    std::size_t at = parsed->image_offset;
    if (at > size || width == 0 || height == 0) return Error::BadSize;
    const auto* palette = data + at;
    // SOURCE_CODE: PC nglLoadTextureDDS passes the first 1024 bytes to
    // nglCreatePalette as 256 PALETTEENTRY (RGBA) records, then advances.
    if (raw == RawFormat::kP8) {
        if (size-at < 1024) return Error::TruncatedInput;
        at += 1024;
    }
    for (std::uint32_t level = 0; level <= mip_level; ++level) {
        std::size_t bytes = 0;
        if (raw == RawFormat::kNone) {
            bytes = expected_block_image_bytes(width, height, 1, format);
        } else {
            constexpr auto limit = std::numeric_limits<std::size_t>::max();
            if (width > limit/raw_pixel_bytes || height > limit/(std::size_t{width}*raw_pixel_bytes))
                return Error::BadSize;
            bytes = std::size_t{width}*height*raw_pixel_bytes;
        }
        if (bytes == 0) return Error::BadSize;
        if (at > size || bytes > size - at) return Error::TruncatedInput;
        if (level == mip_level) break;
        at += bytes;  // The preceding subtraction proves this cannot wrap.
        width = half_dimension(width);
        height = half_dimension(height);
    }

    constexpr std::size_t maximum = std::numeric_limits<std::size_t>::max();
    if (std::uint64_t{width} > maximum / 4u) return Error::BadSize;
    const std::size_t stride = static_cast<std::size_t>(width) * 4u;
    if (std::uint64_t{height} > maximum / stride) return Error::BadSize;
    const std::size_t output_size = stride * static_cast<std::size_t>(height);
    DdsImage image;
    image.width = width;
    image.height = height;
    image.row_stride = stride;
    if (output_size > image.rgba.max_size()) return Error::BadSize;
    try {
        image.rgba.resize(output_size);
    } catch (const std::bad_alloc&) {
        return Error::OutOfMemory;
    } catch (const std::length_error&) {
        return Error::BadSize;
    }

    if (raw != RawFormat::kNone) {
        for (std::size_t i = 0; i < output_size; i += 4, at += raw_pixel_bytes) {
            auto* dst = image.rgba.data()+i;
            if (raw == RawFormat::kP8) {
                std::copy_n(palette+std::size_t{data[at]}*4, 4, dst);
            } else if (raw == RawFormat::kArgb4444) {
                dst[0] = static_cast<std::uint8_t>((data[at+1] & 15)*17);
                dst[1] = static_cast<std::uint8_t>((data[at] >> 4)*17);
                dst[2] = static_cast<std::uint8_t>((data[at] & 15)*17);
                dst[3] = static_cast<std::uint8_t>((data[at+1] >> 4)*17);
            } else {
                dst[0] = data[at+2]; dst[1] = data[at+1];
                dst[2] = data[at]; dst[3] = data[at+3];
            }
        }
        return image;
    }

    const std::size_t block_columns = static_cast<std::size_t>((std::uint64_t{width} + 3u) / 4u);
    const std::size_t block_rows = static_cast<std::size_t>((std::uint64_t{height} + 3u) / 4u);
    std::array<Pixel, 16> pixels{};
    for (std::size_t by = 0; by < block_rows; ++by) {
        for (std::size_t bx = 0; bx < block_columns; ++bx) {
            decode_block(data + at, format, pixels);
            at += block_bytes;
            for (std::size_t py = 0; py < 4; ++py) {
                const std::size_t y = by * 4u + py;
                if (y >= height) continue;
                for (std::size_t px = 0; px < 4; ++px) {
                    const std::size_t x = bx * 4u + px;
                    if (x >= width) continue;
                    const Pixel& value = pixels[py * 4u + px];
                    const std::size_t destination = y * stride + x * 4u;
                    for (std::size_t channel = 0; channel < 4; ++channel) {
                        image.rgba[destination + channel] = value[channel];
                    }
                }
            }
        }
    }
    return image;
}

}  // namespace openusm::format

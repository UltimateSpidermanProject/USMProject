// CPU inspection image from one bounded, explicitly supplied DDS payload.
// Supports the BC, indexed and RGB formats used by the PC texture packs.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "core/result.h"

namespace openusm::format {

struct DdsPixelFormat;

struct DdsImage {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::size_t row_stride = 0;
    // Owned, tightly packed R,G,B,A bytes; top-left origin, rows top to bottom.
    // No gamma/sRGB conversion or alpha premultiplication is performed.
    std::vector<std::uint8_t> rgba;
};

// Parses DDS with the supplied byte extent as its outer bound, then decodes one
// declared mip. Supports BC1/2/3, P8 with an embedded RGBA palette, A4R4G4B4
// and A8R8G8B8. Other formats return UnknownClassId. Payload errors from
// the DDS parser propagate. Missing mip => OffsetOutOfRange; a declaration
// exceeding the logical ceil-half/min-1 chain => ValidationFailed. A count
// above 33 is rejected as BadSize before entering the metadata parser's loop.
// The parser's physical-min-4 consistency flag is not a pixel-decoding gate.
//
// Diagnostic precision: RGB565 endpoints use high-bit replication; RGB thirds
// use +1 before /3, midpoints truncate; BC3 alphas use +3 before /7 or +2 before
// /5, following Microsoft's D3D9 examples. Transparent BC1 texels are zero RGBA.
// The returned pixels own their storage and do not borrow from data.
[[nodiscard]] Result<DdsImage> decode_dds_image(
    const std::uint8_t* data, std::size_t size, std::uint32_t mip_level = 0);
[[nodiscard]] bool dds_image_format_supported(const DdsPixelFormat& format) noexcept;

}  // namespace openusm::format

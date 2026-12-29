#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "core/result.h"

namespace openusm::format {

struct PcanimChannelSamples {
    // Frame-major quantized values. Frame 0 holds the initial value, frame 1
    // holds the first delta, and later frames hold predictor residuals.
    std::vector<std::int32_t> values;
    std::size_t bits_consumed = 0;
};

// Decodes the audited PC scalar streams used by 0x10003 and 0x10000. The caller
// supplies the bounded bitstream, one descriptor byte per active scalar channel,
// the number of frames to read, and the clip's bit-17 wide-quantizer flag.
// Frames 0/1 use fixed widths. Frame 2 onward supports PC dispatch indices
// 0–29 and 33–60. Other indices fail when residuals are requested.
// The output is suitable for subsequent predictor integration and scaling.
// The caller owns clip/skeleton association and the mask-to-channel mapping.
// Evidence: analysis/p2_pcanim_decoder_prefix_audit.py and p2_pcanim_torso_audit.py.
[[nodiscard]] Result<PcanimChannelSamples> decode_pcanim_channels(
    const std::uint8_t* stream, std::size_t stream_size,
    const std::uint8_t* descriptors, std::size_t channels,
    std::size_t frames, bool wide) noexcept;

// Generic PC 0x10200 length-delimited scalar and quaternion streams.
[[nodiscard]] Result<std::vector<float>> decode_generic_scalar(
    const std::uint8_t* data, std::size_t size, std::size_t frames, float scale) noexcept;
[[nodiscard]] Result<std::vector<std::array<float, 4>>> decode_generic_rotation(
    const std::uint8_t* data, std::size_t size, std::size_t frames, float scale) noexcept;

}  // namespace openusm::format

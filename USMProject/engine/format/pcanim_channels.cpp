#include "format/pcanim_channels.h"

#include <array>
#include <cmath>
#include <limits>
#include <new>

namespace openusm::format {
namespace {

class BitReader {
public:
    BitReader(const std::uint8_t* data, std::size_t size) noexcept
        : data_(data), size_bits_(size * 8) {}

    // Callers request at most 32 bits. Return an error before touching the
    // buffer, including reads that straddle the last byte.
    Result<std::uint32_t> take(unsigned count) noexcept {
        if (count > size_bits_ - cursor_) return Error::TruncatedInput;
        const std::size_t byte = cursor_ / 8;
        const auto shift = static_cast<unsigned>(cursor_ % 8);
        const unsigned bytes = (shift + count + 7) / 8;
        std::uint64_t window = 0;
        for (unsigned i = 0; i < bytes; ++i) {
            window |= std::uint64_t{data_[byte + i]} << (8 * i);
        }
        cursor_ += count;
        return static_cast<std::uint32_t>((window >> shift) & ((std::uint64_t{1} << count) - 1));
    }

    std::size_t cursor() const noexcept { return cursor_; }
    bool seek(std::size_t bit) noexcept {
        if (bit > size_bits_) return false;
        cursor_ = bit;
        return true;
    }

private:
    const std::uint8_t* data_;
    std::size_t size_bits_;
    std::size_t cursor_ = 0;
};

struct Residual {
    std::int32_t value = 0;
    unsigned run = 1;
};

struct ResidualBranch {
    std::int16_t zero, one;
};

#include "format/pcanim_residual_table.inc"

bool supported(unsigned index) noexcept {
    return index <= 29 || (index >= 33 && index <= 60);
}

Result<Residual> read_residual(BitReader& bits, unsigned index) noexcept {
    if (index == 0) return Residual{};
    if (index >= 57) {
        // PC 0x5EE870 / 0x5EE910 / 0x5EE9B0 / 0x5EEA50.
        constexpr unsigned widths[]{10,11,16,24};
        const auto width = widths[index-57];
        const auto code = bits.take(width);
        if (!code) return code.error();
        if (!*code) return Residual{0,8};
        return Residual{static_cast<std::int32_t>(*code)-static_cast<std::int32_t>(1u<<(width-1)),1};
    }
    // Slots 33..46 alias 1..14 in the PC consumer's dispatch table.
    if (index >= 33 && index <= 46) index -= 32;
    auto node = kResidualRoots[index >= 47 ? 29 + (index - 47) : index - 1];
    while (node >= 0) {
        const auto bit = bits.take(1);
        if (!bit) return bit.error();
        const auto& branch = kResidualBranches[static_cast<std::size_t>(node)];
        node = *bit ? branch.one : branch.zero;
    }
    return kResidualLeaves[static_cast<std::size_t>(-1 - node)];
}

}  // namespace

Result<PcanimChannelSamples> decode_pcanim_channels(
    const std::uint8_t* stream, std::size_t stream_size,
    const std::uint8_t* descriptors, std::size_t channels,
    std::size_t frames, bool wide) noexcept {
    constexpr std::size_t kMaxSamples = 4u * 1024u * 1024u;
    constexpr std::size_t kMaxChannels = 4096u * 3u;
    constexpr std::size_t kMaxFrames = 65536;
    if (frames == 0 || frames > kMaxFrames || channels > kMaxChannels ||
        channels > kMaxSamples / frames ||
        stream_size > std::numeric_limits<std::size_t>::max() / 8) {
        return Error::BadSize;
    }
    if ((stream_size && !stream) || (channels && !descriptors)) return Error::TruncatedInput;
    if (channels == 0) return PcanimChannelSamples{};

    // PC width tables at 0x937230. The first sample uses the last entry.
    const std::array<unsigned, 4> widths = wide ? std::array<unsigned, 4>{4, 7, 12, 30}
                                               : std::array<unsigned, 4>{2, 4, 7, 20};
    std::size_t prefix_bits = channels * (widths.back() + 1);
    if (frames > 1) {
        for (std::size_t i = 0; i < channels; ++i) {
            if (frames > 2 && !supported(descriptors[i] & 63u)) return Error::ValidationFailed;
            prefix_bits += widths[descriptors[i] >> 6] + 1;
        }
    }
    if (prefix_bits > stream_size * 8) return Error::TruncatedInput;
    BitReader bits(stream, stream_size);
    try {
        PcanimChannelSamples output;
        output.values.reserve(frames * channels);
        for (std::size_t frame = 0; frame < frames && frame < 2; ++frame) {
            for (std::size_t channel = 0; channel < channels; ++channel) {
                const auto width = frame == 0 ? widths.back() : widths[descriptors[channel] >> 6];
                const auto raw = bits.take(width + 1);
                if (!raw) return raw.error();
                const auto magnitude = static_cast<std::int32_t>(*raw >> 1);
                output.values.push_back((*raw & 1) ? -magnitude : magnitude);
            }
        }
        if (frames > 2) {
            std::vector<Residual> runs(channels, Residual{0, 0});
            for (std::size_t frame = 2; frame < frames; ++frame) {
                for (std::size_t channel = 0; channel < channels; ++channel) {
                    auto& run = runs[channel];
                    if (run.run == 0) {
                        const auto decoded = read_residual(bits, descriptors[channel] & 63u);
                        if (!decoded) return decoded.error();
                        run = *decoded;
                    }
                    output.values.push_back(run.value);
                    --run.run;
                }
            }
        }
        output.bits_consumed = bits.cursor();
        return output;
    } catch (const std::bad_alloc&) {
        return Error::OutOfMemory;
    }
}

namespace {

std::uint32_t generic_bits(BitReader& bits, unsigned width) {
    const auto value = bits.take(width);
    if (!value) throw value.error();
    return *value;
}

std::int32_t signed_word(std::uint32_t word) noexcept {
    return word <= 0x7fffffffu ? static_cast<std::int32_t>(word)
        : -1-static_cast<std::int32_t>(~word);
}

std::int32_t generic_wide_sample(BitReader& bits) {
    if (generic_bits(bits,1)) return signed_word(generic_bits(bits,32));
    return static_cast<std::int32_t>(generic_bits(bits,16))-32768;
}

// The scalar (0x78DF40) and quaternion (0x7920C0) initial deltas
// share the small form, with different exponent fields in the other forms.
std::int32_t generic_initial_delta(BitReader& bits, bool rotation) {
    auto peek = bits;
    const auto prefix = generic_bits(peek,5);
    unsigned power = 0, value = 0;
    if (prefix == 0) {
        const auto head = generic_bits(bits,12);
        power = ((head>>5)&15)+(rotation ? 9u : 17u);
        value = head>>9;
    } else if (prefix & 1u) {
        const unsigned exponent_bits = rotation ? 3 : 4;
        const auto head = generic_bits(bits,exponent_bits+4);
        power = ((head>>1)&((1u<<exponent_bits)-1))+1;
        value = head>>(exponent_bits+1);
    } else {
        return static_cast<std::int32_t>(generic_bits(bits,5)>>1)-8;
    }
    const auto signed_value = static_cast<std::int32_t>(value) - ((value & 4u) ? 0 : 7);
    return signed_word(static_cast<std::uint32_t>(signed_value) << (power & 31u));
}

std::int32_t generic_quat_sample(BitReader& bits) {
    constexpr std::array<unsigned, 4> widths{3,5,8,21}; // PC 0x946DC0
    const auto value = generic_bits(bits,widths[generic_bits(bits,2)]);
    const auto magnitude = static_cast<std::int32_t>(value>>1);
    return value & 1u ? -magnitude : magnitude;
}

std::int32_t generic_residual(BitReader& bits, unsigned index, Residual& run) {
    // The generic dispatch at 0x946DD0 shares these prefix trees with
    // character streams (differential prefix and word-boundary comparison).
    if (index == 30 || index == 31 || index == 62 || index == 63)
        return signed_word(generic_bits(bits,32));
    if (index == 32) index = 0;
    if (!supported(index)) throw Error::UnknownClassId;
    if (run.run == 0) {
        const auto next = read_residual(bits,index);
        if (!next) throw next.error();
        run = *next;
    }
    --run.run;
    return run.value;
}

using Quaternion = std::array<float, 4>;

Quaternion generic_quaternion(float x, float y, float z) noexcept {
    return {x,y,z,std::sqrt(std::abs(1-x*x-y*y-z*z))};
}

Quaternion generic_rotation_step(const Quaternion& a, const Quaternion& b) noexcept {
    return {a[3]*b[0]+a[0]*b[3]+a[1]*b[2]-a[2]*b[1],
            a[3]*b[1]+a[1]*b[3]+a[2]*b[0]-a[0]*b[2],
            a[3]*b[2]+a[2]*b[3]+a[0]*b[1]-a[1]*b[0],
            a[3]*b[3]-a[0]*b[0]-a[1]*b[1]-a[2]*b[2]};
}

bool valid_generic_track(const std::uint8_t* data, std::size_t size,
                         std::size_t frames, float scale) noexcept {
    return data && size > 0 && size <= 255 && frames > 0 && frames <= 4096 && std::isfinite(scale);
}

}  // namespace

Result<std::vector<float>> decode_generic_scalar(
    const std::uint8_t* data, std::size_t size, std::size_t frames, float scale) noexcept {
    if (!valid_generic_track(data,size,frames,scale)) return Error::BadSize;
    try {
        BitReader bits(data,size);
        const auto index = generic_bits(bits,5)+(scale < 0 ? 32u : 0u);
        std::int64_t position = generic_wide_sample(bits);
        std::int64_t velocity = scale < 0 ? generic_wide_sample(bits) : generic_initial_delta(bits,false);
        Residual run{0,0};
        std::vector<float> out;
        out.reserve(frames);
        for (std::size_t frame = 0; frame < frames; ++frame) {
            if (frame > 1) velocity += generic_residual(bits,index,run);
            if (frame > 0) position += velocity;
            const float sample = static_cast<float>(position)*std::abs(scale);
            if (!std::isfinite(sample)) return Error::ValidationFailed;
            out.push_back(sample);
        }
        return out;
    } catch (Error error) {
        return error;
    } catch (const std::bad_alloc&) {
        return Error::OutOfMemory;
    }
}

Result<std::vector<std::array<float, 4>>> decode_generic_rotation(
    const std::uint8_t* data, std::size_t size, std::size_t frames, float scale) noexcept {
    if (!valid_generic_track(data,size,frames,scale)) return Error::BadSize;
    try {
        BitReader bits(data,size);
        std::array<float,3> base{};
        std::array<std::vector<float>,3> delta;
        const auto units = std::abs(scale);
        for (std::size_t axis = 0; axis < 3; ++axis) {
            const auto jump = axis < 2 && generic_bits(bits,1) ? generic_bits(bits,11)+256u : 0u;
            const auto index = generic_bits(bits,5)+(scale < 0 ? 32u : 0u);
            base[axis] = static_cast<float>(generic_quat_sample(bits))*units*0.25f;
            std::int64_t velocity = scale < 0 ? generic_quat_sample(bits) : generic_initial_delta(bits,true);
            const auto next = bits.cursor()+jump;
            Residual run{0,0};
            delta[axis].reserve(frames-1);
            for (std::size_t frame = 1; frame < frames; ++frame) {
                if (frame > 1) velocity += generic_residual(bits,index,run);
                const float value = static_cast<float>(velocity)*units;
                if (!std::isfinite(value) || std::abs(value) > 1.01f) return Error::ValidationFailed;
                delta[axis].push_back(value);
            }
            if (jump && (bits.cursor() > next || !bits.seek(next))) return Error::BadSize;
        }
        std::vector<Quaternion> out;
        out.reserve(frames);
        out.push_back(generic_quaternion(base[0],base[1],base[2]));
        for (std::size_t i = 0; i+1 < frames; ++i) {
            const auto q = generic_rotation_step(
                generic_quaternion(delta[0][i],delta[1][i],delta[2][i]),out.back());
            if (!std::isfinite(q[3])) return Error::ValidationFailed;
            out.push_back(q);
        }
        return out;
    } catch (Error error) {
        return error;
    } catch (const std::bad_alloc&) {
        return Error::OutOfMemory;
    }
}

}  // namespace openusm::format

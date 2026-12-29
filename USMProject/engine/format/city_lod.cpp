#include "format/city_lod.h"

#include <cmath>
#include <cstring>
#include <new>

#include "core/byte_reader.h"
#include "format/generic_mash_header.h"

namespace openusm::format {
namespace {

template<class T>
T take(Result<T> result) {
    if (!result) throw result.error();
    return std::move(*result);
}

void require(bool condition, Error error = Error::ValidationFailed) {
    if (!condition) throw error;
}

float as_float(std::uint32_t bits) {
    float value;
    std::memcpy(&value, &bits, sizeof(value));
    require(std::isfinite(value));
    return value;
}

// mashable_vector descriptor: u16 count, 0x0100 in the upper half (the same
// form the DSG and SIN readers accept).
std::size_t vector_count(std::uint32_t descriptor) {
    require((descriptor >> 16) == 0x100);
    return descriptor & 0xffffu;
}

constexpr std::size_t kData = 0x10;          // after the generic mash header
constexpr std::size_t kDataSize = 0x18;      // +0, +4, two 8-byte vectors
constexpr std::size_t kStripSize = 0x48;     // 0x5404F5
constexpr std::size_t kBoxSize = 0x18;       // 0x535483 'lea [eax+eax*2]' x8
constexpr std::size_t kKeySize = 8;          // 0x52751F..0x52752B

}  // namespace

std::array<float, 3> CityLodStrip::centroid() const noexcept {
    std::array<float, 3> sum{};
    for (const auto& corner : corners)
        for (std::size_t axis = 0; axis < 3; ++axis) sum[axis] += corner[axis];
    for (auto& value : sum) value *= 0.25f;  // 0x55F708: 0x87E6F0 = 0.25
    return sum;
}

std::array<float, 4> city_lod_box_colour(std::uint16_t colour) noexcept {
    constexpr float scale = 1.0f / 255.0f;  // 0x871938
    return {static_cast<float>((colour & 0x1fu) << 3) * scale,
            static_cast<float>((colour >> 2) & 0xf8u) * scale,
            static_cast<float>((colour >> 7) & 0xf8u) * scale,
            static_cast<float>((colour >> 8) & 0x80u) * scale};
}

Result<CityLod> parse_pc_city_lod(const std::uint8_t* data, std::size_t size) noexcept {
    try {
        const auto header = take(mash::parse_generic_mash_header(data, size, 0));
        const auto mash_end = static_cast<std::size_t>(header.field_8);
        require(mash_end >= kData + kDataSize, Error::BadSize);
        ByteReader root(data, size);
        CityLod result;
        result.field_0 = take(root.u32_at(kData));
        result.field_4 = take(root.u32_at(kData + 4));
        require(take(root.u32_at(kData + 8)) == 0);  // unrelocated vector pointers
        require(take(root.u32_at(kData + 0x10)) == 0);
        const auto strip_count = vector_count(take(root.u32_at(kData + 0x0c)));
        const auto mesh_count = vector_count(take(root.u32_at(kData + 0x14)));
        root.seek(kData + kDataSize);
        require(strip_count <= (mash_end - root.offset()) / kStripSize, Error::TruncatedInput);
        const auto strip_start = root.offset();
        root.seek(strip_start + strip_count * kStripSize);
        result.strips.resize(strip_count);
        // The box arrays follow the strip images in strip order.
        for (std::size_t i = 0; i < strip_count; ++i) {
            auto& strip = result.strips[i];
            const auto at = strip_start + i * kStripSize;
            strip.field_0 = take(root.u32_at(at));
            require(take(root.u32_at(at + 4)) == 0);
            const auto boxes = vector_count(take(root.u32_at(at + 8)));
            for (std::size_t c = 0; c < 4; ++c)
                for (std::size_t axis = 0; axis < 3; ++axis)
                    strip.corners[c][axis] = as_float(take(root.u32_at(at + 0x0c + (c*3 + axis)*4)));
            strip.top = as_float(take(root.u32_at(at + 0x3c)));
            strip.field_40 = take(root.u32_at(at + 0x40));
            strip.field_44 = take(root.u32_at(at + 0x44));
            require(boxes <= (mash_end - root.offset()) / kBoxSize, Error::TruncatedInput);
            strip.boxes.resize(boxes);
            for (auto& box : strip.boxes) {
                const auto* bytes = take(root.bytes(kBoxSize));
                std::array<std::uint32_t, 6> words{};
                std::memcpy(words.data(), bytes, kBoxSize);
                for (std::size_t axis = 0; axis < 3; ++axis) box.position[axis] = as_float(words[axis]);
                box.colour = static_cast<std::uint16_t>(words[3] & 0xffffu);
                box.height = static_cast<std::uint16_t>(words[3] >> 16);
                box.width = bytes[0x10];
                box.depth = bytes[0x11];
                box.flags = bytes[0x12];
                box.yaw = bytes[0x13];
                box.tail = words[5];
            }
        }
        // The mesh-pointer storage (unrelocated, ignored) then pads to the
        // mash end; the resource keys 0x5274E0 reads start exactly there.
        require(mesh_count <= (mash_end - root.offset()) / 4, Error::TruncatedInput);
        root.seek(root.offset() + mesh_count * 4);
        require(mash_end - root.offset() < 8, Error::BadSize);
        root.seek(mash_end);
        require(mesh_count == (size - mash_end) / kKeySize && (size - mash_end) % kKeySize == 0,
                Error::BadSize);
        result.meshes.resize(mesh_count);
        for (auto& key : result.meshes) {
            key.name_hash = take(root.u32());
            key.key_type = take(root.u32());
        }
        require(root.offset() == size, Error::BadSize);
        return result;
    } catch (Error error) {
        return error;
    } catch (const std::bad_alloc&) {
        return Error::OutOfMemory;
    }
}

}  // namespace openusm::format

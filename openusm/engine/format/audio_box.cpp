#include "format/audio_box.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "core/byte_reader.h"

namespace openusm::format {

bool AudioBox::contains(const std::array<float, 3>& point) const noexcept {
    for (std::size_t axis = 0; axis < 3; ++axis) {
        float along = 0;
        for (std::size_t i = 0; i < 3; ++i) along += (point[i] - center[i]) * axes[axis][i];
        if (!(std::abs(along) <= half_extents[axis])) return false;
    }
    return true;
}

Result<std::vector<AudioBox>> parse_audio_boxes(const std::uint8_t* data, std::size_t size) {
    std::vector<AudioBox> boxes;
    const ByteReader reader(data, size);
    if (!data || !reader.u32_at(0)) return Error::TruncatedInput;
    if (size == 4) return boxes;
    const auto tree = reader.u32_at(0xa0);
    if (!tree || *tree > size - 4) return Error::TruncatedInput;
    std::size_t at = 4 + static_cast<std::size_t>(*tree);
    const auto ambient_count = reader.u32_at(at);
    if (!ambient_count || *ambient_count > (size - at) / 0x44) return Error::TruncatedInput;
    const auto ambients = at + 4;
    at = ambients + *ambient_count * std::size_t{0x44};
    const auto box_count = reader.u32_at(at);
    if (!box_count) return Error::TruncatedInput;
    const auto records = at + 4;
    // The records end the resource, and the boxes fit in the tree part.
    if (*box_count > size / 0x40 || records + *box_count * std::size_t{0x40} != size ||
        0xb0 + *box_count * std::size_t{0x4c} > 4 + static_cast<std::size_t>(*tree))
        return Error::ValidationFailed;
    const auto real = [&](std::size_t offset, float& out) {
        const auto bits = reader.u32_at(offset);
        if (!bits) return false;
        std::memcpy(&out, &*bits, sizeof(out));
        return std::isfinite(out);
    };
    for (std::size_t i = 0; i < *box_count; ++i) {
        AudioBox box;
        const auto node = 0xb0 + i * 0x4c, record = records + i * 0x40;
        const auto kind = reader.u32_at(node);
        if (!kind || (*kind & 0x7fu) != 8) return Error::ValidationFailed;
        bool ok = true;
        for (std::size_t k = 0; k < 3; ++k) {
            ok = ok && real(node + 4 + k * 4, box.center[k]) && real(node + 0x3c + k * 4, box.half_extents[k]);
            for (std::size_t c = 0; c < 3; ++c) ok = ok && real(node + 0x18 + (k * 3 + c) * 4, box.axes[k][c]);
        }
        if (!ok) return Error::ValidationFailed;
        const auto* text = reinterpret_cast<const char*>(data + record);
        box.name.assign(text, std::find(text, text + 0x20, '\0'));
        box.exterior = (*reader.u32_at(record + 0x20) & 1u) != 0;
        const auto count = *reader.u32_at(record + 0x24), first = *reader.u32_at(record + 0x2c);
        for (std::uint32_t k = 0; *ambient_count && k < count; ++k) {
            const auto index = static_cast<std::size_t>(first) + k;
            if (index >= *ambient_count) return Error::ValidationFailed;
            const auto row = ambients + index * 0x44;
            box.ambients.push_back({*reader.u32_at(row + 4), *reader.u32_at(row + 8), *reader.u32_at(row + 0x10)});
        }
        boxes.push_back(std::move(box));
    }
    return boxes;
}

}  // namespace openusm::format

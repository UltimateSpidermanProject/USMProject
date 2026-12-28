#include "format/map_triggers.h"

#include <cmath>
#include <cstring>

namespace openusm::format {

bool MapTrigger::contains(const std::array<float, 3>& point) const noexcept {
    const float x = point[0] - position[0], y = point[1] - position[1], z = point[2] - position[2];
    for (const auto& p : planes)
        if (p[0] * x + p[1] * y + p[2] * z > p[3]) return false;
    return true;
}

bool read_map_trigger(const std::uint8_t* r, MapTrigger& t) {
    t = {};
    for (std::size_t c = 0; c < 32 && r[c]; ++c) t.name += static_cast<char>(r[c]);
    t.dry = (r[0x20] & 1u) != 0;
    std::memcpy(t.planes.data(), r + 0x24, sizeof t.planes);
    std::memcpy(t.min.data(), r + 0x84, sizeof t.min);
    std::memcpy(t.max.data(), r + 0x90, sizeof t.max);
    std::memcpy(t.position.data(), r + 0x9C, sizeof t.position);
    for (const auto& p : t.planes)
        if (!(std::fabs(p[0] * p[0] + p[1] * p[1] + p[2] * p[2] - 1.0f) < 0.01f)) return false;
    return true;
}

Result<std::vector<MapTrigger>> parse_map_triggers(const std::uint8_t* data, std::size_t size) {
    constexpr std::size_t kHeader = 8;
    if (!data || size < kHeader) return Error::ValidationFailed;
    const auto word = [&](std::size_t at) {
        std::uint32_t v;
        std::memcpy(&v, data + at, sizeof v);
        return v;
    };
    const std::size_t count = word(4);
    if (word(0) != 6 || count > (size - kHeader) / kMapTriggerRecord) return Error::ValidationFailed;
    std::vector<MapTrigger> out(count);
    for (std::size_t i = 0; i < count; ++i)
        if (!read_map_trigger(data + kHeader + i * kMapTriggerRecord, out[i])) return Error::ValidationFailed;
    return out;
}

}  // namespace openusm::format

#include "world/glass_house.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace openusm::world::glass_house {

namespace {
constexpr std::size_t kHeader = 0x14, kBox = 0x48;
}

Result<House> parse_house(const std::uint8_t* data, std::size_t size) {
    if (!data || size < kHeader) return Error::ValidationFailed;
    std::uint32_t count = 0;
    std::memcpy(&count, data + 8, 4);
    if (count > (size - kHeader) / kBox) return Error::ValidationFailed;
    House out(count);
    for (std::size_t i = 0; i < count; ++i) {
        std::array<float, 18> f{};
        std::memcpy(f.data(), data + kHeader + i * kBox, kBox);
        auto& box = out[i];
        box.center = {f[1], f[2], f[3]};
        for (std::size_t r = 0; r < 3; ++r) box.rows[r] = {f[6 + r * 3], f[7 + r * 3], f[8 + r * 3]};
        box.half = {f[15], f[16], f[17]};
        for (std::size_t k = 0; k < 3; ++k)
            if (!std::isfinite(box.center[k]) || !std::isfinite(box.half[k]) || box.half[k] < 0)
                return Error::ValidationFailed;
    }
    return out;
}

bool contains(const House& house, const Point& point) noexcept {
    return std::any_of(house.begin(), house.end(), [&](const Box& box) {
        const Point d{point[0] - box.center[0], point[1] - box.center[1], point[2] - box.center[2]};
        for (std::size_t r = 0; r < 3; ++r) {
            const auto& row = box.rows[r];
            if (std::fabs(row[0] * d[0] + row[1] * d[1] + row[2] * d[2]) > box.half[r]) return false;
        }
        return true;
    });
}

void Lists::add(const std::string& name, int list) {
    entries_.push_back({name, std::clamp(list, 0, kLists - 1)});
}

void Lists::remove(const std::string& name) {
    for (int list = 0; list < kLists; ++list) {
        const auto at = std::find_if(entries_.begin(), entries_.end(), [&](const Entry& e) {
            return e.list == list && e.name == name;
        });
        if (at == entries_.end()) continue;
        entries_.erase(at);
        return;
    }
}

std::vector<std::string> Lists::active() const {
    std::vector<std::string> out;
    for (int list = 0; list < kLists && out.empty(); ++list)
        for (const auto& e : entries_)
            if (e.list == list) out.push_back(e.name);
    return out;
}

void Watch::step(bool inside, const Point& hero, float seconds) noexcept {
    outside = !inside;
    if (inside) last_inside = hero;
    message = std::max(0.0f, message - seconds);
}

void Watch::jumped() noexcept {
    outside = false;
    message = kMessageSeconds;
}

}  // namespace openusm::world::glass_house

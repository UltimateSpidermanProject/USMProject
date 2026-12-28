#include "world/limbo.h"

#include <algorithm>
#include <cmath>

namespace openusm::world::limbo {
namespace {

bool flag(const std::vector<bool>& flags, std::size_t index) noexcept {
    return index < flags.size() && flags[index];
}

}  // namespace

Box district_extents(const format::PcDistrict& district) noexcept {
    float ex = 0, ez = 0;
    for (const auto& axis : district.half_axes) {
        ex += std::abs(axis[0]);
        ez += std::abs(axis[2]);
    }
    return {district.center[0]-ex, district.center[2]-ez, district.center[0]+ex, district.center[2]+ez};
}

std::vector<Box> unsafe_areas(const std::vector<format::PcDistrict>& districts, const std::vector<bool>& loaded,
                              const std::vector<bool>& interior) {
    std::vector<Box> areas;
    std::vector<std::size_t> listed;  // 0x53B9F4: each region once
    for (std::size_t region = 0; region < districts.size(); ++region) {
        if (!flag(loaded, region) || flag(interior, region)) continue;
        for (const auto neighbor : districts[region].neighbors) {
            if (neighbor >= districts.size() || flag(loaded, neighbor) || flag(interior, neighbor)) continue;
            if (std::find(listed.begin(), listed.end(), neighbor) != listed.end()) continue;
            listed.push_back(neighbor);
            const auto box = district_extents(districts[neighbor]);
            areas.push_back({box.min_x-kUnsafeMargin, box.min_z-kUnsafeMargin,
                             box.max_x+kUnsafeMargin, box.max_z+kUnsafeMargin});
        }
    }
    return areas;
}

bool sphere_intersects_unsafe_area(const std::vector<Box>& areas, float x, float z, float radius) noexcept {
    return std::any_of(areas.begin(), areas.end(), [&](const Box& box) {
        return x+radius >= box.min_x && x-radius <= box.max_x && z+radius >= box.min_z && z-radius <= box.max_z;
    });
}

std::ptrdiff_t primary_region(const std::vector<format::PcDistrict>& districts, const std::vector<bool>& loaded,
                              const format::PcWorldPoint& point) noexcept {
    for (std::size_t i = 0; i < districts.size(); ++i)
        if (flag(loaded, i) && districts[i].contains(point)) return static_cast<std::ptrdiff_t>(i);
    return -1;
}

bool in_limbo(const std::vector<format::PcDistrict>& districts, const std::vector<bool>& loaded,
              const std::vector<bool>& interior, const std::vector<Box>& areas,
              const format::PcWorldPoint& point, float radius) noexcept {
    auto region = primary_region(districts, loaded, point);
    // Pressed against the wall of a room, his middle can be centimetres out of
    // the room's box while his sphere still is in it (V12's laboratory).
    // INFERENCE: the regions of his sphere stand for the ones he is linked to.
    for (int side = 0; region < 0 && side < 4; ++side) {
        auto near = point;
        near[side < 2 ? 0 : 2] += side % 2 ? radius : -radius;
        if (const auto room = primary_region(districts, loaded, near); room >= 0 && flag(interior, static_cast<std::size_t>(room))) region = room;
    }
    if (region < 0) return true;                                        // 0x5303A6
    if (flag(interior, static_cast<std::size_t>(region))) return false;  // 0x530389 / 0x530391
    return sphere_intersects_unsafe_area(areas, point[0], point[2], radius);
}

}  // namespace openusm::world::limbo

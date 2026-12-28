#include "world/collision_surface.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <optional>

namespace openusm::world {
namespace {

struct CellRange {
    std::int32_t first_x, last_x, first_z, last_z;
};

std::optional<CellRange> cell_range(float min_x, float max_x, float min_z, float max_z,
                                   std::int64_t cell_limit) noexcept {
    // These limits keep float-to-integer conversions and inclusive loop
    // endpoints valid. Outliers use the linear query.
    constexpr float cell_width = 16.0f;
    constexpr float max_coordinate = 1'000'000'000.0f;
    if (!(min_x <= max_x && min_z <= max_z && min_x >= -max_coordinate && min_z >= -max_coordinate &&
          max_x <= max_coordinate && max_z <= max_coordinate)) return std::nullopt;
    const CellRange range{static_cast<std::int32_t>(std::floor(min_x/cell_width)),
                         static_cast<std::int32_t>(std::floor(max_x/cell_width)),
                         static_cast<std::int32_t>(std::floor(min_z/cell_width)),
                         static_cast<std::int32_t>(std::floor(max_z/cell_width))};
    const auto width = static_cast<std::int64_t>(range.last_x)-range.first_x+1;
    const auto depth = static_cast<std::int64_t>(range.last_z)-range.first_z+1;
    if (width*depth > cell_limit) return std::nullopt;
    return range;
}

std::uint64_t cell_key(std::int32_t x, std::int32_t z) noexcept {
    return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(x)) << 32) |
           static_cast<std::uint32_t>(z);
}

}  // namespace

std::uint64_t face_key(const Triangle& triangle) noexcept {
    std::uint64_t key = 0xcbf29ce484222325ull;
    for (const auto& corner : triangle)
        for (const float value : corner) {
            std::uint32_t bits;
            std::memcpy(&bits,&value,sizeof bits);
            key = (key^bits)*0x100000001b3ull;
            key ^= key >> 29;
        }
    return key;
}

void CollisionGrid::rebuild(const std::vector<Triangle>& triangles) {
    invalidate();
    cells_.clear();
    broad_.clear();
    for (std::size_t index = 0; index < triangles.size(); ++index) {
        const auto& t = triangles[index];
        const auto range = cell_range(std::min({t[0][0],t[1][0],t[2][0]}),
                                      std::max({t[0][0],t[1][0],t[2][0]}),
                                      std::min({t[0][2],t[1][2],t[2][2]}),
                                      std::max({t[0][2],t[1][2],t[2][2]}),64);
        if (!range) {
            broad_.push_back(index);
            continue;
        }
        for (auto x = range->first_x; x <= range->last_x; ++x)
            for (auto z = range->first_z; z <= range->last_z; ++z)
                cells_[cell_key(x,z)].push_back(index);
    }
    source_ = triangles.data();
    size_ = triangles.size();
}

bool CollisionGrid::select(float min_x, float max_x, float min_z, float max_z,
                           Buckets& buckets, std::size_t& count) const noexcept {
    const auto range = cell_range(min_x,max_x,min_z,max_z,kMaxQueryCells);
    if (!range) return false;
    if (!broad_.empty()) buckets[count++] = &broad_;
    for (auto x = range->first_x; x <= range->last_x; ++x) {
        for (auto z = range->first_z; z <= range->last_z; ++z) {
            const auto found = cells_.find(cell_key(x,z));
            if (found != cells_.end()) buckets[count++] = &found->second;
        }
    }
    return true;
}

}  // namespace openusm::world

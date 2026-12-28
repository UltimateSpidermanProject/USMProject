#include "world/district_versions.h"

#include <algorithm>
#include <utility>

namespace openusm::world {

std::optional<int> wreck_version_on_load(int story) noexcept {
    static constexpr std::array<int, 20> wrecked{6,  7,  8,  10, 11, 15, 16, 17, 18, 19,
                                                 20, 25, 27, 28, 30, 31, 32, 33, 34, 38};
    if (std::find(wrecked.begin(), wrecked.end(), story) == wrecked.end()) return std::nullopt;
    return 1;
}

std::optional<int> wreck_version_after(int story) noexcept {
    if (story == 30) return 1;
    if (story == 8) return 0;
    return std::nullopt;
}

DistrictVersions district_versions_on_load(int story) {
    DistrictVersions versions;
    if (const auto version = wreck_version_on_load(story))
        for (const auto* district : kWreckedDistricts) versions[district] = *version;
    return versions;
}

DistrictVersions district_versions_after(DistrictVersions left, int story) {
    if (const auto version = wreck_version_after(story))
        for (const auto* district : kWreckedDistricts) left[district] = *version;
    return left;
}

}  // namespace openusm::world

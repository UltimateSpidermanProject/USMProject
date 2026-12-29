#include "world/parked_cars.h"

namespace openusm::world {
namespace {
float across(const std::array<float, 3>& a, const std::array<float, 3>& b) noexcept {
    const float x = a[0] - b[0], z = a[2] - b[2];
    return x * x + z * z;
}
}  // namespace

bool parking_seen(const std::array<float, 3>& spot, const std::array<float, 3>& hero,
                  const std::array<float, 3>& facing) noexcept {
    if (across(spot, hero) >= kParkingSeenRadius * kParkingSeenRadius) return false;
    float ahead = 0;
    for (std::size_t i = 0; i < 3; ++i) ahead += (spot[i] - hero[i]) * facing[i];
    return ahead > 0;
}

bool parking_left(const std::array<float, 3>& spot, const std::array<float, 3>& hero) noexcept {
    return across(spot, hero) > kParkingRelease * kParkingRelease;
}

std::optional<std::size_t> parking_spot(const std::vector<ParkingSpot>& spots, const std::array<float, 3>& hero,
                                        const std::array<float, 3>& facing) noexcept {
    std::optional<std::size_t> found;
    float best = kParkingRadius * kParkingRadius;
    for (std::size_t i = 0; i < spots.size(); ++i) {
        const float away = across(spots[i].position, hero);
        if (spots[i].taken || away >= best) continue;
        best = away;
        found = i;
    }
    if (found && parking_seen(spots[*found].position, hero, facing)) found.reset();
    return found;
}

}  // namespace openusm::world

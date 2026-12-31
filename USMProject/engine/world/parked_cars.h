// ---------------------------------------------------------------------------
// openusm - the cars that stand parked along the streets
//
// The districts place 479 markers of their own class (kParkingMarkerClass,
// format/pc_scene.h); the traffic manager stands its spare cars on them.
//
// VERIFIED in USM.exe:
//   0x6D9740: a car that waits for a place parks if its registry slot is 1 (the
//     modcars, +0x64; the cabs never do) and fewer than parking density
//     [0x937FFC] * traffic density [0x937FF8] * 30 are parked; a car that finds
//     no marker drives, unless the parking density is 1 or more.
//   0x6BC150, 0x6DA4B0: the nearest free marker of the hero's own region, over
//     the ground, within [0x937FA8]: 90 from 0x6D1CF6 on (70 in the image).
//   0x6DA630 -> 0x6DA550: not where he would see it come: nearer than 50 m and
//     ahead of him. The nearest one alone is tried.
//   0x6D8F20: the marker is taken, the car gets its pose, speed 0, state 14.
//   0x6CD1E0: it goes past 1.05 (0x881394) times that radius; 0x6CD130 takes it
//     away with its region. Neither the cull of the cars out of sight nor the
//     count of the ones on the screen (0x6D80F2 returns first) sees it.
//   0x6D0770: nobody sits in it.
// ---------------------------------------------------------------------------
#pragma once

#include <array>
#include <cstddef>
#include <optional>
#include <vector>

#include "format/map_triggers.h"
#include "world/city_settings.h"

namespace openusm::world {

inline constexpr float kParkingRadius = 90.0f;            // 0x6D1CF6
inline constexpr float kParkingRelease = 90.0f * 1.05f;   // 0x6CD247
inline constexpr float kParkingSeenRadius = 50.0f;        // sqrt of 0x451C4000

struct ParkingSpot {
    std::array<float, 3> position{};  // of the car's own frame, over the road
    float yaw = 0;
    bool taken = false;
};

[[nodiscard]] constexpr bool traffic_may_park(std::size_t parked, float parking_density, float density) noexcept {
    return static_cast<float>(parked) < parking_density * density * kTrafficCarsPerDensity;
}
// Whether the cars that find no marker drive.
[[nodiscard]] constexpr bool parking_leaves_drivers(float parking_density) noexcept { return parking_density < 1.0f; }

[[nodiscard]] bool parking_seen(const std::array<float, 3>& spot, const std::array<float, 3>& hero,
                                const std::array<float, 3>& facing) noexcept;
[[nodiscard]] bool parking_left(const std::array<float, 3>& spot, const std::array<float, 3>& hero) noexcept;
// During arena setup the parked cars are part of the encounter. Only ambient
// spawns wait for the hero to look away.
enum class ParkingPass { Ambient, PrepareArena };
// Wait until the full lot is in parking range. Keep district indices intact
// so a car placed here owns the same marker as one from the ambient pass.
[[nodiscard]] std::vector<ParkingSpot> arena_parking(const std::vector<ParkingSpot>& spots,
                                                      const format::MapTrigger& main, const format::MapTrigger& side,
                                                      const std::array<float, 3>& hero, const std::array<float, 3>& boss);
// The marker a car takes now, if any.
[[nodiscard]] std::optional<std::size_t> parking_spot(const std::vector<ParkingSpot>& spots, const std::array<float, 3>& hero,
                                                      const std::array<float, 3>& facing,
                                                      ParkingPass pass = ParkingPass::Ambient) noexcept;

}  // namespace openusm::world

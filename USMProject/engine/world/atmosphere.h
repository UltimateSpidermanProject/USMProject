#pragma once

// Distance fog, the projection far planes and the ambient colour of each time
// of day, as pure functions.
//
// Ported from the PC executable (USM.exe, image base 0x400000). VERIFIED =
// read from the disassembly or the data, INFERENCE = argued.
//
// game::render_world 0x54E1B0 sets the fog after the sky scene and before the
// world scene (city LOD, districts, entities, ocean), so the sky never fogs.
// It is the PC option "distance clipping" (registry Settings\DistanceClipping
// -> 0x95C718, off by default) with the slider Settings\Distance (0x95C2F8,
// 1..100, 50 by default): linear table fog up to the same distance the scene
// is clipped at. With the option off the game has no fog and the world far
// plane is 10000 m. VERIFIED.
//
// The time of day never advances by itself: g_TOD (0x91E000) is written only
// by 0x408790, and its 7 callers are the script function set_time_of_day
// (0x6640E0), the world start (0x55D45E, game variable 0x42), a cut scene
// segment (0x74143A) and two menu screens that force the day while they are
// open and restore it (0x6421CF / 0x614A63, 0x6425DA / 0x61428F). The day
// clock (0x527F80) only computes factors nothing reads. VERIFIED.
//
// In the open city the scripts keep one time of day per hero (game variables
// 6060 for Spider-Man, 6064 for Venom). toggle_hero(), the pause menu's hero
// change, moves the incoming hero's one step on with cycle_tod(), and
// prepare_open_city_vars() applies it. VERIFIED: bytecode of the nine mission
// scripts dumped in full, which hold no other write to either variable.

#include <array>
#include <cstddef>
#include <cstdint>

namespace openusm::world::atmosphere {

inline constexpr int kDefaultDistance = 50;  // 0x95C2F8 default
inline constexpr float kNearPlane = 0.1f, kFarPlane = 10000.0f;  // 0x76C440, 0x921E2C

struct Fog {
    float start = 0, end = 0;
    std::uint32_t colour = 0;  // ARGB
};

// The clip distance of the slider: distance * 0.01 * 1900 + 100. VERIFIED.
[[nodiscard]] float clip_distance(int distance) noexcept;

// Enhanced common.glsl starts exponential haze at 35 m. Leave weather alone
// with the slider off, otherwise add 90% street-level haze at its distance.
[[nodiscard]] inline float remaster_haze_density(float weather, int distance) noexcept {
    constexpr float log_ten = 2.3025851f;
    return distance > 0 ? weather + log_ten / (clip_distance(distance) - 35.0f) : weather;
}

// 0x54E40C..0x54E4DB: D3DFOG_LINEAR from max(end - 200, 100) to end, with the
// colour of 0x922548[tod]. VERIFIED.
[[nodiscard]] Fog distance_fog(int distance, std::size_t tod) noexcept;
// D3D linear fog: 1 = no fog, 0 = fog colour.
[[nodiscard]] float fog_factor(const Fog& fog, float depth) noexcept;

// Script cycle_tod(num): day, night, rainy, sunset, day.
[[nodiscard]] constexpr std::size_t cycle_time_of_day(std::size_t tod) noexcept { return tod == 3 ? 0 : tod + 1; }

// 0x408790 -> 0x730F90: a grey of 0.313726, 32 % darker for the two
// presets without the flag of 0x91E004 (day, sunset), times the colour of
// 0x9566E0[tod]. It fills the cut-scene page and the ngl ambient. VERIFIED.
[[nodiscard]] std::array<float, 3> ambient(std::size_t tod) noexcept;

}  // namespace openusm::world::atmosphere

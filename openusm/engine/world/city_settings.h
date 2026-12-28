// ---------------------------------------------------------------------------
// openusm - what the scripts order about the living city as a whole
//
// VERIFIED in USM.exe:
//   enable_civilians(num) 0x677940 -> 0x6C3240: game flag 0x88 (0x5B87D0).
//   set_parking_density(num) 0x677A40: [0x937FFC], 0.5 at start: the share of
//     the cars that may stand parked (0x6D9762).
//   set_traffic_model_usage(slot, weight) 0x677840 -> 0x6BCEE0: the weight of
//     registry slot 0..7, [0x937FAC] (vehicle_appearance.h); cab 1, modcar 3.
//   set_traffic_density(num) 0x677A10 writes [0x937FF8], but 0x6D8610 computes
//     that value again every frame the traffic or the civilians are on, from
//     the characters in play (peds::density_for): the order never lasts.
//   clear_civilians_within_radius(vector3d, num) 0x677930 only pops its cells.
//   The density rules the cars too: one off-screen car a frame goes while there
//     are more than 30 of them per unit (0x6D81BF), and none comes with 30 in
//     all or 15 on the screen (0x6D9788, 0x6D97B2).
// ---------------------------------------------------------------------------
#pragma once

#include <array>
#include <cstring>

#include "world/mission_natives.h"

namespace openusm::world {

inline constexpr float kTrafficCarsPerDensity = 30.0f;         // 0x87EEC0
inline constexpr float kTrafficVisibleCarsPerDensity = 15.0f;  // 0x8A5A68

struct CitySettings {
    bool civilians = true;
    float parking_density = 0.5f;
    std::array<float, 8> model_usage{{1.0f, 3.0f}};
};

// Answers the natives above; false for any other call.
inline bool city_settings_call(CitySettings& settings, const LibraryCall& call) {
    const auto is = [&call](const char* signature) { return std::strcmp(call.signature, signature) == 0; };
    const auto num = [&call](std::size_t i) {
        float f = 0;
        if (i < call.args.size()) std::memcpy(&f, &call.args[i], sizeof f);
        return f;
    };
    if (is("enable_civilians(num)")) {
        settings.civilians = num(0) != 0.0f;
    } else if (is("set_parking_density(num)")) {
        settings.parking_density = num(0);
    } else if (is("set_traffic_model_usage(num,num)")) {
        const auto slot = retail_ftol(num(0));
        if (slot >= 0 && slot < 8) settings.model_usage[static_cast<std::size_t>(slot)] = num(1);
    } else {
        return is("set_traffic_density(num)") || is("clear_civilians_within_radius(vector3d,num)");
    }
    return true;
}

// Cars on the streets: whether one more may come, and whether one must go.
[[nodiscard]] constexpr bool traffic_may_spawn(std::size_t cars, std::size_t visible, float density) noexcept {
    return static_cast<float>(cars) < density * kTrafficCarsPerDensity &&
           static_cast<float>(visible) < density * kTrafficVisibleCarsPerDensity;
}
[[nodiscard]] constexpr bool traffic_must_cull(std::size_t cars, float density) noexcept {
    return static_cast<float>(cars) > density * kTrafficCarsPerDensity;
}

}  // namespace openusm::world

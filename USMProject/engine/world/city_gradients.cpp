#include "world/city_gradients.h"

#include <algorithm>

namespace openusm::world::city_gradients {
namespace {

constexpr std::array<float, 4> colour(unsigned r, unsigned g, unsigned b) noexcept {
    return {static_cast<float>(r) / 255.0f, static_cast<float>(g) / 255.0f, static_cast<float>(b) / 255.0f,
            128.0f / 255.0f};
}
constexpr std::array<std::array<std::array<float, 4>, 4>, 4> kSteps{{
    {{colour(0xAE, 0xAE, 0xAE), colour(0xB9, 0xB9, 0xB9), colour(0xD3, 0xD3, 0xD3), colour(0xED, 0xED, 0xED)}},
    {{colour(0xD2, 0xCB, 0x8A), colour(0x98, 0x92, 0x6B), colour(0x2E, 0x2C, 0x32), colour(0x00, 0x00, 0x19)}},
    {{colour(0x80, 0x80, 0x80), colour(0x95, 0x95, 0x95), colour(0xB5, 0xB5, 0xB5), colour(0xC8, 0xC8, 0xC8)}},
    {{colour(0x83, 0x83, 0x83), colour(0x9D, 0x9D, 0x9D), colour(0xCD, 0xCD, 0xCD), colour(0xF0, 0xF0, 0xF0)}},
}};

}  // namespace

const char* wall_ramp(std::size_t tod) noexcept {
    constexpr std::array<const char*, 4> names{"us_day_light", "us_night_light", "us_rainy_light", "us_sunset_light"};
    return names[tod < names.size() ? tod : 0];
}

const char* window_ramp(std::size_t tod) noexcept {
    constexpr std::array<const char*, 4> names{"us_day_light_window", "us_night_light_window",
                                               "us_rainy_light_window", "us_sunset_light_window"};
    return names[tod < names.size() ? tod : 0];
}

bool uses_ramps(std::string_view shader) noexcept {
    return shader == "usbuildingsimple" || shader == "usm_building" || shader == "usbuildingglass";
}

const std::array<std::array<float, 4>, 4>& lod_steps(std::size_t tod) noexcept {
    return kSteps[tod < kSteps.size() ? tod : 0];
}

std::size_t lod_step(float height) noexcept {
    return static_cast<std::size_t>(std::clamp(height * kLodStepScale, 0.0f, 3.0f));
}

bool lod_hidden(const std::array<float, 3>& camera, const std::array<float, 3>& centre) noexcept {
    const float x = centre[0] - camera[0], z = centre[2] - camera[2];
    return x * x + z * z < kLodNear2 && camera[1] < kLodHigh;
}

}  // namespace openusm::world::city_gradients

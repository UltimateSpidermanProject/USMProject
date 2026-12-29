#include "world/atmosphere.h"

#include <algorithm>

namespace openusm::world::atmosphere {
namespace {

// 0x922548, D3DCOLOR per g_TOD: day, night, rainy, sunset.
constexpr std::array<std::uint32_t, 4> kFogColours{0xffade1ffu, 0xff1a223cu, 0xff292237u, 0xff90696bu};

}  // namespace

float clip_distance(int distance) noexcept {
    return static_cast<float>(std::clamp(distance, 1, 100)) * 0.01f * 1900.0f + 100.0f;
}

Fog distance_fog(int distance, std::size_t tod) noexcept {
    const float end = clip_distance(distance);
    return {std::max(end - 200.0f, 100.0f), end, kFogColours[std::min<std::size_t>(tod, 3)]};
}

float fog_factor(const Fog& fog, float depth) noexcept {
    if (fog.end <= fog.start) return depth < fog.end ? 1.0f : 0.0f;
    return std::clamp((fog.end - depth) / (fog.end - fog.start), 0.0f, 1.0f);
}

std::array<float, 3> ambient(std::size_t tod) noexcept {
    constexpr std::array<std::array<float, 3>, 4> colours{{{1, 1, 1}, {0.337255f, 0.309804f, 0.392157f},
                                                           {0.513726f, 0.427451f, 0.690196f},
                                                           {0.921569f, 0.65098f, 0.419608f}}};
    tod = std::min<std::size_t>(tod, 3);
    const bool dark = tod == 1 || tod == 2;  // 0x91E004[tod]
    const float base = 0.313726f * (dark ? 1.0f : 1.0f - 0.32f);
    return {base * colours[tod][0], base * colours[tod][1], base * colours[tod][2]};
}

}  // namespace openusm::world::atmosphere

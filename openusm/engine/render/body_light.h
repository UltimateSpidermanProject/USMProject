// NATIVE: the light a character stands in, between the level's lights (PC
// 0x542440 / 0x562B10 pick one of them) and what is drawn. The choice is the
// game's; how it changes from one light to the next is the viewer's.
#pragma once

#include <array>
#include <cmath>
#include <cstddef>

namespace openusm::render {

struct BodyLight {
    std::array<float,3> direction{}, color{}, ambient{1,1,1};
    float influence = 0;
};

// A lamp's colour without most of its dye: it may warm a suit, not repaint it.
inline std::array<float,3> calm_color(const std::array<float,3>& color, float kept) noexcept {
    const float grey = 0.30f*color[0]+0.59f*color[1]+0.11f*color[2];
    return {grey+(color[0]-grey)*kept,grey+(color[1]-grey)*kept,grey+(color[2]-grey)*kept};
}

// Moves `now` towards `target`; the same way whatever the frame rate.
inline void ease_light(BodyLight& now, const BodyLight& target, float seconds, float settle = 0.22f) noexcept {
    const float t = settle > 0 ? 1-std::exp(-(seconds > 0 ? seconds : 0)/settle) : 1.0f;
    const auto to = [t](float& a, float b) { a += (b-a)*t; };
    for (std::size_t i = 0; i < 3; ++i) {
        to(now.direction[i],target.direction[i]);
        to(now.color[i],target.color[i]);
        to(now.ambient[i],target.ambient[i]);
    }
    to(now.influence,target.influence);
}

// What the place throws on the edge of a body: colour as painted, and how much
// of the body's own hue stays in it. The brighter the place, the greyer the rim.
struct PlaceRim {
    std::array<float,3> color{};
    float keep = 0;
};
inline PlaceRim place_rim(std::size_t hour, bool interior) noexcept {
    constexpr std::array<PlaceRim,4> hours{{{{0.60f,0.70f,0.84f},0.35f},     // day: the sky, blue grey
                                            {{0.52f,0.44f,1.00f},0.70f},     // night
                                            {{0.56f,0.63f,0.74f},0.45f},     // rain
                                            {{0.98f,0.68f,0.58f},0.55f}}};   // sunset
    return interior ? PlaceRim{{0.62f,0.69f,0.80f},0.30f} : hours[hour < hours.size() ? hour : 0];
}
inline PlaceRim mix_rim(const PlaceRim& a, const PlaceRim& b, float t) noexcept {
    PlaceRim out;
    for (std::size_t i = 0; i < 3; ++i) out.color[i] = a.color[i]+(b.color[i]-a.color[i])*t;
    out.keep = a.keep+(b.keep-a.keep)*t;
    return out;
}

}  // namespace openusm::render

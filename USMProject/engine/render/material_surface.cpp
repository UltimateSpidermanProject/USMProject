#include "render/material_surface.h"

#include <cmath>
#include <cstring>

namespace openusm::render {

MaterialSurface material_surface(std::string_view shader, const std::uint8_t* object,
                                 std::size_t object_size) noexcept {
    MaterialSurface out;
    std::size_t base = 0;
    const bool ground = shader == "usstreet" || shader == "usfloor";
    if (shader == "usstreet" || shader == "smsimple" || shader == "ussimpletrilinear" || shader == "ussimpleprop" ||
        shader == "usmsimplemorphable" || shader == "smtranslucent" || shader == "ustranslucenttrilinear")
        base = 0x68;
    else if (shader == "ussimpleinterior" || shader == "usmsimplemorphableinterior" ||
             shader == "ustranslucentinterior" || shader == "usfloor")
        base = 0x24;
    const std::size_t bytes = ground ? 16 : 24;
    if (!base || !object || object_size < base + bytes) return out;
    std::array<std::uint32_t, 6> words{};
    std::memcpy(words.data(), object + base, bytes);
    out.clamp_u = words[0] != 0;
    out.clamp_v = words[1] != 0;
    out.blend = words[2];
    if (ground) {
        out.two_sided = words[3] != 0;
        return out;
    }
    std::array<float, 2> speed{};
    std::memcpy(speed.data(), object + base + 12, sizeof speed);
    if (std::isfinite(speed[0]) && std::isfinite(speed[1])) out.scroll = speed;
    out.two_sided = words[5] == 2;
    if (shader.find("translucent") != std::string_view::npos && object_size >= base + 32) {
        std::memcpy(&out.sort_offset, object + base + 28, sizeof out.sort_offset);
        if (!std::isfinite(out.sort_offset)) out.sort_offset = 0;
    }
    return out;
}

std::array<float, 2> scroll_offset(const std::array<float, 2>& speed, double seconds) noexcept {
    std::array<float, 2> out{};
    for (std::size_t i = 0; i < 2; ++i) {
        const double at = static_cast<double>(speed[i]) * seconds;
        out[i] = static_cast<float>(at - std::floor(at));
        if (out[i] >= 1.0f) out[i] = 0;
    }
    return out;
}

}  // namespace openusm::render

// NATIVE: the remaster converts painted lamp cones into live sources.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <string_view>

namespace openusm::render::city_lamps {

// CITY_ARENA: streetlampa002 paints both the post foot and the ground.
// lampc002's zbias section is a flat splash under its actual cone.
inline bool receiver(std::string_view material) noexcept {
    return material == "streetlamp_cone.ifl_grnd" || material == "streetlamp_cone.ifl_zbias";
}

// The beam may contribute while the vehicle is outside the frustum, but
// must fade with the body when it leaves draw reach or a script hides it.
inline float vehicle_strength(float light, float distance, float body_opacity) noexcept {
    return light * body_opacity * std::clamp((110.0f - distance) / 30.0f, 0.0f, 1.0f);
}

using Vec = std::array<float, 3>;
// Area seen from the front. A sloped light wraps around the body, so its
// foremost vertex can be well ahead of the glass at the centre of the lens.
struct Lens {
    Vec sum{};
    float weight = 0;

    void add(const Vec& a, const Vec& b, const Vec& c) noexcept {
        const float area = std::abs((b[0]-a[0])*(c[1]-a[1]) - (b[1]-a[1])*(c[0]-a[0]));
        for (unsigned k = 0; k < 3; ++k) sum[k] += area*(a[k]+b[k]+c[k])/3;
        weight += area;
    }
    Vec center_or(const Vec& fallback) const noexcept {
        return weight > 1e-6f ? Vec{sum[0]/weight, sum[1]/weight, sum[2]/weight} : fallback;
    }
};

// Same local frame as pose_city_traffic: the car can tumble around the
// mesh centre, and a script can supply its own axes at the body origin.
using Axes = std::array<Vec, 3>;
struct VehiclePose {
    Vec origin, right, up, forward;

    VehiclePose(Vec position, float yaw, const std::optional<Axes>& axes, float height,
                float tumble, const Vec& center) noexcept : origin(position) {
        if (axes) {
            right = (*axes)[0];
            up = (*axes)[1];
            forward = (*axes)[2];
            for (unsigned k = 0; k < 3; ++k) origin[k] -= up[k] * height;
        } else {
            const float c = std::cos(yaw), s = std::sin(yaw);
            right = {c, 0, -s};
            up = {0, 1, 0};
            forward = {s, 0, c};
        }
        if (tumble != 0) {
            const float c = std::cos(tumble), s = std::sin(tumble);
            for (unsigned k = 0; k < 3; ++k) {
                const float y = up[k], z = forward[k];
                up[k] = y*c + z*s;
                forward[k] = z*c - y*s;
                origin[k] += (y - up[k])*center[1] + (z - forward[k])*center[2];
            }
        }
    }

    Vec point(float x, float y, float z) const noexcept {
        Vec at = origin;
        for (unsigned k = 0; k < 3; ++k) at[k] += x*right[k] + y*up[k] + z*forward[k];
        return at;
    }
};

}  // namespace openusm::render::city_lamps

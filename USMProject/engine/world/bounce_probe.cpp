#include "world/bounce_probe.h"

#include <cmath>

namespace openusm::world::bounce {
namespace {

float dot(const Vec3& a, const Vec3& b) noexcept { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Vec3 add(const Vec3& a, const Vec3& b, float scale) noexcept {
    return {a[0] + b[0] * scale, a[1] + b[1] * scale, a[2] + b[2] * scale};
}
float distance_squared(const Vec3& a, const Vec3& b) noexcept {
    const auto d = add(a, b, -1.0f);
    return dot(d, d);
}

}  // namespace

std::optional<Hit> find_wall(const Vec3& actor, const Vec3& stick, float height, const Vec3& target,
                             const Cast& cast) {
    if (!(dot(stick, stick) > 1.0e-6f)) return std::nullopt;
    // 0x454FC0: stick x up, normalised.
    Vec3 side{-stick[2], 0.0f, stick[0]};
    if (const float length = std::sqrt(dot(side, side)); length > 1.0e-5f)
        for (auto& axis : side) axis /= length;
    const Vec3 up{0.0f, 1.0f, 0.0f};
    const Vec3 end = add(actor, stick, kReach);
    const std::array<std::array<Vec3, 2>, 5> rays{{
        {actor, end},
        {add(actor, up, height * kHighRay), add(end, up, height * kHighRay)},
        {add(actor, up, -height * kLowRay), add(end, up, -height * kLowRay)},
        {actor, add(end, side, height)},
        {actor, add(end, side, -height)},
    }};
    for (const auto& ray : rays) {
        const auto wall = cast(ray[0], ray[1]);
        if (!wall) continue;
        const Vec3 behind = add(wall->point, wall->normal, -0.01f);
        if (!(distance_squared(target, behind) < kReach * kReach)) continue;
        const auto seen = cast(target, behind);
        if (!seen || !(dot(wall->normal, seen->normal) > kMinNormalDot) ||
            !(distance_squared(wall->point, seen->point) < 1.0f)) continue;
        return wall;
    }
    return std::nullopt;
}

}  // namespace openusm::world::bounce

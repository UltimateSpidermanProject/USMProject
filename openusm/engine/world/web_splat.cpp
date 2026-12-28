#include "world/web_splat.h"

#include <cmath>

namespace openusm::world::web_splat {
namespace {

Point add(const Point& a, const Point& b, float s = 1) noexcept { return {a[0]+b[0]*s, a[1]+b[1]*s, a[2]+b[2]*s}; }
Point cross(const Point& a, const Point& b) noexcept {
    return {a[1]*b[2]-a[2]*b[1], a[2]*b[0]-a[0]*b[2], a[0]*b[1]-a[1]*b[0]};
}
bool is_up(const Point& n) noexcept { return n[0] == 0.0f && n[1] == 1.0f && n[2] == 0.0f; }  // 0x91F4E8

}  // namespace

std::optional<Placement> place(const Ray& ray, const Point& position, const Point& normal, float radius) {
    // 0x46B1B0..0x46B3DA: through the surface along the normal, straight and
    // then twice tilted by half a metre; the first hit counts.
    std::optional<Contact> hit;
    for (const float lift : {0.0f, 0.5f, -0.5f}) {
        auto from = add(position, normal), to = add(position, normal, -1);
        from[1] += lift;
        to[1] -= lift;
        hit = ray(from, to);
        if (hit) break;
    }
    if (!hit) return std::nullopt;
    const auto n = hit->normal;
    // 0x46B3F2: world up, or x on a level surface.
    const Point a = is_up(n) ? Point{1, 0, 0} : Point{0, 1, 0};
    const auto b = cross(n, a);
    const float half = radius*0.5f;  // 0x46B4D1
    // The four corners of the splat, 0.2 (0x871BD4) through the surface.
    const auto solid = [&](float along, float side) {
        const auto corner = add(add(hit->point, a, half*along), b, half*side);
        return ray(add(corner, normal, 0.2f), add(corner, normal, -0.2f)).has_value();
    };
    const bool h1 = solid(1, -1), h2 = solid(-1, -1), h3 = solid(1, 1), h4 = solid(-1, 1);
    const auto lifted = [](bool corner, const Point& at, const Point& facing) {
        return Placement{corner, add(at, facing, 0.1f), facing};  // 0x87E63C
    };
    if (h3) {
        if (!h4) return std::nullopt;                           // 0x46BA77
        if (h1) return h2 ? std::optional(lifted(false, hit->point, n)) : std::nullopt;  // 0x46BCF6
        if (h2) return std::nullopt;                            // 0x46BCF2
        return lifted(true, add(add(hit->point, b, -0.05f), n, -0.05f), n);  // 0x46BB84
    }
    if (h4 || !h1 || !h2 || is_up(n)) return std::nullopt;      // 0x46BB8E..0x46BCAA
    // The surface ends on the other side: the mark faces around the edge.
    return lifted(true, add(add(hit->point, n, -0.05f), b, 0.05f), cross(n, {0, 1, 0}));  // 0x46BCE8
}

std::array<Point, 3> facing_rows(const Point& facing) noexcept {
    const float length = std::sqrt(facing[0]*facing[0]+facing[1]*facing[1]+facing[2]*facing[2]);
    const Point z = length > 1e-5f ? Point{facing[0]/length, facing[1]/length, facing[2]/length} : Point{0, 0, 1};
    if (std::fabs(z[1]) > 0.9999f)  // 0x5BE058
        return z[1] > 0 ? std::array<Point, 3>{{{1, 0, 0}, {0, 0, -1}, {0, 1, 0}}}
                        : std::array<Point, 3>{{{1, 0, 0}, {0, 0, 1}, {0, -1, 0}}};
    auto x = cross({0, 1, 0}, z);
    const float width = std::sqrt(x[0]*x[0]+x[1]*x[1]+x[2]*x[2]);
    for (auto& v : x) v /= width;
    return {x, cross(z, x), z};
}

std::uint8_t Mark::alpha() const noexcept {
    const float fade = kLifetime*kFadeShare;
    if (!(remaining > 0)) return 0;
    if (!(remaining < fade)) return 255;
    return static_cast<std::uint8_t>(remaining/fade*255.0f+0.5f);
}

void Cache::spawn(const Placement& placement) noexcept {
    marks_[next_] = {kLifetime, placement};
    next_ = (next_+1)%marks_.size();  // 0x4EFDC0
}

void Cache::frame_advance(float dt) noexcept {
    for (auto& mark : marks_) {
        if (!(mark.remaining > 0)) continue;
        mark.remaining -= dt;
        if (!(mark.remaining > 0)) mark.remaining = -1;  // 0x4D501D: hidden
    }
}

std::size_t Cache::live() const noexcept {
    std::size_t count = 0;
    for (const auto& mark : marks_) count += mark.remaining > 0;
    return count;
}

}  // namespace openusm::world::web_splat

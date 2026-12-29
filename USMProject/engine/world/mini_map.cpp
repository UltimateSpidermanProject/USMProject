#include "world/mini_map.h"

#include <algorithm>
#include <cmath>

namespace openusm::world::mini_map {
namespace {

constexpr float kHalfFov = 0.436332313f;  // 25 degrees

// Projects a flat offset from the hero. The third value is the depth.
Vec3 project(const View& view, float dx, float dz) noexcept {
    const float right = -view.cos_yaw * dx + view.sin_yaw * dz;
    const float forward = -view.sin_yaw * dx - view.cos_yaw * dz;
    const float depth = kZoom + forward * view.depth_factor;
    if (depth <= 0) return {0, 0, depth};
    return {view.center[0] + right * view.focal[0] / depth,
            view.center[1] - forward * view.height_factor * view.focal[1] / depth, depth};
}

}  // namespace

View View::make(const Rect& area, const Point& center, const Vec3& hero, float yaw, float pitch) noexcept {
    View view;
    view.area = area;
    view.center = center;
    view.hero = hero;
    const float half = std::tan(kHalfFov);
    view.focal = {(area.right - area.left) * 0.5f / (half * (4.0f / 3.0f)), (area.bottom - area.top) * 0.5f / half};
    view.cos_yaw = std::cos(yaw);
    view.sin_yaw = std::sin(yaw);
    const float tilt = std::clamp(std::abs(pitch), 0.7853981634f, 1.570796327f);
    view.depth_factor = std::cos(tilt);
    view.height_factor = std::sin(tilt);
    return view;
}

Placed place(const View& view, const Vec3& position, float ground) noexcept {
    float dx = position[0] - view.hero[0], dz = position[2] - view.hero[2];
    auto at = project(view, dx, dz);
    if (at[2] <= 0) {
        const float length = std::hypot(dx, dz);
        dx *= kBehindDistance / length;
        dz *= kBehindDistance / length;
        at = project(view, dx, dz);
    }
    Placed out;
    float x = at[0], y = at[1];
    // The view's centre, not the hero's point (0x62A53C..0x62A56D).
    const float cx = (view.area.left + view.area.right) * 0.5f, cy = (view.area.top + view.area.bottom) * 0.5f;
    if (const float edge = std::clamp(x, view.area.left, view.area.right); edge != x) {
        y = cy + (y - cy) * (edge - cx) / (x - cx);
        x = edge;
        out.on_border = true;
    }
    if (const float edge = std::clamp(y, view.area.top, view.area.bottom); edge != y) {
        x = cx + (x - cx) * (edge - cy) / (y - cy);
        y = edge;
        out.on_border = true;
    }
    out.ground = {x, y};
    float rise = (position[1] - ground) * view.depth_factor * kHeightScale;
    if (rise > -0.1f && rise < 0.1f) rise = 1.0f;  // 0x62A64D..0x62A669
    out.icon = {x, y - rise};
    return out;
}

Placed place_destination(const View& view, const Vec3& position) noexcept {
    auto pin = place(view,position);
    const auto& rect = view.area;
    // A distant start is a bearing. Lifting its icon by the building height
    // could put it outside the map or point to the other side of the street.
    if (pin.on_border) pin.icon = pin.ground;
    const float inset = 0.10f*std::min(rect.right-rect.left,rect.bottom-rect.top);
    pin.icon[0] = std::clamp(pin.icon[0],rect.left+inset,rect.right-inset);
    pin.icon[1] = std::clamp(pin.icon[1],rect.top+inset,rect.bottom-inset);
    return pin;
}

std::vector<std::size_t> visible(const std::vector<Dot>& dots, const Vec3& hero) {
    std::vector<std::pair<float, std::size_t>> order;
    for (std::size_t i = 0; i < dots.size(); ++i) {
        if (!dots[i].enabled) continue;
        const auto& p = dots[i].position;
        const float x = p[0] - hero[0], y = p[1] - hero[1], z = p[2] - hero[2];
        order.emplace_back(x * x + y * y + z * z, i);
    }
    std::sort(order.begin(), order.end());
    std::vector<std::size_t> out;
    for (std::size_t i = 0; i < order.size(); ++i) {
        if (i >= kAlwaysShown && order[i].first > kFarDistance2) break;
        out.push_back(order[i].second);
    }
    return out;
}

std::optional<Ring> ring(int countdown) noexcept {
    // 0x893060: {alpha, scale} for the counts 0..3, repeated three times.
    static constexpr Ring kTable[]{{0.5f, 255}, {0.83f, 170}, {1.16f, 85}, {1.5f, 0}};
    if (countdown <= 0 || countdown > kRingFrames) return std::nullopt;
    return kTable[static_cast<std::size_t>(countdown - 1) % 4];
}

}  // namespace openusm::world::mini_map

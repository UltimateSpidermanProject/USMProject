#include "world/shadows.h"

#include <algorithm>
#include <cmath>

#include "core/retail_string_hash.h"

namespace openusm::world::shadows {
namespace {

Vec3 add(const Vec3& a, const Vec3& b) noexcept { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
Vec3 sub(const Vec3& a, const Vec3& b) noexcept { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
Vec3 scaled(const Vec3& a, float s) noexcept { return {a[0] * s, a[1] * s, a[2] * s}; }
float dot(const Vec3& a, const Vec3& b) noexcept { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Vec3 cross(const Vec3& a, const Vec3& b) noexcept {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
// 0x4016C0: left alone under 1e-10 squared length.
Vec3 unit(const Vec3& a) noexcept {
    const float square = dot(a, a);
    return square > 1e-10f ? scaled(a, 1.0f / std::sqrt(square)) : a;
}

constexpr std::array<std::string_view, 52> kHiresEntities{
    "alex_ohirn", "alex_ohirn_lite", "arachno_man_costume", "beetle", "beetle_s05", "bolivar_trask_old",
    "bolivar_trask_old_lite", "carnage", "eddie_brock", "eddie_brock_lite", "eddie_brock_sr",
    "gang_skin_base_igc_lite", "gmu_jogger_fem", "green_goblin", "liz_allen", "mary_jane", "mary_jane_lite",
    "nick_fury", "nick_fury_lite", "peter_hooded", "peter_hooded_costume", "peter_hooded_lite",
    "peter_parker", "peter_parker_costume", "peter_parker_lite", "rhino", "rhino_phase2", "sable",
    "sable_lite", "sable_s11", "sable_v09", "sharon_carter_lite", "shocker", "shocker_lite", "shocker_s02",
    "toomes", "toomes_lite", "ultimate_spiderman", "usm_blacksuit", "usm_blacksuit_costume",
    "usm_wrestling_costume", "venom", "venom_eddie_lite", "venom_lite", "venom_s01", "venom_s08",
    "venom_s11", "venom_s13", "venom_spider", "venom_spider_lite", "wolverine", "wolverine_lite"};

}  // namespace

const std::array<std::string_view, 52>& hires_entities() noexcept { return kHiresEntities; }

bool is_hires_entity(std::uint32_t name_hash) noexcept {
    return std::any_of(kHiresEntities.begin(), kHiresEntities.end(),
                       [&](std::string_view name) { return retail_hash(name) == name_hash; });
}

bool caster_in_view(const Vec3& camera, const Vec3& forward, const Vec3& position, float radius) noexcept {
    const Vec3 offset = sub(position, camera);
    const float depth = dot(offset, forward);
    if (depth > 50.0f || -radius > depth) return false;                 // 0x883D94, 0x4F9D0F
    const Vec3 pushed = add(offset, scaled(forward, radius));           // 0x4F9D1E..0x4F9D4C
    return dot(pushed, forward) >= 0.5f * std::sqrt(dot(pushed, pushed));  // 0x870D44, cos 60
}

std::optional<float> simple_alpha(float base, std::size_t tod, float height) noexcept {
    if (height >= 5.0f) return std::nullopt;  // 0x871BD8
    height = std::max(height, 0.0f);
    const float strength = std::min(1.0f, base * kTimeStrength[std::min<std::size_t>(tod, 3)]);
    return strength * (1.0f - 0.2f * height);  // 0x871BD4
}

Plane floor_plane(const Vec3& forward, const Vec3& normal, const Vec3& floor) noexcept {
    Plane plane;
    plane.normal = unit(normal);
    plane.right = unit(cross(plane.normal, unit(forward)));
    if (dot(plane.right, plane.right) < 0.5f)  // a forward along the normal
        plane.right = unit(cross(plane.normal, std::abs(plane.normal[2]) < 0.9f ? Vec3{0, 0, 1} : Vec3{1, 0, 0}));
    plane.forward = cross(plane.right, plane.normal);
    plane.origin = add(floor, scaled(plane.normal, kFloorLift));
    return plane;
}

Vec3 Plane::at(const Vec3& local, float scale) const noexcept {
    return add(origin, add(scaled(right, local[0] * scale),
                           add(scaled(normal, local[1] * scale), scaled(forward, local[2] * scale))));
}

float projected_radius(float mesh_sphere_radius) noexcept {
    return std::max(std::min(mesh_sphere_radius * 0.571429f, 3.75f), 1.1f);  // 0x883C84, 0x883C80, 0x87F0A0
}

std::optional<float> projected_alpha(std::size_t tod, float height) noexcept {
    if (height >= kProjectedHeight) return std::nullopt;
    height = std::max(height, 0.0f);
    return (1.0f - height / kProjectedHeight) * kTimeStrength[std::min<std::size_t>(tod, 3)] * 0.4f;  // 0x8826AC
}

Vec3 projected_axis(const Vec3& light) noexcept {
    return unit({-light[0], 2.0f - light[1], -light[2]});  // 0x4E5517..0x4E5575
}

float projected_priority(float radius, bool hero, float depth, float alpha) noexcept {
    return alpha / (depth + 1.0f) * (radius + (hero ? 10.0f : 0.0f));
}

ProjectedSlots::Offer ProjectedSlots::offer(std::size_t caster, float priority) noexcept {
    // 0x59B15B..0x59B1D4. The second slot wins every tie, and it is compared
    // with the first slot's stored value even when the first one is empty, so
    // a stronger second caster evicts slot 1 although slot 0 is free.
    std::optional<std::size_t> chosen;
    float weakest = 9e9f;
    if (!occupants_[0] || (priorities_[0] < priority && priorities_[0] < 9e9f)) {
        chosen = 0;
        weakest = priorities_[0];
    }
    if (!occupants_[1] || (priorities_[1] < priority && priorities_[1] < weakest)) chosen = 1;
    if (!chosen) return {};
    Offer result{Outcome::Taken, *chosen, occupants_[*chosen]};
    occupants_[*chosen] = caster;
    priorities_[*chosen] = priority;
    return result;
}

Projector make_projector(const Vec3& origin, const Vec3& axis, float radius) noexcept {
    const Vec3 down = scaled(axis, -1.0f);
    // 0x593440: the reference up vector is (0, 0, 1).
    const Vec3 up = unit(sub({0, 0, 1}, scaled(down, down[2])));
    const Vec3 side = cross(up, down);
    Projector result;
    const auto row = [&](const Vec3& v, float scale) {
        return std::array<float, 4>{v[0] * scale, v[1] * scale, v[2] * scale, -dot(v, origin) * scale};
    };
    result.rows = {row(side, 1.0f / radius), row(up, 1.0f / radius), row(down, 1.0f)};
    return result;
}

Vec3 Projector::map(const Vec3& point) const noexcept {
    Vec3 result{};
    for (std::size_t i = 0; i < 3; ++i)
        result[i] = rows[i][0] * point[0] + rows[i][1] * point[1] + rows[i][2] * point[2] + rows[i][3];
    return result;
}

Vec3 building_light(const Vec3& travel) noexcept {
    Vec3 light = unit(travel);
    if (light[1] <= -0.7f) return light;
    const float flat = std::sqrt(light[0] * light[0] + light[2] * light[2]);
    light[1] = -0.7f;
    if (flat <= 1e-5f) return {0, -1, 0};
    const float scale = std::sqrt(1.0f - 0.49f) / flat;
    light[0] *= scale;
    light[2] *= scale;
    return light;
}

bool building_in_range(const Vec3& camera, const Vec3& centre, const std::array<Vec3, 3>& half_axes) noexcept {
    const float dx = centre[0] - camera[0], dz = centre[2] - camera[2];
    float extent = 0;
    for (const auto& axis : half_axes) extent += std::sqrt(dot(axis, axis));
    return dx * dx + dz * dz < (extent > 10.0f ? 62750.2f : 3600.0f);
}

void append_building_volume(std::vector<Vec3>& out, const Vec3& centre,
                            const std::array<Vec3, 3>& half_axes, const Vec3& light) {
    std::array<Vec3, 3> away;  // each half axis on the light's side of travel
    float handed = 1;
    for (std::size_t i = 0; i < 3; ++i) {
        const float sign = dot(half_axes[i], light) < 0 ? -1.0f : 1.0f;
        away[i] = scaled(half_axes[i], sign);
        handed *= sign;
    }
    // P is the corner farthest along the light; the other six corners that are
    // neither P nor its opposite are the silhouette, in ring order.
    const Vec3 p = add(centre, add(away[0], add(away[1], away[2])));
    const auto less = [&](bool a, bool b, bool c) {
        Vec3 v = p;
        if (a) v = sub(v, scaled(away[0], 2));
        if (b) v = sub(v, scaled(away[1], 2));
        if (c) v = sub(v, scaled(away[2], 2));
        return v;
    };
    std::array<Vec3, 6> ring{less(true, true, false), less(false, true, false), less(false, true, true),
                             less(false, false, true), less(true, false, true), less(true, false, false)};
    if (handed <= 0) std::reverse(ring.begin(), ring.end());
    Vec3 middle = centre;
    middle[1] = std::max(middle[1], -0.9f);
    float lowest = 1e30f;
    for (auto& v : ring) {
        v[1] = std::max(v[1], -0.9f);
        lowest = std::min(lowest, v[1]);
    }
    const float plane = std::max(lowest - 30.0f, -1.0f);
    const float drop = std::min(light[1], -0.001f);
    const auto extrude = [&](const Vec3& v) {
        return add(v, scaled({light[0], drop, light[2]}, (plane - v[1]) / drop));
    };
    const Vec3 base = extrude(p);
    const auto triangle = [&](const Vec3& a, const Vec3& b, const Vec3& c) {
        out.push_back(a);
        out.push_back(b);
        out.push_back(c);
    };
    for (std::size_t i = 0; i < 6; ++i) {
        const Vec3 &a = ring[i], &b = ring[(i + 1) % 6];
        const Vec3 a1 = extrude(a), b1 = extrude(b);
        triangle(middle, a, b);
        triangle(a, a1, b);
        triangle(b, a1, b1);
        triangle(base, b1, a1);
    }
}

}  // namespace openusm::world::shadows

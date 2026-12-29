#pragma once

// How far the district meshes, the props and the entities are drawn (N29, U11).
// Past it the far city stands in (city_lod, U09).
//
//   * terrain meshes, 0x53CED0: the flat distance to the sphere of the mesh, plus
//     the camera's height over 250 m + radius, up to the size's distance but
//     157 m at most, then 10 m of fade. Beyond 167 m nothing.
//   * props, 0x53A290: the squared distance to the prop's place against the
//     square of its own distance (row +0x10 & 0xF), or that of its cluster.
//   * entities, 0x547610 -> 0x51E8C0: the squared distance to the visual centre
//     against the distance of entity +8 & 0xF, which actor::_un_mash derives
//     from the visual radius (0x4FC7F8 -> 0x51A330).
//     That radius is the sphere of its first mesh times its scale (0x50A030,
//     0x4CC780; the factors for flags no character has are left out), so a man
//     on foot is seen to 40 m and Venom to 70.
//   * vehicles, 0x6D8F20: 90 m whatever their size (0x6D8FC8, 0x6D90F1,
//     0x6D9F3E, 0x6BAC9B); 0x6D9724 puts 10 m on one that goes back to the pool.
//   * the script's set_distance_clip(num) 0x666D97: the nearest of the distances.
//   Props and entities gain or lose 10/255 of opacity a frame (0x53A44E,
//   0x51E927). Distance 15 is the far-entity list, drawn before the world with
//   the 12000 m plane (0x55A935 -> world +0x23C, 0x54E320). All VERIFIED.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace openusm::world::draw_reach {

using Vec3 = std::array<float, 3>;

// 0x921E48 (metres; 0x921E88 holds the squares) and 0x921EC8 (radius bounds).
inline constexpr std::array<float, 16> kDistance{10, 15, 20, 30, 40, 50, 60, 70, 80, 90, 100, 150, 200, 280, 500, 100000};
inline constexpr std::array<float, 16> kRadius{-1, 0, 0.2f, 0.5f, 1, 1.5f, 2, 2.5f, 3, 3.5f, 4, 7, 10, 15, 20, 40};
inline constexpr float kTerrainLimit = 167;   // 0x88A430
inline constexpr float kTerrainFade = 10;     // 0x871D34, 0x8820A4
inline constexpr float kTerrainHeight = 250;  // 0x53CF4A
inline constexpr float kOpacityStep = 10.0f / 255;
inline constexpr std::uint8_t kFarEntity = 15;

// 0x51A330.
[[nodiscard]] constexpr std::uint8_t size_class(float radius) noexcept {
    for (std::uint8_t i = 0; i < 15; ++i)
        if (radius >= kRadius[i] && radius <= kRadius[i + 1u]) return i;
    return 15;
}

// 0x51A200: the distance nearest to `metres`, the first of two as near.
[[nodiscard]] constexpr std::uint8_t nearest_class(float metres) noexcept {
    std::uint8_t best = 0;
    const auto off = [&](std::size_t i) { return metres < kDistance[i] ? kDistance[i] - metres : metres - kDistance[i]; };
    for (std::uint8_t i = 1; i < kDistance.size(); ++i)
        if (off(i) < off(best)) best = i;
    return best;
}
inline constexpr float kVehicleDistance = 90;

struct Reach {
    enum class Kind : std::uint8_t { Always, Terrain, Prop, Cluster, Entity, Far, Building };
    Kind kind = Kind::Always;
    Vec3 centre{};
    float radius = 0, limit_squared = 0;
};

// The extended-distance renderer replaces the skyline per district. Its
// structural meshes must last as long as that district, including when it
// switches between a playable sector and its cheaper scenery copy.
[[nodiscard]] inline bool district_structure(const Reach& reach) noexcept {
    return reach.kind == Reach::Kind::Building ||
           (reach.kind == Reach::Kind::Terrain && size_class(reach.radius) >= 11);
}

[[nodiscard]] inline float scenery_limit(const Reach& reach) noexcept {
    if (reach.kind == Reach::Kind::Always || district_structure(reach)) return kDistance.back();
    if (reach.kind == Reach::Kind::Terrain) return kDistance[size_class(reach.radius)];
    return std::sqrt(reach.limit_squared);
}

[[nodiscard]] inline Reach terrain(const Vec3& centre, float radius) noexcept {
    return {Reach::Kind::Terrain, centre, radius, 0};
}
[[nodiscard]] inline Reach sized(Reach::Kind kind, const Vec3& centre, float radius, std::uint8_t size) noexcept {
    const float limit = kDistance[size & 15u];
    return {kind == Reach::Kind::Entity && (size & 15u) == kFarEntity ? Reach::Kind::Far : kind, centre, radius, limit * limit};
}

// 0x53D0D7..0x53D1F1: the opacity of a terrain mesh.
// `scale`: NATIVE, how many times its distance (kDrawFar), without the 157 m; 1 is retail.
[[nodiscard]] inline float terrain_opacity(const Reach& reach, const Vec3& eye, float scale = 1) noexcept {
    const float flat = std::max(0.0f, std::hypot(reach.centre[0] - eye[0], reach.centre[2] - eye[2]) - reach.radius);
    const float away = flat + std::max(0.0f, eye[1] - (reach.radius + kTerrainHeight));
    const float most = scale > 1 ? kDistance[size_class(reach.radius)] * scale : kTerrainLimit - kTerrainFade;
    if (away >= most + kTerrainFade) return 0;
    const float limit = std::min(kDistance[size_class(reach.radius)] * scale, most);
    return std::clamp(1 - (away - limit) / kTerrainFade, 0.0f, 1.0f);
}

// Whether a prop or an entity is near enough to gain opacity.
// `scale`: NATIVE, how many times its distance (kDrawFar); 1 is retail.
[[nodiscard]] inline bool within(const Reach& reach, const Vec3& eye, float scale = 1) noexcept {
    const float x = reach.centre[0] - eye[0], z = reach.centre[2] - eye[2];
    float y = reach.centre[1] - eye[1];
    if (reach.kind == Reach::Kind::Prop) y = std::max(0.0f, std::abs(y) - (reach.radius + 0.5f));  // 0x53A315
    if (reach.kind == Reach::Kind::Cluster) y = 0;  // 0x53A387
    // The far buildings (0x53A2FE): past their foot or top, an eighth of the height.
    if (reach.kind == Reach::Kind::Building) y = std::max(0.0f, std::abs(y) - reach.radius) * 0.125f;
    return x * x + y * y + z * z < reach.limit_squared * scale * scale;
}

// NATIVE: the option "DISTANCIA DE DIBUJADO". Level 0 is retail, everything above
// it untouched. The others draw the districts up to `detail` metres whole
// (tools/city_scenery.inl), props and people at `scale` times their distance and
// the boxes of the far city up to `boxes` metres. `megabytes`: of video memory,
// at most, for the districts that retail would not have.
struct DrawFar {
    float detail, scale, boxes;
    std::size_t megabytes;
};
inline constexpr std::array<DrawFar, 5> kDrawFar{{
    {167, 1, 1700, 0}, {350, 2, 2200, 256}, {700, 4, 3000, 512}, {1300, 7, 4500, 1024}, {4000, 12, 6000, 1536}}};
inline constexpr unsigned kDrawFarDefault = 2;
// The game takes a pedestrian away between 55 and 77 m (world/pedestrians.h):
// he has to be gone from the picture by then.
inline constexpr float kPedestrianFar = 65;

}  // namespace openusm::world::draw_reach

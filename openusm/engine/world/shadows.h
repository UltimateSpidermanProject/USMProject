#pragma once

// Entity and building shadows, as pure functions.
//
// Ported from the PC executable (USM.exe, image base 0x400000). VERIFIED =
// read from the disassembly or the data, INFERENCE = argued, UNKNOWN.
//
// Three systems, all VERIFIED:
//
// 1. Entity casters (0x4F9C0C). An entity with flag bit 18 (0x40000, casts a
//    shadow) and bit 9 (visible) is tested against the camera (caster_in_view)
//    and, when bit 27 (0x8000000, hires) is also set, offered to the projected
//    system 0x4E5300; if that does not take it the simple shadow 0x4E4D80 is
//    drawn. The script function set_hires_shadow (0x666740) sets both bits or
//    only the first. In the packs the bit pair is on the heroes, bosses and
//    story characters; thugs, pedestrians and vehicles have only bit 18.
//
// 2. Simple shadow (0x4E4D80, drawn by 0x59F910): the mesh "dropshadow", or
//    "vcl_car_shadow" for an entity with mesh collision, laid flat on the
//    floor point with the floor normal.
//
// 3. Building shadows (0x53D5E0): stencil volumes of the region's collision
//    boxes, then one black full-screen quad.

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace openusm::world::shadows {

using Vec3 = std::array<float, 3>;

// Strength per g_TOD (day, night, rainy, sunset): 0x921B24 simple, 0x921B34
// projected; both tables hold the same values.
inline constexpr std::array<float, 4> kTimeStrength{1.0f, 2.0f, 0.5f, 1.0f};

// 0x4F9C0C: the entity's depth along the camera is within -radius and 50, and
// its position, pushed forward by its radius, is inside a 60 degree cone.
[[nodiscard]] bool caster_in_view(const Vec3& camera, const Vec3& forward,
                                  const Vec3& position, float radius) noexcept;

// The entities whose flags carry bits 18 and 27 in the packs. VERIFIED: every
// type 4 entity of the corpus was read (tests/test_shadows.cpp repeats it).
[[nodiscard]] const std::array<std::string_view, 52>& hires_entities() noexcept;
[[nodiscard]] bool is_hires_entity(std::uint32_t name_hash) noexcept;

// --- Simple shadow 0x4E4D80 ------------------------------------------------
inline constexpr float kVehicleScale = 0.9f;
inline constexpr float kDefaultScale = 2.0f;
// Non-vehicles only: depth limit in front of the camera.
inline constexpr float kSimpleMaxDepth = 30.0f;
// Lift along the floor normal (0x870F1C).
inline constexpr float kFloorLift = 0.01f;
// The floor ray without a physics floor: from 1.5 above to 6.5 below.
inline constexpr float kRayUp = 1.5f, kRayDown = 6.5f;
// A capsule gives 2.5 times its bounding radius; the capsule built from the
// mesh (0x516080) has half the mesh sphere radius V: 1.25 * V.
[[nodiscard]] constexpr float capsule_scale(float mesh_sphere_radius) noexcept {
    return 1.25f * mesh_sphere_radius;
}
// `height` is the entity origin (the pelvis of a character) above the lifted
// floor point. min(1, base * strength) * (1 - 0.2 * height); none from 5 m up.
[[nodiscard]] std::optional<float> simple_alpha(float base, std::size_t tod, float height) noexcept;

// po built by 0x5BD050 from the entity's forward and the floor normal.
struct Plane {
    Vec3 right{}, normal{}, forward{}, origin{};
    [[nodiscard]] Vec3 at(const Vec3& local, float scale) const noexcept;
};
[[nodiscard]] Plane floor_plane(const Vec3& forward, const Vec3& normal, const Vec3& floor) noexcept;

// --- Projected shadow 0x4E5300 ---------------------------------------------
inline constexpr float kProjectedHeight = 7.0f;   // no shadow from this height up
inline constexpr float kProjectedDepth = 6.5f;    // projector length (0x59B283)
inline constexpr std::size_t kProjectedSlots = 2; // 0x965F78, 2 x 0x2C
inline constexpr unsigned kProjectedTarget = 256, kProjectedMap = 128;

// clamp(V * 4/7, 1.1, 3.75).
[[nodiscard]] float projected_radius(float mesh_sphere_radius) noexcept;
// (1 - height / 7) * strength * 0.4; none from 7 m up.
[[nodiscard]] std::optional<float> projected_alpha(std::size_t tod, float height) noexcept;
// normalize(2 * up - light), light = the direction the light travels
// (0x95EF10): the axis the silhouette is taken along, pointing up.
[[nodiscard]] Vec3 projected_axis(const Vec3& light) noexcept;
// 0x593280: alpha / (depth + 1) * (radius, + 10 for the hero).
[[nodiscard]] float projected_priority(float radius, bool hero, float depth, float alpha) noexcept;

// The two slots of 0x59B090, filled once per frame.
class ProjectedSlots {
public:
    enum class Outcome { Taken, Refused };
    struct Offer {
        Outcome outcome = Outcome::Refused;
        std::size_t slot = 0;
        std::optional<std::size_t> evicted;  // draws a simple shadow instead
    };
    // A refused caster draws nothing at all: 0x59B090 still returns true.
    [[nodiscard]] Offer offer(std::size_t caster, float priority) noexcept;
    [[nodiscard]] std::optional<std::size_t> occupant(std::size_t slot) const noexcept { return occupants_[slot]; }

private:
    std::array<std::optional<std::size_t>, kProjectedSlots> occupants_{};
    // An empty slot keeps the value the renderer left (0x59355E: 9e9).
    std::array<float, kProjectedSlots> priorities_{9e9f, 9e9f};
};

// Orthographic projector: u, v in [-1,1] over +-radius, and metres travelled
// from the entity origin away from the light. Rows are (x, y, z, 1) weights.
struct Projector {
    std::array<std::array<float, 4>, 3> rows{};
    [[nodiscard]] Vec3 map(const Vec3& point) const noexcept;
};
[[nodiscard]] Projector make_projector(const Vec3& origin, const Vec3& axis, float radius) noexcept;

// --- Building shadows 0x53D5E0 ---------------------------------------------
inline constexpr float kBuildingDarkness = 0.32f;
inline constexpr std::size_t kVolumeVertices = 72;

// 0x515D50: the light of sky_day, whatever g_TOD is, with y at most -0.7 and
// the horizontal part rescaled to keep the vector unit.
[[nodiscard]] Vec3 building_light(const Vec3& travel) noexcept;
// Horizontal distance limits: 250.5 m for a box whose half extents add up to
// more than 10, else 60 m.
[[nodiscard]] bool building_in_range(const Vec3& camera, const Vec3& centre,
                                     const std::array<Vec3, 3>& half_axes) noexcept;
// 0x4045A0: 24 triangles: near cap through the box centre, six silhouette
// sides, far cap 30 m below the silhouette's lowest corner (not under -1).
void append_building_volume(std::vector<Vec3>& out, const Vec3& centre,
                            const std::array<Vec3, 3>& half_axes, const Vec3& light);

}  // namespace openusm::world::shadows

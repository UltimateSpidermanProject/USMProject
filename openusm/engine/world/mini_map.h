#pragma once

// N20 / U26: the minimap widget (fe_mini_map_widget, IGO +4) and its dots,
// ported from USM.exe. Pure functions; the viewer draws the result.
//
// Evidence (VERIFIED, PC_EXE, unless marked):
//  * Draw 0x641990 clears its own scene to black (0x76C5AF) and looks at the
//    flat district tiles from MINI_MAP_ZOOM = 200 (0x639115) with a 50 degree
//    field of view and 4:3 aspect (0x641A4A).
//  * Dot update 0x62A410: a dot is projected at the ground height of the
//    hero's region; behind the view its offset is rescaled to 190 m
//    (0x433E0000) and projected again; then it slides along the line to the
//    centre onto the border of the view, x first, then y. There is no other
//    edge arrow. The icon rises above that point by (y - ground) * cos(tilt)
//    * 0.609 (0x895754); a rise between -0.1 and 0.1 becomes 1.0.
//    cos: 0x5044F0 is an even polynomial (it takes |x| first) with the sine
//    coefficients 0x883528 / 0x882558; INFERENCE from that shape.
//  * UpdatePOIs 0x63AEC0 sorts the enabled dots by their squared 3D distance
//    to the hero: the first 11 always show, the rest within 200 m (0x895C28).
//  * Types 15 and 16 start a ring countdown of 12 (0x63AD98). Every frame
//    counts down and reads scale and alpha from the table 0x893060.

#include <array>
#include <cstddef>
#include <optional>
#include <vector>

namespace openusm::world::mini_map {

using Point = std::array<float, 2>;
using Vec3 = std::array<float, 3>;

inline constexpr float kZoom = 200.0f;               // 0x936B7C MINI_MAP_ZOOM
inline constexpr float kBehindDistance = 190.0f;     // 0x62A4C5
inline constexpr float kHeightScale = 0.609f;        // 0x895754
inline constexpr std::size_t kAlwaysShown = 11;      // 0x63B0C0: index <= 10
inline constexpr float kFarDistance2 = 40000.0f;     // 0x895C28
inline constexpr int kRingFrames = 12;               // 0x63AD98
inline constexpr float kStemHalf = 0.5f;             // 0x62A6C7
inline constexpr float kStemBorderHalf = 1.5f;       // 0x62A700 (0x87E708)

struct Rect {
    float left = 0, top = 0, right = 0, bottom = 0;
};

// The view of the map scene, in panel units.
struct View {
    Rect area;            // the map aperture
    Point center{};       // where the hero is
    Point focal{};        // panel units per tangent
    Vec3 hero{};
    float cos_yaw = 1, sin_yaw = 0;
    float depth_factor = 0, height_factor = 1;  // cos / sin of the tilt

    // `pitch` is the chase camera's; the tilt is clamped to 45..90 degrees.
    static View make(const Rect& area, const Point& center, const Vec3& hero, float yaw, float pitch) noexcept;
};

struct Dot {
    int type = 0;         // mini_map_dot_type, 0..19 (hud::poi_icon_color)
    Vec3 position{};
    bool enabled = true;  // dot +0x24, set_mini_map_active 0x677370
};

struct Placed {
    Point ground{};       // foot of the stem, clamped to the view
    Point icon{};         // raised icon centre
    bool on_border = false;
};

// 0x62A410. `ground` is the hero region's ground height.
[[nodiscard]] Placed place(const View& view, const Vec3& position, float ground = 0) noexcept;

// Player-selected starts keep their full icon within the minimap.
[[nodiscard]] Placed place_destination(const View& view, const Vec3& position) noexcept;

// 0x63AEC0: the indices of the dots to draw, nearest first.
[[nodiscard]] std::vector<std::size_t> visible(const std::vector<Dot>& dots, const Vec3& hero);

struct Ring {
    float scale = 1;
    int alpha = 255;
};
// The ring of a dot whose countdown was `countdown` before this frame
// (0x62A790..0x62A7D7), or nothing once it reached zero.
[[nodiscard]] std::optional<Ring> ring(int countdown) noexcept;

}  // namespace openusm::world::mini_map

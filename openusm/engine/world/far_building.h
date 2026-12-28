#pragma once

// The buildings of the far shore, which the game builds from three numbers
// instead of a mesh (the scenery rows with +0x10 & 0x10).
//
// VERIFIED: draw callback 0x408A70 (queued by 0x4D31D0 -> 0x40CAE0). Every
// vertex, texture coordinate and draw below was taken by running that routine's
// own instructions, and compared for other sizes. Cells of 5 m (0x91FE6C..74),
// the box centred on the row's place. The nine materials of the row, in order:
// blank wall, corner trim, inside, outside and top of the parapet, roof, wall
// with windows, one the routine loads and never draws, and the windows' map.

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace openusm::world::far_building {

inline constexpr float kCell = 5;            // 0x91FE6C, 0x91FE70, 0x91FE74
inline constexpr float kParapetDepth = 0.3f;
inline constexpr float kParapetHeight = 1;
inline constexpr float kTrimWidth = 1;

// Row +0x13.
enum Flag : std::uint8_t {
    kBlankPlusZ = 1, kBlankMinusX = 2, kBlankMinusZ = 4, kBlankPlusX = 8,
    kTop = 0x10, kTrims = 0x20, kParapet = 0x40,
};
enum Material : std::uint8_t { kBlank, kTrim, kInside, kOutside, kParapetTop, kRoof, kWindowed, kUnused, kWindows };

struct Vertex {
    std::array<float, 3> position{};
    std::array<float, 2> uv{};
};
struct Part {
    std::uint8_t material = 0;
    bool windows = false;     // the windows' map shows through the wall's alpha
    bool lit = false;         // by the building light (0x4151F0); if not, 0x418C70
    float depth_bias = 0;     // nglSetDepthBias
    std::size_t first = 0, count = 0;
};
struct Building {
    std::vector<Vertex> vertices;  // triangle lists
    std::vector<Part> parts;
};

// `cells`: width (x), depth (z) and height, row +0x1D, +0x1E, +0x1F.
[[nodiscard]] Building build(const std::array<std::uint8_t, 3>& cells, std::uint8_t flags);

}  // namespace openusm::world::far_building

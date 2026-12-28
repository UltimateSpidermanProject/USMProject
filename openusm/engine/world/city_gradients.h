#pragma once

// The height gradients of the city shaders: how the streets light the
// buildings at each time of day.
//
// Ported from the PC executable (USM.exe, image base 0x400000), read from the
// disassembly and the shader bytecode. VERIFIED unless a line says otherwise.
//
//   USBuildingSimple 0x407B30, VS 0x8ACD58, PS 0x8ACE1C
//     rgb = map * wall(y * 0.02) * vertex.r * material colour[tod]
//   USM_Building 0x416060, VS 0x8AC848; USBuildingGlass 0x416690, VS 0x8AC940;
//   both PS 0x8ACB40
//     wall = as above
//     rgb = lerp(window map * window(y * 0.01), wall, map.a)
//     The window map repeats at 0.2 of the wall UV in USM_Building and has its
//     own UV set in USBuildingGlass. The windows take neither the vertex
//     colour nor the material colour, so at night they keep their light.
//   USLOD 0x407F80, VS 0x8ADA08: rgb = step(y) * material colour[tod], with
//     four steps by height. The far city's boxes ("bldg_box") multiply their
//     walls by twice the colour of the box record as well (0x5356A3), and their
//     roof, the material BoxMatTop (0x956358), is only its material colour. A mesh
//     nearer than 167 m in plan is skipped while the camera is under 300 m.
//
// wall and window are the textures us_<time>_light and us_<time>_light_window
// (tables 0x91E148 and 0x91E158; 256 x 1 in GAME), sampled with the world
// height, clamped (0x4163AB..0x416448 and 0x4164E1..0x416529). There are no
// other street or window lights: city_lights 0x51B5C0 only loads city/city.lit
// behind a developer option (0x527ED1, flag 0x6C), and that file is not shipped.

#include <array>
#include <cstddef>
#include <string_view>

namespace openusm::world::city_gradients {

inline constexpr std::size_t kRampSize = 256;
inline constexpr float kWallScale = 0.02f, kWindowScale = 0.01f;  // 0x91E3C0, 0x91E3D0
inline constexpr float kLodStepScale = 0.02f * 4.0f;              // 0x91E3C0 x, z
inline constexpr float kLodNear2 = 27889.0f, kLodHigh = 300.0f;   // 0x407FA3, 0x871B40

// Texture names by time of day (day, night, rainy, sunset).
[[nodiscard]] const char* wall_ramp(std::size_t tod) noexcept;
[[nodiscard]] const char* window_ramp(std::size_t tod) noexcept;
// Lower-case mesh shader names that sample the ramps.
[[nodiscard]] bool uses_ramps(std::string_view shader) noexcept;
// 0x91E028, filled into 0x956448 by 0x405CC0: the four steps of a time of day.
[[nodiscard]] const std::array<std::array<float, 4>, 4>& lod_steps(std::size_t tod) noexcept;
[[nodiscard]] std::size_t lod_step(float height) noexcept;
// USLOD's own distance rule, on the mesh sphere centre. True = skip.
[[nodiscard]] bool lod_hidden(const std::array<float, 3>& camera, const std::array<float, 3>& centre) noexcept;

}  // namespace openusm::world::city_gradients

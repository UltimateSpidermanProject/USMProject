#pragma once

// The surface fields the mesh shaders' render nodes read from their material
// object: texture addressing, blend mode, texture scroll and face culling.
//
// Ported from the PC executable (USM.exe, image base 0x400000). VERIFIED:
//   * exterior family (SMSimple 0x4169E0, USSimpleTrilinear 0x416E70,
//     USSimpleProp 0x417820, USMSimpleMorphable 0x417D00, SMTranslucent
//     0x418870, USTranslucentTrilinear 0x418ED0): +0x68 / +0x6C clamp U / V
//     (0x401EF0, 0x401F10: wrap when 0), +0x70 blend mode (0x418D46),
//     +0x74 / +0x78 scroll speed in textures per second, +0x7C == 2 draws
//     both faces, else D3DCULL_CW (0x4169FD);
//   * interior family (USSimpleInterior 0x417300, USMSimpleMorphableInterior
//     0x418160, USTranslucentInterior 0x419390): the same seven fields from
//     +0x24 (blend 0x419866);
//   * USStreet 0x41A6B0: +0x68, +0x6C, +0x70 as the exterior family, no
//     scroll, +0x74 != 0 draws both faces (0x41A6DC); USFloor 0x41AD60 the
//     same from +0x24, with +0x30 (0x41AD8C).
// Blend mode 1 of the state cache (0x774B1F) is the alpha test with
// D3DCMP_GREATER and the reference these shaders push, 0x80 (0x418D64).
// The scroll is frac(speed * time) (0x416B1D..0x416B70) with the clock of the
// animated textures, [0x971F00]+0x3FC.

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace openusm::render {

inline constexpr unsigned kAlphaReference = 0x80;  // 0x418D64, 0x419884

struct MaterialSurface {
    bool clamp_u = false, clamp_v = false;
    bool two_sided = true;   // true as well for the shaders not listed above
    std::uint32_t blend = 0;
    std::array<float, 2> scroll{};
    float sort_offset = 0;   // see translucent_key
    [[nodiscard]] bool cutout() const noexcept { return blend == 1; }
    [[nodiscard]] bool scrolls() const noexcept { return scroll[0] != 0 || scroll[1] != 0; }
};

[[nodiscard]] MaterialSurface material_surface(std::string_view shader, const std::uint8_t* object,
                                               std::size_t object_size) noexcept;

// Where a translucent mesh section goes in NGL's translucent list, which is drawn
// from the greatest key to the smallest, equal ones as they were queued, after
// every opaque node and with depth writes off. VERIFIED: 0x77D18A (state 14
// cleared, 0x77E220), 0x77D5C2 (order), 0x415D10 and 0x417C10: the view depth of
// the centre of the section's own sphere (+0x10) plus its radius (+0x20);
// SMTranslucent and USTranslucentTrilinear add the material's +0x84 (0x418DDF),
// USTranslucentInterior its +0x40 (0x4198FF). The game gives skid marks, grass
// edges and road markings hundreds or 10000 there, so what lies on the ground
// always comes first. Fading opaque sections join the list with no offset.
[[nodiscard]] constexpr float translucent_key(float centre_depth, float radius, float sort_offset) noexcept {
    return centre_depth + radius + sort_offset;
}

// The offset added to the texture coordinates at `seconds`, each in [0,1).
[[nodiscard]] std::array<float, 2> scroll_offset(const std::array<float, 2>& speed, double seconds) noexcept;

}  // namespace openusm::render

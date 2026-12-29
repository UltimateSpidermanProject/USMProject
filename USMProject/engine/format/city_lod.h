// ---------------------------------------------------------------------------
// openusm - PC far-city LOD image (generic resource key type 40)
//
// The city level pack carries exactly one type-40 row named after the level
// (CITY_ARENA, 135,464 bytes). Its consumer is city_lod (PC 0x550420 builds
// it, 0x540380 renders it):
//
//   * 0x550420 looks the row up with resource key type 0x28 and un-mashes it.
//   * 0x5274E0 (the class un_mash) walks the strip vector at +0x08 and the
//     mesh-pointer vector at +0x10, then reads one 8-byte resource key per
//     mesh from the bytes after the mash end and resolves it with 0x76F010.
//   * 0x540380 walks the strips (stride 0x48, 0x5404F5 i*9*8),
//     takes the centroid of the four corners at +0x0C (0x55F6C0, x0.25) and
//     draws a strip's building boxes with 0x535450.
//   * 0x535450 reads each 0x18-byte box record: position +0, u16 colour +0x0C
//     (0x5629B0), u16 height +0x0E, u8 width/depth +0x10/+0x11, flags +0x12
//     and yaw +0x13 (bit 0x10 of the flags adds 256 degrees).
//   * 0x540250 draws the resolved meshes (the *_LOD files' submeshes).
//
// Pure reader: validates the mash header and every count, and returns the
// records with their raw fields. No distance rule is applied here.
// ---------------------------------------------------------------------------
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "core/result.h"

namespace openusm::format {

// Generic resource key type the city_lod constructor asks for (0x55048A
// 'push 0x28'). VERIFIED.
inline constexpr std::uint32_t kCityLodKeyType = 0x28;

struct CityLodBox {
    std::array<float, 3> position{};  // +0x00 base of the box (y is its floor)
    std::uint16_t colour = 0;          // +0x0C 1-5-5-5, decoded by 0x5629B0
    std::uint16_t height = 0;          // +0x0E metres (x0.5 = half height)
    std::uint8_t width = 0;            // +0x10 metres along local x
    std::uint8_t depth = 0;            // +0x11 metres along local z
    std::uint8_t flags = 0;            // +0x12 bit 0x10 extends the yaw byte
    std::uint8_t yaw = 0;              // +0x13 degrees (low 8 bits)
    std::uint32_t tail = 0;            // +0x14 not read by 0x535450

    // 0x5355FC..0x535623: yaw in degrees, +256 when flags bit 0x10 is set.
    [[nodiscard]] unsigned yaw_degrees() const noexcept {
        return (flags & 0x10u) ? yaw + 0x100u : yaw;
    }
};

struct CityLodStrip {
    std::uint32_t field_0 = 0;                    // +0x00 not read by the renderer
    std::array<std::array<float, 3>, 4> corners{};  // +0x0C footprint
    float top = 0;                                // +0x3C
    std::uint32_t field_40 = 0, field_44 = 0;     // +0x40 / +0x44 preserved
    std::vector<CityLodBox> boxes;

    // 0x55F6C0: the mean of the four corners.
    [[nodiscard]] std::array<float, 3> centroid() const noexcept;
};

struct CityLodMeshKey {
    std::uint32_t name_hash = 0;  // full mesh name, e.g. "sf_lodlod01"
    std::uint32_t key_type = 0;   // always 21 (PCMESH) in the corpus
};

struct CityLod {
    std::uint32_t field_0 = 0, field_4 = 0;  // data +0x00/+0x04, not read by 0x540380
    std::vector<CityLodStrip> strips;
    std::vector<CityLodMeshKey> meshes;
};

[[nodiscard]] Result<CityLod> parse_pc_city_lod(const std::uint8_t* data,
                                                std::size_t size) noexcept;

// 0x5629B0 decodes the box colour into four floats in this order: bits 0-4,
// bits 5-9 and bits 10-14 (each <<3 / 255) and bit 15 (128 / 255). 0x5356A3
// doubles every component before it reaches the material parameter.
[[nodiscard]] std::array<float, 4> city_lod_box_colour(std::uint16_t colour) noexcept;

}  // namespace openusm::format

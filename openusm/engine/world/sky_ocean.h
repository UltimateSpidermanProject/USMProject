#pragma once

// The city sky domes and the ocean, as pure functions.
//
// Ported from the PC executable (USM.exe, image base 0x400000). Every rule is
// tagged with the retail address it was read from: VERIFIED = read
// from the disassembly or the data, INFERENCE = argued, UNKNOWN = not recovered.
//
// Time of day (g_TOD, int at 0x91E000; 0 day, 1 night, 2 rainy, 3 sunset)
//   us_lighting_switch_time_of_day 0x408790(tod): when 0 <= tod < 4 it stores
//   g_TOD. For each i in 0..3 it creates, once, the entity named by the
//   string_hash table 0x956388 (sky_day, sky_night, sky_rainy, sky_sunset) at
//   po_identity_matrix (0x5E0A10 with the identity pushed at 0x408848), sets
//   ext flag 0x200000, appends it to the world's far-entity list (+0x23C),
//   gives it fade distance 1e6 (0x4088E6, 0x49742400), and then makes it
//   visible exactly when i == g_TOD (vtable+0x44 with sete, 0x40893C).
//   VERIFIED. The callers that change g_TOD are a script function (0x6640E0),
//   the world init (0x55D45E, int game variable 0x42 or the old g_TOD), and
//   mission/region code (0x61428F, 0x614A63, 0x6421CF, 0x6425DA, 0x74143A).
//   Nothing advances g_TOD with the clock: daynight::frame_advance 0x527F80
//   only derives a continuous night factor for lights and shadows. INFERENCE
//   from the full caller list (7 sites).
//
// Far entities (the sky): game::render_world draws the far-entity list in its
//   own scene before the world, with the projection far plane set to 12000
//   (0x54E30F push 0x463B8000 -> 0x5400B0 writes 0x921E2C), then flushes it
//   (0x76A030) and restores the camera far plane (0x54E36F). VERIFIED. The
//   sky is therefore placed at the world origin, unscaled, and clipped at 12000.
//
// Ocean (shader USOcean2, name at 0x870DA8, shader vtable 0x870D7C):
//   OceanMeshFileName 0x91E1F4 -> "oceanmesh" (0x86F798), loaded by
//   0x403210 into OceanMesh 0x9562EC. game::render_world (0x54E565) calls
//   USOcean2Shader::Draw 0x408A00 with the camera entity's world position
//   (entity+0x14 matrix, +0x30) unless the region test at 0x54E532 fails.
//   Draw builds an identity matrix (0x415740) translated to (camera.x, 0,
//   camera.z) and adds the mesh (0x770360). VERIFIED.
//   The render node (vtable 0x871954, created by 0x412090 only for the ocean
//   mesh) renders through 0x40CB70. With vertex shaders (0x972AB0 set by
//   0x772712 on vs_1_1 hardware) it loads VS 0x970714 / PS 0x970710 created by
//   0x403270 from the bytecode at 0x8ADCB8 / 0x8ADF60 with the declaration at
//   0x939710 (POSITION float3 @0, TEXCOORD0 float2 @12). The constants and the
//   shader arithmetic are ported below. VERIFIED.

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

namespace openusm::world::sky_ocean {

using Vec3 = std::array<float, 3>;
using Rgba = std::array<float, 4>;

inline constexpr std::size_t kTimesOfDay = 4;

// string_hash table 0x956388..0x956394, indexed by g_TOD. VERIFIED.
[[nodiscard]] const char* sky_entity_name(std::size_t tod) noexcept;

// us_lighting_switch_time_of_day 0x40893C: dome i is visible iff i == g_TOD.
[[nodiscard]] constexpr bool sky_dome_visible(std::size_t dome, std::size_t tod) noexcept {
    return dome == tod;
}

// 0x54E30F: far-entity scene far plane. VERIFIED.
inline constexpr float kFarEntityFarPlane = 12000.0f;
// 0x4088E6: sky dome fade distance (never fades inside the far plane). VERIFIED.
inline constexpr float kSkyFadeDistance = 1000000.0f;

// The serialized USOcean2 material. The six map slots are rebased by the
// material's fixup 0x4105C0 (+0x18 .. +0x40, 8 bytes apart, the texture
// handle follows each name). 0x40CB70 binds +0x1C on stage 0, the per-TOD
// slot (+0x24 + 8*tod, jump table 0x40D724) on stage 1 and +0x44 on stage 2.
enum OceanMap : std::size_t {
    kOceanFrames = 0,       // +0x18 "ocean_frames" (IFL)
    kOceanSpecularDay = 1,  // +0x20, then night, rainy, sunset
    kOceanMask = 5,         // +0x40 "s_ocean_mask"
    kOceanMapCount = 6
};

struct OceanMaterial {
    std::array<std::uint32_t, kOceanMapCount> map_hashes{};
    std::array<std::string, kOceanMapCount> map_names;
    // Per TOD (0x40CCE6..0x40CDAB): +0x48 + 16*tod -> VS c8, +0x88 -> c7,
    // +0xC8 -> c6. VERIFIED.
    // oD0 = lerp(c8, c7, (1 - (1 - |dir.y|)^4) / sqrt(1 + max(0.1*cam.y, 0))):
    // c8 at grazing angles, towards c7 when looking down from low heights.
    std::array<Rgba, kTimesOfDay> horizon_color{};   // c8
    std::array<Rgba, kTimesOfDay> down_color{};      // c7
    std::array<Rgba, kTimesOfDay> specular_color{}; // c6 -> oD1
    float uv_scale = 0;        // +0x108 (UV scroll per world unit)
    float surface_height = 0;  // +0x10C (VS c9.z, the drawn y)
};

// Stage-1 slot for a time of day (jump table 0x40D724). VERIFIED.
[[nodiscard]] constexpr std::size_t ocean_specular_map(std::size_t tod) noexcept {
    return kOceanSpecularDay + (tod < kTimesOfDay ? tod : 0);
}

// Reads a USOcean2 material object. `payload` is the PCMESH payload (all
// fixed-string pointers inside the object are payload offsets), `object` the
// material object span. Returns nullopt when a field is missing or a name's
// stored hash does not match its text.
[[nodiscard]] std::optional<OceanMaterial> parse_ocean_material(
    const std::uint8_t* payload, std::size_t payload_size,
    std::size_t object_offset, std::size_t object_size);

// Mask rectangle, .data 0x91E1F8 / 0x91E1FC / 0x91E200 / 0x91E204 (read-only,
// no writer in .text): x from 1600 to -1900, z from -1900 to 2500. VERIFIED.
inline constexpr float kMaskX0 = 1600.0f, kMaskZ0 = -1900.0f;
inline constexpr float kMaskX1 = -1900.0f, kMaskZ1 = 2500.0f;

// The vertex shader's constants for one frame (0x40CE30..0x40D16C).
struct OceanConstants {
    Vec3 node_translation{};  // Draw 0x408A00: (camera.x, 0, camera.z)
    Vec3 local_camera{};      // c4: camera in the node's space
    float uv_offset_u = 0, uv_offset_v = 0;  // c9.xy
    float surface_y = 0;                     // c9.z
    Rgba horizon{}, down{}, specular{};     // c8, c7, c6
};

[[nodiscard]] OceanConstants ocean_constants(const OceanMaterial& material, std::size_t tod,
                                             const Vec3& camera) noexcept;

// One vertex through VS 0x8ADCB8. `local` is the mesh position, `uv` its
// TEXCOORD0. Outputs are in world space (node translation applied).
struct OceanVertex {
    Vec3 position{};           // oPos source (y replaced by c9.z)
    float u0 = 0, v0 = 0;      // oT0: frames
    float u1 = 0, v1 = 0;      // oT1: specular map
    float mask_u = 0, mask_v = 0;  // oT2: mask
    Rgba diffuse{};            // oD0 (saturated, as vs_1_1 outputs are)
};

[[nodiscard]] OceanVertex ocean_vertex(const OceanConstants& constants, const Vec3& local,
                                       float u, float v) noexcept;

// PS 0x8ADF60 (ps.1.1): returns the pixel, or nullopt when alpha test
// (ALPHAFUNC GREATER, ALPHAREF 0, set at 0x40CC2F..0x40CC74) discards it.
[[nodiscard]] std::optional<Rgba> ocean_pixel(const Rgba& frames, const Rgba& specular_map,
                                              const Rgba& mask, const Rgba& diffuse,
                                              const Rgba& specular) noexcept;

}  // namespace openusm::world::sky_ocean

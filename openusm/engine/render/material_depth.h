#pragma once

// Per-material depth bias of the retail mesh shaders (U10).
//
// Ported from the PC executable (USM.exe, image base 0x400000). Tags follow
// Evidence: VERIFIED = read from the disassembly or the data, INFERENCE =
// argued, UNKNOWN = not recovered.
//
// nglSetDepthBias 0x76DBA0(float b) multiplies b by -1e-5 (0x93AF20) and
// writes the product to BOTH D3DRS_DEPTHBIAS (0xC3) and
// D3DRS_SLOPESCALEDEPTHBIAS (0xAF), each through a cached copy (0x973A20,
// 0x973A24). b = 0 clears both. VERIFIED.
//
// Each shader's render node sets b from one field of its material object
// (the node's +0x14 points at it) before the draw and clears it after.
// Materials are the PCMESH material objects; offsets are relative to the
// object start. VERIFIED, render functions found through the shader vtables
// (GetName slot, AddNode slot + 4, node vtable slot 0):
//
//   USBuildingSimple        0x407B30  +0x74 != 0 -> b = +0x74 + 1  (0x407BF6)
//   SMSimple                0x4169E0  +0x80 != 0 -> b = +0x80 + 1  (0x416A4E)
//   USSimpleTrilinear       0x416E70  +0x80 != 0 -> b = +0x80 + 1  (0x416EDE)
//   USSimpleProp            0x417820  +0x80 != 0 -> b = +0x80 + 1  (0x41788E)
//   USMSimpleMorphable      0x417D00  +0x80 != 0 -> b = +0x80 + 1  (0x417D6E)
//   USSimpleInterior        0x417300  +0x3C != 0 -> b = +0x3C + 1  (0x41736E)
//   USMSimpleMorphableInterior
//                           0x418160  +0x3C != 0 -> b = +0x3C + 1  (0x4181CE)
//   SMTranslucent           0x418870  +0x80 != 0 -> b = 4          (0x4188DE)
//   USTranslucentTrilinear  0x418ED0  +0x80 != 0 -> b = 4          (0x418F3E)
//   USTranslucentInterior   0x419390  +0x3C != 0 -> b = 4          (0x4193FE)
//   USStreet                0x41A6B0  +0x7C != 0 -> b = 1          (0x41A938)
//   USFloor                 0x41AD60  +0x38 != 0 -> b = 1          (0x41AFE8)
//   us_grunge(_morphable)   0x406FE0  b = ftol(-0.00016 at 0x91E710) = 0
//
// The "+ 1" forms convert the u32 field + 1 through x87 (fild, _ftol2
// 0x822160, fild, +2^32 when negative); for any field below 2^24 that is
// exactly field + 1. VERIFIED.
//
// US_Decal3D (0x407260) sets no bias: its blended mode (+0x68 == 2) draws with
// ZFUNC LESSEQUAL (0x4074DF) and its modes 0 and 1 are stencil passes.
// VERIFIED that b is only cleared there (0x40750B, 0x407724, 0x4078DF).
// Every other mesh shader (SMShiny, USBuildingGlass, USM_Building, US_Outline,
// USOcean2, ...) never calls 0x76DBA0. VERIFIED by the full call list (36 sites).

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace openusm::render {

// The material field and rule a shader's render node uses.
struct DepthBiasRule {
    std::size_t field = 0;   // material object offset of the u32 flag
    enum Kind { kNone, kFieldPlusOne, kConstant } kind = kNone;
    float constant = 0;      // kConstant: b when the field is non-zero
};

// Rule for a lower-case shader name as stored in the PCMESH material.
[[nodiscard]] DepthBiasRule depth_bias_rule(std::string_view shader) noexcept;

// b as passed to 0x76DBA0, 0 when none (or when the object is too short).
[[nodiscard]] float material_depth_bias(std::string_view shader, const std::uint8_t* object,
                                        std::size_t object_size) noexcept;

// 0x93AF20.
inline constexpr float kDepthBiasScale = -1e-5f;

// The value written to D3DRS_DEPTHBIAS and to D3DRS_SLOPESCALEDEPTHBIAS.
[[nodiscard]] constexpr float depth_bias_offset(float bias) noexcept { return bias * kDepthBiasScale; }

}  // namespace openusm::render

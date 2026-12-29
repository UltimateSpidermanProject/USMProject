// ---------------------------------------------------------------------------
// openusm - PCM / PCMESH vertex layout
//
// WHAT IS VERIFIED HERE, AND HOW
// ------------------------------
// P1-FMT.1 verified the container, the six strides and the 28 vertex-definition
// names. It left the bytes of those strides UNKNOWN. P2.7 measured them over the
// real corpus (4,571,583 vertices in 71,992 sections) and this file is the
// result. Every row below cites the test that established it and the population
// the test ran on. A row with no such test is `kUnknown`, not a guess.
//
// THE FOUR TESTS, each of which rejects a wrong offset
// ----------------------------------------------------
// POSITION  |p - sphere_center| <= sphere_radius. The sphere is the MESH's own,
//            read from a different part of the same file, so this is a geometric
//            constraint and not a plausibility check. 100.0000% at offset 0.
//
// NORMAL    |len| == 1. 100.0000% at offset 12 for strides 60 and 64.
//
// UV        A unit vector's components cannot exceed 1.0. A candidate whose
//            components exceed 1.0 in a large fraction of vertices therefore CAN
//            NOT be a normal. This is the test that works: an earlier "all
//            components within [-8, 8]" metric scored 100% on `usperson` offset
//            12, which is PROVEN to be the normal there -- it was satisfied by
//            normals, positions and small integers alike, and was worthless.
//
// COLOR     A D3DCOLOR is R,G,B,A, so read little-endian its top byte is alpha.
//            Two counterexamples forced the discriminator that made this usable:
//            a small non-negative integer (a bone index) also has a 0x00 top
//            byte, and a constant 0.0f (a flat plane's Z) is 0x00000000. A
//            match on a field with one or two distinct values is a coincidence
//            and is recorded as one -- `usocean2` offset 4 is exactly that.
//
// WEIGHTS   |sum(float4) - 1| <= 1e-3. 100.0000% of 1,904,345 stride-64
//            vertices, which is what makes offset 60 a weight component and NOT
//            a colour, even though 92.96% of them match the colour signature.
//
// WHAT IS NOT HERE
// ---------------
// No invented attributes. TANGENT, BINORMAL, SECONDARY_UV and vertex COLOR for
// the stride-64 skinned layout are all `kUnknown` or absent: the stride-64
// declaration in `us_person.cpp` names exactly five elements and this table
// reproduces those five. Index buffers are u16 with NO sentinel and NO restart
// (0xFFFF occurs zero times in 70,593 sections).
//
// INDEPENDENCE: this header cites retail source file paths and line numbers as
// PROVENANCE in comments only. No retail address, type, macro or header is used,
// included or linked.
// ---------------------------------------------------------------------------
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

#include "core/result.h"

namespace openusm::format {

/// The attributes this checkpoint could establish. `kCount` is the table width.
enum class VertexAttribute : std::uint8_t {
    kPosition = 0,
    kNormal,
    kUv0,
    kColor,
    kBoneIndices,
    kBoneWeights,
    /// RETAINED FOR FORWARD COMPATIBILITY, AND USED BY NO ROW.
    /// P2.7 claimed a tangent at stride 60 offset 24 from "a second unit-length
    /// triple". P2.7R falsified that: against the tangent computed from
    /// POSITION + UV0 the field agrees 1.454 % of the time while being
    /// 100.0000 % perpendicular to the normal. A sweep of every float3 offset
    /// of every stride found no tangent anywhere, and the retail source
    /// contains no `D3DDECLUSAGE_TANGENT` at all. The enum slot stays so a
    /// future finding has a home, but nothing claims it.
    kTangent,
    kCount
};

/// How much evidence stands behind an offset.
enum class AttributeConfidence : std::uint8_t {
    /// Measured on the whole population, with a denominator reported.
    kVerified,
    /// Measured and consistent, but on a minority, or matched by a signature
    /// that also admits another explanation.
    kPartial,
    /// No test established it.
    kUnknown,
};

[[nodiscard]] const char* vertex_attribute_name(VertexAttribute a) noexcept;
[[nodiscard]] const char* attribute_confidence_name(AttributeConfidence c) noexcept;

/// A byte offset, or -1 when the attribute is absent from this layout. An
/// ABSENT attribute and an UNKNOWN one are different states: absent means the
/// stride has no room for it, unknown means there is room and no evidence.
inline constexpr int kNoVertexAttribute = -1;

struct VertexLayout {
    const char* definition_name = nullptr;
    std::uint32_t stride = 0;
    std::array<int, static_cast<std::size_t>(VertexAttribute::kCount)> offset{};
    std::array<AttributeConfidence,
               static_cast<std::size_t>(VertexAttribute::kCount)> confidence{};
    /// The population the evidence was measured over. A layout with zero
    /// evidence is not a layout, so these are printed by the corpus tool.
    std::uint32_t evidence_sections = 0;
    std::uint32_t evidence_vertices = 0;
    std::uint32_t evidence_meshes = 0;
    /// The percentage of the population that satisfied the attribute's test.
    /// Reported so a reader can see a 99.9% result next to a 55% one instead of
    /// both being flattened into a boolean.
    std::array<std::uint32_t, static_cast<std::size_t>(VertexAttribute::kCount)>
        evidence_pct{};
};

/// The layout for a vertex-definition name, or nullptr when the name is not one
/// of the 28 observed. Case-sensitive: retail names are lower-case in the file
/// and no evidence shows the engine folding case for THIS table.
[[nodiscard]] const VertexLayout* vertex_layout_for(std::string_view name) noexcept;
[[nodiscard]] const VertexLayout* vertex_layout_for_stride(
    std::string_view name, std::uint32_t stride) noexcept;

/// Every observed layout, in stride order. Used by the corpus test to re-measure
/// the whole table rather than a hand-picked subset.
[[nodiscard]] const VertexLayout* vertex_layouts(std::size_t& count) noexcept;

/// The distinct strides observed, ascending.
[[nodiscard]] const std::uint32_t* vertex_layout_strides(std::size_t& count) noexcept;

// --- decoders ---------------------------------------------------------------
// Each takes a POINTER TO ONE VERTEX and the layout, and refuses when the
// attribute is not verified. A decoder that guessed would be the exact failure
// this file exists to prevent, so an absent attribute is an Error, never a
// zero vector and never a read from a neighbouring offset.

[[nodiscard]] Result<std::array<float, 3>> vertex_position(
    const std::uint8_t* vertex, const VertexLayout& layout) noexcept;
[[nodiscard]] Result<std::array<float, 3>> vertex_normal(
    const std::uint8_t* vertex, const VertexLayout& layout) noexcept;
[[nodiscard]] Result<std::array<float, 2>> vertex_uv0(
    const std::uint8_t* vertex, const VertexLayout& layout) noexcept;
/// TEXCOORD1 of usbuildingglass (declaration 0x91E168): the window map's UV.
// us_grunge(_morphable) +0x14: TEXCOORD1, of the damage map (VERIFIED: the
// declaration at 0x939630 and the shaders 0x8AD720 / 0x8AD7C0).
[[nodiscard]] std::optional<std::array<float, 2>> vertex_damage_uv(
    const std::uint8_t* vertex, const VertexLayout& layout) noexcept;

[[nodiscard]] std::optional<std::array<float, 2>> vertex_window_uv(
    const std::uint8_t* vertex, const VertexLayout& layout) noexcept;
/// D3DCOLOR as 0xAARRGGBB, matching the on-disk byte order.
[[nodiscard]] Result<std::uint32_t> vertex_color(
    const std::uint8_t* vertex, const VertexLayout& layout) noexcept;
[[nodiscard]] Result<std::array<std::int32_t, 4>> vertex_bone_indices(
    const std::uint8_t* vertex, const VertexLayout& layout) noexcept;
[[nodiscard]] Result<std::array<float, 4>> vertex_bone_weights(
    const std::uint8_t* vertex, const VertexLayout& layout) noexcept;

/// Index element width, VERIFIED: 16 bits. `kIndexBits` is not a guess from
/// "it fits" -- every one of 70,593 index arrays read as u16 lies entirely below
/// its own vertexCount, and 0xFFFF occurs zero times, so there is no 32-bit
/// reading and no restart sentinel.
inline constexpr std::uint32_t kIndexBits = 16;
inline constexpr std::uint16_t kIndexSentinel = 0xFFFF;

}  // namespace openusm::format

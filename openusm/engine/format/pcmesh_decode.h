// ---------------------------------------------------------------------------
// openusm - explicit CPU decode of one selected PC PCMESH mesh
//
// Owns decoded output. Selection is by mesh index only: no LOD, material,
// skeleton, camera, coordinate conversion or rendering policy is applied.
// ---------------------------------------------------------------------------
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "core/result.h"
#include "format/pcmesh.h"

namespace openusm::format {

struct DecodedPcMeshVertex {
    std::array<float, 3> position{};
    std::optional<std::array<float, 3>> normal;
    std::optional<std::array<float, 2>> uv0;
    std::optional<std::array<float, 2>> window_uv;  // usbuildingglass only
    std::optional<std::array<float, 2>> damage_uv;  // us_grunge(_morphable) only
    std::optional<std::uint32_t> color;
};

struct DecodedPcMeshBounds {
    std::array<float, 3> min{};
    std::array<float, 3> max{};
};

struct DecodedPcMeshSection {
    std::size_t source_section_index = 0;
    std::size_t first_vertex = 0;
    std::size_t vertex_count = 0;
    std::size_t first_index = 0;
    std::size_t index_count = 0;  // Expanded triangle-list index count.
    std::uint32_t primitive = 0;  // Preserves the serialized source primitive.
    bool indexed_source = false;
    AttributeConfidence position_confidence = AttributeConfidence::kUnknown;
    AttributeConfidence normal_confidence = AttributeConfidence::kUnknown;
    AttributeConfidence uv0_confidence = AttributeConfidence::kUnknown;
    PcmeshFixedString material_name;
    PcmeshFixedString vertex_definition_name;
    std::array<std::uint32_t, 24> raw_words{};
};

struct DecodedPcMesh {
    std::size_t mesh_index = 0;
    PcmeshFixedString name;
    std::array<std::uint32_t, 16> mesh_raw_words{};
    std::vector<DecodedPcMeshVertex> vertices;
    // Owned u32 triangle-list indices, rebased into vertices across sections.
    std::vector<std::uint32_t> indices;
    std::vector<DecodedPcMeshSection> sections;
    // Actual decoded position bounds, absent if there are no vertices.
    std::optional<DecodedPcMeshBounds> bounds;
};

// Strict all-or-error decode of one selected mesh. Rechecks metadata and byte
// spans because Pcmesh is a public mutable model, then uses its named layout
// through the existing vertex_position/normal/uv0 helpers. Complete attribute
// widths are bounded first. Missing/unknown optional attributes remain absent.
// Named UV and color fields can be read at PARTIAL confidence. Original table
// confidence is preserved. POSITION must be VERIFIED; Partial/Unknown position confidence
// returns ValidationFailed. No bone, tangent or unestablished field is
// decoded here.
//
// Supported source primitives are 4 (list) and 5 (strip). Every raw u16 index
// is checked, even one that cannot form a triangle; indexed list tails are
// rejected. Nonindexed lists retain every vertex and use floor(count/3), as
// the source DrawPrimitive path and the existing expander do.
// The existing expand_indices supplies parity and repeated-index degenerate
// removal separately for each section. No geometric-area culling or extra
// winding flip is performed. With zero raw indices, the source's nonindexed
// draw path is represented by sequential indices, limited to 65,536 vertices
// for the existing u16 expander. Empty supported sections are retained.
//
// Unsupported layouts/primitives return UnknownClassId; metadata, index and
// span errors return BadSize/OffsetOutOfRange; a decoded nonfinite component
// returns ValidationFailed. Output counts fit size_t and the u32 vertex-index
// domain before allocation/rebasing. No input pointer is retained, and neither
// bytes nor parsed metadata are modified. Allocation failures return
// OutOfMemory (the shared index expander must honor that same contract).
[[nodiscard]] Result<DecodedPcMesh> decode_pcmesh_mesh(
    const std::uint8_t* data, std::size_t size,
    const Pcmesh& parsed, std::size_t mesh_index) noexcept;

}  // namespace openusm::format

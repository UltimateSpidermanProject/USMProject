#include "format/pcmesh_decode.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <new>
#include <stdexcept>

#include "format/pcmesh_geometry.h"

namespace openusm::format {
namespace {

using Conf = AttributeConfidence;
using Attr = VertexAttribute;

constexpr std::size_t attr_index(Attr a) noexcept {
    return static_cast<std::size_t>(a);
}

[[nodiscard]] bool fits_width(const VertexLayout& layout, Attr a,
                              std::size_t width) noexcept {
    const auto i = attr_index(a);
    if (layout.offset[i] == kNoVertexAttribute) return false;
    const auto offset = static_cast<std::size_t>(layout.offset[i]);
    return offset <= layout.stride && width <= layout.stride - offset;
}

[[nodiscard]] Result<void> recheck_span(const PcmeshSpan& span,
                                        const std::uint8_t* data,
                                        std::size_t size) noexcept {
    const auto view = span.slice(data, size);
    if (!view) return view.error();
    return Ok{};
}

[[nodiscard]] Result<void> check_raw_indices(const std::uint16_t* indices,
                                             std::size_t count,
                                             std::uint32_t vertex_count) noexcept {
    for (std::size_t i = 0; i < count; ++i) {
        if (indices[i] >= vertex_count) return Error::OffsetOutOfRange;
    }
    return Ok{};
}

[[nodiscard]] bool finite3(const std::array<float, 3>& value) noexcept {
    return std::isfinite(value[0]) && std::isfinite(value[1]) &&
           std::isfinite(value[2]);
}

[[nodiscard]] bool finite2(const std::array<float, 2>& value) noexcept {
    return std::isfinite(value[0]) && std::isfinite(value[1]);
}

[[nodiscard]] Result<void> grow_vertices(
    std::vector<DecodedPcMeshVertex>& vertices, std::size_t add) noexcept try {
    if (add > vertices.max_size() - vertices.size()) return Error::BadSize;
    if (vertices.size() + add >
        static_cast<std::size_t>(std::numeric_limits<std::uint32_t>::max())) {
        return Error::BadSize;
    }
    vertices.reserve(vertices.size() + add);
    return Ok{};
} catch (const std::bad_alloc&) {
    return Error::OutOfMemory;
} catch (const std::length_error&) {
    return Error::OutOfMemory;
}

[[nodiscard]] Result<void> append_triangle_list(
    std::vector<std::uint32_t>& out, const std::vector<Triangle>& triangles,
    std::uint32_t vertex_base) noexcept try {
    if (triangles.size() > (out.max_size() - out.size()) / 3u) {
        return Error::BadSize;
    }
    out.reserve(out.size() + triangles.size() * 3u);
    for (const auto& triangle : triangles) {
        for (const auto local : triangle.v) {
            const auto absolute = static_cast<std::uint64_t>(vertex_base) + local;
            if (absolute > std::numeric_limits<std::uint32_t>::max()) {
                return Error::BadSize;
            }
            out.push_back(static_cast<std::uint32_t>(absolute));
        }
    }
    return Ok{};
} catch (const std::bad_alloc&) {
    return Error::OutOfMemory;
} catch (const std::length_error&) {
    return Error::OutOfMemory;
}

}  // namespace

Result<DecodedPcMesh> decode_pcmesh_mesh(const std::uint8_t* data,
                                         std::size_t size, const Pcmesh& parsed,
                                         std::size_t mesh_index) noexcept try {
    if (data == nullptr && size != 0) return Error::ReadFailed;
    if (mesh_index >= parsed.meshes.size()) return Error::OffsetOutOfRange;

    const PcmeshMesh& mesh = parsed.meshes[mesh_index];
    if (mesh.sections.size() != mesh.section_count()) return Error::BadSize;

    DecodedPcMesh out;
    out.mesh_index = mesh_index;
    out.name = mesh.name;
    out.mesh_raw_words = mesh.raw_words;

    for (std::size_t section_i = 0; section_i < mesh.sections.size(); ++section_i) {
        const PcmeshSection& section = mesh.sections[section_i];
        const auto primitive = section.primitive();
        if (primitive != 4 && primitive != 5) return Error::UnknownClassId;

        const auto vertices_ok = recheck_span(section.vertices, data, size);
        if (!vertices_ok) return vertices_ok.error();
        const auto indices_ok = recheck_span(section.indices, data, size);
        if (!indices_ok) return indices_ok.error();

        const auto vertex_count = section.vertex_count();
        const auto index_count = section.index_count();
        const auto stride = section.stride();
        if (vertex_count != 0 && stride == 0) return Error::BadSize;
        if (static_cast<std::size_t>(vertex_count) * static_cast<std::size_t>(stride) >
            section.vertices.size) {
            return Error::TruncatedInput;
        }
        if (static_cast<std::size_t>(index_count) * 2u > section.indices.size) {
            return Error::TruncatedInput;
        }

        const VertexLayout* layout = section.known_layout();
        if (layout == nullptr) return Error::UnknownClassId;
        if (layout->stride != stride) return Error::UnknownClassId;

        const Conf position_confidence =
            layout->confidence[attr_index(Attr::kPosition)];
        const Conf normal_confidence =
            layout->confidence[attr_index(Attr::kNormal)];
        const Conf uv0_confidence = layout->confidence[attr_index(Attr::kUv0)];
        if (position_confidence != Conf::kVerified) {
            return Error::ValidationFailed;
        }
        if (!fits_width(*layout, Attr::kPosition, 12)) {
            return Error::OffsetOutOfRange;
        }

        const bool decode_normal =
            layout->offset[attr_index(Attr::kNormal)] != kNoVertexAttribute &&
            normal_confidence == Conf::kVerified;
        // Partial UV still has a measured offset (often the D3D declaration);
        // decode it and leave confidence on the section so callers can gate.
        const bool decode_uv0 =
            layout->offset[attr_index(Attr::kUv0)] != kNoVertexAttribute &&
            (uv0_confidence == Conf::kVerified ||
             uv0_confidence == Conf::kPartial);
        const bool decode_color = layout->offset[attr_index(Attr::kColor)] != kNoVertexAttribute;
        if (decode_normal && !fits_width(*layout, Attr::kNormal, 12)) {
            return Error::OffsetOutOfRange;
        }
        if (decode_uv0 && !fits_width(*layout, Attr::kUv0, 8)) {
            return Error::OffsetOutOfRange;
        }
        if (decode_color && !fits_width(*layout, Attr::kColor, 4)) return Error::OffsetOutOfRange;

        DecodedPcMeshSection decoded_section;
        decoded_section.source_section_index = section.table_index;
        decoded_section.first_vertex = out.vertices.size();
        decoded_section.vertex_count = vertex_count;
        decoded_section.first_index = out.indices.size();
        decoded_section.primitive = primitive;
        decoded_section.indexed_source = index_count != 0;
        decoded_section.position_confidence = position_confidence;
        decoded_section.normal_confidence = normal_confidence;
        decoded_section.uv0_confidence = uv0_confidence;
        decoded_section.material_name = section.material_name;
        decoded_section.vertex_definition_name = section.vertex_definition_name;
        decoded_section.raw_words = section.raw_words;

        if (vertex_count == 0) {
            if (index_count != 0) return Error::BadSize;
            decoded_section.index_count = 0;
            out.sections.push_back(std::move(decoded_section));
            continue;
        }

        const auto grow = grow_vertices(out.vertices, vertex_count);
        if (!grow) return grow.error();

        const auto vertex_bytes = section.vertices.slice(data, size);
        if (!vertex_bytes) return vertex_bytes.error();
        for (std::uint32_t v = 0; v < vertex_count; ++v) {
            const std::uint8_t* vertex =
                vertex_bytes->data + static_cast<std::size_t>(v) * stride;
            const auto position = vertex_position(vertex, *layout);
            if (!position) return position.error();
            if (!finite3(*position)) return Error::ValidationFailed;

            DecodedPcMeshVertex decoded;
            decoded.position = *position;
            if (decode_normal) {
                const auto normal = vertex_normal(vertex, *layout);
                if (!normal) return normal.error();
                if (!finite3(*normal)) return Error::ValidationFailed;
                decoded.normal = *normal;
            }
            if (decode_uv0) {
                const auto uv0 = vertex_uv0(vertex, *layout);
                if (!uv0) return uv0.error();
                if (!finite2(*uv0)) return Error::ValidationFailed;
                decoded.uv0 = *uv0;
            }
            decoded.window_uv = vertex_window_uv(vertex, *layout);
            if (decoded.window_uv && !finite2(*decoded.window_uv)) return Error::ValidationFailed;
            decoded.damage_uv = vertex_damage_uv(vertex, *layout);
            if (decoded.damage_uv && !finite2(*decoded.damage_uv)) return Error::ValidationFailed;
            if (decode_color) {
                // The named layout preserves the observed packed color for
                // both verified and partial declaration rows.
                const auto* rgba = vertex + layout->offset[attr_index(Attr::kColor)];
                decoded.color = std::uint32_t(rgba[0]) | std::uint32_t(rgba[1]) << 8 |
                                std::uint32_t(rgba[2]) << 16 | std::uint32_t(rgba[3]) << 24;
            }
            out.vertices.push_back(std::move(decoded));
        }

        std::vector<std::uint16_t> sequential;
        const std::uint16_t* raw_indices = nullptr;
        std::size_t raw_count = 0;
        if (index_count != 0) {
            if (primitive == 4 && (index_count % 3u) != 0u) return Error::BadSize;
            const auto index_bytes = section.indices.slice(data, size);
            if (!index_bytes) return index_bytes.error();
            raw_indices = reinterpret_cast<const std::uint16_t*>(index_bytes->data);
            raw_count = index_count;
            const auto bounds = check_raw_indices(raw_indices, raw_count, vertex_count);
            if (!bounds) return bounds.error();
        } else {
            if (vertex_count > 65536u) return Error::BadSize;
            try {
                sequential.resize(vertex_count);
            } catch (const std::bad_alloc&) {
                return Error::OutOfMemory;
            } catch (const std::length_error&) {
                return Error::OutOfMemory;
            }
            for (std::uint32_t i = 0; i < vertex_count; ++i) {
                sequential[i] = static_cast<std::uint16_t>(i);
            }
            raw_indices = sequential.data();
            raw_count = sequential.size();
        }

        const auto triangles =
            expand_indices(raw_indices, raw_count, primitive, vertex_count);
        if (!triangles) return triangles.error();

        const auto vertex_base =
            static_cast<std::uint32_t>(decoded_section.first_vertex);
        const auto append = append_triangle_list(out.indices, *triangles, vertex_base);
        if (!append) return append.error();
        decoded_section.index_count = triangles->size() * 3u;
        out.sections.push_back(std::move(decoded_section));
    }

    if (!out.vertices.empty()) {
        DecodedPcMeshBounds bounds;
        bounds.min = out.vertices.front().position;
        bounds.max = out.vertices.front().position;
        for (const auto& vertex : out.vertices) {
            for (std::size_t i = 0; i < 3; ++i) {
                bounds.min[i] = std::min(bounds.min[i], vertex.position[i]);
                bounds.max[i] = std::max(bounds.max[i], vertex.position[i]);
            }
        }
        out.bounds = bounds;
    }
    return out;
} catch (const std::bad_alloc&) {
    return Error::OutOfMemory;
} catch (const std::length_error&) {
    return Error::OutOfMemory;
}

}  // namespace openusm::format

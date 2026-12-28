#pragma once

#include <array>
#include <cmath>
#include <cstring>
#include <locale>
#include <sstream>

#include "asset_tool_io.h"
#include "format/pcmesh_decode.h"
#include "format/pcpack_directory.h"

namespace openusm::model_edit {
using namespace format;
using asset_tool::Bytes;
using asset_tool::fail;
using Vec3 = std::array<float, 3>;

struct ObjGeometry {
    std::vector<Vec3> positions, normals;
    std::vector<std::array<float, 2>> uv;
};

inline ObjGeometry read_obj(std::istream& input, const DecodedPcMesh& original, bool flip) {
    ObjGeometry obj;
    const bool uv = std::all_of(original.vertices.begin(), original.vertices.end(),
        [](const auto& v) { return v.uv0.has_value(); });
    const bool normals = std::all_of(original.vertices.begin(), original.vertices.end(),
        [](const auto& v) { return v.normal.has_value(); });
    if (!normals) fail("OBJ import requires a verified normal for each vertex");
    auto read_vector = [](std::istringstream& line, auto& values) {
        for (auto& component : values) {
            if (!(line >> component) || !std::isfinite(component)) fail("invalid OBJ vector");
        }
        std::string extra;
        if (line >> extra) fail("unexpected OBJ vector component");
    };
    std::size_t face_words = 0;
    for (std::string text; std::getline(input, text);) {
        if (const auto comment = text.find('#'); comment != std::string::npos) text.resize(comment);
        std::istringstream line(text);
        line.imbue(std::locale::classic());
        std::string kind;
        if (!(line >> kind) || kind == "o" || kind == "g" || kind == "s" ||
            kind == "usemtl" || kind == "mtllib") continue;
        if (kind == "v" || kind == "vn") {
            auto& values = kind == "v" ? obj.positions : obj.normals;
            if (values.size() >= original.vertices.size()) fail("OBJ vertex/normal count changed");
            Vec3 value{};
            read_vector(line, value);
            values.push_back(value);
        } else if (kind == "vt") {
            if (!uv || obj.uv.size() >= original.vertices.size()) fail("OBJ UV count changed");
            std::array<float, 2> value{};
            read_vector(line, value);
            obj.uv.push_back(value);
        } else if (kind == "f") {
            if (original.indices.size() - face_words < 3) fail("OBJ face count changed");
            for (std::size_t corner = 0; corner < 3; ++corner) {
                const auto order = flip && corner != 0 ? 3 - corner : corner;
                const auto index = original.indices[face_words + order];
                const auto token = std::to_string(static_cast<std::uint64_t>(index) + 1);
                const auto expected = token + '/' + (uv ? token : "") + '/' + token;
                std::string actual;
                if (!(line >> actual) || actual != expected) fail("OBJ face order or attribute indices changed");
            }
            face_words += 3;
            std::string extra;
            if (line >> extra) fail("OBJ face is not a triangle");
        } else {
            fail("unsupported OBJ record: " + kind);
        }
    }
    if (obj.positions.size() != original.vertices.size() || obj.normals.size() != original.vertices.size() ||
        face_words != original.indices.size() || (uv && obj.uv.size() != original.vertices.size())) {
        fail("OBJ geometry counts do not match the native mesh");
    }
    if (uv) {
        for (std::size_t i = 0; i < obj.uv.size(); ++i) {
            if (obj.uv[i] != *original.vertices[i].uv0) fail("OBJ UV values changed");
        }
    }
    for (const auto& n : obj.normals) {
        const double length = std::hypot(n[0], n[1], n[2]);
        if (length < 0.9 || length > 1.1) fail("OBJ normal must be a unit vector");
    }
    return obj;
}

inline bool overlaps(PcmeshSpan a, PcmeshSpan b) {
    return a.size && b.size && a.offset < b.offset + b.size && b.offset < a.offset + a.size;
}

inline void check_resource_aliases(const PcPackDirectory& directory, const TlDirectoryEntry& selected) {
    const auto intersects = [&](const auto& other) {
        return other.payload_size && selected.payload_offset < other.payload_offset + other.payload_size &&
            other.payload_offset < selected.payload_offset + selected.payload_size;
    };
    if (!selected.payload_size || selected.payload_offset < directory.directory_end) fail("invalid PCMESH resource extent");
    for (const auto& row : directory.generic_entries) {
        if (!intersects(row)) continue;
        // SOURCE_CODE and verified local corpus: generic MESH (21) and TL2
        // can point at the same PCMESH. Writes affect both views of its bytes.
        if (row.key_type != 21 || row.name_hash != selected.name_hash ||
            row.payload_offset != selected.payload_offset || row.payload_size != selected.payload_size) {
            fail("PCMESH overlaps an unrelated generic resource");
        }
    }
    for (const auto& row : directory.tl_entries) {
        if (row.record_offset != selected.record_offset && intersects(row)) fail("PCMESH overlaps another TL resource");
    }
}

struct Edit {
    std::size_t offset;
    float value;
};

inline std::vector<Edit> plan_edit(const Pcmesh& parsed, const DecodedPcMesh& original,
                                  const ObjGeometry& obj) {
    const auto& mesh = parsed.meshes.at(original.mesh_index);
    // SOURCE_CODE: sphere center and radius live at mesh +0x20 and +0x30.
    // Keep the original center and reject an edit that would leave its sphere.
    const auto scalar = [](std::uint32_t bits) {
        float value;
        static_assert(sizeof(value) == sizeof(bits));
        std::memcpy(&value, &bits, sizeof(value));
        return value;
    };
    const Vec3 center{scalar(mesh.raw_words[8]), scalar(mesh.raw_words[9]), scalar(mesh.raw_words[10])};
    const double radius = scalar(mesh.raw_words[12]);
    if (!std::isfinite(radius) || radius <= 0) fail("invalid recorded mesh radius");
    for (auto value : center) if (!std::isfinite(value)) fail("invalid recorded mesh center");
    std::vector<PcmeshSpan> protected_spans{{0, kPcmeshHeaderSize},
        {parsed.header.directory_offset(), parsed.directory.size() * kPcmeshDirectoryEntrySize}};
    for (const auto& entry : parsed.directory) protected_spans.push_back(entry.object_span());
    for (const auto& material : parsed.materials) {
        protected_spans.push_back({material.name.offset, kPcmeshFixedStringSize});
        protected_spans.push_back({material.shader.offset, kPcmeshFixedStringSize});
    }
    for (const auto& part : parsed.meshes) {
        protected_spans.push_back(part.bones);
        protected_spans.push_back(part.lod_table);
        protected_spans.push_back(part.section_table);
        protected_spans.push_back({part.name.offset, kPcmeshFixedStringSize});
        for (const auto& lod : part.lods) protected_spans.push_back({lod.name.offset, kPcmeshFixedStringSize});
        for (const auto& section : part.sections) {
            protected_spans.push_back({section.offset, kPcmeshSectionHeaderSize});
            protected_spans.push_back({section.material_name.offset, kPcmeshFixedStringSize});
            protected_spans.push_back(section.indices);
            protected_spans.push_back(section.palette);
            if (section.has_vertex_definition) {
                protected_spans.push_back({section.raw_words[21], kPcmeshVertexDefinitionSize});
                protected_spans.push_back({section.vertex_definition_name.offset, kPcmeshFixedStringSize});
            }
        }
    }
    std::vector<Edit> edits;
    for (const auto& decoded : original.sections) {
        const auto& section = mesh.sections.at(decoded.source_section_index);
        if (!section.vertex_count()) continue;
        for (const auto& span : protected_spans) {
            if (overlaps(section.vertices, span)) fail("vertex storage overlaps PCMESH metadata");
        }
        for (const auto& part : parsed.meshes) {
            for (const auto& other : part.sections) {
                if (&other != &section && overlaps(section.vertices, other.vertices)) fail("vertex storage is shared");
            }
        }
        const auto* layout = section.known_layout();
        if (!layout || decoded.position_confidence != AttributeConfidence::kVerified ||
            decoded.normal_confidence != AttributeConfidence::kVerified) fail("unverified geometry layout");
        const auto pos = layout->offset[static_cast<std::size_t>(VertexAttribute::kPosition)];
        const auto norm = layout->offset[static_cast<std::size_t>(VertexAttribute::kNormal)];
        const auto stride = section.stride();
        if (pos < 0 || norm < 0 || stride < 12 || static_cast<unsigned>(pos) > stride - 12 ||
            static_cast<unsigned>(norm) > stride - 12 || overlaps({static_cast<std::size_t>(pos),12},
            {static_cast<std::size_t>(norm),12})) fail("invalid geometry attribute offsets");
        for (std::size_t i = 0; i < decoded.vertex_count; ++i) {
            const auto index = decoded.first_vertex + i;
            const auto& v = original.vertices[index];
            const auto& p = obj.positions[index];
            const auto& n = obj.normals[index];
            const auto at = section.vertices.offset + i * stride;
            if (p != v.position) {
                const double distance = std::hypot(
                    static_cast<double>(p[0]) - static_cast<double>(center[0]),
                    static_cast<double>(p[1]) - static_cast<double>(center[1]),
                    static_cast<double>(p[2]) - static_cast<double>(center[2]));
                if (distance > radius) fail("edited vertex exceeds the original culling sphere");
            }
            for (std::size_t j = 0; j < 3; ++j) {
                if (p[j] != v.position[j]) edits.push_back({at + static_cast<std::size_t>(pos) + 4*j, p[j]});
                if (!v.normal || n[j] != (*v.normal)[j]) edits.push_back({at + static_cast<std::size_t>(norm) + 4*j, n[j]});
            }
        }
    }
    return edits;
}

inline void apply_edits(Bytes& pack, std::size_t base, const std::vector<Edit>& edits) {
    for (const auto& edit : edits) {
        std::uint32_t bits;
        std::memcpy(&bits, &edit.value, sizeof(bits));
        for (std::size_t j = 0; j < 4; ++j) {
            pack.at(base + edit.offset + j) = static_cast<std::uint8_t>(bits >> (8*j));
        }
    }
}
}  // namespace openusm::model_edit

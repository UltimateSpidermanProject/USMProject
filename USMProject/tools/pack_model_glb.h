#pragma once

#include <iomanip>
#include <cmath>
#include <cstring>
#include <limits>
#include <locale>
#include <sstream>

#include "asset_tool_io.h"
#include "format/pcanim_preview.h"

namespace openusm::model_glb {

using namespace format;
using asset_tool::Bytes;
using asset_tool::fail;

inline void word(Bytes& out, std::uint32_t value, unsigned bytes = 4) {
    for (unsigned i = 0; i < bytes; ++i) out.push_back(static_cast<std::uint8_t>(value >> (8*i)));
}

inline void scalar(Bytes& out, float value) {
    std::uint32_t bits;
    std::memcpy(&bits, &value, sizeof(bits));
    word(out, bits);
}

template<class T, std::size_t N>
std::string array(const std::array<T, N>& values) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(9) << '[';
    for (std::size_t i = 0; i < N; ++i) out << (i ? "," : "") << values[i];
    out << ']';
    return out.str();
}

template<class Quote>
Bytes build(PcmeshBytes payload, const PcmeshMesh& mesh, const DecodedPcMesh& geometry,
            const std::vector<PcrigJoint>& joints, bool flip, Quote quote, bool bind_only = false) {
    if (geometry.vertices.empty() || geometry.indices.empty() || !geometry.bounds) fail("empty mesh");
    Bytes buffer;
    std::vector<std::string> views, accessors, primitives, materials, nodes;
    constexpr unsigned vertex_buffer = 34962;
    constexpr unsigned index_buffer = 34963;
    const auto accessor = [&](std::size_t count, unsigned component, unsigned target, std::string type,
                              const std::string& bounds, auto emit) {
        if (count == 0) fail("empty GLB accessor");
        while (buffer.size() % 4 != 0) buffer.push_back(0);
        const auto offset = buffer.size();
        for (std::size_t i = 0; i < count; ++i) emit(i);
        const auto view = views.size();
        auto view_json = "{\"buffer\":0,\"byteOffset\":" + std::to_string(offset) +
            ",\"byteLength\":" + std::to_string(buffer.size() - offset);
        if (target) view_json += ",\"target\":" + std::to_string(target);
        views.push_back(view_json + '}');
        accessors.push_back("{\"bufferView\":" + std::to_string(view) + ",\"componentType\":" +
            std::to_string(component) + ",\"count\":" + std::to_string(count) + ",\"type\":\"" + type + '"' + bounds + '}');
        return std::to_string(accessors.size()-1);
    };
    const auto vertex_count = geometry.vertices.size();
    const auto positions = accessor(vertex_count, 5126, vertex_buffer, "VEC3",
        ",\"min\":" + array(geometry.bounds->min) + ",\"max\":" + array(geometry.bounds->max),
        [&](auto i) { for (float v : geometry.vertices[i].position) scalar(buffer, v); });
    const bool has_normals = std::all_of(geometry.vertices.begin(), geometry.vertices.end(),
        [](const auto& vertex) {
            if (!vertex.normal) return false;
            const auto& n = *vertex.normal;
            const auto length = std::hypot(n[0], n[1], n[2]);
            return std::isfinite(length) && length > 0;
        });
    const bool has_uv = std::all_of(geometry.vertices.begin(), geometry.vertices.end(),
        [](const auto& vertex) { return vertex.uv0.has_value(); });
    std::string attributes = "{\"POSITION\":" + positions;
    if (has_normals) attributes += ",\"NORMAL\":" + accessor(vertex_count, 5126, vertex_buffer, "VEC3", "", [&](auto i) {
        const auto& n = geometry.vertices[i].normal;
        if (!n) fail("missing verified normal");
        const auto length = std::hypot((*n)[0], (*n)[1], (*n)[2]);
        if (!std::isfinite(length) || length <= 0) fail("invalid normal");
        for (float v : *n) scalar(buffer, v / length);
    });
    if (has_uv) attributes += ",\"TEXCOORD_0\":" + accessor(vertex_count, 5126, vertex_buffer, "VEC2", "", [&](auto i) {
        if (!geometry.vertices[i].uv0) fail("missing UV");
        for (float v : *geometry.vertices[i].uv0) scalar(buffer, v);
    });
    std::string inverse;
    if (!joints.empty()) {
        std::vector<std::array<std::uint16_t, 4>> bone_indices(vertex_count);
        std::vector<std::array<float, 4>> weights(vertex_count);
        for (const auto& part : geometry.sections) {
            const auto& section = mesh.sections.at(part.source_section_index);
            const auto* layout = section.known_layout();
            const auto vertices = section.vertices.slice(payload.data, payload.size);
            const auto palette = section.palette.slice(payload.data, payload.size);
            if (!vertices || !palette || !layout || !section.palette_count()) fail("missing native skin palette");
            for (std::size_t i = 0; i < part.vertex_count; ++i) {
                const auto* vertex = vertices->data + i * layout->stride;
                const auto indices = vertex_bone_indices(vertex, *layout);
                const auto source_weights = vertex_bone_weights(vertex, *layout);
                if (!indices || !source_weights) fail("unknown vertex skin layout");
                auto& ids = bone_indices[part.first_vertex+i];
                auto& ws = weights[part.first_vertex+i];
                std::size_t used = 0;
                float sum = 0;
                for (std::size_t j = 0; j < 4; ++j) {
                    const auto value = (*source_weights)[j];
                    if (!std::isfinite(value) || value < 0) fail("invalid skin weight");
                    if (value == 0) continue;
                    const auto index = (*indices)[j];
                    if (index < 0 || static_cast<std::size_t>(index) >= section.palette_count()) fail("invalid palette index");
                    const auto k = static_cast<std::size_t>(index)*2;
                    const auto joint = static_cast<std::uint16_t>(palette->data[k] | (palette->data[k+1] << 8));
                    if (joint >= joints.size()) fail("skin bone is outside exported rig");
                    const auto end = ids.begin() + static_cast<std::ptrdiff_t>(used);
                    const auto duplicate = std::find(ids.begin(),end,joint);
                    if (duplicate == end) { ids[used] = joint; ws[used++] = value; }
                    else ws[static_cast<std::size_t>(duplicate-ids.begin())] += value;
                    sum += value;
                }
                if (std::abs(sum-1.f) > 0.001f) fail("native skin weights do not sum to one");
                for (auto& w : ws) w /= sum;
            }
        }
        const auto bone_accessor = accessor(vertex_count, 5123, vertex_buffer, "VEC4", "",
            [&](auto i) { for (auto v : bone_indices[i]) word(buffer, v, 2); });
        const auto weight_accessor = accessor(vertex_count, 5126, vertex_buffer, "VEC4", "",
            [&](auto i) { for (auto v : weights[i]) scalar(buffer, v); });
        inverse = accessor(joints.size(), 5126, 0, "MAT4", "",
            [&](auto i) { for (auto v : joints[i].inverse_bind) scalar(buffer, v); });
        attributes += ",\"JOINTS_0\":" + bone_accessor + ",\"WEIGHTS_0\":" + weight_accessor;
    }
    attributes += '}';
    for (const auto& part : geometry.sections) {
        if (!part.index_count) continue;
        const auto index = accessor(part.index_count, 5125, index_buffer, "SCALAR", "", [&](auto k) {
            const auto corner = k % 3;
            if (flip && corner) k = k - corner + (3-corner);
            word(buffer, geometry.indices[part.first_index+k]);
        });
        primitives.push_back("{\"attributes\":" + attributes +
            ",\"indices\":" + index + ",\"material\":" + std::to_string(materials.size()) + '}');
        materials.push_back("{\"name\":" + quote(part.material_name.text()) +
            ",\"pbrMetallicRoughness\":{\"metallicFactor\":0}}");
    }
    const auto list = [](const std::vector<std::string>& values) {
        std::string result = "[";
        for (std::size_t i = 0; i < values.size(); ++i) result += (i ? "," : "") + values[i];
        return result + ']';
    };
    std::vector<std::vector<std::string>> children(joints.size());
    std::vector<std::string> joint_ids, roots;
    for (std::size_t i = 0; i < joints.size(); ++i) {
        joint_ids.push_back(std::to_string(i));
        if (joints[i].parent < 0) roots.push_back(joint_ids.back());
        else children[static_cast<std::size_t>(joints[i].parent)].push_back(joint_ids.back());
    }
    std::string skeleton_root;
    const bool flat = roots.size() > 1;
    if (!joints.empty()) skeleton_root = flat ? std::to_string(joints.size()) : roots.front();
    for (std::size_t i = 0; i < joints.size(); ++i) {
        // Native row-vector storage is the transposed glTF column-vector
        // matrix when the same scalar sequence is read column-major.
        auto node = "{\"name\":" + quote(joints[i].name) + ",\"matrix\":" + array(joints[i].local);
        if (!children[i].empty()) node += ",\"children\":" + list(children[i]);
        nodes.push_back(node + '}');
    }
    if (flat) {
        nodes.push_back("{\"name\":\"PCMESH bind rig\",\"children\":" + list(roots) + '}');
        roots = {skeleton_root};
    }
    roots.push_back(std::to_string(nodes.size()));
    nodes.push_back("{\"name\":" + quote(mesh.name.text()) + ",\"mesh\":0" +
        (joints.empty() ? "}" : ",\"skin\":0}"));
    std::string json = "{\"asset\":{\"version\":\"2.0\",\"generator\":\"USMProject pack_model\"},\"scene\":0,"
        "\"scenes\":[{\"nodes\":" + list(roots) + "}],\"nodes\":" + list(nodes) +
        ",\"meshes\":[{\"primitives\":" + list(primitives) + "}],\"materials\":" + list(materials);
    if (!joints.empty()) {
        json += ",\"skins\":[{\"joints\":" + list(joint_ids) + ",\"skeleton\":" + skeleton_root +
            ",\"inverseBindMatrices\":" + inverse + (bind_only ? ",\"extras\":{\"hierarchy\":\"bind-only\"}" : "") + "}]";
    }
    json += ",\"buffers\":[{\"byteLength\":" + std::to_string(buffer.size()) +
        "}],\"bufferViews\":" + list(views) + ",\"accessors\":" + list(accessors) + '}';
    while (json.size() % 4 != 0) json += ' ';
    while (buffer.size() % 4 != 0) buffer.push_back(0);
    const std::uint64_t total = 28ull + json.size() + buffer.size();
    if (total > std::numeric_limits<std::uint32_t>::max()) fail("GLB exceeds container size limit");
    Bytes result;
    word(result, 0x46546c67); word(result, 2); word(result, static_cast<std::uint32_t>(total));
    word(result, static_cast<std::uint32_t>(json.size())); word(result, 0x4e4f534a);
    result.insert(result.end(), json.begin(), json.end());
    word(result, static_cast<std::uint32_t>(buffer.size())); word(result, 0x004e4942);
    result.insert(result.end(), buffer.begin(), buffer.end());
    return result;
}
}  // namespace openusm::model_glb

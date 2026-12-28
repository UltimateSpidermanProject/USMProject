#include "format/web_suit.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "format/pcmesh.h"
#include "format/pcmesh_decode.h"
#include "format/pcmesh_vertex.h"

namespace openusm::format {
namespace {

using Matrix = std::array<float, 16>;  // row-major, row vectors
using Vec = std::array<float, 3>;

template <class T>
T load(const std::uint8_t* at) noexcept {
    T out;
    std::memcpy(&out, at, sizeof(out));
    return out;
}

Matrix multiply(const Matrix& a, const Matrix& b) noexcept {
    Matrix out{};
    for (std::size_t r = 0; r < 4; ++r)
        for (std::size_t c = 0; c < 4; ++c)
            for (std::size_t k = 0; k < 4; ++k) out[r * 4 + c] += a[r * 4 + k] * b[k * 4 + c];
    return out;
}

Matrix inverse_rigid(const Matrix& m) noexcept {
    Matrix out{m[0], m[4], m[8], 0, m[1], m[5], m[9], 0, m[2], m[6], m[10], 0, 0, 0, 0, 1};
    for (std::size_t i = 0; i < 3; ++i) out[12 + i] = -(m[12] * out[i] + m[13] * out[4 + i] + m[14] * out[8 + i]);
    return out;
}

Vec transform(const Vec& p, const Matrix& m) noexcept {
    return {p[0] * m[0] + p[1] * m[4] + p[2] * m[8] + m[12], p[0] * m[1] + p[1] * m[5] + p[2] * m[9] + m[13],
            p[0] * m[2] + p[1] * m[6] + p[2] * m[10] + m[14]};
}

}  // namespace

std::vector<EntityBone> entity_bones(const std::uint8_t* data, std::size_t size) {
    std::vector<EntityBone> out;
    if (!data) return out;
    for (std::size_t at = 0; at + 0x44 <= size; at += 4) {
        // The mark, the word 0xD0000140 at +8 (the flags of a skeleton node), a
        // zero, a name, and the 0xFFFF that precedes the slot.
        if (load<std::uint32_t>(data + at) != 0x7ACE5BADu || load<std::uint32_t>(data + at + 0x08) != 0xD0000140u ||
            load<std::uint32_t>(data + at + 0x0C) != 0 || load<std::uint32_t>(data + at + 0x3C) != 0xFFFFu) continue;
        const auto name = load<std::uint32_t>(data + at + 0x10);
        if (name) out.push_back({name, load<std::uint16_t>(data + at + 0x40)});
    }
    return out;
}

std::optional<WebSuitEntry> find_web_suit_entry(const std::uint8_t* data, std::size_t size,
                                                std::uint32_t suit) noexcept {
    if (!data) return std::nullopt;
    for (std::size_t at = 0x18; at + 4 <= size; at += 4) {
        if (load<std::uint32_t>(data + at) != suit) continue;
        const auto* entry = data + at - 0x18;
        const WebSuitEntry out{load<float>(entry + 0x08), load<float>(entry + 0x0C)};
        // An entry that has not run yet: no time shown, no share of the fade.
        if (load<std::uint32_t>(entry + 0x04) || load<std::uint32_t>(entry + 0x10) || !std::isfinite(out.fade) ||
            !std::isfinite(out.delay) || out.fade < 0 || out.delay < 0) continue;
        return out;
    }
    return std::nullopt;
}

std::optional<WebSuit> read_web_suit(PcmeshBytes mesh_bytes, PcmeshBytes entity) {
    const auto mesh = parse_pcmesh(mesh_bytes.data, mesh_bytes.size);
    if (!mesh || mesh->meshes.empty()) return std::nullopt;
    const auto& source = mesh->meshes.front();
    const auto geometry = decode_pcmesh_mesh(mesh_bytes.data, mesh_bytes.size, *mesh, 0);
    if (!geometry || geometry->indices.empty() || !source.bone_count()) return std::nullopt;
    WebSuit out;
    out.bones = entity_bones(entity.data, entity.size);
    out.indices = geometry->indices;
    const auto binds = source.bones.slice(mesh_bytes.data, mesh_bytes.size);
    if (!binds || binds->size < source.bone_count() * sizeof(Matrix)) return std::nullopt;
    for (std::size_t i = 0; i < source.bone_count(); ++i) out.bind.push_back(load<Matrix>(binds->data + i * sizeof(Matrix)));
    out.vertices.resize(geometry->vertices.size());
    for (const auto& section : geometry->sections) {
        const auto& raw = source.sections[section.source_section_index];
        const auto* layout = raw.known_layout();
        const auto bytes = raw.vertices.slice(mesh_bytes.data, mesh_bytes.size);
        const auto palette = raw.palette.slice(mesh_bytes.data, mesh_bytes.size);
        if (!layout || !bytes || !palette || !layout->stride || section.vertex_count > bytes->size / layout->stride)
            return std::nullopt;
        for (std::size_t i = 0; i < section.vertex_count; ++i) {
            const auto& from = geometry->vertices[section.first_vertex + i];
            auto& to = out.vertices[section.first_vertex + i];
            to.position = from.position;
            to.uv = from.uv0.value_or(std::array<float, 2>{});
            const auto* vertex = bytes->data + i * layout->stride;
            const auto indices = vertex_bone_indices(vertex, *layout);
            const auto weights = vertex_bone_weights(vertex, *layout);
            if (!indices || !weights) return std::nullopt;
            for (std::size_t j = 0; j < 4; ++j) {
                if ((*weights)[j] <= 0) continue;
                const auto index = static_cast<std::size_t>((*indices)[j]);
                if ((*indices)[j] < 0 || (index + 1) * 2 > palette->size) return std::nullopt;
                to.bones[j] = load<std::uint16_t>(palette->data + index * 2);
                to.weights[j] = (*weights)[j];
                if (to.bones[j] >= out.bind.size()) return std::nullopt;
            }
        }
    }
    return out;
}

bool WebSuitFit::complete() const noexcept {
    return !bones.empty() && std::all_of(bones.begin(), bones.end(), [](const Bone& b) { return b.found; });
}

WebSuitFit fit_web_suit(const WebSuit& suit, const std::vector<Matrix>& wearer_bind,
                        const std::vector<EntityBone>& wearer_bones, const std::vector<std::size_t>& order) {
    WebSuitFit out;
    out.bones.resize(suit.bind.size());
    for (const auto& bone : suit.bones) {
        if (bone.slot >= out.bones.size()) continue;
        for (const auto& own : wearer_bones) {
            if (own.name != bone.name || own.slot >= wearer_bind.size()) continue;
            auto& to = out.bones[bone.slot];
            to.slot = own.slot < order.size() ? order[own.slot] : own.slot;
            to.to_wearer = multiply(inverse_rigid(suit.bind[bone.slot]), wearer_bind[own.slot]);
            to.found = true;
            break;
        }
    }
    return out;
}

std::vector<Vec> pose_web_suit(const WebSuit& suit, const WebSuitFit& fit, const PcanimPreview& clip, float cursor) {
    std::vector<Vec> out;
    if (!clip.frames || !clip.skin_slots || clip.skin_deformation.size() != clip.frames * clip.skin_slots) return out;
    const auto a = std::min(clip.frames - 1, static_cast<std::size_t>(std::max(0.0f, cursor)));
    const auto b = std::min(clip.frames - 1, a + 1);
    const float t = std::clamp(cursor - static_cast<float>(a), 0.0f, 1.0f);
    std::vector<Matrix> now(fit.bones.size()), next(fit.bones.size());
    for (std::size_t i = 0; i < fit.bones.size(); ++i) {
        const auto& bone = fit.bones[i];
        if (!bone.found || bone.slot >= clip.skin_slots) return out;
        now[i] = multiply(bone.to_wearer, clip.skin_deformation[a * clip.skin_slots + bone.slot]);
        next[i] = multiply(bone.to_wearer, clip.skin_deformation[b * clip.skin_slots + bone.slot]);
    }
    out.reserve(suit.vertices.size());
    for (const auto& vertex : suit.vertices) {
        Vec p{};
        for (std::size_t j = 0; j < 4; ++j) {
            if (vertex.weights[j] <= 0 || vertex.bones[j] >= now.size()) continue;
            const auto from = transform(vertex.position, now[vertex.bones[j]]);
            const auto to = transform(vertex.position, next[vertex.bones[j]]);
            for (std::size_t k = 0; k < 3; ++k) p[k] += vertex.weights[j] * (from[k] + (to[k] - from[k]) * t);
        }
        out.push_back(p);
    }
    return out;
}

void WebSuitState::step(bool wanted, float dt) noexcept {
    shown = wanted;
    if (shown) seconds += dt;  // 0x4ED94D: only while the interface is on
}

float WebSuitState::alpha(const WebSuitEntry& entry) const noexcept {
    if (!shown || seconds < entry.delay) return 0;
    return entry.fade > 0 ? std::clamp((seconds - entry.delay) / entry.fade, 0.0f, 1.0f) : 1.0f;
}

}  // namespace openusm::format

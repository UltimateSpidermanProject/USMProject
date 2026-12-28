#include "format/conglomerate_nodes.h"

#include <algorithm>
#include <cstring>
#include <string_view>

#include "core/retail_string_hash.h"
#include "format/colmesh.h"
#include "format/generic_mash_header.h"

namespace openusm::format {
namespace {

std::uint32_t read_u32(const std::uint8_t* p) noexcept {
    std::uint32_t v = 0;
    std::memcpy(&v, p, sizeof(v));
    return v;
}

std::uint16_t read_u16(const std::uint8_t* p) noexcept {
    std::uint16_t v = 0;
    std::memcpy(&v, p, sizeof(v));
    return v;
}

}  // namespace

std::vector<ConglomerateNode> parse_conglomerate_nodes(const std::uint8_t* data, std::size_t size) {
    std::vector<ConglomerateNode> nodes;
    if (!data || size < kConglomNodeHeader) return nodes;
    // Mash records are 4-aligned. The tag conjunction (placeholder vtable,
    // +0x08 tag, zero +0x0C/+0x14, nonzero name) is what was measured.
    for (std::size_t at = 0; at + kConglomNodeHeader <= size; at += 4) {
        const auto* r = data + at;
        if (read_u32(r) != kMashVtablePlaceholder || read_u32(r + 0x08) != kConglomNodeTag ||
            read_u32(r + 0x0C) != 0 || read_u32(r + 0x14) != 0 || read_u32(r + 0x10) == 0)
            continue;
        nodes.push_back({at, read_u32(r + 0x04) & 0xFFFFu, read_u32(r + 0x10), read_u16(r + 0x42)});
    }
    if (nodes.empty()) return nodes;
    std::vector<std::uint32_t> names;
    for (std::size_t at = nodes.back().offset + kConglomNodeHeader; at + 0x3C <= size; at += 4) {
        const auto* r = data + at;
        const bool longer = (read_u32(r) & 2u) != 0;
        if ((read_u32(r) & kConglomNodeMesh) != kConglomNodeMesh || read_u32(r + 0x04) != 0x50000140u) continue;
        if (read_u32(r + 0x08) == 0xE3E3E3E3u) r += 4;
        if (read_u32(r + 0x08) != 0 || read_u32(r + 0x0C) != 0) continue;
        if (longer) r += 8;
        const auto* text = reinterpret_cast<const char*>(r + 0x14);
        const auto length = static_cast<std::size_t>(std::find(text, text + 28, '\0') - text);
        if (length && length < 28 && retail_hash(std::string_view(text, length)) == read_u32(r + 0x10))
            names.push_back(read_u32(r + 0x10));
    }
    const auto drawn = static_cast<std::size_t>(std::count_if(nodes.begin(), nodes.end(), [](const auto& n) { return n.has_mesh(); }));
    if (names.size() != drawn) return nodes;
    auto name = names.begin();
    for (auto& node : nodes)
        if (node.has_mesh()) node.mesh_hash = *name++;
    return nodes;
}

Result<std::vector<ConglomerateNode>> conglomerate_mesh_nodes(const std::vector<ConglomerateNode>& nodes) {
    std::vector<ConglomerateNode> drawn;
    for (const auto& node : nodes) {
        // PCPACK_DIRECTORY, S05_TAM1_PACK / FX_HJDEBRIS: the synthetic
        // skeleton root is record 7 after six matrices and carries 0x8300
        // like the five visible children. The PCMESH contains five pieces.
        if (node.has_mesh() && node.name_hash != retail_hash("fakeroot")) drawn.push_back(node);
    }
    std::sort(drawn.begin(), drawn.end(),
              [](const auto& a, const auto& b) { return a.bone < b.bone; });
    for (std::size_t i = 1; i < drawn.size(); ++i)
        if (drawn[i].bone == drawn[i - 1].bone) return Error::ValidationFailed;
    return drawn;
}

bool pcmesh_is_lod(const Pcmesh& mesh, std::size_t index) {
    if (index >= mesh.meshes.size()) return false;
    const auto& part = mesh.meshes[index];
    return std::any_of(mesh.meshes.begin(), mesh.meshes.end(), [&](const auto& parent) {
        return &parent != &part &&
               std::any_of(parent.lods.begin(), parent.lods.end(), [&](const auto& link) {
                   return link.name.hash == part.name.hash && link.name.text() == part.name.text();
               });
    });
}

Result<std::vector<std::size_t>> bind_conglomerate_meshes(
    const std::vector<ConglomerateNode>& mesh_nodes, const Pcmesh& mesh) {
    std::vector<std::size_t> rigid;
    for (std::size_t i = 0; i < mesh.meshes.size(); ++i)
        if (!pcmesh_is_lod(mesh, i)) rigid.push_back(i);
    std::vector<std::size_t> named;
    for (const auto& node : mesh_nodes) {
        const auto part = std::find_if(mesh.meshes.begin(), mesh.meshes.end(),
                                       [&](const auto& m) { return node.mesh_hash && m.name.hash == node.mesh_hash; });
        if (part == mesh.meshes.end()) break;
        named.push_back(static_cast<std::size_t>(part - mesh.meshes.begin()));
    }
    if (!named.empty() && named.size() == mesh_nodes.size()) return named;
    if (rigid.size() != mesh_nodes.size()) return Error::ValidationFailed;
    return rigid;
}

std::optional<ConglomerateRest> conglomerate_rest(const std::uint8_t* data, std::size_t size,
                                                  const std::vector<ConglomerateNode>& nodes) {
    constexpr std::size_t kFirst = 0x140, kRow = 0x40;
    if (!data || size < kFirst || nodes.empty()) return std::nullopt;
    const auto count = [&](std::size_t at) {
        std::uint16_t value = 0;
        std::memcpy(&value, data + at, sizeof value);
        return static_cast<std::size_t>(value);
    };
    const std::size_t children = count(0xD4), joints = count(0xF4), all = count(0xEC);
    const std::size_t from = kFirst + kRow * (children + joints);
    const std::size_t end = (from + kRow * all + 4 * children + 15) & ~std::size_t{15};
    std::size_t first = size;
    for (const auto& node : nodes) first = std::min(first, node.offset);
    if (end != first || first == size || !all) return std::nullopt;
    ConglomerateRest out;
    out.jointed = joints != 0;
    out.places.resize(all);
    for (std::size_t i = 0; i < all; ++i) {
        std::memcpy(out.places[i].data(), data + from + kRow * i, kRow);
        const auto& m = out.places[i];
        if (m[3] != 0 || m[7] != 0 || m[11] != 0 || m[15] != 1) return std::nullopt;
    }
    return out;
}

std::vector<ConglomerateSolid> conglomerate_solids(const std::uint8_t* data, std::size_t size,
                                                   const std::vector<ConglomerateNode>& nodes) {
    std::vector<ConglomerateSolid> out;
    if (!data) return out;
    for (const auto& node : nodes)
        if (node.flags & 2u) out.push_back({node.name_hash, node.bone, 0});
    std::size_t keys = 0;
    for (std::size_t at = mash::kGenericMashHeaderSize; at + 8 <= size; at += 4)
        if (read_u32(data + at + 4) == kColmeshKeyType && read_u32(data + at) > 0xFFFFu) {
            if (keys < out.size()) out[keys].mesh_hash = read_u32(data + at);
            ++keys;
        }
    if (keys != out.size() + 1) out.clear();
    return out;
}

}  // namespace openusm::format

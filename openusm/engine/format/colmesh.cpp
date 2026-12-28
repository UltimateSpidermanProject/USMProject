#include "format/colmesh.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

namespace openusm::format {
namespace {

std::uint16_t u16(const std::uint8_t* p) noexcept {
    return static_cast<std::uint16_t>(p[0] | (p[1] << 8));
}
std::uint32_t u32(const std::uint8_t* p) noexcept {
    return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) |
           (static_cast<std::uint32_t>(p[2]) << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}
float f32(const std::uint8_t* p) noexcept {
    const auto bits = u32(p);
    float value;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

}  // namespace

std::size_t Colmesh::triangle_count() const noexcept {
    std::size_t total = 0;
    for (const auto& leaf : leaves) total += leaf.triangles.size();
    return total;
}

Result<Colmesh> parse_colmesh(const std::uint8_t* data, std::size_t size) noexcept {
    try {
        if (!data || size < 0x10) return Error::TruncatedInput;
        if (std::memcmp(data, "COLL", 4) != 0) return Error::BadMagic;
        if (u32(data + 4) != kColmeshVersion) return Error::BadVersion;
        if (u32(data + 8) != size) return Error::BadSize;
        const std::size_t count = u32(data + 12);
        if (count == 0) return Error::ValidationFailed;
        if (count > (size - 0x10) / kColmeshNodeSize) return Error::OffsetOutOfRange;
        const std::size_t table_end = 0x10 + count * kColmeshNodeSize;

        Colmesh mesh;
        mesh.nodes.resize(count);
        std::vector<std::pair<std::size_t, std::size_t>> payloads;
        for (std::size_t i = 0; i < count; ++i) {
            const auto* record = data + 0x10 + i * kColmeshNodeSize;
            auto& node = mesh.nodes[i];
            for (std::size_t a = 0; a < 3; ++a) node.center[a] = f32(record + a * 4);
            node.radius = f32(record + 0x0C);
            const auto leaf = record[0x34];
            if (leaf > 1) return Error::ValidationFailed;
            node.leaf = leaf == 1;
            const auto link = u16(record + 0x36);
            if (!node.leaf) {
                node.child_count = record[0x35];
                node.first_child = link;
                if (node.child_count == 0 || link == 0 ||
                    static_cast<std::size_t>(link) + node.child_count > count)
                    return Error::OffsetOutOfRange;
                continue;
            }
            const std::size_t at = 0x10 + i * kColmeshNodeSize + link;
            if (at < table_end || at > size || size - at < 4) return Error::OffsetOutOfRange;
            const std::size_t vertices = u16(data + at), triangles = u16(data + at + 2);
            if (!vertices || !triangles) return Error::ValidationFailed;
            const std::size_t end = at + 4 + vertices * 12 + triangles * 6;
            if (end > size) return Error::TruncatedInput;
            ColmeshLeaf out;
            out.node = i;
            out.vertices.resize(vertices);
            for (std::size_t v = 0; v < vertices; ++v)
                for (std::size_t a = 0; a < 3; ++a) {
                    const float value = f32(data + at + 4 + v * 12 + a * 4);
                    if (!std::isfinite(value)) return Error::ValidationFailed;
                    out.vertices[v][a] = value;
                }
            out.triangles.resize(triangles);
            for (std::size_t t = 0; t < triangles; ++t)
                for (std::size_t c = 0; c < 3; ++c) {
                    const auto index = u16(data + at + 4 + vertices * 12 + t * 6 + c * 2);
                    if (index >= vertices) return Error::OffsetOutOfRange;
                    out.triangles[t][c] = index;
                }
            node.leaf_index = mesh.leaves.size();
            mesh.leaves.push_back(std::move(out));
            payloads.emplace_back(at, end);
        }
        // Payloads tile the tail after the node table without overlap and
        // end exactly at the image size (measured on every corpus COLL).
        std::sort(payloads.begin(), payloads.end());
        std::size_t cursor = table_end;
        for (const auto& [begin, end] : payloads) {
            if (begin < cursor) return Error::ValidationFailed;
            cursor = end;
        }
        if (cursor != size) return Error::BadSize;
        // The child links form a tree rooted at node 0: every node is reached
        // exactly once.
        std::vector<std::uint8_t> seen(count, 0);
        std::vector<std::size_t> stack{0};
        while (!stack.empty()) {
            const auto at = stack.back();
            stack.pop_back();
            if (seen[at]) return Error::ValidationFailed;
            seen[at] = 1;
            const auto& node = mesh.nodes[at];
            if (node.leaf) continue;
            for (std::size_t c = 0; c < node.child_count; ++c) {
                const std::size_t child = node.first_child + c;
                if (child <= at) return Error::ValidationFailed;
                stack.push_back(child);
            }
        }
        if (std::find(seen.begin(), seen.end(), 0) != seen.end()) return Error::ValidationFailed;
        return mesh;
    } catch (const std::bad_alloc&) {
        return Error::OutOfMemory;
    }
}

std::vector<std::array<ColmeshPoint, 3>> colmesh_world_triangles(
    const Colmesh& mesh, const std::array<float, 16>& pose) {
    std::vector<std::array<ColmeshPoint, 3>> out;
    out.reserve(mesh.triangle_count());
    for (const auto& leaf : mesh.leaves) {
        std::vector<ColmeshPoint> world(leaf.vertices.size());
        for (std::size_t v = 0; v < world.size(); ++v) {
            const auto& p = leaf.vertices[v];
            for (std::size_t a = 0; a < 3; ++a)
                world[v][a] = p[0] * pose[a] + p[1] * pose[4 + a] + p[2] * pose[8 + a] + pose[12 + a];
        }
        for (const auto& t : leaf.triangles) out.push_back({world[t[0]], world[t[1]], world[t[2]]});
    }
    return out;
}

}  // namespace openusm::format

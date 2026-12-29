#pragma once

// COLL collision meshes (resource_key type 24, ".COLL", "collision_mesh").
//
// cg_mesh::_un_mash (PC 0x53B100) reads an 8-byte resource_key {hash, 24}
// from the owning entity's mash stream (0x53B15E..0x53B176), resolves the
// COLL image, checks the magic and version 0x10003F (0x53B223) and keeps the
// image in place. The image is a node table of 0x38-byte records
// (collision_obb_t in the decompiled vocabulary) followed by leaf payloads.
//
// Layout, VERIFIED on all 811 COLL resources of the PC corpus (every payload
// ends exactly at the header size, every node is reached once from node 0):
//   +0x00 "COLL", +0x04 version 0x0010003F, +0x08 image size, +0x0C node count
//   +0x10 nodes[count], 0x38 bytes each:
//     +0x00 center (3 x f32), +0x0C radius (f32)   (cg_mesh bounding sphere:
//           get_local_space_bounding_sphere_center/radius read node 0)
//     +0x10 .. +0x33 per-node floats: role UNKNOWN (not needed to collide)
//     +0x34 leaf flag (u8): 0 = inner, 1 = leaf
//     +0x35 inner: child count (u8)
//     +0x36 inner: first child index (u16); leaf: payload offset from the
//           node record (u16)
//   leaf payload: u16 vertex count, u16 triangle count, vertices (3 x f32,
//   mesh-local space), triangles (3 x u16 vertex indices of that leaf).
// The node/child reading is PCPACK_DIRECTORY (measured), the field names are
// SOURCE_CODE vocabulary only.

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "core/result.h"

namespace openusm::format {

inline constexpr std::uint32_t kColmeshKeyType = 24;        // resource_key COLL
inline constexpr std::uint32_t kColmeshVersion = 0x0010003F; // PC 0x53B223
inline constexpr std::size_t kColmeshNodeSize = 0x38;

using ColmeshPoint = std::array<float, 3>;

struct ColmeshNode {
    ColmeshPoint center{};
    float radius = 0;
    bool leaf = false;
    std::uint8_t child_count = 0;      // inner nodes
    std::uint16_t first_child = 0;     // inner nodes
    std::size_t leaf_index = 0;        // leaves: index into Colmesh::leaves
};

struct ColmeshLeaf {
    std::size_t node = 0;
    std::vector<ColmeshPoint> vertices;
    std::vector<std::array<std::uint16_t, 3>> triangles;
};

struct Colmesh {
    std::vector<ColmeshNode> nodes;
    std::vector<ColmeshLeaf> leaves;
    [[nodiscard]] std::size_t triangle_count() const noexcept;
};

// Exact type-24 payload. Rejects a wrong magic/version/size, an unreachable or
// doubly linked node, overlapping payloads, out-of-range indices and
// non-finite vertices.
[[nodiscard]] Result<Colmesh> parse_colmesh(const std::uint8_t* data, std::size_t size) noexcept;

// Every leaf triangle placed by a row-major entity pose (rows 0..2 are the
// axes, row 3 the translation: p = x*row0 + y*row1 + z*row2 + row3), the
// convention of the scene entity poses and of the S01 red car.
[[nodiscard]] std::vector<std::array<ColmeshPoint, 3>> colmesh_world_triangles(
    const Colmesh& mesh, const std::array<float, 16>& pose);

}  // namespace openusm::format

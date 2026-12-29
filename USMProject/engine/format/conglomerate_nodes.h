// ---------------------------------------------------------------------------
// openusm - child nodes of a mashed conglomerate entity and their meshes
//
// A rigid conglomerate (a car, a traffic light, a prop; generic resource key
// type 4, ENTITY) mashes one entity record per named child: BODY, N1, N1_D,
// T1, DF, TAXI_LIGHTCONES ... Retail code finds a child by name
// (PC 0x4D0590) and shows, hides, tints or damages it (vehicle.cpp,
// PC 0x6BA3A0 / 0x6BB1E0).
//
// Child record (PCPACK_DIRECTORY, measured over all 618 packs):
//   +0x00 vtable placeholder 0x7ACE5BAD
//   +0x04 entity flags (low 16 bits; see kConglomNodeMesh)
//   +0x08 0xD0000140 in 20,265 records (0xD0001140 in 17, left UNKNOWN and
//         not accepted here)
//   +0x0C 0, +0x10 string_hash name, +0x14 0
//   +0x42 u16 bone index into the conglomerate skeleton (the TL type 11 row
//         of the same name names its bones in this order)
//
// Mesh binding: the nodes whose flags carry 0x300 are the ones drawn. After
// the child records the payload names the mesh of each, in the order of the
// records (VERIFIED on the data: every name is one of the mesh file, and the
// doors of vcl_tam_suv get doors, its wheels tyres):
//   u32 the child's flags, 0x50000140, [0xE3E3E3E3 filling], 0, 0,
//   [two words when the flags have bit 1], u32 hash, char[28] mesh name
// Without those names (INFERENCE) the drawn nodes in bone order take the
// mesh file's non-LOD meshes in file order. Evidence: vcl_modcar has 30 such
// nodes and 30 meshes; mesh 25 holds the policegear material and node 25
// is POLICE_GEAR; meshes 2/4 hold the door decal and nodes 2/4 are N1_D /
// N1_P; vcl_checkercab mesh 5 is the light cone and node 5 is
// TAXI_LIGHTCONES. Skinned characters carry no 0x300 node at all.
// Corpus: 173 of 174 entities with drawn children bind exactly; the one
// exception is FX_HJDEBRIS (S05_TAM1_PACK), whose FAKEROOT child has the
// same 0x8300 flags as its five debris children but there are five meshes
// (which child goes without a mesh is UNKNOWN).
//
// Pure format module: no I/O, no retail process, no reference source.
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

inline constexpr std::uint32_t kMashVtablePlaceholder = 0x7ACE5BADu;
inline constexpr std::uint32_t kConglomNodeTag = 0xD0000140u;
inline constexpr std::size_t kConglomNodeHeader = 0x44;
// Flag bits on every drawn child (0xC330, 0xC332, 0x8300 measured).
inline constexpr std::uint32_t kConglomNodeMesh = 0x300;

struct ConglomerateNode {
    std::size_t offset = 0;        // byte offset of the record in the payload
    std::uint32_t flags = 0;       // +0x04
    std::uint32_t name_hash = 0;   // +0x10
    std::uint16_t bone = 0;        // +0x42
    std::uint32_t mesh_hash = 0;   // name of the mesh it draws, 0 when not found

    [[nodiscard]] bool has_mesh() const noexcept {
        return (flags & kConglomNodeMesh) == kConglomNodeMesh;
    }
};

// Every child record in payload order. A payload without one is an empty
// list (characters and plain props are not conglomerates of rigid parts).
[[nodiscard]] std::vector<ConglomerateNode> parse_conglomerate_nodes(
    const std::uint8_t* data, std::size_t size);

// The drawn children in bone order. The synthetic skeleton root is excluded.
// Duplicate drawn bones are ValidationFailed.
[[nodiscard]] Result<std::vector<ConglomerateNode>> conglomerate_mesh_nodes(
    const std::vector<ConglomerateNode>& nodes);

// Where the children of a conglomerate prop stand (PCPACK_DIRECTORY): counts at
// +0xD4 (children), +0xF4 (joints of a skeleton, often 0) and +0xEC (children
// and the entity itself), then from +0x140 as many 0x40-byte row-major
// matrices of each in that order, a word per child, and at the next multiple of
// 16 the first child record. It holds for the 112 drawn props of the corpus, to
// the byte; cars and people have more in between and are refused here.
struct ConglomerateRest {
    std::vector<std::array<float, 16>> places;  // by the child's bone, 0 = the entity
    bool jointed = false;  // it hangs by its skeleton: the places are in the TL type 11 row, by name
};
[[nodiscard]] std::optional<ConglomerateRest> conglomerate_rest(const std::uint8_t* data, std::size_t size,
                                                                const std::vector<ConglomerateNode>& nodes);

// The children that collide by themselves (+0x04 & 2) and their COLL meshes: the
// keys {hash, 24} of the payload follow the order of the records, and the last
// one is of the whole (EntityGeometry::own_mesh_hash). PCPACK_DIRECTORY: true of
// the 44 entities with several. Empty when the counts disagree.
struct ConglomerateSolid {
    std::uint32_t name_hash = 0;
    std::uint16_t bone = 0;
    std::uint32_t mesh_hash = 0;
};
[[nodiscard]] std::vector<ConglomerateSolid> conglomerate_solids(const std::uint8_t* data, std::size_t size,
                                                                 const std::vector<ConglomerateNode>& nodes);

// A mesh named in another mesh's LOD table is a lower detail copy.
[[nodiscard]] bool pcmesh_is_lod(const Pcmesh& mesh, std::size_t index);

// mesh index for each drawn child (same order as conglomerate_mesh_nodes).
// ValidationFailed when the counts disagree.
[[nodiscard]] Result<std::vector<std::size_t>> bind_conglomerate_meshes(
    const std::vector<ConglomerateNode>& mesh_nodes, const Pcmesh& mesh);

}  // namespace openusm::format

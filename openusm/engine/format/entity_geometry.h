// The collision geometry an ENTITY resource (key type 4) carries.
//
// actor un_mash (VERIFIED, USM.exe): the mash header's +0x04 flag word picks
// what entity+0x54 becomes:
//   bit 1 (2), 0x4FBE96: a collision_capsule (vtable global 0x95A664);
//   bit 2 (4), 0x4FBEEF: a cg_mesh (vtable global 0x95A668 = 0x888E58), whose
//              un_mash reads a {hash, 24} key and keeps that COLL image;
//   neither,   0x4FBF3F: no geometry.
#pragma once

#include <cstddef>
#include <cstdint>

#include "core/result.h"

namespace openusm::format {

struct EntityGeometry {
    enum class Kind : std::uint8_t { None, Capsule, Mesh };
    Kind kind = Kind::None;
    // Mesh only: the COLL resource. INFERENCE when an entity has several
    // (children with their own mesh): the first key of the mash is taken.
    std::uint32_t mesh_hash = 0;
    // The last one. The records of the children come first, so it is the
    // entity's own (S03's barrier_lg: seven pieces, then the whole fence;
    // the crane GN_wreckingball: its arm, then the truck).
    std::uint32_t own_mesh_hash = 0;
    std::size_t mesh_keys = 0;  // COLL keys found in the mash
};

[[nodiscard]] Result<EntityGeometry> parse_entity_geometry(const std::uint8_t* data, std::size_t size) noexcept;

}  // namespace openusm::format

#include "format/entity_geometry.h"

#include <cstring>

#include "format/colmesh.h"
#include "format/generic_mash_header.h"

namespace openusm::format {

Result<EntityGeometry> parse_entity_geometry(const std::uint8_t* data, std::size_t size) noexcept {
    if (!data || size < mash::kGenericMashHeaderSize) return Error::TruncatedInput;
    const auto word = [&](std::size_t at) {
        std::uint32_t value = 0;
        std::memcpy(&value, data + at, sizeof value);
        return value;
    };
    const std::uint32_t flags = word(4);
    EntityGeometry out;
    if (flags & 2u) {
        out.kind = EntityGeometry::Kind::Capsule;
        return out;
    }
    if (!(flags & 4u)) return out;
    out.kind = EntityGeometry::Kind::Mesh;
    for (std::size_t at = mash::kGenericMashHeaderSize; at + 8 <= size; at += 4)
        if (word(at + 4) == kColmeshKeyType && word(at) > 0xFFFFu) {
            if (!out.mesh_keys++) out.mesh_hash = word(at);
            out.own_mesh_hash = word(at);
        }
    if (!out.mesh_keys) return Error::ValidationFailed;
    return out;
}

}  // namespace openusm::format

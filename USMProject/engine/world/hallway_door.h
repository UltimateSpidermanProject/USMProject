#pragma once

// VERIFIED, PK_V12_VENVSCAR @3C28. Once the final passage is
// closed, the script spawns a door, copies position and set_xz_facing
// from the old one and purges ZG_INT_C. cg_mesh (0x53B15E) resolves the
// type-24 key of the ENTITY. This is the same COLL as in that district.
// INFERENCE: carry just this static script solid in the city surface
// until the owning script removes it or disables collisions.
#include "core/retail_string_hash.h"
#include "format/colmesh.h"
#include "format/entity_geometry.h"
#include "format/entity_variant.h"
#include "world/mission_world.h"
#include "world/world_types.h"

#include <array>
#include <cmath>
#include <map>
#include <utility>
#include <string_view>
#include <vector>

namespace openusm::world {

class HallwayDoor {
public:
    static constexpr const char* type = "levels\\city\\zg_int_c\\entities\\zgc_door_hallway";

    template<class Lookup>
    bool load(const Lookup& lookup) {
        *this = HallwayDoor{};
        const auto ent = lookup(retail_hash("zgc_door_hallway"),format::kEntityKeyType);
        if (!ent.data) return false;
        const auto geo = format::parse_entity_geometry(ent.data,ent.size);
        if (!geo || geo->kind != format::EntityGeometry::Kind::Mesh || geo->mesh_keys != 1) return false;
        const auto data = lookup(geo->mesh_hash,format::kColmeshKeyType);
        if (!data.data) return false;
        auto mesh = format::parse_colmesh(data.data,data.size);
        if (!mesh || !mesh->triangle_count()) return false;
        mesh_ = std::move(*mesh);
        return true;
    }

    // The passage is still being traversed when create_entity runs.
    // INFERENCE: install the replacement on the script's actual purge,
    // never by a timer. Earlier purges of an unoccupied room do not arm it.
    void purged(std::string_view district, const std::map<EntityHandle,WorldEntity>& entities) {
        if (mesh_.nodes.empty() || district != "ZG_INT_C") return;
        for (const auto& [id,e] : entities)
            if (e.kind == WorldEntity::Kind::Created && e.type_name == type) owner_ = id;
    }

    bool update(const std::map<EntityHandle,WorldEntity>& entities) {
        if (!owner_) return false;
        const auto found = entities.find(owner_);
        if (found != entities.end()) {
            const auto& e = found->second;
            if (e.kind != WorldEntity::Kind::Created || e.type_name != type || !e.solid ||
                e.position.x == -999.0f) return clear();
            const auto& p = e.position;
            const float len = std::hypot(e.facing.x,e.facing.z);
            if (!(len > 0) || !std::isfinite(len) || !std::isfinite(p.x) || !std::isfinite(p.y) ||
                !std::isfinite(p.z)) return clear();
            const float x = e.facing.x/len, z = e.facing.z/len;
            const std::array<float,16> pose{z,0,-x,0, 0,1,0,0, x,0,z,0, p.x,p.y,p.z,1};
            if (!faces_.empty() && pose == pose_) return false;
            faces_ = format::colmesh_world_triangles(mesh_,pose);
            pose_ = pose;
            return true;
        }
        owner_ = 0;
        return clear();
    }

    bool owns(EntityHandle entity) const noexcept { return owner_ && owner_ == entity; }
    bool active() const noexcept { return !faces_.empty(); }
    const std::vector<Triangle>& faces() const noexcept { return faces_; }
    void append(std::vector<Triangle>& surface) const {
        surface.insert(surface.end(),faces_.begin(),faces_.end());
    }

private:
    bool clear() {
        const bool changed = !faces_.empty();
        faces_.clear();
        return changed;
    }
    EntityHandle owner_ = 0;
    std::array<float,16> pose_{};
    format::Colmesh mesh_;
    std::vector<Triangle> faces_;
};

} // namespace openusm::world

#pragma once

// The things a script makes (create_entity) that carry a COLL mesh of their
// own: the Beetle's barriers of S05, the cage of V10, S10's broken dividers.
// VERIFIED: cg_mesh 0x53B100 resolves the type-24 key of the ENTITY and every
// actor of the region collides with it; disable_collisions() takes it away and
// set_crawlable(0) 0x666AF0 sets +8 bit 0x8000, which 0x68A9D0 refuses.
#include "format/colmesh.h"
#include "world/collision_surface.h"
#include "world/mission_world.h"

#include <array>
#include <memory>
#include <string>
#include <vector>

namespace openusm::world {

// The last name of a thing with a body of its own, in lower case; empty for
// people, cars, tubes and particles, which are made elsewhere. The other folders
// say nothing (resource_name): "Levels\\City\\GN\\...",
// "cutscenes\\shared\\entities\\tvbox" and "effecs\\entities\\..." are the scripts' own.
[[nodiscard]] std::string script_prop_name(const std::string& type_name);

class ScriptSolids {
public:
    using Mesh = std::shared_ptr<const format::Colmesh>;
    struct Placed {
        EntityHandle entity = 0;
        Mesh mesh;
        std::array<float, 16> pose{};
        bool crawlable = true;
        bool operator==(const Placed& other) const {
            return entity == other.entity && mesh == other.mesh && pose == other.pose && crawlable == other.crawlable;
        }
    };
    // The mesh of the entity itself (EntityGeometry::own_mesh_hash), null when it
    // has none, with those of the children of a jointed one (S04's crane: the arm
    // over the truck) where they rest. NATIVE: the other props with several are
    // things that broke or will, and their whole stands for the pieces.
    // `lookup(key, type)` answers a payload of the entity's pack, `rest(name)`
    // where a joint of its skeleton rests (row major), if it has it.
    template <class Lookup, class Rest>
    [[nodiscard]] static Mesh load(const Lookup& lookup, std::uint32_t entity, const Rest& rest);
    static void add_child(format::Colmesh& whole, const format::Colmesh& child, const std::array<float, 16>& pose);

    // Whether it stops anybody as it is now. NATIVE: a loose body (its physics
    // on, with weight) does not, because here nothing would push it away, nor
    // does what is smaller than a metre.
    [[nodiscard]] static bool stands(const WorldEntity& entity, const format::Colmesh& mesh);
    [[nodiscard]] static std::array<float, 16> pose_of(const WorldEntity& entity);

    // What stands this frame. True when the faces changed.
    bool update(std::vector<Placed> now);
    [[nodiscard]] const SolidSet& set() const noexcept { return set_; }
    [[nodiscard]] std::size_t size() const noexcept { return placed_.size(); }

private:
    std::vector<Placed> placed_;
    SolidSet set_;
};

}  // namespace openusm::world

#include "format/conglomerate_nodes.h"
#include "format/entity_geometry.h"
#include "format/entity_variant.h"

namespace openusm::world {

template <class Lookup, class Rest>
ScriptSolids::Mesh ScriptSolids::load(const Lookup& lookup, std::uint32_t entity, const Rest& rest) {
    const auto ent = lookup(entity, format::kEntityKeyType);
    if (!ent.data) return nullptr;
    const auto geometry = format::parse_entity_geometry(ent.data, ent.size);
    if (!geometry || geometry->kind != format::EntityGeometry::Kind::Mesh ) return nullptr;
    const auto data = lookup(geometry->own_mesh_hash, format::kColmeshKeyType);
    if (!data.data) return nullptr;
    auto mesh = format::parse_colmesh(data.data, data.size);
    if (!mesh || !mesh->triangle_count()) return nullptr;
    const auto nodes = format::parse_conglomerate_nodes(ent.data, ent.size);
    if (const auto places = format::conglomerate_rest(ent.data, ent.size, nodes); places && places->jointed)
        for (const auto& child : format::conglomerate_solids(ent.data, ent.size, nodes)) {
            const auto part = lookup(child.mesh_hash, format::kColmeshKeyType);
            const auto pose = rest(child.name_hash);
            if (!part.data || !pose) continue;
            if (const auto piece = format::parse_colmesh(part.data, part.size)) add_child(*mesh, *piece, *pose);
        }
    return std::make_shared<const format::Colmesh>(std::move(*mesh));
}

}  // namespace openusm::world

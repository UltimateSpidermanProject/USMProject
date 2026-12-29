#include "test_harness.h"

#include <array>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <vector>

#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/pcmesh.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "world/hallway_door.h"

namespace {

namespace fmt=openusm::format;

fmt::PcmeshBytes payload(const std::vector<std::uint8_t>& bytes,std::uint32_t key,std::uint32_t kind) {
    const auto dir=fmt::parse_pcpack_directory(bytes.data(),bytes.size());
    if (dir) for (const auto& row:dir->generic_entries) {
        if (row.name_hash!=key || row.key_type!=kind || !row.payload_size) continue;
        const auto view=fmt::pcpack_payload_view(bytes.data(),bytes.size(),row);
        if (view) return {view->data,view->size};
    }
    return {};
}

OPENUSM_TEST(V12Hallway, v12_uses_the_spawned_door_after_purge) {
    const auto* root=std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for V12 door");
    namespace ow=openusm::world;
    const auto path=std::filesystem::path(root);
    const auto pack=openusm::fs::read_file((path/"PK_V12_VENVSCAR.PCPACK").string());
    const auto sector=openusm::fs::read_file((path/"ZG_INT_C.PCPACK").string());
    CHECK_TRUE(pack && sector);
    ow::HallwayDoor door;
    CHECK_FALSE(door.load([](auto,auto) { return fmt::PcmeshBytes{}; }));
    CHECK_TRUE(door.load([&](auto hash,auto kind) { return payload(*pack,hash,kind); }));
    std::map<ow::EntityHandle,ow::WorldEntity> objects;
    door.purged("ZG_INT_C",objects); // first visit, no replacement
    CHECK_FALSE(door.update(objects));
    auto& e=objects[315];
    e.type_name=ow::HallwayDoor::type;
    // VERIFIED, ZG_INT_C scene instance ZG_INT_C_ZGC_DOOR_hallway02.
    e.position={1.400011f,-100.0f,3209.226074f};
    door.purged("ZG_INT_B",objects);
    CHECK_FALSE(door.update(objects));
    CHECK_FALSE(door.owns(315));
    door.purged("ZG_INT_C",objects);
    CHECK_TRUE(door.owns(315));
    CHECK_TRUE(door.update(objects));
    CHECK_FALSE(door.update(objects));
    CHECK_EQ(door.faces().size(),std::size_t{12});
    const auto image=payload(*sector,0x9b314dd8u,fmt::kColmeshKeyType);
    CHECK_TRUE(image.data);
    const auto original=fmt::parse_colmesh(image.data,image.size);
    CHECK_TRUE(original);
    const auto expected=fmt::colmesh_world_triangles(*original,
        {1,0,0,0, 0,1,0,0, 0,0,1,0, e.position.x,e.position.y,e.position.z,1});
    CHECK_TRUE(door.faces()==expected);
    e.solid=false;
    CHECK_TRUE(door.update(objects));
    CHECK_FALSE(door.active());
    CHECK_TRUE(door.owns(315));
    e.solid=true;
    e.facing={1,0,0};
    CHECK_TRUE(door.update(objects));
    CHECK_TRUE(door.faces()!=expected);
    std::vector<ow::Triangle> added;
    door.append(added);
    CHECK_TRUE(added==door.faces());
    objects.clear();
    CHECK_TRUE(door.update(objects));
    CHECK_FALSE(door.owns(315));
    CHECK_FALSE(door.active());
    CHECK_FALSE(door.update(objects));
}
} // namespace

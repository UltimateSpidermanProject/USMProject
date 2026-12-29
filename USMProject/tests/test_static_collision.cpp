// U08: format/colmesh (COLL, resource_key type 24, cg_mesh PC 0x53B100),
// the scene collision entities of format/pc_scene and world/static_collision.
// Synthetic images pin the layout; the corpus tests read every PC pack when
// OPENUSM_CORPUS is set and print their counts before asserting them.

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/colmesh.h"
#include "format/pc_scene.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "test_harness.h"
#include "world/static_collision.h"
#include "world/venom_race_pad.h"
#include "world/walk_controller.h"

namespace {

using namespace openusm;
using namespace openusm::format;

void put8(std::vector<std::uint8_t>& out, std::size_t at, std::uint8_t value) {
    if (out.size() < at + 1) out.resize(at + 1);
    std::memcpy(out.data() + at, &value, 1);
}
void put16(std::vector<std::uint8_t>& out, std::size_t at, std::uint16_t value) {
    if (out.size() < at + 2) out.resize(at + 2);
    std::memcpy(out.data() + at, &value, 2);
}
void put32(std::vector<std::uint8_t>& out, std::size_t at, std::uint32_t value) {
    if (out.size() < at + 4) out.resize(at + 4);
    std::memcpy(out.data() + at, &value, 4);
}
void putf(std::vector<std::uint8_t>& out, std::size_t at, float value) {
    std::uint32_t bits;
    std::memcpy(&bits, &value, 4);
    put32(out, at, bits);
}

// Root node 0 with two children; leaf 1 is a unit floor triangle in XZ,
// leaf 2 a wall triangle. Payloads follow the table, as in every corpus COLL.
std::vector<std::uint8_t> synthetic_coll() {
    std::vector<std::uint8_t> out(0x10 + 3 * kColmeshNodeSize, 0);
    std::memcpy(out.data(), "COLL", 4);
    put32(out, 4, kColmeshVersion);
    put32(out, 12, 3);
    putf(out, 0x10 + 0x0c, 2.5f);           // root radius
    out[0x10 + 0x34] = 0;                    // inner
    out[0x10 + 0x35] = 2;                    // two children
    put16(out, 0x10 + 0x36, 1);              // first child
    const float leaves[2][3][3]{{{0, 0, 0}, {1, 0, 0}, {0, 0, 1}}, {{0, 0, 0}, {0, 1, 0}, {1, 0, 0}}};
    for (std::size_t leaf = 0; leaf < 2; ++leaf) {
        const std::size_t node = 0x10 + (leaf + 1) * kColmeshNodeSize;
        const std::size_t at = out.size();
        out[node + 0x34] = 1;
        put16(out, node + 0x36, static_cast<std::uint16_t>(at - node));
        put16(out, at, 3);
        put16(out, at + 2, 1);
        for (std::size_t v = 0; v < 3; ++v)
            for (std::size_t a = 0; a < 3; ++a) putf(out, at + 4 + v * 12 + a * 4, leaves[leaf][v][a]);
        put16(out, at + 40, 0);
        put16(out, at + 42, 1);
        put16(out, at + 44, 2);
    }
    put32(out, 8, static_cast<std::uint32_t>(out.size()));
    return out;
}

}  // namespace

OPENUSM_TEST(StaticCollision, indexed_queries_keep_order_across_cells_and_fall_back_after_edits) {
    using namespace openusm::world;
    std::vector<Triangle> triangles{
        {{{-18,0,-18},{-14,0,-18},{-18,0,-14}}},
        {{{-200,-2,-200},{200,-2,-200},{-200,-2,200}}},
        {{{100,0,100},{102,0,100},{100,0,102}}}
    };
    CollisionGrid grid;
    grid.rebuild(triangles);
    const CollisionSurface indexed{triangles,&grid};
    std::vector<std::size_t> seen;
    const auto gather = [&](const Triangle& t) { seen.push_back(static_cast<std::size_t>(&t-triangles.data())); };
    indexed.visit(-17,-15,-17,-15,gather);
    CHECK((seen == std::vector<std::size_t>{0,1}));
    seen.clear();
    indexed.visit(-500,500,-500,500,gather);
    CHECK((seen == std::vector<std::size_t>{0,1,2}));
    const Point above{-17,4,-17};
    CHECK_EQ(ground_height(indexed,above,-10).value_or(-99),0.0f);
    CHECK(ground_height(indexed,above,-10) == ground_height(triangles,above,-10));
    triangles.push_back({{{-18,3,-18},{-14,3,-18},{-18,3,-14}}});
    CHECK_EQ(ground_height(indexed,above,-10).value_or(-99),3.0f);
    grid.rebuild(triangles);
    CHECK_EQ(ground_height(indexed,above,-10).value_or(-99),3.0f);
}

OPENUSM_TEST(StaticCollision, indexed_wall_sweep_agrees_with_linear_collision) {
    using namespace openusm::world;
    std::vector<Triangle> triangles;
    append_box_surface(triangles,{-16,-0.1f,-16},{{{35,0,0},{0,0.1f,0},{0,0,35}}});
    append_box_surface(triangles,{-16,2,-16},{{{0.1f,0,0},{0,2,0},{0,0,12}}});
    CollisionGrid grid;
    grid.rebuild(triangles);
    const CollisionSurface indexed{triangles,&grid};
    WalkController linear;
    linear.position = {-18,0,-17};
    auto binned = linear;
    for (int i = 0; i < 120; ++i) {
        linear.step(triangles,{1,0,0},false,1/120.0f);
        binned.step(indexed,{1,0,0},false,1/120.0f);
    }
    CHECK(linear.position[0] > -18 && linear.position[0] < -16);
    CHECK(binned.position == linear.position);
    CHECK_EQ(binned.grounded,linear.grounded);
}

OPENUSM_TEST(Colmesh, synthetic_tree_and_leaves) {
    const auto image = synthetic_coll();
    const auto mesh = parse_colmesh(image.data(), image.size());
    CHECK_OK(mesh, "synthetic COLL");
    CHECK_EQ(mesh->nodes.size(), std::size_t{3});
    CHECK_EQ(mesh->leaves.size(), std::size_t{2});
    CHECK_EQ(mesh->triangle_count(), std::size_t{2});
    CHECK(!mesh->nodes[0].leaf && mesh->nodes[0].child_count == 2 && mesh->nodes[0].first_child == 1);
    CHECK(mesh->nodes[2].leaf && mesh->nodes[2].leaf_index == 1);
    CHECK(std::abs(mesh->nodes[0].radius - 2.5f) < 1e-6f);
    // Row-major pose: yaw 90 degrees (x -> -z), translated by (10, 2, 30).
    const std::array<float, 16> pose{0, 0, -1, 0, 0, 1, 0, 0, 1, 0, 0, 0, 10, 2, 30, 1};
    const auto world = colmesh_world_triangles(*mesh, pose);
    CHECK_EQ(world.size(), std::size_t{2});
    // Leaf 1 vertex (1,0,0) -> (10, 2, 29); vertex (0,0,1) -> (11, 2, 30).
    CHECK(std::abs(world[0][1][0] - 10) < 1e-5f && std::abs(world[0][1][2] - 29) < 1e-5f);
    CHECK(std::abs(world[0][2][0] - 11) < 1e-5f && std::abs(world[0][2][1] - 2) < 1e-5f);
}

OPENUSM_TEST(Colmesh, rejects_corrupt_images) {
    const auto good = synthetic_coll();
    auto magic = good;
    put8(magic, 3, 'Z');  // the in-memory marker 0x53B21D writes, never on disk
    CHECK_ERR(parse_colmesh(magic.data(), magic.size()), Error::BadMagic, "magic");
    auto version = good;
    put32(version, 4, 0x0010003e);
    CHECK_ERR(parse_colmesh(version.data(), version.size()), Error::BadVersion, "version");
    auto longer = good;
    longer.push_back(0);
    CHECK_ERR(parse_colmesh(longer.data(), longer.size()), Error::BadSize, "header size");
    put32(longer, 8, static_cast<std::uint32_t>(longer.size()));
    CHECK_ERR(parse_colmesh(longer.data(), longer.size()), Error::BadSize, "tail byte");
    auto index = good;
    put16(index, good.size() - 2, 3);  // last triangle corner past 3 vertices
    CHECK_ERR(parse_colmesh(index.data(), index.size()), Error::OffsetOutOfRange, "index");
    auto orphan = good;
    put8(orphan, 0x10 + 0x35, 1);  // node 2 no longer reached from the root
    CHECK_ERR(parse_colmesh(orphan.data(), orphan.size()), Error::ValidationFailed, "orphan");
    auto loop = good;
    put16(loop, 0x10 + 0x36, 0);  // root names itself
    CHECK_ERR(parse_colmesh(loop.data(), loop.size()), Error::OffsetOutOfRange, "self link");
}

OPENUSM_TEST(StaticCollision, boxes_flags_and_entity_meshes) {
    std::vector<PcTerrainBox> boxes(3);
    for (auto& box : boxes) box.half_axes = {{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};
    boxes[1].flags = 0x100;  // rejected, PC 0x52B880
    boxes[2].flags = 0x001;  // rejected
    CHECK(world::scene_box_collides(0x0448));
    CHECK(!world::scene_box_collides(0x0101));
    const auto image = synthetic_coll();
    const auto mesh = parse_colmesh(image.data(), image.size());
    CHECK_OK(mesh, "synthetic COLL");
    std::vector<PcSceneCollisionEntity> entities;
    PcSceneCollisionEntity placed;
    placed.class_id = 3;
    placed.collision_meshes = {0x1234};
    placed.poses.push_back({1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 5, 0, 5, 1});
    placed.poses.push_back({1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 9, 0, 9, 1});
    entities.push_back(placed);
    PcSceneCollisionEntity conglomerate;
    conglomerate.class_id = 5;
    conglomerate.collision_meshes = {0x1234};
    entities.push_back(conglomerate);
    PcSceneCollisionEntity missing = placed;
    missing.collision_meshes = {0x9999};
    entities.push_back(missing);
    std::vector<world::Triangle> surface;
    const auto stats = world::append_static_collision(surface, boxes, entities, [&](std::uint32_t key) {
        return key == 0x1234 ? &*mesh : nullptr;
    });
    CHECK_EQ(stats.boxes, std::size_t{1});
    CHECK_EQ(stats.rejected_boxes, std::size_t{2});
    CHECK_EQ(stats.mesh_entities, std::size_t{1});
    CHECK_EQ(stats.mesh_instances, std::size_t{2});
    CHECK_EQ(stats.mesh_triangles, std::size_t{4});
    CHECK_EQ(stats.unplaced_entities, std::size_t{1});
    CHECK_EQ(stats.missing_meshes, std::size_t{1});
    CHECK_EQ(surface.size(), std::size_t{12 + 4});
    // The placed floor triangle (y = 0) supports a point above it; the same
    // column outside both instances has no support.
    const auto floor = world::ground_height(surface, {5.2f, 0.5f, 5.2f}, -1.0f);
    CHECK(floor.has_value() && std::abs(*floor) < 1e-4f);
    CHECK(!world::ground_height(surface, {7.5f, 0.5f, 7.5f}, -1.0f).has_value());
}

OPENUSM_TEST(StaticCollision, faces_nobody_crawls_on) {
    using namespace openusm::world;
    const auto bytes = synthetic_coll();
    const auto mesh = parse_colmesh(bytes.data(), bytes.size());
    CHECK_OK(mesh, "synthetic COLL");
    const auto at = [](float x) { return std::array<float, 16>{1,0,0,0, 0,1,0,0, 0,0,1,0, x,0,0,1}; };
    const std::array<PcWorldPoint, 3> axes{{{1,0,0},{0,1,0},{0,0,1}}};
    std::vector<PcTerrainBox> boxes(2);
    boxes[0].half_axes = boxes[1].half_axes = axes;
    boxes[0].center = {-10,1,0};
    boxes[1].center = {-20,1,0};
    boxes[1].flags = 0x40;
    PcSceneCollisionEntity props{0xA0, 3, {9}, {at(20), at(30)}, {0xA0, 0xA1}, {0, 0}, {0x80000u, 0x8000u}};
    std::vector<Triangle> surface;
    std::vector<SolidPiece> pieces;
    FaceMarks marks;
    const auto stats = append_static_collision(surface, boxes, {props}, [&](std::uint32_t) { return &*mesh; }, &pieces, &marks);
    CHECK_EQ(stats.no_crawl, std::size_t{2});
    CHECK_EQ(marks.no_crawl.size(), std::size_t{12+2});
    CHECK(marks.no_camera.empty() && marks.eye_path.empty());
    CHECK(scene_contact({surface, nullptr,nullptr,&marks}, {20.2f, 3, 0.2f}, {20.2f, -1, 0.2f})->tight);
    {   // The camera's own bits of a box.
        std::vector<PcTerrainBox> own(3);
        for (auto& box : own) box.half_axes = axes;
        own[1].flags = 0x20;
        own[1].center = {10,1,0};
        own[2].flags = 0x400;
        own[2].center = {20,1,0};
        std::vector<Triangle> faces;
        FaceMarks bits;
        append_static_collision(faces, own, {}, {}, nullptr, &bits);
        CHECK(bits.no_crawl.empty() && bits.tight.empty());
        CHECK_EQ(bits.no_camera.size(), std::size_t{12});
        CHECK_EQ(bits.eye_path.size(), std::size_t{12});
        CHECK(bits.no_camera.count(face_key(faces[12])) && bits.eye_path.count(face_key(faces[24])));
    }
    // The mark stays with its faces when others go.
    CHECK(set_piece_solid(surface, pieces, 0xA0, false));
    const CollisionSurface marked{surface, nullptr,nullptr,&marks};
    const auto down = [&](float x, float z) { return scene_contact(marked, {x, 3, z}, {x, -1, z}); };
    CHECK(down(-10, 0) && down(-10, 0)->crawlable && down(-20, 0) && !down(-20, 0)->crawlable);
    CHECK(!down(20.2f, 0.2f) && down(30.2f, 0.2f) && !down(30.2f, 0.2f)->crawlable && !down(30.2f, 0.2f)->tight);
    CHECK(scene_contact(CollisionSurface{surface}, {-20, 3, 0}, {-20, -1, 0})->crawlable);
}

OPENUSM_TEST(StaticCollision, a_script_switches_one_named_piece) {
    using namespace openusm::world;
    const auto bytes = synthetic_coll();
    const auto mesh = parse_colmesh(bytes.data(), bytes.size());
    CHECK_OK(mesh, "synthetic COLL");
    const auto at = [](float x) { return std::array<float, 16>{1,0,0,0, 0,1,0,0, 0,0,1,0, x,0,0,1}; };
    // A conglomerate with two members, each with its own mesh, and a neighbour.
    PcSceneCollisionEntity doors{0xD0, 5, {7, 8}, {at(0), at(10)}, {0xD0, 0xD0}, {7, 8}};
    PcSceneCollisionEntity wall{0xA0, 3, {9}, {at(20), at(30)}, {0xA0, 0xA1}, {0, 0}};
    std::vector<Triangle> surface;
    std::vector<SolidPiece> pieces;
    const auto stats = append_static_collision(surface, {}, {doors, wall},
        [&](std::uint32_t) { return &*mesh; }, &pieces);
    CHECK_EQ(stats.mesh_triangles, std::size_t{8});  // a member takes its own mesh only
    CHECK_EQ(pieces.size(), std::size_t{4});
    const auto floor = [&](float x) { return ground_height(surface, {x + 0.2f, 0.5f, 0.2f}, -1.0f).has_value(); };
    CHECK(floor(0) && floor(10) && floor(20) && floor(30));
    CHECK(set_piece_solid(surface, pieces, 0xD0, false));
    CHECK(!floor(0) && !floor(10) && floor(20) && floor(30));
    CHECK(!set_piece_solid(surface, pieces, 0xD0, false));
    CHECK(set_piece_solid(surface, pieces, 0xA1, false));
    CHECK(floor(20) && !floor(30));
    CHECK(set_piece_solid(surface, pieces, 0xD0, true));
    CHECK(floor(0) && floor(10) && floor(20) && !floor(30));
    CHECK(set_piece_solid(surface, pieces, 0xA0, false));
    CHECK(set_piece_solid(surface, pieces, 0xA1, true));
    CHECK(floor(0) && floor(10) && !floor(20) && floor(30));
    CHECK_EQ(surface.size(), std::size_t{6});
    CHECK(!set_piece_solid(surface, pieces, 0xBB, false));
}

OPENUSM_TEST(StaticCollisionCorpus, every_coll_and_scene_key) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the PC packs");
    const auto listing = fs::list_directory(root);
    CHECK_OK(listing, "pack directory");
    std::size_t packs = 0, coll_packs = 0, colls = 0, parsed = 0, triangles = 0, scenes = 0;
    std::map<std::uint32_t, std::set<std::string>> where;
    struct Scene { std::string pack; std::vector<PcSceneCollisionEntity> entities; };
    std::vector<Scene> scene_entities;
    for (const auto& file : listing.value()) {
        if (file.is_directory || fs::extension_of(file.path) != ".PCPACK") continue;
        const auto bytes = fs::read_file(file.path);
        CHECK_OK(bytes, file.path);
        const auto directory = parse_pcpack_directory(bytes->data(), bytes->size());
        if (!directory) continue;
        ++packs;
        bool any = false;
        for (const auto& entry : directory->generic_entries) {
            if (!entry.payload_size) continue;
            const auto view = pcpack_payload_view(bytes->data(), bytes->size(), entry);
            if (!view) continue;
            if (entry.key_type == kColmeshKeyType) {
                ++colls;
                any = true;
                const auto mesh = parse_colmesh(view->data, view->size);
                if (mesh) {
                    ++parsed;
                    triangles += mesh->triangle_count();
                    where[entry.name_hash].insert(file.path);
                }
            } else if (entry.key_type == 10) {
                auto found = parse_pc_scene_collision_entities(view->data, view->size);
                if (!found) continue;
                ++scenes;
                scene_entities.push_back({file.path, std::move(*found)});
            }
        }
        coll_packs += any;
    }
    std::size_t class3 = 0, class5 = 0, class3_instances = 0, class5_instances = 0;
    std::size_t keys = 0, resolved_local = 0, resolved_arena = 0, unresolved = 0;
    for (const auto& scene : scene_entities)
        for (const auto& entity : scene.entities) {
            (entity.class_id == 3 ? class3 : class5) += 1;
            (entity.class_id == 3 ? class3_instances : class5_instances) += entity.poses.size();
            for (const auto key : entity.collision_meshes) {
                ++keys;
                const auto at = where.find(key);
                if (at == where.end()) ++unresolved;
                else if (at->second.count(scene.pack)) ++resolved_local;
                else if (std::any_of(at->second.begin(), at->second.end(), [](const std::string& path) {
                             return path.find("CITY_ARENA.PCPACK") != std::string::npos;
                         })) ++resolved_arena;
                else ++unresolved;
            }
        }
    std::printf("COLMESH packs=%zu coll_packs=%zu colls=%zu parsed=%zu triangles=%zu\n", packs, coll_packs, colls,
                parsed, triangles);
    std::printf("SCENE_COLLISION scenes=%zu class3=%zu class5=%zu class3_instances=%zu class5_instances=%zu keys=%zu local=%zu "
                "arena=%zu unresolved=%zu\n", scenes, class3, class5, class3_instances, class5_instances, keys, resolved_local,
                resolved_arena, unresolved);
    // Positive controls first: the walk read the packs and found COLLs.
    CHECK(packs > 600);
    CHECK_EQ(colls, std::size_t{811});
    CHECK_EQ(coll_packs, std::size_t{177});
    CHECK_EQ(parsed, colls);
    CHECK_EQ(scenes, std::size_t{246});
    CHECK_EQ(triangles, std::size_t{35536});
    CHECK_EQ(class3, std::size_t{363});
    CHECK_EQ(class5, std::size_t{136});  // 9 of them only with a mesh of their own
    CHECK_EQ(class3_instances, std::size_t{1218});
    CHECK_EQ(class5_instances, std::size_t{446});  // 3 doors, 7 limousines, 4 searchlights...
    CHECK_EQ(keys, std::size_t{502});
    CHECK_EQ(resolved_arena, std::size_t{112});
    CHECK_EQ(unresolved, std::size_t{0});
    CHECK_EQ(resolved_local + resolved_arena, keys);
}

// The doors of V12 and the parked limousines: a body lies between their place
// and the marker, and their COLL is the entity's own, the last key it has.
OPENUSM_TEST(StaticCollision, the_doors_of_v12_stand_and_stop) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the packs");
    struct Row { const char* pack; const char* name; const char* mesh; std::size_t parts; float x, z; };
    for (const Row& row : {Row{"ZG_INT_C", "ZG_INT_C_ZGC_DOOR_hallway_b", "zgc_door_hallway_b000", 2, 1.4f, 3265.73f},
                           Row{"ZG_INT_A", "ZG_INT_A_ZGA_DOOR", "zga_door_hallway000", 2, 1.2f, 3305.1f},
                           Row{"NE", "NE_VCL_LIMOA01", "VCL_LIMOA000", 5, 353.95f, 705.48f}}) {
        const auto bytes = fs::read_file(std::string(root) + "/" + row.pack + ".PCPACK");
        CHECK_OK(bytes, row.pack);
        const auto directory = parse_pcpack_directory(bytes->data(), bytes->size());
        CHECK_OK(directory, row.pack);
        bool drawn = false, solid = false;
        for (const auto& entry : directory->generic_entries) {
            if (entry.key_type != 10 || !entry.payload_size) continue;
            const auto view = pcpack_payload_view(bytes->data(), bytes->size(), entry);
            const auto entities = parse_pc_scene_entities(view->data, view->size);
            const auto collision = parse_pc_scene_collision_entities(view->data, view->size);
            CHECK_TRUE(entities && collision);
            if (!entities || !collision) return;
            for (const auto& entity : *entities) {
                if (entity.name_hash != retail_hash(row.name)) continue;
                drawn = entity.parts.size() == row.parts;
                if (entity.members.size() != 12) continue;
                // The limousine: her body where she stands, a front wheel at its corner.
                CHECK_TRUE(std::abs(entity.parts[4].transform[13] - 1.01f) < 0.01f);
                CHECK_TRUE(std::abs(entity.parts[0].transform[13] - 0.44f) < 0.02f);
                const float x = entity.parts[0].transform[12] - row.x, z = entity.parts[0].transform[14] - row.z;
                CHECK_TRUE(std::abs(std::hypot(x, z) - std::hypot(0.84f, 3.49f)) < 0.05f);
            }
            for (const auto& entity : *collision)
                for (std::size_t i = 0; i < entity.poses.size(); ++i)
                    if (entity.pose_names[i] == retail_hash(row.name) && entity.pose_meshes[i] == retail_hash(row.mesh))
                        solid = std::abs(entity.poses[i][12] - row.x) < 0.1f && std::abs(entity.poses[i][14] - row.z) < 0.1f;
        }
        CHECK_MSG(drawn, row.name);
        CHECK_MSG(solid, row.name);
    }
}

namespace {

struct DistrictCollision {
    std::vector<world::Triangle> surface;
    std::vector<PcTerrainBox> solid;  // the OBB leaves that entered the surface
    std::vector<PcQuadPathCell> cells;
    world::StaticCollisionStats stats;
};

const GenericDirectoryEntry* find_entry(const PcPackDirectory& directory, std::uint32_t hash, std::uint32_t type) {
    for (const auto& entry : directory.generic_entries)
        if (entry.name_hash == hash && entry.key_type == type && entry.payload_size) return &entry;
    return nullptr;
}

// Builds a district's collision exactly as the viewer does (U08).
std::optional<DistrictCollision> load_district(const std::string& root, const std::string& name,
                                               const std::vector<std::uint8_t>& arena,
                                               const PcPackDirectory& arena_directory) {
    const auto bytes = fs::read_file(root + "/" + name + ".PCPACK");
    if (!bytes) return std::nullopt;
    const auto directory = parse_pcpack_directory(bytes->data(), bytes->size());
    if (!directory) return std::nullopt;
    const auto* scn = find_entry(*directory, retail_hash(name), 10);
    const auto* nav = find_entry(*directory, retail_hash(name), 13);
    if (!scn || !nav) return std::nullopt;
    const auto scn_view = pcpack_payload_view(bytes->data(), bytes->size(), *scn);
    const auto nav_view = pcpack_payload_view(bytes->data(), bytes->size(), *nav);
    if (!scn_view || !nav_view) return std::nullopt;
    const auto terrain = parse_pc_scene_terrain(scn_view->data, scn_view->size);
    const auto entities = parse_pc_scene_collision_entities(scn_view->data, scn_view->size);
    auto cells = parse_pc_quad_paths(nav_view->data, nav_view->size);
    if (!terrain || !entities || !cells) return std::nullopt;
    std::map<std::uint32_t, Colmesh> meshes;
    for (const auto& entity : *entities)
        for (const auto key : entity.collision_meshes) {
            const auto* entry = find_entry(*directory, key, kColmeshKeyType);
            const auto* data = bytes->data();
            auto size = bytes->size();
            if (!entry) {
                entry = find_entry(arena_directory, key, kColmeshKeyType);
                data = arena.data();
                size = arena.size();
            }
            if (!entry) continue;
            const auto view = pcpack_payload_view(data, size, *entry);
            if (!view) continue;
            auto mesh = parse_colmesh(view->data, view->size);
            if (mesh) meshes.emplace(key, std::move(*mesh));
        }
    DistrictCollision out;
    out.cells = std::move(*cells);
    for (const auto& box : terrain->collision)
        if (world::scene_box_collides(box.flags)) out.solid.push_back(box);
    out.stats = world::append_static_collision(out.surface, terrain->collision, *entities,
        [&](std::uint32_t key) -> const Colmesh* {
            const auto found = meshes.find(key);
            return found == meshes.end() ? nullptr : &found->second;
        });
    return out;
}

bool inside_box(const PcTerrainBox& box, const world::Point& p, float margin) {
    for (const auto& axis : box.half_axes) {
        const float length2 = axis[0]*axis[0] + axis[1]*axis[1] + axis[2]*axis[2];
        if (length2 <= 1e-8f) return false;
        const float length = std::sqrt(length2);
        const float along = ((p[0]-box.center[0])*axis[0] + (p[1]-box.center[1])*axis[1] +
                             (p[2]-box.center[2])*axis[2]) / length;
        if (std::abs(along) > length - margin) return false;
    }
    return true;
}

world::Point cell_center(const PcQuadPathCell& cell) {
    world::Point center{};
    for (const auto& corner : cell.corners)
        for (std::size_t a = 0; a < 3; ++a) center[a] += corner[a] / 4;
    return center;
}

}  // namespace

// NATIVE: one borrowed view, two poses, then the same city alone.
OPENUSM_TEST(StaticCollision, race_pad_support_does_not_mutate_the_district) {
    using namespace openusm::world;
    Colmesh mesh;
    ColmeshLeaf leaf;
    // The wall's tiny positive cross.y disappears on translation.
    leaf.vertices = {{0,2,0},{0,2,4},{4,2,0},{0,-0.2f,-1e-7f},{4,-0.2f,0},{0,-0.2f,4}};
    leaf.triangles = {{0,1,2},{3,4,5},{0,2,3}};
    mesh.leaves.push_back(leaf);
    const std::array<Point,3> identity{{{1,0,0},{0,1,0},{0,0,1}}};
    const std::array<Point,3> turned{{{0,0,-1},{0,1,0},{1,0,0}}};
    std::vector<Triangle> district{{{{-1,0,-1},{-1,0,30},{30,0,-1}}}};
    CollisionGrid grid;
    grid.rebuild(district);
    VenomRacePad pad;
    pad.load(mesh);
    const CollisionSurface view{district,&grid,&pad.faces()};
    const Point first{4,13,5};
    CHECK_EQ(ground_height(view,first,-1).value_or(-99),0.0f);
    pad.place(41,{3,10,4},identity,{1,1,1});
    CHECK_EQ(pad.owner(),41u);
    CHECK_EQ(pad.faces().size(),std::size_t{1});
    CHECK_EQ(ground_height(view,first,-1).value_or(-99),12.0f);
    CHECK_EQ(ground_height(view,{4,10,5},-1).value_or(-99),0.0f);
    CHECK_FALSE(ground_height(view,{6,13,7},1));
    // Same ray through the physical triangle and through the city overlay.
    // Cameras and upward casts must never see a ceiling under the pad.
    CHECK(scene_contact(pad.faces(),{4,10,5},first));
    CHECK_FALSE(scene_contact(view,{4,10,5},first));
    CHECK_FALSE(scene_contact(view,first,{4,10,5}));
    CHECK(scene_contact(view,first,{4,-1,5}));
    CHECK_EQ(ground_height(CollisionSurface(district,nullptr,&pad.faces()),first,-1).value_or(-99),12.0f);
    WalkController walker;
    walker.position = first;
    for (int i = 0; i < 120; ++i) walker.step(view,{},false,1/120.0f);
    CHECK(walker.grounded);
    CHECK_EQ(walker.position[1],12.0f);
    pad.place(41,{23,10,4},turned,{1,2,2});
    CHECK_EQ(ground_height(view,first,-1).value_or(-99),0.0f);
    CHECK_EQ(ground_height(view,{28,16,3},1).value_or(-99),14.0f);
    walker.step(view,{},false,1/120.0f);
    CHECK_FALSE(walker.grounded);
    pad.clear();
    CHECK_FALSE(ground_height(view,{28,16,3},1));
    CHECK_EQ(pad.owner(),0u);
    CHECK_EQ(view.triangles().size(),std::size_t{1});
    pad.place(41,{3,10,4},identity,{1,1,1});
    pad.place(0,{3,10,4},identity,{1,1,1});
    CHECK(pad.faces().empty());
    pad.place(41,{3,10,4},identity,{1,0,1});
    CHECK(pad.faces().empty());
    pad.place(41,{3,10,4},identity,{1,1,1});
    pad.load(Colmesh{});
    CHECK(pad.faces().empty());
}

// VERIFIED: the PC type-4 reference and the authored type-24 face counts.
// GF 14, marker 10 is translated 32 m on Z by the PK translator.
OPENUSM_TEST(StaticCollisionCorpus, venom_race_moving_pad) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the PC packs");
    const auto bytes = fs::read_file(std::string(root)+"/VENOM_TRICK_RACE_RES.PCPACK");
    CHECK_OK(bytes,"VENOM_TRICK_RACE_RES");
    const auto directory = parse_pcpack_directory(bytes->data(),bytes->size());
    CHECK_OK(directory,"race resource directory");
    const auto payload = [&](std::uint32_t key,std::uint32_t kind) -> std::optional<PcPackPayloadView> {
        if (const auto* entry = find_entry(*directory,key,kind)) {
            const auto view = pcpack_payload_view(bytes->data(),bytes->size(),*entry);
            if (view) return *view;
        }
        return std::nullopt;
    };
    const auto actor = payload(retail_hash("fx_tmvenompad"),4);
    CHECK(actor && actor->size >= 0x978);
    std::uint32_t name = 0, type = 0;
    std::memcpy(&name,actor->data+0x970,sizeof(name));
    std::memcpy(&type,actor->data+0x974,sizeof(type));
    CHECK_EQ(name,retail_hash("fx_tmvenompad000"));
    CHECK_EQ(type,kColmeshKeyType);
    const auto blob = payload(name,type);
    CHECK(blob);
    const auto mesh = parse_colmesh(blob->data,blob->size);
    CHECK_OK(mesh,"fx_tmvenompad000 COLL");
    CHECK_EQ(mesh->triangle_count(),std::size_t{48});
    world::VenomRacePad pad;
    pad.load(*mesh);
    CHECK_EQ(pad.local_count(),std::size_t{12});
    const std::array<world::Point,3> identity{{{1,0,0},{0,1,0},{0,0,1}}};
    const world::Point first{205.473f,129.082f,-934.878f};
    const world::Point last{first[0],first[1],first[2]-32};
    const auto support = [&](const world::Point& p) {
        return world::ground_height(pad.faces(),{p[0],p[1]+3,p[2]},p[1]-1);
    };
    for (const auto& p : {first,last}) {
        pad.place(1,p,identity,{1,1,1});
        CHECK_EQ(pad.faces().size(),std::size_t{12});
        CHECK(std::abs(support(p).value_or(-99)-p[1]-2.10118f) < 0.001f);
        CHECK_FALSE(world::ground_height(pad.faces(),p,p[1]-1));
        CHECK_FALSE(support(p == first ? last : first));
    }
    pad.clear();
    CHECK_FALSE(support(last));
}

// The acceptance walk of U08: on several districts the walker follows the
// authored pedestrian cells (type 13). With the retail collision only, every
// step must stay outside the solid OBB leaves (no pass-through) and each walk
// between linked cells must arrive (no sticking). Counts are printed first.
OPENUSM_TEST(StaticCollisionCorpus, district_walks_follow_the_retail_collision) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the PC packs");
    const auto arena = fs::read_file(std::string(root) + "/CITY_ARENA.PCPACK");
    CHECK_OK(arena, "CITY_ARENA");
    const auto arena_directory = parse_pcpack_directory(arena->data(), arena->size());
    CHECK_OK(arena_directory, "CITY_ARENA directory");
    std::size_t total_walks = 0, total_open = 0, total_stuck = 0, total_arrived = 0, total_inside = 0;
    std::size_t total_supported = 0, total_cells = 0;
    for (const char* name : {"KG", "KH", "LG", "ME", "PH", "FL"}) {
        const auto district = load_district(root, name, *arena, *arena_directory);
        CHECK(district.has_value());
        std::size_t supported = 0, walks = 0, arrived = 0, inside = 0, steps = 0, open_walks = 0, stuck = 0;
        std::vector<std::optional<float>> floor(district->cells.size());
        for (std::size_t i = 0; i < district->cells.size(); ++i) {
            auto c = cell_center(district->cells[i]);
            floor[i] = world::ground_height(district->surface, {c[0], c[1] + 1.0f, c[2]}, c[1] - 2.0f);
            supported += floor[i].has_value();
        }
        // Up to 30 links between supported cells, in cell order.
        for (std::size_t i = 0; i < district->cells.size() && walks < 30; ++i) {
            if (!floor[i]) continue;
            for (const auto& edge : district->cells[i].neighbors)
                for (const auto j : edge) {
                    if (walks >= 30 || j <= i || !floor[j]) continue;
                    auto from = cell_center(district->cells[i]);
                    auto to = cell_center(district->cells[j]);
                    from[1] = *floor[i];
                    to[1] = *floor[j];
                    // A walk is "open" when the two cells are level and a
                    // body-wide corridor (centre and both sides, 0.3 m out:
                    // the walker radius is 0.28) is free of retail collision
                    // at knee and chest height; only an open walk may not
                    // stop. A centre line alone missed a pole beside it.
                    const auto raised = [](world::Point p, float dy) { p[1] += dy; return p; };
                    const float run = std::hypot(to[0] - from[0], to[2] - from[2]);
                    const world::Point side{run > 0 ? -(to[2] - from[2]) / run * 0.3f : 0.0f, 0,
                                            run > 0 ? (to[0] - from[0]) / run * 0.3f : 0.0f};
                    bool open = std::abs(to[1] - from[1]) < 0.1f;
                    for (const float lateral : {-1.0f, 0.0f, 1.0f})
                        for (const float height : {0.5f, 1.5f}) {
                            world::Point a = raised(from, height), b = raised(to, height);
                            for (int k = 0; k < 3; k += 2) {
                                a[static_cast<std::size_t>(k)] += side[static_cast<std::size_t>(k)] * lateral;
                                b[static_cast<std::size_t>(k)] += side[static_cast<std::size_t>(k)] * lateral;
                            }
                            open = open && world::line_clear(district->surface, a, b);
                        }
                    world::WalkController walker;
                    walker.position = from;
                    walker.grounded = true;
                    ++walks;
                    open_walks += open;
                    bool tunneled = false, reached = false;
                    // Frame budget: the straight distance at 2 m/s plus 5 s,
                    // so a long link is not counted as stuck for running out
                    // of time (the first FL "stuck" walks were 95 m links
                    // cut off at 10 s).
                    const float span = std::hypot(to[0] - from[0], to[2] - from[2]);
                    const int budget = 150 + static_cast<int>(span * 15.0f);
                    for (int frame = 0; frame < budget; ++frame) {
                        const world::Point delta{to[0] - walker.position[0], 0, to[2] - walker.position[2]};
                        const float distance = std::hypot(delta[0], delta[2]);
                        if (distance < 0.3f) {
                            ++arrived;
                            reached = true;
                            break;
                        }
                        walker.step(district->surface, {delta[0] / distance, 0, delta[2] / distance}, false,
                                    1.0f / 30.0f);
                        ++steps;
                        const world::Point body{walker.position[0], walker.position[1] + 0.9f, walker.position[2]};
                        for (const auto& box : district->solid)
                            if (inside_box(box, body, 0.05f)) tunneled = true;
                    }
                    inside += tunneled;
                    if (open && !reached) {
                        ++stuck;
                        std::printf("U08_STUCK district=%s from=%.2f,%.2f,%.2f to=%.2f,%.2f,%.2f at=%.2f,%.2f,%.2f "
                                    "clear_0.25=%d clear_0.05=%d\n", name, static_cast<double>(from[0]),
                                    static_cast<double>(from[1]), static_cast<double>(from[2]),
                                    static_cast<double>(to[0]), static_cast<double>(to[1]),
                                    static_cast<double>(to[2]), static_cast<double>(walker.position[0]),
                                    static_cast<double>(walker.position[1]), static_cast<double>(walker.position[2]),
                                    world::line_clear(district->surface, raised(from, 0.25f), raised(to, 0.25f)),
                                    world::line_clear(district->surface, raised(from, 0.05f), raised(to, 0.05f)));
                    }
                }
        }
        std::printf("U08_WALK district=%s boxes=%zu rejected=%zu mesh_entities=%zu mesh_instances=%zu "
                    "mesh_triangles=%zu unplaced=%zu cells=%zu supported=%zu walks=%zu open=%zu arrived=%zu "
                    "stuck_open=%zu inside_solid=%zu steps=%zu\n",
                    name, district->stats.boxes, district->stats.rejected_boxes, district->stats.mesh_entities,
                    district->stats.mesh_instances, district->stats.mesh_triangles,
                    district->stats.unplaced_entities, district->cells.size(), supported, walks, open_walks, arrived,
                    stuck, inside, steps);
        CHECK(district->stats.boxes > 0);  // positive control: collision was built
        CHECK(walks > 0);                   // positive control: the walk ran
        total_walks += walks;
        total_open += open_walks;
        total_stuck += stuck;
        total_arrived += arrived;
        total_inside += inside;
        total_supported += supported;
        total_cells += district->cells.size();
    }
    std::printf("U08_WALK total cells=%zu supported=%zu walks=%zu open=%zu arrived=%zu stuck_open=%zu "
                "inside_solid=%zu\n", total_cells, total_supported, total_walks, total_open, total_arrived,
                total_stuck, total_inside);
    CHECK(total_open > 0);  // positive control for the sticking check
    CHECK_EQ(total_inside, std::size_t{0});
    CHECK_EQ(total_stuck, std::size_t{0});
}

// 0x5620D7: a segment that starts inside a box passes over it.
OPENUSM_TEST(StaticCollision, a_segment_from_inside_a_box_leaves_it) {
    PcTerrainBox wall;
    wall.center = {0, 0, 1};
    wall.half_axes = {{{5, 0, 0}, {0, 5, 0}, {0, 0, 1}}};
    const std::vector<PcTerrainBox> boxes{wall};
    CHECK_TRUE(openusm::world::leaves_box(boxes, {0, 0, 0.3f}, {0, 0, 0}));      // out through the face z = 0
    CHECK_FALSE(openusm::world::leaves_box(boxes, {0, 0, -0.3f}, {0, 0, 0}));    // into it
    CHECK_FALSE(openusm::world::leaves_box(boxes, {0, 0, 0.3f}, {0, 0, 0.1f}));  // a hit on something inside
    auto open = boxes;
    open[0].flags = 0x100;
    CHECK_FALSE(openusm::world::leaves_box(open, {0, 0, 0.3f}, {0, 0, 0}));
}

// 0x68A9D0: bit 0x40 of a leaf, lamp posts and railings mostly.
OPENUSM_TEST(StaticCollision, some_leaves_cannot_be_crawled) {
    PcTerrainBox post;
    post.center = {0, 2, 0};
    post.half_axes = {{{0.1f, 0, 0}, {0, 2, 0}, {0, 0, 0.1f}}};
    post.flags = 0x40;
    std::vector<PcTerrainBox> boxes{post};
    CHECK_TRUE(openusm::world::noncrawlable_at(boxes, {0.1f, 2, 0}));
    CHECK_FALSE(openusm::world::noncrawlable_at(boxes, {0.3f, 2, 0}));
    boxes[0].flags = 0x140;  // no query meets this one
    CHECK_FALSE(openusm::world::noncrawlable_at(boxes, {0.1f, 2, 0}));
    boxes[0].flags = 0;
    CHECK_FALSE(openusm::world::noncrawlable_at(boxes, {0.1f, 2, 0}));
    boxes.push_back(post);  // flush with a wall
    CHECK_FALSE(openusm::world::noncrawlable_at(boxes, {0.1f, 2, 0}));
}

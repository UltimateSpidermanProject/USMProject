// format/entity_geometry (actor un_mash 0x4FBE96..0x4FBF48) and the victim
// volume of the hit test 0x4685B0. The synthetic cases test the software; the
// corpus case (OPENUSM_CORPUS) reads every ENTITY row.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/colmesh.h"
#include "format/entity_geometry.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "test_harness.h"
#include "world/combat_hits.h"
#include "world/venom_roof.h"

using namespace openusm::format;
namespace cb = openusm::world::combat;

namespace {
std::vector<std::uint8_t> entity(std::uint32_t flags, std::vector<std::uint32_t> words) {
    std::vector<std::uint32_t> all{0, 0x40000000u | flags, 0, 0};
    all.insert(all.end(), words.begin(), words.end());
    std::vector<std::uint8_t> bytes(all.size() * 4);
    std::memcpy(bytes.data(), all.data(), bytes.size());
    return bytes;
}
}  // namespace

OPENUSM_TEST(EntityGeometry, header_flags_pick_the_shape) {
    const auto capsule = entity(0x1B, {0xAABBCCDD, 24});
    const auto mesh = entity(0x1C, {7, 0xAABBCCDD, 24, 0x11223344, 24});
    const auto none = entity(0x08, {0xAABBCCDD, 24});
    const auto a = parse_entity_geometry(capsule.data(), capsule.size());
    const auto b = parse_entity_geometry(mesh.data(), mesh.size());
    const auto c = parse_entity_geometry(none.data(), none.size());
    CHECK_TRUE(a && a->kind == EntityGeometry::Kind::Capsule);
    CHECK_TRUE(b && b->kind == EntityGeometry::Kind::Mesh && b->mesh_hash == 0xAABBCCDDu && b->mesh_keys == 2);
    CHECK_TRUE(c && c->kind == EntityGeometry::Kind::None);
    const auto keyless = entity(0x04, {1, 2, 3});
    CHECK_FALSE(static_cast<bool>(parse_entity_geometry(keyless.data(), keyless.size())));
    CHECK_FALSE(static_cast<bool>(parse_entity_geometry(none.data(), 8)));
}

OPENUSM_TEST(EntityGeometry, victim_volume_follows_the_three_cases) {
    const cb::Vec3 at{1, 2, 3}, center{1, 4, 3};
    const auto capsule = cb::victim_volume(cb::VictimShape::Capsule, at, 1.2f, center, 9);
    CHECK_TRUE(capsule.center == at && capsule.radius > 0.599f && capsule.radius < 0.601f);
    const auto mesh = cb::victim_volume(cb::VictimShape::Mesh, at, 1.2f, center, 9);
    CHECK_TRUE(mesh.center == at && mesh.radius == 9.0f);
    const auto visual = cb::victim_volume(cb::VictimShape::Visual, at, 1.2f, center, 9);
    CHECK_TRUE(visual.center == center && visual.radius == 1.2f);
}

OPENUSM_TEST(EntityGeometry, corpus_props_and_characters) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root) { std::printf("    SKIP_AT: OPENUSM_CORPUS not set\n"); return; }
    std::size_t entities = 0, capsules = 0, meshes = 0, none = 0, errors = 0;
    bool device = false, beetle = false, dam = false;
    for (const auto& file : std::filesystem::directory_iterator(root)) {
        if (file.path().extension() != ".PCPACK") continue;
        const auto bytes = openusm::fs::read_file(file.path().string().c_str());
        if (!bytes) continue;
        const auto dir = parse_pcpack_directory(bytes->data(), bytes->size());
        if (!dir) continue;
        const auto view_of = [&](std::uint32_t hash, std::uint32_t type) {
            for (const auto& row : dir->generic_entries)
                if (row.key_type == type && row.name_hash == hash && row.payload_size)
                    if (const auto view = pcpack_payload_view(bytes->data(), bytes->size(), row)) return *view;
            return PcPackPayloadView{};
        };
        for (const auto& row : dir->generic_entries) {
            if (row.key_type != 4 || !row.payload_size) continue;
            const auto view = pcpack_payload_view(bytes->data(), bytes->size(), row);
            if (!view) continue;
            ++entities;
            const auto g = parse_entity_geometry(view->data, view->size);
            if (!g) { ++errors; continue; }
            capsules += g->kind == EntityGeometry::Kind::Capsule;
            meshes += g->kind == EntityGeometry::Kind::Mesh;
            none += g->kind == EntityGeometry::Kind::None;
            if (file.path().stem() == "PK_V10_BEETLE" && row.name_hash == openusm::retail_hash("BEETLE_DEVICE")) {
                const auto coll = view_of(g->mesh_hash, kColmeshKeyType);
                const auto mesh = parse_colmesh(coll.data, coll.size);
                CHECK_TRUE(g->kind == EntityGeometry::Kind::Mesh && g->mesh_keys == 1 && mesh);
                if (mesh) CHECK_TRUE(mesh->nodes.front().radius > 0.1332f && mesh->nodes.front().radius < 0.1334f);
                device = true;
            }
            if (file.path().stem() == "PK_V10_BEETLE" && row.name_hash == openusm::retail_hash("beetle"))
                beetle = g->kind == EntityGeometry::Kind::Capsule;
            if (row.name_hash == openusm::retail_hash("KF_EMBASSY_DAM")) dam = g->kind == EntityGeometry::Kind::None;
        }
    }
    std::printf("ENTITY_GEOMETRY entities=%zu capsule=%zu mesh=%zu none=%zu errors=%zu\n", entities, capsules, meshes, none, errors);
    CHECK_TRUE(entities > 2000 && capsules > 0 && meshes > 0 && none > 0);
    CHECK_EQ(errors, std::size_t{0});
    CHECK_TRUE(device && beetle && dam);
}

// S13: Trask's helicopter is struck by its hull, not by its blades (24.9 m
// across), or Venom's place beside it (0x6FB8B0) cannot be reached.
OPENUSM_TEST(EntityGeometry, corpus_the_hull_of_trasks_helicopter_leaves_venom_his_place) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root) { std::printf("    SKIP_AT: OPENUSM_CORPUS not set\n"); return; }
    const auto file = std::string(root) + "/PK_S13_FINAL_BATTLE.PCPACK";
    const auto bytes = openusm::fs::read_file(file.c_str());
    CHECK_TRUE(static_cast<bool>(bytes));
    if (!bytes) return;
    const auto dir = parse_pcpack_directory(bytes->data(), bytes->size());
    CHECK_TRUE(static_cast<bool>(dir));
    if (!dir) return;
    std::size_t found = 0;
    for (const auto& row : dir->generic_entries) {
        if (row.key_type != kColmeshKeyType || row.name_hash != openusm::retail_hash("vcl_traskcopter000") || !row.payload_size) continue;
        const auto view = pcpack_payload_view(bytes->data(), bytes->size(), row);
        CHECK_TRUE(static_cast<bool>(view));
        if (!view) continue;
        const auto mesh = parse_colmesh(view->data, view->size);
        CHECK_TRUE(static_cast<bool>(mesh));
        if (!mesh) continue;
        ++found;
        std::array<float, 3> half{};
        for (const auto& leaf : mesh->leaves)
            for (const auto& at : leaf.vertices)
                for (std::size_t k = 0; k < 3; ++k) half[k] = std::max(half[k], std::abs(at[k]));
        CHECK_TRUE(half[0] > 2.0f && half[0] < 2.2f);
        CHECK_TRUE(half[2] > 10.0f && half[2] < 10.5f);
        openusm::world::ai::RoofSenses in;  // at the origin, its axes x and z
        const auto place = openusm::world::ai::VenomRoof::copter_place(in, {});
        CHECK_TRUE(std::abs(place[0]) > half[0] + 0.26f);  // his body's radius
    }
    CHECK_EQ(found, std::size_t{1});
}

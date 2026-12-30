// Tests for engine/format/conglomerate_nodes and engine/world/vehicle_appearance.
//
// Synthetic cases test the software (scripted rand values, hand-built
// records), never the format. The corpus case (OPENUSM_CORPUS) walks every
// ENTITY row of every pack and binds its drawn children to its mesh file.

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/conglomerate_nodes.h"
#include "format/entity_variant.h"
#include "format/pcmesh.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "render/city_lamps.h"
#include "test_harness.h"
#include "world/vehicle_appearance.h"

using namespace openusm::format;
using namespace openusm::world;
using openusm::retail_hash;

namespace {

// Returns the scripted values in order; counts how many were drawn.
struct Script {
    std::vector<std::uint32_t> values;
    std::size_t drawn = 0;
    RandDraw draw() {
        return [this] { return drawn < values.size() ? values[drawn++] : 0u; };
    }
};

void put32(std::vector<std::uint8_t>& b, std::size_t at, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) b[at + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(v >> (8 * i));
}

void node(std::vector<std::uint8_t>& b, std::size_t at, std::uint32_t flags, std::uint32_t hash,
          std::uint16_t bone) {
    if (b.size() < at + 0x70) b.resize(at + 0x70, 0xCD);
    put32(b, at, kMashVtablePlaceholder);
    put32(b, at + 4, flags);
    put32(b, at + 8, kConglomNodeTag);
    put32(b, at + 0x0C, 0);
    put32(b, at + 0x10, hash);
    put32(b, at + 0x14, 0);
    b[at + 0x42] = static_cast<std::uint8_t>(bone & 0xFF);
    b[at + 0x43] = static_cast<std::uint8_t>(bone >> 8);
}

}  // namespace

OPENUSM_TEST(ConglomerateNodes, parses_tags_and_orders_drawn_children_by_bone) {
    std::vector<std::uint8_t> b(0x10, 0);
    node(b, 0x10, 0xC330, 0xAAAA0001u, 9);   // drawn
    node(b, 0x80, 0x8000, 0xAAAA0002u, 3);   // locator: not drawn
    node(b, 0xF0, 0x8300, 0xAAAA0003u, 2);   // drawn
    node(b, 0x160, 0xC130, 0xAAAA0004u, 1);  // skin bone: 0x100 without 0x200
    auto bad = b;
    put32(bad, 0x10 + 8, 0xD0001140u);       // the unaccepted +0x08 form
    const auto nodes = parse_conglomerate_nodes(b.data(), b.size());
    CHECK_EQ(nodes.size(), 4u);
    CHECK_EQ(parse_conglomerate_nodes(bad.data(), bad.size()).size(), 3u);
    const auto drawn = conglomerate_mesh_nodes(nodes);
    CHECK_OK(drawn, "drawn nodes");
    CHECK_EQ(drawn->size(), 2u);
    CHECK_EQ((*drawn)[0].name_hash, 0xAAAA0003u);
    CHECK_EQ((*drawn)[1].bone, 9u);
    // Negative control: a zero name is not a record.
    put32(b, 0x10 + 0x10, 0);
    CHECK_EQ(parse_conglomerate_nodes(b.data(), b.size()).size(), 3u);
}

OPENUSM_TEST(ConglomerateNodes, refuses_duplicate_bones_and_count_mismatch) {
    std::vector<std::uint8_t> b;
    node(b, 0, 0xC330, 1, 4);
    node(b, 0x70, 0xC330, 2, 4);
    CHECK_ERR(conglomerate_mesh_nodes(parse_conglomerate_nodes(b.data(), b.size())),
              openusm::Error::ValidationFailed, "duplicate bone");
    const Pcmesh empty;
    const std::vector<ConglomerateNode> none;
    const auto ok = bind_conglomerate_meshes(none, empty);
    CHECK_OK(ok, "empty binds empty");
    const std::vector<ConglomerateNode> one{{0, 0xC330, 1, 2}};
    CHECK_ERR(bind_conglomerate_meshes(one, empty), openusm::Error::ValidationFailed, "count");
}

// 0x6C41B4: int(taken)*4/(int(whole)+1), at most 3 (0x6C1330).
OPENUSM_TEST(VehicleAppearance, damage_level_follows_the_hit_points_lost) {
    CHECK_EQ(vehicle_damage_level(0, 50), 0u);
    CHECK_EQ(vehicle_damage_level(12.9f, 50), 0u);  // 48/51
    CHECK_EQ(vehicle_damage_level(13, 50), 1u);
    CHECK_EQ(vehicle_damage_level(26, 50), 2u);
    CHECK_EQ(vehicle_damage_level(50, 50), 3u);
    CHECK_EQ(vehicle_damage_level(500, 50), 3u);
}

OPENUSM_TEST(VehicleAppearance, damage_and_ifl_words_follow_the_retail_bits) {
    CHECK_EQ(vehicle_damage_word(0xFFFF, 0), 0xFFFFu);
    CHECK_EQ(vehicle_damage_word(0xFFFF, 1), 0xBFFFu);
    CHECK_EQ(vehicle_damage_word(0x0005, 3), 0x0005u);
    CHECK_EQ(vehicle_damage_word(0x0005, 7), 0x0005u);  // level & 3
    CHECK_EQ(damage_render_param(0xC000), 0u);
    CHECK_EQ(damage_render_param(0x8000), 1u);
    CHECK_EQ(damage_render_param(0x0000), 3u);
    CHECK_EQ(ifl_lock_word(0xFFFF, 0), 0xC000u);
    CHECK_EQ(ifl_lock_word(0x4123, 7), 0x4007u);
    CHECK_EQ(ifl_unlock_word(0x8000), 0xBFFFu);
    // Damage 0 shows grunge frame 0 (vcl_damage_00, fully transparent).
    CHECK_EQ(grunge_damage_frame(vehicle_damage_word(0x3FFF, 0), 4), 0u);
    CHECK_EQ(grunge_damage_frame(vehicle_damage_word(0x3FFF, 2), 4), 2u);
    CHECK_EQ(grunge_damage_frame(vehicle_damage_word(0x3FFF, 3), 2), 1u);
    CHECK_EQ(grunge_damage_frame(0, 0), 0u);
}

OPENUSM_TEST(CityLamps, painted_pavement_and_pole_feet_are_not_emitters) {
    using openusm::render::city_lamps::receiver;
    CHECK_TRUE(receiver("streetlamp_cone.ifl_grnd"));
    CHECK_TRUE(receiver("streetlamp_cone.ifl_zbias"));
    CHECK_TRUE(!receiver("streetlamp_cone.ifl"));
    CHECK_TRUE(!receiver("streetlamp_cone_add_lampb"));
}

OPENUSM_TEST(CityLamps, sloped_lens_source_sits_on_the_glass) {
    openusm::render::city_lamps::Lens lens;
    CHECK_EQ(lens.center_or({1, 2, 3})[2], 3.0f);
    lens.add({1, 0, 3}, {2, 0, 3}, {2, 1, 2});
    lens.add({1, 0, 3}, {1, 1, 2}, {2, 1, 2});
    lens.add({2, 0, 3}, {2, 0, 1}, {2, 1, 2});  // edge, no frontal area
    const auto at = lens.center_or({});
    CHECK_EQ(at[0], 1.5f);
    CHECK_EQ(at[1], 0.5f);
    CHECK_EQ(at[2], 2.5f);
}

OPENUSM_TEST(CityLamps, traffic_lamps_fade_with_the_body) {
    using openusm::render::city_lamps::vehicle_strength;
    CHECK_EQ(vehicle_strength(1, 25, 0), 0.0f);
    CHECK_EQ(vehicle_strength(1, 25, 0.5f), 0.5f);
    CHECK_EQ(vehicle_strength(1, 95, 0), 0.0f);
    CHECK_EQ(vehicle_strength(1, 95, 1), 0.5f);
    CHECK_EQ(vehicle_strength(1, 110, 1), 0.0f);
    CHECK_EQ(vehicle_strength(0, 25, 1), 0.0f);
}

OPENUSM_TEST(CityLamps, headlights_follow_yaw_script_axes_and_tumble_pivot) {
    namespace lamps = openusm::render::city_lamps;
    constexpr float quarter = 1.570796327f;
    const lamps::Vec origin{10, 2, 30}, centre{0, 1, 0.5f};
    const auto near = [](const lamps::Vec& p, const lamps::Vec& q) {
        return std::hypot(p[0]-q[0], p[1]-q[1], p[2]-q[2]) < 1e-4f;
    };
    const lamps::VehiclePose driving(origin, quarter, std::nullopt, 1, 0, centre);
    CHECK_TRUE(near(driving.point(1, 1, 2), {12, 3, 29}));
    CHECK_TRUE(near(driving.forward, {1, 0, 0}));
    const lamps::Axes upside_down{{{-1, 0, 0}, {0, -1, 0}, {0, 0, 1}}};
    const lamps::VehiclePose scripted(origin, quarter, upside_down, 1, 0, centre);
    CHECK_TRUE(near(scripted.point(1, 1, 2), {9, 2, 32}));
    CHECK_TRUE(near(scripted.up, {0, -1, 0}));
    const lamps::VehiclePose thrown(origin, 0, std::nullopt, 1, quarter, centre);
    CHECK_TRUE(near(thrown.point(1, 1, 2), {11, 1.5f, 30.5f}));
    CHECK_TRUE(near(thrown.forward, {0, -1, 0}));
}

OPENUSM_TEST(VehicleAppearance, weighted_type_pick_matches_the_float_walk) {
    const std::vector<float> w(kTrafficTypeWeights.begin(), kTrafficTypeWeights.end());
    Script s{{0, 8191, 8192, 32766, 32767}};
    const auto rand = s.draw();
    CHECK_EQ(pick_traffic_vehicle_type(w, rand), kTrafficTypeCheckerCab);
    CHECK_EQ(pick_traffic_vehicle_type(w, rand), kTrafficTypeCheckerCab);  // r = 0.99997
    CHECK_EQ(pick_traffic_vehicle_type(w, rand), kTrafficTypeModcar);      // r = 1.00009
    CHECK_EQ(pick_traffic_vehicle_type(w, rand), kTrafficTypeModcar);
    // [0x87E690] as a float (3.0518509447574615e-05) is just below 1/32767,
    // so even rand 32767 gives r = 3.99999999 < 4: the last slot, not a
    // fall-through.
    CHECK_EQ(pick_traffic_vehicle_type(w, rand), kTrafficTypeModcar);
    CHECK_EQ(pick_traffic_vehicle_type({0.0f, 0.0f}, rand), 0u);
}

OPENUSM_TEST(VehicleAppearance, modcar_draws_colour_front_rear_and_shows_one_group_each) {
    Script s{{0x7FFF, 0, 0x7FFF}};
    const auto a = traffic_vehicle_appearance(kBodyModcar, s.draw());
    CHECK_EQ(s.drawn, 3u);
    CHECK_EQ(a.color_index, 12u);
    CHECK_EQ(a.front, 0);
    CHECK_EQ(a.rear, 2);
    CHECK_EQ(vehicle_front_group(kBodyModcar, a.front), 0);
    CHECK_EQ(vehicle_rear_group(kBodyModcar, a.rear), 2);
    CHECK_TRUE(a.calls.front().kind == VehiclePartCall::Kind::kHide);
    CHECK_TRUE(a.calls.front().name == "POLICE_GEAR");
    // 1 hide + 18 front + 6 rear + BODY tint, unlock, damage.
    CHECK_EQ(a.calls.size(), 1u + 18u + 6u + 3u);
    CHECK_TRUE(a.calls[1].name == "N1_D");
    CHECK_TRUE(a.calls[6].name == "N1");
    CHECK_TRUE(a.calls[7].name == "N2_D");
    CHECK_TRUE(a.calls[13].name == "N5_D");
    const auto colour = kCarColors[12];
    CHECK_EQ(vehicle_node_state(a, "N1").color, colour);
    CHECK_EQ(vehicle_node_state(a, "N1_P").color, colour);
    CHECK_EQ(vehicle_node_state(a, "N1_D_WINDOW_NOTINT").color, kCarColors[0]);
    CHECK_EQ(vehicle_node_state(a, "N1_XTRAS_NOTINT").color, kCarColors[0]);
    CHECK_TRUE(vehicle_node_state(a, "N1_XTRAS_NOTINT").visible);
    CHECK_FALSE(vehicle_node_state(a, "N2").visible);
    CHECK_FALSE(vehicle_node_state(a, "N5_P").visible);
    CHECK_TRUE(vehicle_node_state(a, "T3").visible);
    CHECK_EQ(vehicle_node_state(a, "T3").color, colour);
    CHECK_EQ(vehicle_node_state(a, "T3_XTRAS_NOTINT").color, kCarColors[0]);
    CHECK_FALSE(vehicle_node_state(a, "T1").visible);
    CHECK_FALSE(vehicle_node_state(a, "POLICE_GEAR").visible);
    const auto body = vehicle_node_state(a, "BODY");
    CHECK_EQ(body.color, kCarColors[0]);
    CHECK_FALSE(body.ifl_frame.has_value());
    CHECK_TRUE(vehicle_node_state(a, "N1").ifl_frame == std::optional<std::uint16_t>{0});
    CHECK_EQ(vehicle_node_state(a, "N1").damage_level, 0u);
}

OPENUSM_TEST(VehicleAppearance, taxi_draws_nothing_and_unlocks_body_and_cones) {
    Script s{{1, 2, 3}};
    const auto a = traffic_vehicle_appearance(kBodyTaxi, s.draw());
    CHECK_EQ(s.drawn, 0u);
    CHECK_EQ(a.front, -1);
    CHECK_FALSE(vehicle_node_state(a, "BODY").ifl_frame.has_value());
    CHECK_FALSE(vehicle_node_state(a, "TAXI_LIGHTCONES").ifl_frame.has_value());
    CHECK_TRUE(vehicle_node_state(a, "DF").visible);
    CHECK_EQ(vehicle_node_state(a, "BODY").color, kCarColors[0]);
}

OPENUSM_TEST(VehicleAppearance, type3_uses_pair_rows_and_keeps_the_n5_quirk) {
    Script s{{0, 0x7FFF, 0x5555}};
    const auto a = traffic_vehicle_appearance(kBodyType3, s.draw());
    CHECK_EQ(a.front, 2);
    CHECK_EQ(a.rear, 1);
    CHECK_EQ(vehicle_front_group(kBodyType3, 2), 4);
    CHECK_EQ(vehicle_rear_group(kBodyType3, 1), 3);
    CHECK_TRUE(vehicle_node_state(a, "N5").visible);
    CHECK_TRUE(a.calls[0].name == "N3_XTRAS_NOTINT");  // 0x96CB54 holds N3's hash
    CHECK_TRUE(vehicle_node_state(a, "T4").visible);
    CHECK_FALSE(vehicle_node_state(a, "T2").visible);
    CHECK_TRUE(vehicle_node_state(a, "POLICE_GEAR").visible);  // only type 1 hides it
    CHECK_TRUE(vehicle_node_state(a, "BODY").ifl_frame.has_value());
}

OPENUSM_TEST(VehicleAppearanceCorpus, drawn_children_bind_to_the_non_lod_meshes) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for conglomerate evidence");
    const auto files = openusm::fs::list_directory(root);
    CHECK_OK(files, "corpus directory");
    std::size_t packs = 0, entities = 0, with_nodes = 0, with_drawn = 0, no_mesh_file = 0;
    std::size_t named = 0, reordered = 0, bound = 0, mismatched = 0, nodes_total = 0, drawn_total = 0;
    bool wreck_seen = false, modcar_seen = false, cab_seen = false, debris_bound = false;
    for (const auto& f : *files) {
        if (f.is_directory || openusm::fs::extension_of(f.path) != ".PCPACK") continue;
        const auto bytes = openusm::fs::read_file(f.path);
        if (!bytes) continue;
        const auto dir = parse_pcpack_directory(bytes->data(), bytes->size());
        if (!dir) continue;
        ++packs;
        const bool arena = f.path.find("CITY_ARENA.PCPACK") != std::string::npos;
        for (const auto& row : dir->generic_entries) {
            if (row.key_type != kEntityKeyType || !row.payload_size) continue;
            const auto view = pcpack_payload_view(bytes->data(), bytes->size(), row);
            if (!view) continue;
            ++entities;
            const auto nodes = parse_conglomerate_nodes(view->data, view->size);
            if (nodes.empty()) continue;
            ++with_nodes;
            nodes_total += nodes.size();
            const auto drawn = conglomerate_mesh_nodes(nodes);
            CHECK_OK(drawn, "drawn nodes");
            if (drawn->empty()) continue;
            ++with_drawn;
            drawn_total += drawn->size();
            std::optional<Pcmesh> mesh;
            for (const auto& tl : dir->tl_entries) {
                if (tl.tl_type != 2 || tl.name_hash != row.name_hash || !tl.payload_size) continue;
                const auto mv = pcpack_payload_view(bytes->data(), bytes->size(), tl);
                if (!mv) continue;
                auto parsed = parse_pcmesh(mv->data, mv->size);
                if (parsed) mesh = std::move(*parsed);
            }
            if (!mesh) {
                ++no_mesh_file;
                continue;
            }
            const auto meshes = bind_conglomerate_meshes(*drawn, *mesh);
            if (!meshes) {
                ++mismatched;
                std::printf("CONGLOM_MISMATCH pack=%s entity=0x%08X drawn=%zu meshes=%zu\n",
                            f.path.c_str(), row.name_hash, drawn->size(), mesh->meshes.size());
                continue;
            }
            ++bound;
            {
                const bool all = std::all_of(drawn->begin(), drawn->end(), [](const auto& n) { return n.mesh_hash != 0; });
                auto plain = *drawn;
                for (auto& n : plain) n.mesh_hash = 0;
                const auto order = bind_conglomerate_meshes(plain, *mesh);
                named += all;
                reordered += all && (!order || *order != *meshes);
            }
            if (row.name_hash == retail_hash("vcl_tam_carwreck")) {
                // The mesh file's order gives this one's wheels its doors.
                wreck_seen = true;
                for (std::size_t i = 0; i < drawn->size(); ++i)
                    for (const char* wheel : {"DF", "PF", "DR", "PR"})
                        if ((*drawn)[i].name_hash == retail_hash(wheel))
                            CHECK_TRUE(mesh->meshes[(*meshes)[i]].sections.front().material_name.text().find("tire") != std::string_view::npos);
            }
            if (row.name_hash == retail_hash("FX_HJDEBRIS")) {
                // The six nodes include the unrendered synthetic root.
                CHECK_EQ(nodes.size(), 6u);
                CHECK_EQ(meshes->size(), 5u);
                debris_bound = true;
            }
            if (!arena) continue;
            std::map<std::uint32_t, std::size_t> index;
            for (std::size_t i = 0; i < drawn->size(); ++i) index[(*drawn)[i].name_hash] = (*meshes)[i];
            const auto has_material = [&](std::uint32_t name, const char* material) {
                const auto found = index.find(name);
                if (found == index.end()) return false;
                for (const auto& section : mesh->meshes[found->second].sections)
                    if (section.material_name.text() == material) return true;
                return false;
            };
            if (row.name_hash == retail_hash("vcl_modcar")) {
                modcar_seen = true;
                CHECK_EQ(drawn->size(), 30u);
                CHECK_EQ(index[retail_hash("BODY")], 0u);
                CHECK_EQ(index[retail_hash("N1")], 1u);
                CHECK_EQ(index[retail_hash("N1_XTRAS_NOTINT")], 6u);
                CHECK_EQ(index[retail_hash("N5_XTRAS_NOTINT")], 18u);
                CHECK_EQ(index[retail_hash("T1")], 19u);
                CHECK_EQ(index[retail_hash("T3_XTRAS_NOTINT")], 24u);
                CHECK_EQ(index[retail_hash("POLICE_GEAR")], 25u);
                // Content cross-check: door decals on the doors, gear on the gear.
                CHECK_TRUE(has_material(retail_hash("POLICE_GEAR"), "policegear"));
                CHECK_TRUE(has_material(retail_hash("N1_D"), "modcar_vcl_mission_car_2"));
                CHECK_TRUE(has_material(retail_hash("N1_P"), "modcar_vcl_mission_car_2"));
                CHECK_TRUE(has_material(retail_hash("N1_D_WINDOW_NOTINT"), "mod_car_glass"));
                CHECK_TRUE(has_material(retail_hash("DF"), "mod_car_tire"));
            }
            if (row.name_hash == retail_hash("vcl_checkercab")) {
                cab_seen = true;
                CHECK_EQ(drawn->size(), 6u);
                CHECK_EQ(index[retail_hash("BODY")], 0u);
                CHECK_EQ(index[retail_hash("TAXI_LIGHTCONES")], 5u);
                CHECK_TRUE(has_material(retail_hash("TAXI_LIGHTCONES"), "streetlamp_cone_taxi"));
                CHECK_TRUE(has_material(retail_hash("BODY"), "taxi_body_damage"));
            }
        }
    }
    std::printf("CONGLOM_NODES packs=%zu entities=%zu with_nodes=%zu nodes=%zu with_drawn=%zu drawn=%zu "
                "bound=%zu named=%zu reordered=%zu mismatched=%zu fx_hjdebris_bound=%d no_mesh_file=%zu\n",
                packs, entities, with_nodes, nodes_total, with_drawn, drawn_total, bound, named, reordered, mismatched,
                debris_bound,no_mesh_file);
    // Positive control first: the walk must have found and bound real cars.
    CHECK_TRUE(modcar_seen);
    CHECK_TRUE(cab_seen);
    CHECK_TRUE(bound > 100u);
    CHECK_EQ(mismatched, 0u);
    CHECK_EQ(named, bound);
    CHECK_TRUE(reordered > 0u);
    CHECK_TRUE(wreck_seen);
    CHECK_TRUE(debris_bound);
}

// 0x6C4240: a blow from the hood dents the front, one from the roof the rear;
// everything else (0x6C41B4) both.
OPENUSM_TEST(VehicleAppearance, a_fight_on_a_car_dents_the_end_he_stands_on) {
    openusm::world::VehicleDents dents;
    dents.take(2, 0);
    const auto of = [&](const char* child, bool split) { return openusm::world::vehicle_part_dent(dents, split, openusm::retail_hash(child)); };
    CHECK_EQ(of("N2_D", true), 2u);
    CHECK_EQ(of("T2", true), 0u);
    CHECK_EQ(of("BODY", true), 0u);
    CHECK_EQ(of("BODY", false), 0u);  // a car in one piece shows the rear's (0x6C16DF)
    dents.take(3, 1);
    CHECK_EQ(of("N2_D", true), 2u);
    CHECK_EQ(of("T2_XTRAS_NOTINT", true), 3u);
    CHECK_EQ(of("BODY", false), 3u);
    dents.take(1, std::nullopt);
    CHECK_TRUE(dents.front == 1 && dents.rear == 1);
    CHECK_TRUE(openusm::world::vehicle_part_is_split(openusm::retail_hash("T1")));
    CHECK_FALSE(openusm::world::vehicle_part_is_split(openusm::retail_hash("BODY")));
}

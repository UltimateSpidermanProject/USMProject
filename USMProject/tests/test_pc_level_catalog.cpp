#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <string_view>

#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/pc_level_catalog.h"
#include "format/pc_scene.h"
#include "format/pc_script.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "resource/directory_index.h"
#include "test_harness.h"
#include "world/walk_controller.h"

OPENUSM_TEST(PcLevelCatalogCorpus, startup_catalog_and_city_scene_resources) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the PC startup catalog");
    using namespace openusm;
    using namespace openusm::format;
    const auto game = fs::read_file(std::string(root) + "/GAME.PCPACK");
    CHECK_OK(game, "startup pack");
    const auto levels = read_pc_level_catalog(game->data(), game->size());
    CHECK_OK(levels, "generic level descriptor");
    constexpr std::array<std::string_view, 10> names{{
        "AI_ARENA", "BLANK_ARENA", "CHARACTERA_ARENA", "CHARACTERB_ARENA", "CITY_ARENA",
        "COMBATA_ARENA", "COMBATB_ARENA", "MOCKUPJ_ARENA", "SHADER_ARENA", "TRAFFIC_ARENA"}};
    CHECK_EQ(levels->size(), names.size());
    for (std::size_t i = 0; i < names.size(); ++i)
        CHECK_EQ(std::string_view((*levels)[i].name), names[i]);
    const auto& city = (*levels)[4];
    CHECK_EQ(city.field_20, "levels\\City\\arena\\scenes\\");
    CHECK_EQ(city.field_60, "city");
    CHECK_EQ(city.memory_map_index, 0u);
    CHECK_EQ(city.remaining_words[0], 245u);

    const auto city_pack = fs::read_file(std::string(root) + "/" + city.name + ".PCPACK");
    CHECK_OK(city_pack, "city scene pack named by the descriptor");
    CHECK_ERR(read_pc_level_catalog(city_pack->data(), city_pack->size()), Error::FileNotFound,
              "level catalog belongs to the startup pack");
    const auto directory = parse_pcpack_directory(city_pack->data(), city_pack->size());
    CHECK_OK(directory, "city scene directory");
    const resource::DirectoryIndex index(*directory);
    const auto hash = retail_hash(city.name);
    // SOURCE_CODE: game::load_this_level and world_dynamics_system::load_scene.
    constexpr std::array<std::uint32_t, 5> types{{10, 11, 14, 27, 41}};
    constexpr std::array<std::uint32_t, 5> sizes{{34484, 266460, 11432, 32816, 9568}};
    std::size_t matched = 0;
    for (std::size_t i = 0; i < types.size(); ++i) {
        const auto& rows = index.generic_matches({hash, types[i]});
        CHECK_EQ(rows.size(), std::size_t{1});
        CHECK_EQ(directory->generic_entries[rows.front()].payload_size, sizes[i]);
        ++matched;
    }
    std::printf("PC level catalog: levels=%zu city_scene_keys=%zu\n", levels->size(), matched);
    const std::array<const char*,4> skies{"sky_day","sky_night","sky_rainy","sky_sunset"};
    for (std::size_t phase = 0; phase < skies.size(); ++phase) {
        const auto& rows = index.generic_matches({retail_hash(skies[phase]),4});
        CHECK_EQ(rows.size(),std::size_t{1});
        const auto image = pcpack_payload_view(city_pack->data(),city_pack->size(),
                                               directory->generic_entries[rows.front()]);
        CHECK_OK(image,skies[phase]);
        const auto light = parse_pc_sky_light(image->data,image->size);
        CHECK_OK(light,skies[phase]);
        CHECK_EQ(light->has_value(),phase == 0 || phase == 3);
        if (!*light) continue;
        CHECK_TRUE((*light)->type == PcLightType::Directional);
        CHECK_TRUE(std::abs((*light)->axis[1]-(phase == 0 ? 0.927933f : 0.342020f)) < 0.0001f);
        CHECK_TRUE(std::abs((*light)->color[0]-(phase == 0 ? 0.501961f : 0.784314f)) < 0.0001f);
        CHECK_EQ((*light)->influence({0,1,0}),1.0f);
        CHECK_FALSE(parse_pc_sky_light(image->data,0x150).has_value());
    }
}

OPENUSM_TEST(PcLevelCatalogCorpus, city_hero_marker_overlaps_two_district_volumes) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the authored city scene");
    using namespace openusm;
    using namespace openusm::format;
    const auto pack = fs::read_file(std::string(root) + "/CITY_ARENA.PCPACK");
    CHECK_OK(pack, "city pack");
    const auto directory = parse_pcpack_directory(pack->data(), pack->size());
    CHECK_OK(directory, "city directory");
    const resource::DirectoryIndex index(*directory);
    const auto payload = [&](std::uint32_t type) {
        const auto& rows = index.generic_matches({retail_hash("CITY_ARENA"), type});
        CHECK_EQ(rows.size(), std::size_t{1});
        const auto view = pcpack_payload_view(pack->data(), pack->size(), directory->generic_entries[rows.front()]);
        CHECK_OK(view, "city payload");
        return *view;
    };
    const auto scn = payload(10), dsg = payload(45);
    const auto entities = parse_pc_scene_entities(scn.data, scn.size);
    CHECK_OK(entities, "city entity groups");
    CHECK_EQ(entities->size(), std::size_t{173});
    const auto districts = parse_pc_district_graph(dsg.data, dsg.size);
    CHECK_OK(districts, "city district graph");
    CHECK_EQ(districts->size(), std::size_t{229});
    const auto sin_bytes = payload(41);
    const auto sin = parse_pc_sin(sin_bytes.data, sin_bytes.size);
    CHECK_OK(sin, "city SIN");
    CHECK_EQ(sin->master_script, "city_arena");
    CHECK_EQ(sin->district_graph, "city_arena.dsg");
    CHECK_EQ(sin->strips.size(), std::size_t{1});
    CHECK_EQ(sin->strips.front().name, "CITY_STRIP");
    CHECK_FALSE(parse_pc_sin(sin_bytes.data, sin_bytes.size-1).has_value());
    std::map<std::string, std::uint32_t> sin_flags;
    std::map<std::uint32_t, std::size_t> flag_counts;
    for (const auto& district : sin->strips.front().districts) {
        CHECK_TRUE(sin_flags.emplace(district.name, district.flags).second);
        ++flag_counts[district.flags];
    }
    CHECK_EQ(sin_flags.size(), districts->size());
    CHECK_EQ(flag_counts[1], std::size_t{195});
    CHECK_EQ(flag_counts[3], std::size_t{6});
    CHECK_EQ(flag_counts[33], std::size_t{28});
    CHECK_EQ(flag_counts.size(), std::size_t{3});
    CHECK_EQ(entities->front().name_hash, retail_hash("HERO_START"));
    CHECK_TRUE(entities->front().marker_transform.has_value());
    const auto& pose = *entities->front().marker_transform;
    CHECK_TRUE(std::abs(pose[12] - 88.90313f) < 0.0001f);
    CHECK_TRUE(std::abs(pose[13] - 18.78031f) < 0.0001f);
    CHECK_TRUE(std::abs(pose[14] - 204.88046f) < 0.0001f);
    std::size_t hits = 0;
    std::set<std::string> exterior_neighbors;
    for (const auto& district : *districts) {
        CHECK_EQ(sin_flags.count(district.name), std::size_t{1});
        if (!district.contains({pose[12], pose[13], pose[14]})) continue;
        CHECK_TRUE(district.name == "KG" || district.name == "KG_INT_A");
        CHECK_EQ(district.neighbors.size(), district.name == "KG" ? std::size_t{7} : std::size_t{1});
        CHECK_EQ(sin_flags.at(district.name), district.name == "KG" ? 1u : 3u);
        if (district.name == "KG")
            for (auto neighbor : district.neighbors) {
                const auto& name = (*districts)[neighbor].name;
                if (sin_flags.at(name) == 1u) exterior_neighbors.insert(name);
            }
        ++hits;
    }
    std::printf("City scene: entities=%zu districts=%zu spawn_districts=%zu\n",
                entities->size(), districts->size(), hits);
    CHECK_EQ(hits, std::size_t{2});
    CHECK_TRUE(exterior_neighbors == (std::set<std::string>{"JF", "JG", "KF", "KH", "LF", "LG"}));
}

OPENUSM_TEST(WalkController, lands_jumps_and_stops_at_a_wall) {
    using namespace openusm::world;
    const std::vector<Triangle> surface{
        Triangle{{{-8,0,-8},{8,0,-8},{8,0,8}}},
        Triangle{{{-8,0,-8},{8,0,8},{-8,0,8}}},
        Triangle{{{2,0,-4},{2,4,-4},{2,4,4}}},
        Triangle{{{2,0,-4},{2,4,4},{2,0,4}}}};
    WalkController player;
    player.position = {0,5,0};
    constexpr float step = 1.0f/120.0f;
    for (int i = 0; i < 180; ++i) player.step(surface, {0,0,0}, false, step);
    CHECK_TRUE(player.grounded);
    CHECK_TRUE(std::abs(player.position[1]) < 0.0001f);
    for (int i = 0; i < 90; ++i) player.step(surface, {1,0,0}, false, step);
    CHECK_TRUE(player.position[0] > 1.70f && player.position[0] < 1.74f);
    player.step(surface, {0,0,1}, true, step);
    CHECK_FALSE(player.grounded);
    CHECK_TRUE(player.position[1] > 0 && player.vertical_speed > 0);
    for (int i = 0; i < 150; ++i) player.step(surface, {0,0,0}, false, step);
    CHECK_TRUE(player.grounded);
    CHECK_TRUE(std::abs(player.position[1]) < 0.0001f);
}

OPENUSM_TEST(PcLevelCatalogCorpus, city_traffic_has_directed_vehicle_lanes) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the authored traffic graph");
    using namespace openusm;
    using namespace openusm::format;
    const auto pack = fs::read_file(std::string(root)+"/CITY_ARENA.PCPACK");
    CHECK_OK(pack,"city pack");
    const auto directory = parse_pcpack_directory(pack->data(),pack->size());
    CHECK_OK(directory,"city directory");
    const resource::DirectoryIndex index(*directory);
    const auto& rows = index.generic_matches({retail_hash("CITY_ARENA"),11});
    CHECK_EQ(rows.size(),std::size_t{1});
    const auto payload = pcpack_payload_view(pack->data(),pack->size(),directory->generic_entries[rows.front()]);
    CHECK_OK(payload,"traffic graph payload");
    const auto graph = parse_pc_traffic_graph(payload->data,payload->size);
    CHECK_OK(graph,"traffic graph");
    CHECK_EQ(graph->intersections,std::size_t{429});
    // 1676 one-way car lanes (lane type 0, flag 2) and 1225 sidewalks (type 1).
    CHECK_EQ(graph->lanes.size(),std::size_t{1676});
    CHECK_EQ(graph->walkways.size(),std::size_t{1225});
    const auto& walk = graph->walkways[40];
    CHECK_EQ(walk.nodes.size(),std::size_t{2});
    CHECK_TRUE(std::abs(walk.nodes.front()[0]-91.2682f) < 0.001f);
    CHECK_TRUE(walk.nodes.back()[2] > walk.nodes.front()[2]+34);
    CHECK_TRUE(walk.ends[1] && walk.ends[1]->junction == 0);
    for (const auto& vehicle_lane : graph->lanes)
        CHECK_TRUE(vehicle_lane.end_intersection && *vehicle_lane.end_intersection < graph->intersections);
    CHECK_FALSE(parse_pc_traffic_graph(payload->data,payload->size-1).has_value());
}

OPENUSM_TEST(PcLevelCatalogCorpus, fathers_pride_scripts_have_bounded_pc_bytecode) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the S01 scripts");
    using namespace openusm;
    using namespace openusm::format;
    struct Fixture {
        const char* pack;
        const char* script;
        std::size_t code, objects, functions, strings, links, instructions, host_calls, host_pairs;
    };
    for (const auto& fixture : {Fixture{"PK_S01_FATHERS_PRIDE","S01_FATHERS_PRIDE",19394,16,196,191,74,7897,1325,170},
                                Fixture{"S01_GAMEPLAY_PACK","venom_s01",663,8,28,14,37,287,31,19}}) {
        const auto pack = fs::read_file(std::string(root)+"/"+fixture.pack+".PCPACK");
        CHECK_OK(pack,"mission pack");
        const auto directory = parse_pcpack_directory(pack->data(),pack->size());
        CHECK_OK(directory,"mission directory");
        const resource::DirectoryIndex index(*directory);
        const auto& rows = index.generic_matches({retail_hash(fixture.script),15});
        CHECK_EQ(rows.size(),std::size_t{1});
        const auto payload = pcpack_payload_view(pack->data(),pack->size(),directory->generic_entries[rows.front()]);
        CHECK_OK(payload,"mission script payload");
        const auto script = parse_pc_script(payload->data,payload->size);
        CHECK_OK(script,"mission PCSX");
        CHECK_EQ(script->name,std::string(fixture.script));
        CHECK_EQ(script->code.size(),fixture.code);
        CHECK_EQ(script->objects.size(),fixture.objects);
        CHECK_EQ(script->functions.size(),fixture.functions);
        CHECK_EQ(script->strings.size(),fixture.strings);
        CHECK_EQ(script->link_records,fixture.links);
        CHECK_EQ(script->functions.front().owner,script->objects.front());
        std::size_t instructions = 0, host_calls = 0;
        std::set<std::array<std::uint16_t,2>> host_pairs;
        for (const auto& function : script->functions) {
            const auto decoded = decode_pc_script_function(*script,function);
            CHECK_OK(decoded,"mission instruction framing");
            instructions += decoded->size();
            for (const auto& instruction : *decoded) {
                if (instruction.argument_type != 10) continue;
                ++host_calls;
                host_pairs.insert(instruction.arguments);
            }
        }
        CHECK_EQ(instructions,fixture.instructions);
        CHECK_EQ(host_calls,fixture.host_calls);
        CHECK_EQ(host_pairs.size(),fixture.host_pairs);
        const char* event = fixture.objects == 16 ? "MISSION_END" : "VENOM_FEEDING";
        CHECK_TRUE(std::find(script->strings.begin(),script->strings.end(),event) != script->strings.end());
        CHECK_FALSE(parse_pc_script(payload->data,payload->size-1).has_value());
        if (fixture.objects == 16) {
            for (const auto* name : {"S01_FIELD_FIGHT","S01_STREET_FIGHT"}) {
                const auto hash = retail_hash(name);
                const auto& zones = index.generic_matches({hash,39});
                CHECK_EQ(zones.size(),std::size_t{1});
                const auto raw = pcpack_payload_view(pack->data(),pack->size(),directory->generic_entries[zones.front()]);
                CHECK_OK(raw,"mission encounter zone");
                const auto zone = parse_pc_mission_zone(raw->data,raw->size,hash);
                CHECK_OK(zone,name);
                const bool field = std::string_view(name) == "S01_FIELD_FIGHT";
                CHECK_TRUE(std::abs(zone->center[0]-(field ? -1025.999f : -744.915f)) < 0.002f);
                CHECK_TRUE(std::abs(zone->center[2]-(field ? -843.659f : -807.671f)) < 0.002f);
                CHECK_TRUE(zone->half_axes[0][0] > (field ? 47 : 15));
                CHECK_FALSE(parse_pc_mission_zone(raw->data,raw->size-1,hash).has_value());
                CHECK_FALSE(parse_pc_mission_zone(raw->data,raw->size,0).has_value());
            }
        }
    }
}

OPENUSM_TEST(PcLevelCatalogCorpus, district_collision_supplies_ground_in_the_render_mesh_gap) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the authored district collision");
    using namespace openusm;
    using namespace openusm::format;
    using namespace openusm::world;
    std::vector<Triangle> surface;
    for (const std::string district : {"KG", "LG"}) {
        const auto pack = fs::read_file(std::string(root) + "/" + district + ".PCPACK");
        CHECK_OK(pack, "district pack");
        const auto directory = parse_pcpack_directory(pack->data(), pack->size());
        CHECK_OK(directory, "district directory");
        const resource::DirectoryIndex index(*directory);
        const auto& rows = index.generic_matches({retail_hash(district), 10});
        CHECK_EQ(rows.size(), std::size_t{1});
        const auto bytes = pcpack_payload_view(pack->data(), pack->size(), directory->generic_entries[rows.front()]);
        CHECK_OK(bytes, "district scene");
        const auto boxes = parse_pc_scene_terrain(bytes->data, bytes->size);
        CHECK_OK(boxes, "original collision boxes");
        CHECK_EQ(boxes->collision.size(), district == "KG" ? std::size_t{518} : std::size_t{619});
        CHECK_EQ(boxes->props.size(), district == "KG" ? std::size_t{274} : std::size_t{373});
        CHECK_TRUE(boxes->special_props.empty());
        if (district == "KG") {
            CHECK_EQ(boxes->lights.size(),std::size_t{40});
            const auto& light = boxes->lights.front();
            CHECK_EQ(light.name_hash,0xaf6fa4f1u);
            CHECK_TRUE(light.type == PcLightType::Point);
            CHECK_TRUE(std::abs(light.position[1]-2.60756f) < 0.0001f);
            CHECK_TRUE(std::abs(light.color[2]-0.4f) < 0.0001f);
            auto sample = light.position;
            sample[0] += (light.near_range+light.cutoff_range)*0.5f;
            CHECK_TRUE(std::abs(light.influence(sample)-0.5f) < 0.0001f);
            CHECK_TRUE(light.direction_to_light(sample)[0] < -0.99f);
            sample[0] += light.cutoff_range;
            CHECK_EQ(light.influence(sample),0.0f);
            std::size_t switched_props = 0;
            for (const auto& prop : boxes->props) {
                bool has_material_switch = false;
                for (auto material : prop.material_hashes) has_material_switch |= material != 0;
                switched_props += has_material_switch;
            }
            CHECK_EQ(switched_props, std::size_t{113});
        }
        CHECK_FALSE(parse_pc_scene_terrain(bytes->data, bytes->size-4).has_value());
        for (const auto& box : boxes->collision)
            if (!(box.flags & 0x101u)) append_box_surface(surface, box.center, box.half_axes);
        const auto& nav_rows = index.generic_matches({retail_hash(district), 13});
        CHECK_EQ(nav_rows.size(), std::size_t{1});
        const auto navigation = pcpack_payload_view(pack->data(), pack->size(),
                                                    directory->generic_entries[nav_rows.front()]);
        CHECK_OK(navigation, "district navigation");
        const auto cells = parse_pc_quad_paths(navigation->data, navigation->size);
        CHECK_OK(cells, "authored NPC navigation quads");
        CHECK_EQ(cells->size(), district == "KG" ? std::size_t{93} : std::size_t{101});
        CHECK_FALSE(parse_pc_quad_paths(navigation->data, navigation->size-1).has_value());
    }
    for (float z = 273.5f; z <= 296.0f; z += 0.5f) {
        const auto height = ground_height(surface, {88.90313f, 1, z}, -1);
        CHECK_TRUE(height.has_value());
        CHECK_TRUE(*height >= -0.01f && *height <= 0.25f);
    }
}

OPENUSM_TEST(PcLevelCatalogCorpus, city_special_scenery_references_district_materials) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for original city scenery");
    using namespace openusm;
    using namespace openusm::format;
    const auto load_scene_resource = [&](const std::string& name, std::uint32_t type, auto parse) {
        const auto path = std::string(root)+"/"+name+".PCPACK";
        const auto pack = fs::read_file(path);
        CHECK_OK(pack,path);
        const auto directory = parse_pcpack_directory(pack->data(),pack->size());
        CHECK_OK(directory,path);
        const resource::DirectoryIndex index(*directory);
        const auto& rows = index.generic_matches({retail_hash(name),type});
        CHECK_MSG(rows.size() == 1,path);
        const auto bytes = pcpack_payload_view(pack->data(),pack->size(),directory->generic_entries[rows.front()]);
        CHECK_OK(bytes,path);
        auto result = parse(bytes->data,bytes->size);
        CHECK_OK(result,path);
        return std::move(*result);
    };
    const auto districts = load_scene_resource("CITY_ARENA",45,parse_pc_district_graph);
    std::size_t scenes = 0, ordinary = 0, special = 0, lights = 0;
    std::set<std::uint32_t> materials;
    for (const auto& district : districts) {
        if (!std::filesystem::is_regular_file(std::string(root)+"/"+district.name+".PCPACK")) continue;
        const auto scene = load_scene_resource(district.name,10,[&](const std::uint8_t* data,std::size_t size) {
            auto terrain = parse_pc_scene_terrain(data,size);
            CHECK_OK(terrain,district.name);
            const auto entities = parse_pc_scene_entities(data,size);
            CHECK_OK(entities,district.name);
            const auto classified = std::count_if(entities->begin(),entities->end(),
                [](const auto& entity) { return entity.class_id == 14; });
            CHECK_EQ(terrain->lights.size(),static_cast<std::size_t>(classified));
            return terrain;
        });
        ++scenes;
        ordinary += scene.props.size();
        special += scene.special_props.size();
        lights += scene.lights.size();
        for (const auto& prop : scene.special_props)
            materials.insert(prop.material_hashes.begin(),prop.material_hashes.end());
    }
    std::printf("City scenery: scenes=%zu ordinary=%zu special=%zu special_material_hashes=%zu lights=%zu\n",
                scenes,ordinary,special,materials.size(),lights);
    CHECK_EQ(scenes,std::size_t{228});
    CHECK_EQ(ordinary,std::size_t{49968});
    CHECK_EQ(special,std::size_t{576});
    CHECK_EQ(materials.size(),std::size_t{118});
    CHECK_EQ(lights,std::size_t{3757});
}

OPENUSM_TEST(WalkController, wall_contact_swing_and_charged_leap) {
    using namespace openusm::world;
    std::vector<Triangle> surface;
    append_box_surface(surface, {0,-1,0}, {{{30,0,0}, {0,1,0}, {0,0,30}}});
    append_box_surface(surface, {0,6,3}, {{{4,0,0}, {0,6,0}, {0,0,0.2f}}});
    constexpr float step = 1.0f/120.0f;
    WalkController climber;
    climber.position = {0,0,2.2f};
    climber.grounded = true;
    for (int i = 0; i < 48; ++i)
        climber.step_traversal(surface, {{0,0,1}, {0,0,1}, false, true}, step);
    CHECK_TRUE(climber.wall_normal.has_value());
    CHECK_TRUE(climber.position[1] > 1.5f);
    CHECK_TRUE(std::abs(climber.position[2]-2.8f) < 0.22f);
    CHECK_TRUE(climber.climb_distance > 0.03f);
    climber.step_traversal(surface, {{}, {0,0,1}, false, true}, step);
    CHECK_TRUE(std::abs(climber.climb_distance) < 0.001f);
    climber.step_traversal(surface, {{0,0,-1}, {0,0,1}, false, true}, step);
    CHECK_TRUE(climber.climb_distance < -0.03f);
    climber.step_traversal(surface, {{}, {0,0,1}, true, true}, step);
    CHECK_FALSE(climber.wall_normal.has_value());
    CHECK_TRUE(climber.momentum[2] < 0);

    // No swing rows (loco_allow_swing 0, 0x4882FC): the web button does
    // nothing. The retail swing is covered by test_swing_state.
    WalkController swinger;
    swinger.position = {0,0,-4};
    swinger.grounded = true;
    swinger.step_traversal(surface, {{0,0,1}, {0,0,1}, false, false, true}, step);
    CHECK_FALSE(swinger.web_anchor.has_value());
    CHECK_FALSE(swinger.swing.attached);
    CHECK_TRUE(swinger.grounded);

    // Venom's leap is jump type 15 (0x6A7110: the web button with
    // loco_allow_super_jump), on the press; there is no charge. Without the
    // BASE_AI rows there is no leap either.
    WalkController leaper;
    leaper.grounded = true;
    for (int i = 0; i < 60; ++i)
        leaper.step_traversal(surface, {{}, {1,0,0}, false, false, true, true}, step);
    leaper.step_traversal(surface, {{}, {1,0,0}, false, false, false, true}, step);
    CHECK_TRUE(leaper.grounded && !leaper.charged_leap);
    JumpProfile venom{6,16,5,7,5,0,9.8f,3,2,3.78f,8.5f,3.75f,2.25f,0,0,0,0,0,0};
    venom.allow_super_jump = true;
    venom.type_height[15] = 45;
    venom.type_distance[15] = 120;
    TraversalInput leap{{1,0,0}, {1,0,0}, false, false, true, true};
    leap.jump_profile = &venom;
    leaper.ability_held = false;
    leaper.step_traversal(surface, leap, step);
    CHECK_FALSE(leaper.grounded);
    CHECK_TRUE(leaper.vertical_speed > 11);
    CHECK_TRUE(leaper.momentum[0] > 10 && leaper.charged_leap);

    // Variable jump height needs the BASE_AI jump_mario rows; it is covered
    // by releasing_jump_applies_the_retail_mario_brake.
    WalkController tap, held;
    tap.grounded = held.grounded = true;
    tap.step_traversal(surface, {{}, {1,0,0}, true, false, false, true}, step);
    held.step_traversal(surface, {{}, {1,0,0}, true, false, false, true, true}, step);
    for (int i = 0; i < 60; ++i) {
        tap.step_traversal(surface, {{}, {1,0,0}, i == 10, false, false, true}, step);
        CHECK_FALSE(tap.air_jump_fired);
        held.step_traversal(surface, {{}, {1,0,0}, false, false, false, true, true}, step);
    }
    CHECK_FALSE(held.charged_leap);
}

OPENUSM_TEST(WalkController, climbs_over_a_supported_ledge_and_camera_stays_on_its_side_of_collision) {
    using namespace openusm::world;
    std::vector<Triangle> surface;
    append_box_surface(surface,{0,-1,0},{{{8,0,0},{0,1,0},{0,0,8}}});
    append_box_surface(surface,{0,1.5f,3},{{{3,0,0},{0,1.5f,0},{0,0,1}}});
    constexpr float step = 1.0f/120.0f;
    WalkController climber;
    climber.position = {0,0,1.4f};
    climber.grounded = true;
    bool crossed_ledge = false;
    for (int i = 0; i < 120; ++i) {
        climber.step_traversal(surface,{{0,0,1},{0,0,1},false,true},step);
        crossed_ledge = crossed_ledge || climber.ledge.has_value();
        if (crossed_ledge && climber.grounded) break;
    }
    CHECK_TRUE(crossed_ledge && climber.grounded && !climber.wall_normal);
    CHECK_TRUE(std::abs(climber.position[1]-3) < 0.01f && climber.position[2] > 2.25f);

    const Point target{0,1,1};
    const auto wall_camera = camera_position(surface,target,{0,1,7});
    CHECK_TRUE(wall_camera[2] > 1 && wall_camera[2] < 1.75f && line_clear(surface,target,wall_camera));
    const auto low_camera = camera_position(surface,target,{0,-3,-1});
    CHECK_TRUE(low_camera[1] > 0.2f && line_clear(surface,target,low_camera));
    CHECK_TRUE(camera_position(surface,target,{0,2,-2}) == (Point{0,2,-2}));
}

OPENUSM_TEST(WalkController, ground_to_swing_jump_needs_swing_rows_and_a_reachable_anchor) {
    using namespace openusm::world;
    std::vector<Triangle> surface;
    append_box_surface(surface,{0,-1,0},{{{50,0,0},{0,1,0},{0,0,50}}});
    constexpr float step = 1.0f/120.0f;
    JumpProfile profile{6,16,5,7,5,0,9.8f,0,0,0,0,3.75f,2.25f,0,0,0,0,0,0};
    TraversalInput press{{},{0,0,1},false,false,true};
    press.jump_profile = &profile;
    // Parker / VENOM rows: loco_allow_swing 0 (swing_params_for) -> nothing.
    SwingParams parker;
    parker.allow_swing = false;
    press.swing = &parker;
    WalkController walker;
    walker.grounded = true;
    walker.step_traversal(surface,press,step);
    CHECK_TRUE(walker.grounded && !walker.web_anchor && walker.vertical_speed == 0);
    // No anchor in reach (an empty plain). Even a held button must not
    // take him off his feet or queue a swing clip.
    const SwingParams spidey;
    press.swing = &spidey;
    press.floor_offset = 1;
    profile.type_height[9] = 5;
    profile.type_distance[9] = 10;
    WalkController jumper;
    jumper.grounded = true;
    for (int i = 0; i < 60; ++i) jumper.step_traversal(surface,press,step);
    CHECK_TRUE(jumper.grounded && jumper.vertical_speed == 0 && !jumper.profiled_jump);
    CHECK_TRUE(int(jumper.jump_type) != int(jump::JumpType::ToSwing));
    CHECK_FALSE(jumper.swing.attached);
    CHECK_FALSE(jumper.web_anchor.has_value());
    // Facing a tall wall, a fresh press still initiates a real jump and
    // the next airborne check attaches to the wall.
    append_box_surface(surface,{0,40,18},{{{20,0,0},{0,40,0},{0,0,1}}});
    press.ability = false;
    jumper.step_traversal(surface,press,step);
    press.ability = true;
    jumper.step_traversal(surface,press,step);
    CHECK_EQ(int(jumper.jump_type),int(jump::JumpType::ToSwing));
    CHECK_FALSE(jumper.grounded);
    CHECK_FALSE(jumper.swing.attached);
    for (int i = 0; i < 60 && !jumper.swing.attached; ++i) jumper.step_traversal(surface,press,step);
    CHECK_TRUE(jumper.swing.attached && jumper.web_anchor.has_value());
}

OPENUSM_TEST(WalkController, fall_damage_uses_takeoff_height_once_and_respects_the_hero_profile) {
    using namespace openusm::world;
    JumpProfile profile{};
    CHECK_EQ(profile.fall_damage(150),0.0f);  // takes_fall_damage off
    profile.fall_medium_height = 60;
    profile.fall_large_height = 90;
    CHECK_EQ(profile.fall_damage(60),0.0f);
    CHECK_EQ(profile.fall_damage(61),1.0f);
    CHECK_EQ(profile.fall_damage(90),30.0f);
    CHECK_EQ(profile.fall_damage(160),100.0f);
    WalkController roof, rising, landing;
    FallTracker tracker;
    roof.grounded = landing.grounded = true;
    roof.position[1] = 100;
    rising.position[1] = 113;
    landing.position[1] = 16;
    CHECK_EQ(tracker.step(roof,rising),0.0f);
    CHECK_EQ(profile.fall_damage(tracker.step(rising,landing)),24.0f);
    CHECK_EQ(tracker.step(landing,landing),0.0f);
}

OPENUSM_TEST(WalkController, breaking_a_fall_or_teleporting_clears_the_prior_height) {
    using namespace openusm::world;
    WalkController ledge, falling, landing;
    ledge.grounded = landing.grounded = true;
    ledge.position[1] = 135;
    falling.position[1] = 94;
    for (int mode = 0; mode < 5; ++mode) {
        WalkController stop, released;
        stop.position[1] = 30;
        released.position[1] = 25;
        FallTracker tracker;
        tracker.step(ledge,falling);
        if (mode == 0) stop.swing.attached = true;
        if (mode == 1) stop.wall_normal = Point{1,0,0};
        if (mode == 2) stop.zip.emplace();
        if (mode == 3) stop.air_jump_fired = true;
        if (mode != 4) tracker.step(falling,stop); // the last case teleports
        tracker.step(stop,released);
        CHECK_EQ(tracker.step(released,landing),30.0f);
    }
}

OPENUSM_TEST(WalkController, air_jump_recharges_on_landing_and_cannot_be_repeated) {
    using namespace openusm::world;
    std::vector<Triangle> surface;
    append_box_surface(surface,{0,-1,0},{{{20,0,0},{0,1,0},{0,0,20}}});
    constexpr float step = 1.0f/120.0f;
    const TraversalInput jump{{},{1,0,0},true};
    WalkController player;
    player.grounded = true;
    player.step_traversal(surface,jump,step);
    CHECK_TRUE(!player.air_jump_fired && player.air_jump_available);
    for (int i = 0; i < 38; ++i) player.step_traversal(surface,{},step);
    player.step_traversal(surface,jump,step);
    // Native fallback launch (7.8) less one step of the PC normal gravity.
    CHECK_TRUE(player.air_jump_fired && player.vertical_speed > 7.8f-9.8f*3.75f*step-1e-3f && player.momentum[0] > 4.9f);
    const auto speed = player.vertical_speed;
    player.step_traversal(surface,jump,step);
    CHECK_TRUE(!player.air_jump_fired && !player.air_jump_available && player.vertical_speed < speed);
    for (int i = 0; i < 160; ++i) player.step_traversal(surface,{},step);
    CHECK_TRUE(player.grounded && player.air_jump_available);
}

OPENUSM_TEST(WalkController, profiled_launch_separates_directional_and_stationary_jumps) {
    using namespace openusm::world;
    std::vector<Triangle> surface;
    append_box_surface(surface,{0,-1,0},{{{50,0,0},{0,1,0},{0,0,50}}});
    constexpr float step = 1.0f/120.0f;
    // Every phase equal to the normal multiplier: the arc closes on the
    // BASE_AI distance exactly as PC calculate_force_vector intends.
    const JumpProfile profile{4,12,3,8,3,0,9.8f,3.75f,3.75f,3.75f,0};
    TraversalInput input{{1,0,0},{0,0,1},true};
    input.jump_profile = &profile;
    input.jump_held = true;
    WalkController player;
    player.grounded = true;
    player.step_traversal(surface,input,step);
    CHECK_TRUE(!player.grounded && player.profiled_jump && player.momentum[0] > 8 && player.momentum[2] == 0);
    CHECK_EQ(player.wall_jumps, 0u);
    input.jump = false;
    for (int i = 0; i < 240 && !player.grounded; ++i) player.step_traversal(surface,input,step);
    CHECK_TRUE(player.grounded && player.position[0] > 11.7f && player.position[0] < 12.2f);
    input.jump = true;
    player.step_traversal(surface,input,step);
    const auto incoming = player.momentum;
    player.step_traversal(surface,input,step);
    // PC initiate_from_air (0x44B220): after a run jump the vertical speed is
    // zeroed and the double-jump force is ADDED to the horizontal velocity
    // (0x4ECFF0). Air control is still off on the activation frame.
    const float g = 9.8f*3.75f, vert = std::sqrt(2*g*3), horiz = 8/(2*vert/g);
    CHECK_TRUE(player.air_jump_fired && player.momentum[0] > incoming[0]+horiz-0.3f &&
               player.momentum[0] < incoming[0]+horiz+0.05f && std::fabs(player.momentum[2]-incoming[2]) < 1e-3f);
    // The jets did not act this frame (the momentum is exact); +0x83 is set
    // at the end of it by the per-type rule (0x469AC0).
    CHECK_TRUE(player.jump_type == 2 && player.air_control_on);
    player = {};
    player.grounded = true;
    input.movement = {};
    input.jump = true;
    player.step_traversal(surface,input,step);
    player.step_traversal(surface,input,step);
    // Type 3 (double_idle, distance 0); the standing take-off keeps its 1%
    // forward component (PC 0x44AB30).
    CHECK_TRUE(player.air_jump_fired && player.jump_type == 3 && player.vertical_speed > 10 &&
               player.momentum[0] == 0 && player.momentum[2] > 0 && player.momentum[2] < 0.2f);

    const JumpProfile phased{4,12,3,8,3,0,18,2,0.5f,1.5f,2};
    input.jump_profile = &phased;
    input.movement = {1,0,0};
    player = {};
    player.grounded = true;
    player.step_traversal(surface,input,step);
    CHECK_TRUE(player.jump_gravity_multiplier == 2 && !player.passed_jump_apex);
    input.jump = false;
    for (int i = 0; i < 240 && !player.passed_jump_apex; ++i) player.step_traversal(surface,input,step);
    CHECK_TRUE(player.passed_jump_apex && player.jump_gravity_multiplier > 0.5f && player.jump_gravity_multiplier < 0.6f);
    for (int i = 0; i < 360 && !player.grounded; ++i) player.step_traversal(surface,input,step);
    CHECK_TRUE(player.grounded && player.jump_gravity_multiplier == 1.5f);
}

OPENUSM_TEST(WalkController, ground_take_off_uses_the_normal_physics_multiplier) {
    // PC 0x4584E0 resets the physics multiplier to physics_gravity_normal and
    // the take-off force (PC 0x44A580) reads it before apply_jets switches to
    // jump_gravity_initial. A double jump reads the running phase value.
    using namespace openusm::world;
    std::vector<Triangle> surface;
    append_box_surface(surface,{0,-1,0},{{{50,0,0},{0,1,0},{0,0,50}}});
    constexpr float step = 1.0f/120.0f;
    const JumpProfile profile{6,16,5,7,5,0,9.8f,3,2,3.78f,8.5f,3.75f,2.25f,45,0};
    TraversalInput input{{},{0,0,1},true};
    input.jump_profile = &profile;
    input.jump_held = true;
    WalkController player;
    player.grounded = true;
    player.step_traversal(surface,input,step);
    CHECK_TRUE(std::fabs(player.jump_launch_speed-std::sqrt(2*9.8f*3.75f*6)) < 1e-4f);
    CHECK_TRUE(player.jump_gravity_multiplier == 3);
    player.step_traversal(surface,input,step);
    CHECK_TRUE(player.air_jump_fired && player.jump_gravity_multiplier == 3);
    // The PC default drag (0.001, scale 1) acts before gravity (0x4BCCE0).
    const float double_launch = std::sqrt(2*9.8f*3*5);
    CHECK_TRUE(std::fabs(player.vertical_speed-(double_launch-double_launch*double_launch*0.001f*step-9.8f*3*step)) < 1e-3f);
}

OPENUSM_TEST(WalkController, releasing_jump_applies_the_retail_mario_brake) {
    // Retail tutorial text 57: holding the jump button longer jumps higher.
    // PC 0x458BEC latches the release and PC 0x458C82 then removes
    // jump_mario_power per second while the vertical speed is above
    // -jump_mario_peak. A tap therefore climbs h*g/(g+power).
    using namespace openusm::world;
    std::vector<Triangle> surface;
    append_box_surface(surface,{0,-1,0},{{{50,0,0},{0,1,0},{0,0,50}}});
    constexpr float step = 1.0f/120.0f;
    const JumpProfile profile{4,12,3,8,3,0,9.8f,3.75f,3.75f,3.75f,0,3.75f,2.25f,45,0};
    const auto apex = [&](bool held, Point movement) {
        TraversalInput input{movement,{0,0,1},true};
        input.jump_profile = &profile;
        input.jump_held = held;
        WalkController player;
        player.grounded = true;
        float peak = 0;
        for (int i = 0; i < 480; ++i) {
            player.step_traversal(surface,input,step);
            input.jump = false;
            peak = std::max(peak,player.position[1]);
            if (i > 2 && player.grounded) break;
        }
        return std::array<float,2>{peak,std::hypot(player.position[0],player.position[2])};
    };
    const auto held_run = apex(true,{1,0,0}), tap_run = apex(false,{1,0,0});
    const auto held_stand = apex(true,{}), tap_stand = apex(false,{});
    const float expected_tap = 4*36.75f/(36.75f+45);
    CHECK_TRUE(held_run[0] > 3.8f && held_run[0] < 4.05f);
    CHECK_TRUE(std::fabs(tap_run[0]-expected_tap) < 0.15f);
    CHECK_TRUE(tap_run[1] < held_run[1]);
    // PC 0x44AB30: a neutral stick launches along forward*0.01, so a standing
    // jump keeps 1% of the run distance.
    CHECK_TRUE(held_stand[0] > 3.8f && held_stand[0] < 4.05f && held_stand[1] > 0.05f && held_stand[1] < 0.2f);
    CHECK_TRUE(std::fabs(tap_stand[0]-expected_tap) < 0.15f);
}

OPENUSM_TEST(WalkController, retail_air_control_pushes_books_a_reaction_and_caps_speed) {
    // PC apply_jets: 35*dt along the stick, limited to max(previous, 8); the
    // reaction returns on a neutral stick; above 33 m/s an accumulator wears
    // the horizontal speed down.
    using namespace openusm::world;
    std::vector<Triangle> surface;
    append_box_surface(surface,{0,-1,0},{{{400,0,0},{0,1,0},{0,0,400}}});
    constexpr float step = 1.0f/120.0f;
    const JumpProfile profile{6,16,5,7,5,0,9.8f,0,0,0,0,3.75f,2.25f,0,0,2,0.5f,0.6f,0.6f};
    const auto airborne = [] {
        WalkController body;
        body.position = {0,200,0};
        body.profiled_jump = true;
        body.air_control_on = true;  // jump_state+0x83, one frame after initiate
        return body;
    };
    TraversalInput input{{0,0,1},{0,0,1}};
    input.jump_profile = &profile;
    auto player = airborne();
    player.step_traversal(surface,input,step);
    CHECK_TRUE(std::fabs(player.momentum[2]-35*step) < 1e-4f);
    CHECK_TRUE(player.jets_reaction[2] < 0 && std::hypot(player.jets_reaction[0],player.jets_reaction[2]) <= 2.0001f);
    for (int i = 0; i < 60; ++i) player.step_traversal(surface,input,step);
    CHECK_TRUE(std::fabs(std::hypot(player.momentum[0],player.momentum[2])-8) < 1e-3f);
    const auto held_speed = player.momentum[2];
    input.movement = {};
    player.step_traversal(surface,input,step);
    CHECK_TRUE(player.momentum[2] < held_speed);
    for (int i = 0; i < 240; ++i) player.step_traversal(surface,input,step);
    CHECK_TRUE(std::hypot(player.jets_reaction[0],player.jets_reaction[2]) < 1e-3f);

    player = airborne();
    player.momentum = {40,0,0};
    player.step_traversal(surface,input,step);
    CHECK_TRUE(player.jets_cap_accumulator > 0 && player.momentum[0] < 40);
    for (int i = 0; i < 600 && player.momentum[0] > 33; ++i) player.step_traversal(surface,input,step);
    player.step_traversal(surface,input,step);
    CHECK_TRUE(player.momentum[0] <= 33 && player.momentum[0] > 30 && player.jets_cap_accumulator == 0);
}

OPENUSM_TEST(WalkController, retail_air_drag_is_quadratic_above_the_minimum_speed) {
    // PC 0x4BCCE0: loss = (speed-min)^2 * drag * scale * dt along -velocity,
    // scale blending horz with up/down by the horizontal fraction.
    using namespace openusm::world;
    std::vector<Triangle> surface;
    append_box_surface(surface,{0,-1,0},{{{400,0,0},{0,1,0},{0,0,400}}});
    constexpr float step = 1.0f/120.0f;
    JumpProfile profile{6,16,5,7,5,0,9.8f,0,0,0,0,3.75f,2.25f,0,0,0,0,0,0};
    profile.drag = 0.0013f;
    profile.drag_up = 0.9f;
    profile.drag_down = 0.85f;
    TraversalInput input{{},{0,0,1}};
    input.jump_profile = &profile;
    WalkController player;
    player.position = {0,300,0};
    player.profiled_jump = true;
    player.jump_gravity_multiplier = 0;
    player.vertical_speed = 30;
    player.step_traversal(surface,input,step);
    CHECK_TRUE(std::fabs(player.vertical_speed-(30-30*30*0.0013f*0.9f*step)) < 1e-4f);
    player.vertical_speed = -30;
    player.step_traversal(surface,input,step);
    CHECK_TRUE(std::fabs(player.vertical_speed-(-30+30*30*0.0013f*0.85f*step)) < 1e-4f);
    profile.drag_min_speed = 31;
    player.vertical_speed = -30;
    player.step_traversal(surface,input,step);
    CHECK_TRUE(player.vertical_speed == -30);
}

OPENUSM_TEST(WalkController, web_swing_uses_the_retail_swing_air_resistance) {
    // PC setup_for_swing (0x694AF0) loads physics_swing_drag_<level>; the
    // integrator (0x4BCCE0) then removes (speed-min)^2*drag*scale*dt.
    using namespace openusm::world;
    std::vector<Triangle> surface;
    append_box_surface(surface,{0,-1,0},{{{400,0,0},{0,1,0},{0,0,400}}});
    constexpr float step = 1.0f/120.0f;
    JumpProfile profile{6,16,5,7,5,0,9.8f,0,0,0,0,3.75f,2.25f,0,0,0,0,0,0};
    profile.swing_drag = 0.042f;
    profile.swing_drag_min_speed = 7;
    profile.swing_drag_up = 0.8f;
    profile.swing_drag_down = 1.1f;
    TraversalInput input{{},{0,0,1},false,false,true};
    input.jump_profile = &profile;
    WalkController player;
    player.position = {0,50,0};
    player.web_anchor = Point{0,150,0};
    player.web_length = 500;
    player.momentum = {20,0,0};
    player.step_traversal(surface,input,step);
    CHECK_TRUE(player.web_anchor.has_value());
    // The blend divides the horizontal part of the EXCESS vector (13) by the
    // whole speed (20), as PC 0x4BCE45 does: k = 0.35*down + 0.65*horz.
    const float k = (1-13.0f/20)*1.1f+13.0f/20;
    CHECK_TRUE(std::fabs(player.momentum[0]-(20-13*13*0.042f*k*step)) < 1e-3f);
    player.momentum = {6,0,0};
    player.vertical_speed = 0;
    player.step_traversal(surface,input,step);
    CHECK_TRUE(std::fabs(player.momentum[0]-6) < 1e-5f);
}

OPENUSM_TEST(WalkController, profiled_wall_jump_uses_jump_wall_idle_through_calculate_force_vector) {
    // Jump type 6 (jump_wall_idle) goes through PC 0x459630 ->
    // calculate_force_vector with the normal multiplier, scale 0.4.
    using namespace openusm::world;
    std::vector<Triangle> surface;
    append_box_surface(surface, {0,-1,0}, {{{30,0,0}, {0,1,0}, {0,0,30}}});
    append_box_surface(surface, {0,6,3}, {{{4,0,0}, {0,6,0}, {0,0,0.2f}}});
    constexpr float step = 1.0f/120.0f;
    JumpProfile profile{6,16,5,7,5,0,9.8f,3,2,3.78f,8.5f,3.75f,2.25f,45,0};
    profile.wall_idle_height = 3;
    profile.wall_idle_distance = 12;
    profile.wall_crawl_height = 3;
    profile.wall_crawl_distance = 12;
    WalkController climber;
    climber.position = {0,0,2.2f};
    climber.grounded = true;
    TraversalInput climb{{0,0,1},{0,0,1},false,true};
    climb.jump_profile = &profile;
    for (int i = 0; i < 48; ++i) climber.step_traversal(surface,climb,step);
    CHECK_TRUE(climber.wall_normal.has_value());
    TraversalInput jump{{},{0,0,1},true,true};
    jump.jump_profile = &profile;
    jump.jump_held = true;
    climber.step_traversal(surface,jump,step);
    const float g = 9.8f*3.75f, up = std::sqrt(2*g*3);
    // PC 0x459F94: scale 0.4 ramping at 0.5/s (0x449F30, first in apply_jets).
    CHECK_TRUE(!climber.wall_normal && climber.profiled_jump && std::fabs(climber.jets_scale-(0.4f+0.5f*step)) < 1e-5f);
    CHECK_TRUE(climber.jump_type == 6 && climber.air_control_on);
    CHECK_EQ(climber.wall_jumps, 1u);  // TRICK_WALL_JUMP of the races (0x45A07F)
    CHECK_TRUE(climber.jump_gravity_multiplier == 3);
    CHECK_TRUE(climber.momentum[2] < -12*g/(2*up)+0.1f && climber.momentum[2] > -12*g/(2*up)-0.1f);
    CHECK_TRUE(climber.vertical_speed > up-0.6f && climber.vertical_speed < up);
}

OPENUSM_TEST(WalkController, head_rim_and_diagonal_body_motion_respect_thin_colliders) {
    using namespace openusm::world;
    std::vector<Triangle> surface;
    append_box_surface(surface,{0,-1,0},{{{20,0,0},{0,1,0},{0,0,20}}});
    append_box_surface(surface,{0.35f,2.20f,0},{{{0.18f,0,0},{0,0.1f,0},{0,0,0.5f}}});
    append_box_surface(surface,{1.0f,1.0f,0},{{{0.02f,0,0},{0,1,0},{0,0,5}}});
    constexpr float step = 1.0f/120.0f;
    WalkController jumper;
    jumper.grounded = true;
    // A held jump climbs into the head rim; a released one would stop below it.
    TraversalInput held{{},{},true};
    held.jump_held = true;
    jumper.step_traversal(surface,held,step);
    held.jump = false;
    float peak = 0;
    for (int i = 0; i < 90; ++i) {
        jumper.step_traversal(surface,held,step);
        peak = std::max(peak,jumper.position[1]);
    }
    CHECK_TRUE(peak > 0.45f && peak < 0.56f && jumper.grounded);
    WalkController runner;
    runner.grounded = true;
    runner.momentum = {24,0,18};
    for (int i = 0; i < 18; ++i) runner.step_traversal(surface,{{1,0,1}},step);
    CHECK_TRUE(runner.position[0] > 0.67f && runner.position[0] < 0.74f && runner.position[2] > 0.7f);
    const auto impact = scene_contact(surface,{0,1,0},{3,1,0});
    CHECK_TRUE(impact && impact->fraction > 0.32f && impact->fraction < 0.34f && impact->normal[0] < -0.99f);
}

OPENUSM_TEST(WalkController, actor_sweep_blocks_ground_contact_and_allows_passing_above) {
    using namespace openusm::world;
    WalkController player;
    player.position = {2,0,0};
    player.momentum = {24,0,3};
    player.stop_at_actor({}, {0,0,0}, {1,0,0}, 0.55f);
    CHECK_TRUE(std::abs(player.position[0]-0.45f) < 0.01f);
    CHECK_TRUE(player.momentum[0] < 0.01f && player.momentum[2] == 3);
    player.position = {2,2,0};
    player.stop_at_actor({}, {0,2,0}, {1,0,0}, 0.55f);
    CHECK_TRUE(player.position[0] == 2);
}

OPENUSM_TEST(WalkController, stops_at_a_wall_between_discrete_probe_heights) {
    using namespace openusm::world;
    std::vector<Triangle> surface;
    append_box_surface(surface,{0,-1,0},{{{20,0,0},{0,1,0},{0,0,20}}});
    append_box_surface(surface,{1.0f,0.56f,0},{{{0.02f,0,0},{0,0.11f,0},{0,0,4}}});
    WalkController player;
    player.position = {0.70f,0,0};
    player.grounded = true;
    for (int i = 0; i < 60; ++i) player.step_traversal(surface,{{1,0,0}},1.0f/120);
    CHECK_TRUE(player.position[0] >= 0.69f && player.position[0] <= 0.71f);
    player.step_traversal(surface,{{-1,0,0}},1.0f/120);
    CHECK_TRUE(player.position[0] < 0.69f);
}

OPENUSM_TEST(WalkController, body_sweep_hits_a_thin_post_between_horizontal_probes) {
    using namespace openusm::world;
    std::vector<Triangle> surface;
    append_box_surface(surface,{0,-1,0},{{{20,0,0},{0,1,0},{0,0,20}}});
    append_box_surface(surface,{1,1,0.11f},{{{0.02f,0,0},{0,1,0},{0,0,0.02f}}});
    WalkController player;
    player.position = {0.68f,0,0};
    player.grounded = true;
    player.step(surface,{1,0,0},false,1.0f/30);
    CHECK_TRUE(player.position[0] > 0.70f && player.position[0] < 0.81f);
    CHECK_TRUE(player.position[2] < -0.02f);
    for (int i = 0; i < 30; ++i) player.step(surface,{1,0,-1},false,1.0f/120);
    CHECK_TRUE(player.position[0] > 1.05f && player.position[2] < -0.35f);
}

OPENUSM_TEST(WalkController, a_box_beneath_the_center_does_not_cover_a_whole_roof_face) {
    using namespace openusm::world;
    const Triangle roof{{{0,3,0},{6,3,0},{0,3,6}}};
    std::vector<Triangle> surface;
    append_box_surface(surface,{2,2,2},{{{0.5f,0,0},{0,1,0},{0,0,0.5f}}});
    CHECK_TRUE(ground_height(surface,{2,3.25f,2},2.75f).has_value());
    CHECK_TRUE(!has_walkable_support(surface,roof));
    surface.push_back(roof);
    CHECK_TRUE(has_walkable_support(surface,roof));
    WalkController body;
    body.position = {4.8f,8,0.45f};
    for (int i = 0; i < 130 && !body.grounded; ++i) body.step(surface,{},false,1.0f/120);
    CHECK_TRUE(body.grounded && std::abs(body.position[1]-3) < 0.001f);
}

OPENUSM_TEST(WalkController, swing_slack_follows_the_constraint_origin_and_clears_on_release) {
    using namespace openusm::world;
    WalkController body;
    body.web_anchor = Point{0,9.15f,0};
    body.web_length = 9;
    CHECK_TRUE(std::abs(body.web_slack()-1) < 0.0001f);
    body.position[1] = -1;
    CHECK_TRUE(body.web_slack() < 0.0001f);
    body.vertical_speed = -2;
    TraversalInput hold;
    hold.ability = true;
    body.web_held = true;
    body.step_traversal({},hold,1.0f/120);
    CHECK_TRUE(body.web_anchor && std::abs(body.position[1]+1) < 0.001f && body.web_slack() < 0.001f);
    body.step_traversal({}, {}, 1.0f/120);
    CHECK_TRUE(!body.web_anchor && body.web_slack() == 0);
}

OPENUSM_TEST(WalkController, running_off_an_edge_starts_the_type_0_jump) {
    // 0x4D1A30 leaves him no speed of the clip's, 0x469951 picks type 0 and
    // jump_fall_height / _distance are both 0: he drops with the air control.
    using namespace openusm::world;
    std::vector<Triangle> surface;
    append_box_surface(surface,{0,-1,0},{{{2,0,0},{0,1,0},{0,0,2}}});
    const JumpProfile profile{6,16,5,7,5,0,9.8f,3,2,3.78f,8.5f,3.75f,2.25f,45,0,2,0.5f,0.6f,0.6f};
    WalkController body;
    body.position = {0,0,1.8f};
    body.grounded = true;
    body.jump_type = 1;  // of the last jump
    TraversalInput input;
    input.jump_profile = &profile;
    input.movement = {0,0,1};
    input.root_motion = Point{0,0,0.07f};
    for (int i = 0; i < 60 && body.grounded; ++i) body.step_traversal(surface,input,1.0f/120);
    CHECK_TRUE(!body.grounded && body.profiled_jump && body.jump_type == 0);
    CHECK_TRUE(std::hypot(body.momentum[0],body.momentum[2]) < 0.01f && std::abs(body.vertical_speed) < 1);
    CHECK_TRUE(body.jets_scale == 0.4f && body.air_jump_available);
}

OPENUSM_TEST(WalkController, segment_enters_rotated_box_from_side_or_roof) {
    using namespace openusm::world;
    const YawBox box{{2,1,3},{1,1,3},1.57079632679f};
    const auto side = box_entry(box,{2,1,0},{2,1,6});
    CHECK_TRUE(side && std::abs(side->fraction-1.0f/3.0f) < 0.001f && side->normal[2] < -0.999f);
    const auto roof = box_entry(box,{2,4,3},{2,-1,3});
    CHECK_TRUE(roof && std::abs(roof->point[1]-2) < 0.001f && roof->normal[1] == 1);
    CHECK_TRUE(!box_entry(box,{2,3,0},{2,3,6}));
    CHECK_TRUE(!box_entry(box,{2,1,3},{2,1,6}));
    CHECK_TRUE(!box_entry(box,{2,2,0},{2,2,6}));
}

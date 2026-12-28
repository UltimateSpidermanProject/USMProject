// The characters who follow a path_graph (engine/world/path_follow) and the
// actions its nodes carry (engine/format/path_graph).

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "core/retail_string_hash.h"
#include "format/map_triggers.h"
#include "format/path_graph.h"
#include "format/pc_scene.h"
#include "format/pcpack_payload.h"
#include "format/placed_entities.h"
#include "test_harness.h"
#include "world/path_follow.h"
#include "world/script_actors.h"

namespace {
using namespace openusm;
using format::PathGraph;
using world::PathFollower;

// n nodes 10 m apart along x.
PathGraph line(std::size_t n) {
    PathGraph g;
    for (std::size_t i = 0; i < n; ++i) {
        PathGraph::Node node;
        node.position = {static_cast<float>(i) * 10.0f, 0, 0};
        if (i) node.edges.push_back(static_cast<std::uint16_t>(i - 1));
        if (i + 1 < n) {
            node.edges.push_back(static_cast<std::uint16_t>(i));
            g.edges.push_back({10.0f, static_cast<std::int16_t>(i), static_cast<std::int16_t>(i + 1)});
        }
        g.nodes.push_back(node);
    }
    return g;
}

std::vector<std::uint8_t> read_file(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}
std::optional<std::vector<std::uint8_t>> graph_bytes(const std::vector<std::uint8_t>& pack, std::uint32_t name) {
    const auto rows = format::parse_pcpack_directory(pack.data(), pack.size());
    if (!rows) return std::nullopt;
    for (const auto& row : rows->generic_entries)
        if (row.key_type == format::kPathGraphResource && row.name_hash == name)
            if (const auto view = format::pcpack_payload_view(pack.data(), pack.size(), row))
                return std::vector<std::uint8_t>(view->data, view->data + view->size);
    return std::nullopt;
}
}  // namespace

OPENUSM_TEST(PathFollow, runs_to_the_end_and_stops) {
    PathFollower f(line(4), 0);
    f.speed = 10;
    f.radius = 1;
    world::ScriptVector3 at{};
    int frames = 0;
    while (frames < 1000 && f.step(at, 0.1f)) ++frames;
    CHECK_TRUE(f.done());
    CHECK_FALSE(f.left());
    CHECK_TRUE(at.x > 28.9f && at.x < 30.01f);
}

// Started in the middle: an edge that is one-way is not left by its closed end (0x5D8D54).
OPENUSM_TEST(PathFollow, a_one_way_edge_is_not_run_backwards) {
    const auto end_of = [](std::int16_t closed, std::size_t way) {
        auto g = line(5);
        for (auto& edge : g.edges) edge.closed = closed;
        PathFollower f(std::move(g), 2, [way](std::size_t) { return way; });
        f.speed = 10;
        world::ScriptVector3 p{20, 0, 0};
        for (int i = 0; i < 600 && !f.done(); ++i) static_cast<void>(f.step(p, 0.05f));
        return p.x;
    };
    for (const std::size_t way : {std::size_t{0}, std::size_t{1}}) {
        CHECK_TRUE(end_of(1, way) > 35.0f);
        CHECK_TRUE(end_of(0, way) < 5.0f);
    }
    CHECK_TRUE(end_of(-1, 0) < 5.0f);   // control: both ways, the draw decides
    CHECK_TRUE(end_of(-1, 1) > 35.0f);
}

// 0x5DAFC0: at a fork the first way is taken more often than the others.
OPENUSM_TEST(PathFollow, the_first_way_of_a_fork_is_the_likelier) {
    std::uint32_t seed = 1;
    const auto rand = [&seed](std::size_t n) {
        seed = seed * 214013u + 2531011u;
        return static_cast<std::size_t>((seed >> 16) & 0x7FFF) * n / 32768u;
    };
    int first = 0;
    for (int run = 0; run < 2000; ++run) {
        PathFollower f(line(3), 1, rand);
        world::ScriptVector3 p{10, 0, 0};
        f.speed = 10;
        for (int i = 0; i < 60 && !f.done(); ++i) static_cast<void>(f.step(p, 0.05f));
        first += p.x < 5.0f;
    }
    CHECK_TRUE(first > 1420 && first < 1580);  // three in four
}

// S04: Rhino runs 0 to 7, wherever he joins the path.
OPENUSM_TEST(PathFollowCorpus, rhinos_path_goes_one_way) {
    const auto* corpus = std::getenv("OPENUSM_CORPUS");
    if (!corpus || !*corpus) SKIP_AT("set OPENUSM_CORPUS for the packs");
    const auto pack = read_file(std::filesystem::path(corpus) / "PK_S04_RHINO_BEATDOWN.PCPACK");
    const auto bytes = graph_bytes(pack, retail_hash("s04_rhino_path"));
    CHECK_TRUE(bytes.has_value());
    const auto graph = format::parse_path_graph(bytes->data(), bytes->size());
    CHECK_TRUE(static_cast<bool>(graph));
    CHECK_EQ(graph->nodes.size(), std::size_t{8});
    for (const auto& edge : graph->edges) CHECK_TRUE(edge.closed == 0 && edge.a == edge.b + 1);
    for (const std::size_t way : {std::size_t{0}, std::size_t{1}}) {
        PathFollower f(*graph, 2, [way](std::size_t) { return way; });
        f.speed = 10;
        world::ScriptVector3 p{graph->nodes[2].position[0], graph->nodes[2].position[1], graph->nodes[2].position[2]};
        for (int i = 0; i < 2000 && !f.done(); ++i) static_cast<void>(f.step(p, 0.05f));
        CHECK_TRUE(f.done());
        CHECK_TRUE(std::abs(p.x - graph->nodes[7].position[0]) <= f.radius);
    }
}

OPENUSM_TEST(PathFollow, a_node_holds_him_or_ends_the_machine) {
    auto graph = line(4);
    graph.nodes[1].action = graph.nodes[2].action = true;
    graph.nodes[1].state = 1;
    graph.nodes[2].state = 2;
    graph.nodes[1].script = "stop_me";
    PathFollower f(graph, 0);
    f.speed = 10;
    f.radius = 1;
    bool open = false;
    int called = 0;
    f.on_arrival = [&](const PathGraph::Node& node) { called += node.script == "stop_me"; };
    f.at_node = [&](const PathGraph::Node& node) {
        return node.state == 2 ? PathFollower::Verdict::Leave : open ? PathFollower::Verdict::Go : PathFollower::Verdict::Stay;
    };
    world::ScriptVector3 at{};
    for (int i = 0; i < 100; ++i) CHECK_TRUE(f.step(at, 0.1f).has_value());
    CHECK_TRUE(f.waiting());
    CHECK_TRUE(at.x < 10.01f);
    CHECK_EQ(called, 1);  // once, however long he waits
    open = true;
    for (int i = 0; i < 100 && f.step(at, 0.1f); ++i) {}
    CHECK_TRUE(f.left());
    CHECK_FALSE(f.done());
    CHECK_TRUE(at.x > 18.9f && at.x < 20.01f);
    // The machine again: he goes on past the node where he left it.
    f.resume();
    CHECK_FALSE(f.left());
    for (int i = 0; i < 100 && f.step(at, 0.1f); ++i) {}
    CHECK_TRUE(f.done());
}

OPENUSM_TEST(PathFollow, a_leap_lands_where_its_time_says) {
    PathFollower f(line(3), 1);
    f.speed = 10;
    f.radius = 1;
    int leaps = 0;
    f.leap = [&](const world::ScriptVector3&, const std::array<float, 3>&) -> std::optional<PathFollower::Leap> {
        if (leaps++) return std::nullopt;
        return PathFollower::Leap{{5, 4.9f, 0}, 9.8f, 1.0f};
    };
    world::ScriptVector3 at{};
    float top = 0;
    for (int i = 0; i < 20; ++i) {
        CHECK_TRUE(f.step(at, 0.05f).has_value());
        top = std::max(top, at.y);
    }
    CHECK_FALSE(f.leaping());
    CHECK_TRUE(std::fabs(at.x - 5) < 0.01f);
    CHECK_TRUE(std::fabs(at.y) < 0.01f);
    CHECK_TRUE(std::fabs(top - 1.225f) < 0.01f);  // v^2 / 2g
}

// Every path_graph of the game reads to its last byte, with its waiting nodes.
OPENUSM_TEST(PathFollowCorpus, every_graph_of_the_game_parses) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the packs");
    std::size_t scripts = 0, graphs = 0, waits = 0, empties = 0, params = 0;
    for (const char* file : {"PK_V07_ELECTRO_CHASE", "PK_S07_GG_VS_SPIDEY", "PK_S05_SKY_CHASE", "PK_S03_RHINO_RAMPAGE_ENC",
                             "PK_S11_DEFEND_SABLE", "PK_V10_BEETLE_BATTLE", "PK_V12_VENVSCAR", "PK_S06_SKYSCRAPER_BATTLE"}) {
        const auto pack = read_file(std::filesystem::path(root) / (std::string(file) + ".PCPACK"));
        const auto rows = format::parse_pcpack_directory(pack.data(), pack.size());
        CHECK_MSG(static_cast<bool>(rows), file);
        if (!rows) continue;
        for (const auto& row : rows->generic_entries) {
            if (row.key_type != format::kPathGraphResource) continue;
            const auto view = format::pcpack_payload_view(pack.data(), pack.size(), row);
            if (!view) continue;
            const auto graph = format::parse_path_graph(view->data, view->size);
            CHECK_MSG(static_cast<bool>(graph), file);
            if (!graph) continue;
            ++graphs;
            for (const auto& node : graph->nodes) {
                if (!node.action) continue;
                scripts += !node.script.empty();
                params += node.params.size();
                waits += node.state == retail_hash("wait_for_player") || node.state == retail_hash("wait_for_tam");
                empties += node.state == retail_hash("EMPTY");
            }
        }
    }
    std::printf("    [path_follow] graphs=%zu scripts=%zu waits=%zu empties=%zu params=%zu\n", graphs, scripts, waits, empties, params);
    CHECK_TRUE(graphs >= 25);
    CHECK_TRUE(scripts >= 90);
    CHECK_TRUE(waits > 0);
    CHECK_TRUE(empties > 0);
    CHECK_TRUE(params > 0);
}

OPENUSM_TEST(PathFollow, a_new_start_can_redirect_a_flying_actor_outside_the_wait_radius) {
    PathFollower f(line(4), 0);
    f.speed = 10.0f;
    f.radius = 1.0f;
    f.weight = world::flight::Params{30.0f, 20.0f, 50.0f, 0.1f, 0.1f, 0.0f, false};
    world::ScriptVector3 pos{};
    constexpr float dt = 1.0f / 120.0f;
    for (int i = 0; i < 60; ++i) f.step(pos, dt);
    CHECK_FALSE(f.waiting());
    CHECK_EQ(f.node().value_or(99), std::size_t{1});
    f.resume(2);
    CHECK_EQ(f.node().value_or(99), std::size_t{2});
    const auto before = pos.x;
    f.step(pos, dt);
    CHECK_TRUE(pos.x - before > 9.0f * dt);  // the flight did not restart from rest
    f.resume(999);
    CHECK_EQ(f.node().value_or(99), std::size_t{2});
}

OPENUSM_TEST(PathFollowCorpus, beetle_and_johnny_honor_the_requested_restart_only_on_machine_change) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the packs");
    const auto run = [&](const char* pack_name, std::uint32_t graph_key, const char* name,
                         const char* type, const char* machine) {
        const auto pack = read_file(std::filesystem::path(root) / pack_name);
        const auto bytes = graph_bytes(pack, graph_key);
        CHECK_TRUE(bytes.has_value());
        if (!bytes) return;
        const auto graph = format::parse_path_graph(bytes->data(), bytes->size());
        CHECK_TRUE(graph && graph->nodes.size() > 2);
        if (!graph || graph->nodes.size() <= 2) return;
        world::MissionWorld city;
        const auto id = city.create_entity({}, type, std::string(name));
        auto* e = city.entity(id);
        e->path_graph = "fixture";  // resolver below returns the selected PC graph
        e->path_start = 0;
        const auto& start = graph->nodes[0].position;
        e->position = {start[0], start[1], start[2]};
        e->base_machines = {machine};
        world::ScriptActors actors;
        const auto resolve = [&](const std::string&) { return bytes; };
        const auto step = [&](std::size_t expected) {
            actors.step(city, 1.0f / 120.0f, resolve);
            const auto* path = actors.path_of(id);
            CHECK_TRUE(path && path->node().value_or(99) == expected);
        };
        step(1);
        e->path_start = 2;
        step(1);
        ++e->machine_changes;
        step(2);
        ++e->machine_changes;
        step(2);
    };
    run("PK_V10_BEETLE_BATTLE.PCPACK", retail_hash("v10_final_path"), "BEETLE", "characters\\beetle\\beetle", "beetle_chase");
    // The 88-node graph ending with race0_finish.
    run("PK_LM_STORM_RACES.PCPACK", 0x7A3C42F9u, "JOHNNY_STORM", "characters\\johnny_storm\\johnny_storm", "electro_fly");
}

// V07: Electro waits at the nodes that ask for the hero until the script
// says he is there.
OPENUSM_TEST(PathFollowCorpus, electro_waits_for_the_player_on_his_path) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the packs");
    const auto pack = read_file(std::filesystem::path(root) / "PK_V07_ELECTRO_CHASE.PCPACK");
    const auto bytes = graph_bytes(pack, retail_hash("v07_electro_path01"));
    CHECK_TRUE(bytes.has_value());
    if (!bytes) return;
    world::MissionWorld city;
    const auto electro = city.create_entity({}, "characters\\electro\\electro_v07", std::string("ELECTRO"));
    auto* e = city.entity(electro);
    const auto graph = format::parse_path_graph(bytes->data(), bytes->size());
    CHECK_TRUE(static_cast<bool>(graph));
    if (!graph) return;
    e->path_graph = "V07_ELECTRO_PATH01";
    e->path_start = 0;
    e->position = {graph->nodes[0].position[0], graph->nodes[0].position[1], graph->nodes[0].position[2]};
    e->base_machines = {"electro_chase"};
    world::ScriptActors actors;
    const auto path = [&](const std::string&) { return bytes; };
    const auto run = [&](float seconds) {
        for (float t = 0; t < seconds; t += 1.0f / 30.0f) actors.step(city, 1.0f / 30.0f, path);
    };
    run(120);
    const auto* follower = actors.path_of(electro);
    CHECK_TRUE(follower && follower->waiting());
    const auto held = e->position;
    run(5);
    CHECK_TRUE(std::fabs(e->position.x - held.x) + std::fabs(e->position.z - held.z) < 0.01f);
    e->ai_int[retail_hash("player_here")] = 1;
    run(5);
    CHECK_TRUE(std::fabs(e->position.x - held.x) + std::fabs(e->position.z - held.z) > 5.0f);
}

// State 0x34 (0x4C9010 / 0x4C9220): 20 hit points a second at first, slower
// the more it gave back, 300 in all and never over his maximum.
OPENUSM_TEST(PathFollow, carnage_heals_at_the_retail_rate) {
    world::MissionWorld city;
    const auto carnage = city.create_entity({}, "characters\\carnage\\carnage", std::string("CARNAGE"));
    auto* e = city.entity(carnage);
    const auto hp = world::script_string_hash(std::string("HIT_POINTS")), most = world::script_string_hash(std::string("MAX_HIT_POINTS"));
    e->ifc[most] = 1000.0f;
    e->ifc[hp] = 89.0f;
    e->base_machines = {"carnage_heal"};
    world::ScriptActors actors;
    const auto run = [&](float seconds) {
        for (float t = 0; t < seconds; t += 1.0f / 30.0f)
            actors.step(city, 1.0f / 30.0f, [](const std::string&) { return std::optional<std::vector<std::uint8_t>>{}; });
    };
    run(1);
    CHECK_TRUE(e->ifc[hp] > 107.0f && e->ifc[hp] < 110.0f);
    run(5);
    CHECK_TRUE(e->ifc[hp] > 180.0f && e->ifc[hp] < 200.0f);
    run(200);
    CHECK_TRUE(e->ifc[hp] > 388.0f && e->ifc[hp] < 390.5f);
    e->base_machines = {"idle"};
    run(1);
    e->base_machines = {"carnage_heal"};
    e->ifc[most] = 400.0f;
    run(20);
    CHECK_TRUE(e->ifc[hp] == 400.0f);
}

// The volumes of the map: 68, S04's wet cement among them.
OPENUSM_TEST(MapTriggersCorpus, the_map_has_the_places_the_chapters_look_for) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the packs");
    const auto pack = read_file(std::filesystem::path(root) / "CITY_ARENA.PCPACK");
    const auto rows = format::parse_pcpack_directory(pack.data(), pack.size());
    CHECK_TRUE(static_cast<bool>(rows));
    if (!rows) return;
    std::vector<format::MapTrigger> zones;
    for (const auto& row : rows->generic_entries)
        if (row.key_type == format::kMapTriggerResource)
            if (const auto view = format::pcpack_payload_view(pack.data(), pack.size(), row)) {
                const auto read = format::parse_map_triggers(view->data, view->size);
                CHECK_TRUE(static_cast<bool>(read));
                if (read) zones = *read;
            }
    CHECK_EQ(zones.size(), std::size_t{68});
    for (const auto& zone : zones) CHECK_FALSE(zone.dry);
    // S03's pit lies under the sea level: IL's first version marks it dry.
    const auto district = read_file(std::filesystem::path(root) / "IL_V1.PCPACK");
    const auto entries = format::parse_pcpack_directory(district.data(), district.size());
    CHECK_TRUE(static_cast<bool>(entries));
    if (!entries) return;
    bool pit = false;
    for (const auto& row : entries->generic_entries)
        if (row.key_type == 10 && row.name_hash == openusm::retail_hash("il_v1"))
            if (const auto view = format::pcpack_payload_view(district.data(), district.size(), row))
                if (const auto scene = format::parse_pc_scene_terrain(view->data, view->size))
                    for (const auto& zone : scene->triggers) pit = pit || (zone.dry && zone.contains({-930.9f, -4.0f, -177.6f}));
    CHECK_TRUE(pit);
    world::MissionWorld world;
    world.set_map_triggers(zones);
    const auto cement = world.find_entity_by_name(world::script_string_hash(std::string("S04_CEMENT_01")));
    CHECK_TRUE(cement != 0);
    CHECK_EQ(world.find_entity_by_name(world::script_string_hash(std::string("S04_CEMENT_01"))), cement);
    CHECK_TRUE(world.trigger_holds(cement, {-1237.5f, 3.0f, -637.0f}));
    CHECK_TRUE(world.trigger_holds(cement, {-1229.0f, 3.0f, -645.0f}));
    CHECK_FALSE(world.trigger_holds(cement, {-1220.0f, 3.0f, -637.0f}));
    CHECK_EQ(world.find_entity_by_name(world::script_string_hash(std::string("NO_SUCH_PLACE"))), 0u);
}

// V10 distance_checker @349e asks for 40 m/s. A node with goto_radius 8
// is entered before the movement has finished braking (deceleration 20).
OPENUSM_TEST(PathFollow, coasting_outside_a_wait_node_does_not_restart_the_approach) {
    for (const int hz : {30, 60, 120}) {
        auto graph = line(3);
        graph.nodes[1].position[0] = 50.0f;
        graph.nodes[1].action = true;
        graph.nodes[2].position[0] = 140.0f;
        PathFollower f(std::move(graph), 0);
        f.speed = 40.0f;
        f.radius = 8.0f;
        f.weight = world::flight::Params{30.0f, 20.0f, 50.0f, 0.1f, 0.1f, 0.0f, false};
        int arrivals = 0;
        f.on_arrival = [&](const PathGraph::Node& node) { if (node.action) ++arrivals; };
        f.at_node = [](const PathGraph::Node&) { return PathFollower::Verdict::Stay; };
        world::ScriptVector3 pos{};
        const float dt = 1.0f / static_cast<float>(hz);
        for (int i = 0; i < 7 * hz; ++i) f.step(pos, dt);
        CHECK_EQ(arrivals, 1);
        CHECK_TRUE(pos.x > 58.0f);  // actually coasted out of the radius
        CHECK_TRUE(f.waiting());
        const auto held = pos.x;
        for (int i = 0; i < hz; ++i) f.step(pos, dt);
        CHECK_TRUE(std::abs(pos.x - held) < 0.01f);
        f.resume();
        CHECK_EQ(f.node().value_or(99), std::size_t{2});
        CHECK_FALSE(f.waiting());
    }
}

// V10's Beetle: he holds at a node, attacks on another machine, and goes on
// when the script puts him back on beetle_chase.
OPENUSM_TEST(PathFollow, a_restarted_machine_leaves_the_node_it_waited_at) {
    auto graph = line(3);
    graph.nodes[1].action = true;
    PathFollower f(graph, 0);
    f.speed = 10;
    f.radius = 1;
    f.at_node = [](const PathGraph::Node&) { return PathFollower::Verdict::Stay; };
    world::ScriptVector3 at{};
    for (int i = 0; i < 100; ++i) f.step(at, 0.1f);
    CHECK_TRUE(f.waiting());
    CHECK_EQ(f.node().value_or(99), std::size_t{1});
    f.resume();
    CHECK_EQ(f.node().value_or(99), std::size_t{2});
    for (int i = 0; i < 100 && f.step(at, 0.1f); ++i) {}
    CHECK_TRUE(f.done());
}

// Pieces the scripts look for, where the map has them.
OPENUSM_TEST(MapTriggersCorpus, named_pieces_of_the_map_have_their_place) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the packs");
    const auto find = [&](const char* pack_name, const char* name) -> std::optional<format::NamedPlacement> {
        const auto pack = read_file(std::filesystem::path(root) / (std::string(pack_name) + ".PCPACK"));
        const auto rows = format::parse_pcpack_directory(pack.data(), pack.size());
        if (!rows) return std::nullopt;
        for (const auto& row : rows->generic_entries)
            if (row.key_type == format::kPlacedEntityResource)
                if (const auto view = format::pcpack_payload_view(pack.data(), pack.size(), row))
                    if (auto found = format::find_named_placement(view->data, view->size, retail_hash(name))) return found;
        return std::nullopt;
    };
    const auto tank = find("GN", "GN_GASTANK");
    CHECK_TRUE(tank.has_value());
    if (tank) {
        CHECK_TRUE(std::fabs(tank->entity.position()[0] + 1266.79f) < 0.1f);
        CHECK_TRUE(std::fabs(tank->entity.position()[2] + 653.17f) < 0.1f);
        CHECK_TRUE(tank->visible);
    }
    // The broken wall waits for Rhino, the whole one does not.
    const auto broken = find("HL_V2", "HL_CRUSHEDWALL"), whole = find("HL_V2", "HL_CRUSHEDWALL_CLEAN");
    CHECK_TRUE(broken && !broken->visible);
    CHECK_TRUE(whole && whole->visible);
    CHECK_FALSE(find("GN", "NO_SUCH_PIECE").has_value());
    const auto door = find("ZG_INT_A", "ZG_INT_A_ZGA_DOOR"), light = find("GK_V2", "GK_TRAFFICLIGHTA_DMG");
    CHECK_TRUE(door && std::fabs(door->entity.position()[1] + 100.0f) < 0.1f && std::fabs(door->entity.position()[2] - 3305.1f) < 0.1f);
    CHECK_TRUE(light && std::fabs(light->entity.position()[0] + 654.0f) < 0.1f);
    world::MissionWorld world;
    world.map_place = [&](const std::string& name) -> std::optional<world::MissionWorld::MapPlace> {
        const auto found = find("GN", name.c_str());
        if (!found) return std::nullopt;
        const auto p = found->entity.position(), f = found->entity.facing();
        return world::MissionWorld::MapPlace{{p[0], p[1], p[2]}, {f[0], f[1], f[2]}, found->visible};
    };
    const auto handle = world.find_named("GN_GASTANK");
    CHECK_TRUE(handle != 0);
    CHECK_EQ(world.find_named("gn_gastank"), handle);
    CHECK_EQ(world.find_named("NO_SUCH_PIECE"), 0u);
}

// What the artists placed besides the packed scenery: single things, the
// composites with a mesh per member, and the poles made from a shared ENTITY.
OPENUSM_TEST(MapTriggersCorpus, the_objects_of_the_districts_have_their_meshes) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the packs");
    const auto arena = read_file(std::filesystem::path(root) / "CITY_ARENA.PCPACK");
    std::size_t singles = 0, composites = 0, pieces = 0, poles = 0, lamps = 0;
    const auto resource_parts = [](const std::vector<std::uint8_t>& pack, std::uint32_t name) {
        if (const auto rows = format::parse_pcpack_directory(pack.data(), pack.size()))
            for (const auto& row : rows->generic_entries)
                if (row.key_type == 4 && row.name_hash == name && row.payload_size)
                    if (const auto view = format::pcpack_payload_view(pack.data(), pack.size(), row))
                        return format::parse_entity_parts(view->data, view->size);
        return std::vector<format::PcSceneEntity::Part>{};
    };
    const auto pole = resource_parts(arena, retail_hash("POWERPOLEA"));
    CHECK_EQ(pole.size(), std::size_t{1});
    CHECK_EQ(pole.empty() ? 0u : pole.front().mesh, retail_hash("powerpolea000"));
    for (const auto& file : std::filesystem::directory_iterator(root)) {
        const auto stem = file.path().stem().string();
        if (stem.size() != 2 || file.path().extension() != ".PCPACK") continue;
        const auto pack = read_file(file.path());
        const auto rows = format::parse_pcpack_directory(pack.data(), pack.size());
        if (!rows) continue;
        for (const auto& row : rows->generic_entries) {
            if (row.key_type != format::kPlacedEntityResource || !row.payload_size) continue;
            const auto view = format::pcpack_payload_view(pack.data(), pack.size(), row);
            const auto entities = view ? format::parse_pc_scene_entities(view->data, view->size)
                                       : Result<std::vector<format::PcSceneEntity>>(view.error());
            if (!entities) continue;
            for (const auto& e : *entities) {
                singles += e.class_id == 3 && e.parts.size() == 1;
                composites += e.class_id == 5 && !e.parts.empty();
                poles += e.entity_resource == retail_hash("POWERPOLEA");
                pieces += e.parts.size();
                for (const auto& part : e.parts) {
                    // A lamp stands on the street, near where it is.
                    CHECK_TRUE(std::isfinite(part.transform[12]) && std::fabs(part.transform[12]) < 10000.0f);
                    lamps += part.mesh == retail_hash("streetlampa000") || part.mesh == retail_hash("strtlampa000");
                }
            }
        }
    }
    std::printf("    [map objects] singles=%zu composites=%zu pieces=%zu poles=%zu lamps=%zu\n", singles, composites, pieces, poles, lamps);
    CHECK_TRUE(singles > 700);
    CHECK_TRUE(composites > 2000);
    CHECK_TRUE(poles > 70);
    CHECK_TRUE(lamps > 500);
}

// With the weight of their Fly clips the Beetle and Electro still get to every
// node of the routes they fly: nobody is left going round one.
OPENUSM_TEST(PathFollowCorpus, a_flight_with_weight_reaches_every_node) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the routes");
    struct Route { const char *pack, *graph; float radius; bool beetle; std::vector<float> speeds; };
    const world::flight::Params beetle{30.0f, 20.0f, 50.0f, 0.1f, 0.1f, 0.0f, false};
    const auto electro = *world::flight::class_params(0x1FA);
    std::vector<Route> routes;
    for (const char* g : {"S05_TO_TAM1", "S05_TO_ENC1", "S05_TO_TAM2B", "S05_TO_TAM3", "S05_TO_TAM4", "S05_TAM4_PANEL", "S05_TO_ENC2", "S05_TO_TAM5",
                          "S05_TO_TAM6", "S05_TO_ENC3", "S05_TO_DITKO", "S05_TO_SKYSCRAPER"})
        routes.push_back({"PK_S05_SKY_CHASE", g, 6.0f, true, {16.0f, 30.0f}});
    routes.push_back({"PK_V10_BEETLE_BATTLE", "V10_FINAL_PATH", 6.0f, true, {16.0f, 30.0f}});
    routes.push_back({"PK_V07_ELECTRO_CHASE", "V07_ELECTRO_PATH01", 2.0f, false, {5.0f, 16.0f, 25.0f, 30.0f}});
    int found = 0;
    for (const auto& route : routes) {
        const auto pack = read_file(std::filesystem::path(root) / (std::string(route.pack) + ".PCPACK"));
        const auto bytes = graph_bytes(pack, retail_hash(route.graph));
        if (!bytes) continue;
        const auto graph = format::parse_path_graph(bytes->data(), bytes->size());
        CHECK_TRUE(static_cast<bool>(graph));
        ++found;
        for (const float speed : route.speeds) {
            float worst = 0.0f;
            std::size_t at = 0;
            for (std::size_t start = 0; start < graph->nodes.size(); ++start)
                for (std::size_t way = 0; way < 3; ++way) {
                    PathFollower f(*graph, static_cast<int>(start), [way](std::size_t n) { return way % n; });
                    f.speed = speed;
                    f.radius = route.radius;
                    f.weight = route.beetle ? beetle : electro;
                    const auto& from = graph->nodes[start].position;
                    world::ScriptVector3 position{from[0], from[1], from[2]};
                    auto node = f.node();
                    float leg = 0.0f;
                    for (int frame = 0; frame < 60 * 60 && f.step(position, 1.0f / 60); ++frame) {
                        leg = f.node() == node ? leg + 1.0f / 60 : 0.0f;
                        node = f.node();
                        if (leg > worst) worst = leg, at = node.value_or(0);
                    }
                }
            std::printf("    [flight] %s at %.0f m/s: the longest leg takes %.1f s, to node %zu\n", route.graph, static_cast<double>(speed),
                        static_cast<double>(worst), at);
            CHECK_TRUE(worst < 30.0f);
        }
    }
    CHECK_EQ(found, 14);
}

// sh02_breakin_thugs: two of the four walk round the roof until they see him
// (noncombat_idle 0x4484D7, patrol 0x6CEF56 with target_stops_patrol).
OPENUSM_TEST(PathFollowCorpus, a_thug_walks_his_round_of_the_roof_until_he_sees_an_enemy) {
    const auto* corpus = std::getenv("OPENUSM_CORPUS");
    if (!corpus || !*corpus) SKIP_AT("set OPENUSM_CORPUS for the packs");
    const auto pack = read_file(std::filesystem::path(corpus) / "PK_SH02_BREAKIN_THUGS.PCPACK");
    const auto bytes = graph_bytes(pack, retail_hash("ph_roofpath_0001"));
    CHECK_TRUE(bytes.has_value());
    const auto graph = format::parse_path_graph(bytes->data(), bytes->size());
    CHECK_TRUE(static_cast<bool>(graph) && graph->nodes.size() >= 2);
    world::MissionWorld w;
    world::ScriptActors actors;
    const auto person = [&](world::ai_team::Team team, const std::array<float, 3>& at) {
        const auto who = w.create_entity({}, "characters\\gang_mercs_base\\gang_mercs_base", std::string("thug"));
        auto& e = *w.entity(who);
        e.team = static_cast<int>(team);
        e.position = {at[0], at[1], at[2]};
        e.ifc[world::script_string_hash(std::string("HIT_POINTS"))] = 21.0f;
        return who;
    };
    const auto thug = person(world::ai_team::Team::GangMerc, graph->nodes[0].position);
    w.entity(thug)->path_graph = "ph_roofpath_0001";
    w.entity(thug)->inode_float["biped_layer/default_goto_speed"] = 2.0f;
    w.entity(thug)->ai_int[world::script_string_hash(std::string("target_stops_patrol"))] = 1;
    const auto step = [&] { actors.step(w, 1.0f / 30.0f, [&](const std::string&) { return bytes; }); };
    std::set<std::size_t> visited;
    float ran = 0.0f;
    for (int i = 0; i < 30 * 120; ++i) {
        const auto before = w.entity(thug)->position;
        step();
        const auto& now = w.entity(thug)->position;
        ran += std::hypot(now.x - before.x, now.z - before.z);
        for (std::size_t n = 0; n < graph->nodes.size(); ++n)
            if (std::hypot(graph->nodes[n].position[0] - now.x, graph->nodes[n].position[2] - now.z) < 1.6f) visited.insert(n);
    }
    CHECK_EQ(visited.size(), graph->nodes.size());
    CHECK_TRUE(ran > 200.0f && ran < 245.0f);  // 2 m/s, never still
    const auto cop = person(world::ai_team::Team::Police, graph->nodes[0].position);
    for (int i = 0; i < 30; ++i) {
        const auto& at = w.entity(thug)->position;
        w.entity(cop)->position = {at.x + w.entity(thug)->facing.x * 5.0f, at.y, at.z + w.entity(thug)->facing.z * 5.0f};
        step();
    }
    CHECK_TRUE(!actors.way_of(thug));
}

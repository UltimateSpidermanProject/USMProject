// world/pedestrians: the retail pool of ten, its spawning, walking, crossing,
// reactions and removal. Synthetic graphs test the rules; the corpus case runs
// the whole population on the CITY_ARENA graph and measures it.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/pc_scene.h"
#include "format/pcanim.h"
#include "format/pcanim_preview.h"
#include "format/pcmesh.h"
#include "format/pcmesh_vertex.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "test_harness.h"
#include "world/als_machine.h"
#include "world/pedestrians.h"

using namespace openusm;
using namespace openusm::world;
using namespace openusm::world::peds;

namespace {

struct Rand {
    std::uint32_t seed = 1;
    int operator()() { seed = seed * 214013u + 2531011u; return static_cast<int>((seed >> 16) & 0x7FFFu); }
};

format::PcTrafficWalkway lane(std::vector<Vec> nodes) {
    format::PcTrafficWalkway out;
    out.nodes = std::move(nodes);
    return out;
}

// One straight pavement along +z, 100 m, no junctions.
format::PcTrafficGraph street() {
    format::PcTrafficGraph graph;
    graph.walkways.push_back(lane({{0, 0, 0}, {0, 0, 50}, {0, 0, 100}}));
    return graph;
}

Environment surroundings(const format::PcTrafficGraph& graph, Rand& rand) {
    Environment env;
    env.graph = &graph;
    env.floor = [](const Vec&, float) { return std::optional<float>(0.0f); };
    env.clear = [](const Vec&, const Vec&) { return true; };
    env.clip_length = [](std::size_t, Clip) { return 1.0f; };
    env.rand = [&rand] { return rand(); };
    return env;
}

// A hero far enough to leave the pedestrian alone and not be greeted.
Hero far_hero(float z = 50) { return {{30, 0, z}, 0, true, false}; }

}  // namespace

OPENUSM_TEST(Pedestrians, density_follows_the_other_actors) {
    CHECK_EQ(density_for(0), 1.0f);
    CHECK_EQ(density_for(3), 1.0f);
    CHECK_TRUE(std::fabs(density_for(4) - 0.8f) < 1e-6f);
    CHECK_TRUE(std::fabs(density_for(6) - 0.4f) < 1e-6f);
    CHECK_EQ(density_for(7), 0.2f);
    Population people;
    people.set_density(density_for(7));
    CHECK_EQ(people.cap(), std::size_t{2});
    people.set_density(5.0f);
    CHECK_EQ(people.cap(), kPoolSize);
}

OPENUSM_TEST(Pedestrians, zones_keep_the_heaviest_and_the_table_is_bounded) {
    Zones zones;
    const int light = zones.add({{0, 0, 0}, 5, 0.3f, 20, 7});
    CHECK_EQ(light, 0);
    CHECK_EQ(zones.add({{9, 0, 0}, 5, 0.9f, 20, 7}), -1);  // the actor has that type already
    const int heavy = zones.add({{0, 0, 0}, 1, 1.0f, 15, 7});
    CHECK_EQ(zones.strongest({0, 0, 14}, light), heavy);
    CHECK_EQ(zones.strongest({0, 0, 18}, heavy), light);
    CHECK_EQ(zones.strongest({0, 0, 30}, light), -1);
    CHECK_EQ(zones.strongest({0, 16, 0}, heavy), light);   // measured in 3D
    zones.move_owner(7, {100, 0, 0});
    CHECK_EQ(zones.strongest({0, 0, 0}, heavy), -1);
    CHECK_EQ(zones.strongest({100, 0, 0}, -1), heavy);
    zones.remove_owner(7, 1);
    CHECK_TRUE(zones.at(heavy) == nullptr && zones.at(light) != nullptr);
    for (int i = 0; i < 100; ++i) zones.add({{float(i) * 5, 0, 0}, 3, 1, 1, 0});
    CHECK_EQ(zones.size(), Zones::kSlots);
    CHECK_TRUE(zones.contains({10, 50, 0}, 3));            // 0x6C49B0 is flat
    CHECK_EQ(zones.add({{-50, 0, 0}, 3, 1, 1, 0}), -1);
}

OPENUSM_TEST(Pedestrians, an_equal_zone_does_not_replace_the_current_one) {
    Zones zones;
    const int first = zones.add({{0, 0, 0}, 5, 1, 20, 1}), second = zones.add({{1, 0, 0}, 1, 1, 20, 2});
    CHECK_EQ(zones.strongest({0, 0, 0}, second), second);
    CHECK_EQ(zones.strongest({0, 0, 0}, first), first);
}

OPENUSM_TEST(Pedestrians, walks_to_the_end_of_a_pavement_and_turns_round) {
    Rand rand;
    const auto graph = street();
    const auto env = surroundings(graph, rand);
    Population people;
    people.create(env.rand);
    people.enable(true);
    Zones zones;
    people.place(1, {0, 0, 40}, 0, env);  // serial 1
    CHECK_TRUE(people.at(1).lane == std::size_t{0});
    float highest = 0, lowest = 1e9f, fastest = 0;
    Vec previous = people.at(1).position;
    for (int i = 0; i < 60 * 180; ++i) {
        people.advance(1.0f / 60, far_hero(), zones, env);
        const auto& at = people.at(1).position;
        highest = std::max(highest, at[2]);
        if (highest > 100) lowest = std::min(lowest, at[2]);
        fastest = std::max(fastest, std::hypot(at[0] - previous[0], at[2] - previous[2]) * 60);
        previous = at;
    }
    CHECK_TRUE(highest > 100 && highest < 101.6f);  // the end node lies 1.5 m further out
    CHECK_TRUE(lowest < 1);
    CHECK_TRUE(fastest <= 2.01f && fastest >= 0.99f);
    CHECK_TRUE(people.at(1).clip <= Clip::walk_m2);
}

OPENUSM_TEST(Pedestrians, somebody_of_a_script_walks_the_pavement_from_where_his_body_is) {
    const auto graph = street();
    Rand rand;
    const auto env = surroundings(graph, rand);
    Population people;
    Zones zones;
    Vec body{0, 0, 40};
    for (int i = 0; i < 300; ++i) {
        const auto* ped = people.drive(3, body, 0.0f, 1.0f / 30.0f, far_hero(-40), zones, env);
        CHECK_TRUE(ped != nullptr);
        // The body gets only half as far as he would have.
        for (std::size_t k = 0; k < 3; ++k) body[k] += 0.5f * (ped->position[k] - body[k]);
    }
    CHECK_TRUE(std::fabs(body[0]) < 1.5f);
    CHECK_TRUE(std::fabs(body[2] - 40) > 5.0f && std::fabs(body[2] - 40) < 15.0f);
    CHECK_EQ(people.active(), std::size_t{1});
}

OPENUSM_TEST(Pedestrians, pace_depends_on_sex_and_pool_number) {
    Rand rand;
    const auto graph = street();
    const auto env = surroundings(graph, rand);
    Zones zones;
    const auto speed = [&](std::size_t index, bool female) {
        Population people;
        people.create(env.rand);
        people.at(index).female = female;
        people.place(index, {0, 0, 10}, 0, env);
        for (int i = 0; i < 30; ++i) people.advance(1.0f / 60, far_hero(), zones, env);
        return people.at(index).speed;
    };
    CHECK_EQ(speed(0, false), 1.5f);
    CHECK_EQ(speed(6, false), 1.5f);
    CHECK_EQ(speed(1, false), 2.0f);
    CHECK_EQ(speed(5, true), 1.0f);
    CHECK_EQ(speed(6, true), 1.25f);
    CHECK_EQ(speed(2, true), 2.0f);
}

OPENUSM_TEST(Pedestrians, danger_makes_them_run_away_or_cower_and_scream) {
    Rand rand;
    const auto graph = street();
    const auto env = surroundings(graph, rand);
    std::size_t fled = 0, cowered = 0, cried = 0;
    for (int run = 0; run < 40; ++run) {
        Population people;
        people.create(env.rand);
        people.place(1, {0, 0, 50}, 0, env);
        Zones zones;
        zones.add({{0, 0, run % 2 ? 48.0f : 27.0f}, 1, 1, 26, 9});
        const float before = 50;
        bool cower = false;
        for (int i = 0; i < 60 * 3; ++i) {
            people.advance(1.0f / 60, far_hero(), zones, env);
            cower |= people.at(1).state == State::cower;
        }
        for (const auto& gab : people.take_gabs())
            cried += gab.request.name == retail_hash("Terror") || gab.request.name == retail_hash("Fear");
        cowered += cower;
        if (!cower) {
            CHECK_TRUE(people.at(1).position[2] > before + 8);  // 4 or 8 m/s, away from the zone
            ++fled;
        }
        if (run % 2) CHECK_FALSE(cower);                          // under 20 m nobody freezes
    }
    CHECK_TRUE(fled > 10 && cowered > 2 && cried > 20);
}

OPENUSM_TEST(Pedestrians, calm_returns_when_the_zone_is_gone) {
    Rand rand;
    const auto graph = street();
    const auto env = surroundings(graph, rand);
    Population people;
    people.create(env.rand);
    people.place(1, {0, 0, 50}, 0, env);
    Zones zones;
    const int zone = zones.add({{0, 0, 40}, 1, 1, 30, 9});
    for (int i = 0; i < 60; ++i) people.advance(1.0f / 60, far_hero(), zones, env);
    CHECK_TRUE(people.at(1).state != State::lane_walk);
    zones.remove(zone);
    for (int i = 0; i < 60 * 20; ++i) people.advance(1.0f / 60, far_hero(), zones, env);
    CHECK_TRUE(people.at(1).state == State::lane_walk);
    CHECK_FALSE(people.at(1).afraid);
}

OPENUSM_TEST(Pedestrians, an_interesting_place_is_looked_at_and_pointed_at) {
    Rand rand;
    const auto graph = street();
    const auto env = surroundings(graph, rand);
    Population people;
    people.create(env.rand);
    people.place(1, {0, 0, 50}, 0, env);
    Zones zones;
    zones.add({{0, 8, 60}, 5, 0.3f, 20, 9});
    bool spot = false, point = false;
    for (int i = 0; i < 60 * 90; ++i) {
        people.advance(1.0f / 60, far_hero(), zones, env);
        spot |= people.at(1).clip == Clip::spot;
        point |= people.at(1).clip == Clip::point_forward;
        CHECK_TRUE(std::fabs(people.at(1).position[2] - 50) < 1.0f);
    }
    CHECK_TRUE(spot && point);
}

OPENUSM_TEST(Pedestrians, a_fast_car_across_the_way_is_dodged_and_a_parked_one_is_not) {
    Rand rand;
    const auto graph = street();
    auto env = surroundings(graph, rand);
    Zones zones;
    const auto dodges = [&](Car car) {
        Population people;
        people.create(env.rand);
        people.place(1, {0, 0, 50}, 0, env);
        env.cars = {car};
        for (int i = 0; i < 30; ++i) {
            people.advance(1.0f / 60, far_hero(), zones, env);
            for (std::size_t k = 0; k < 3; ++k) env.cars[0].position[k] += car.velocity[k] / 60;
        }
        return people.counters().dodges;
    };
    CHECK_EQ(dodges({{0, 0, 45}, {0, 0, 10}}), std::size_t{1});
    CHECK_EQ(dodges({{0, 0, 45}, {0, 0, 0}}), std::size_t{0});
    CHECK_EQ(dodges({{4, 0, 45}, {0, 0, 10}}), std::size_t{0});  // passes 4 m to the side
}

OPENUSM_TEST(Pedestrians, a_hit_costs_health_and_the_last_one_leaves_him_down) {
    Rand rand;
    const auto graph = street();
    const auto env = surroundings(graph, rand);
    Population people;
    people.create(env.rand);
    people.place(1, {0, 0, 50}, 0, env);
    Zones zones;
    people.hit(1, 20);
    CHECK_TRUE(people.at(1).state == State::hit && people.at(1).clip == Clip::wounded);
    const auto gabs = people.take_gabs();
    CHECK_TRUE(gabs.size() == 1 && gabs[0].request.name == retail_hash("thug_hit") &&
               gabs[0].request.priority == GabPriority::high);
    for (int i = 0; i < 90; ++i) people.advance(1.0f / 60, far_hero(), zones, env);
    CHECK_TRUE(people.at(1).state == State::lane_walk);
    people.hit(1, 50);
    for (int i = 0; i < 90; ++i) people.advance(1.0f / 60, far_hero(), zones, env);
    CHECK_TRUE(people.at(1).state == State::subdued && people.at(1).spent);
}

OPENUSM_TEST(Pedestrians, a_rotated_camera_protects_nearby_pedestrians_but_not_distant_seeds) {
    Rand rand;
    format::PcTrafficGraph graph;
    // The hero faces +z while the camera sees the side streets.
    for (float x : {-6.0f, 6.0f}) graph.walkways.push_back(lane({{x, 0, -12}, {x, 0, 20}}));
    auto env = surroundings(graph, rand);
    bool visible = true;
    env.visible = [&](const Vec&) { return visible; };
    Population people;
    people.create(env.rand);
    const Hero hero{};
    Zones zones;
    people.advance(1.0f / 60, hero, zones, env);
    CHECK_EQ(people.active(), std::size_t{0});
    visible = false;
    people.advance(1.0f / 60, hero, zones, env);
    CHECK_TRUE(people.active() > 0);

    // When the camera looks forward the street can still populate at 40 m.
    format::PcTrafficGraph ahead;
    for (float x : {-3.0f, 3.0f}) ahead.walkways.push_back(lane({{x, 0, 25}, {x, 0, 55}}));
    env.graph = &ahead;
    visible = true;
    Population distant;
    distant.create(env.rand);
    distant.advance(1.0f / 60, hero, zones, env);
    CHECK_TRUE(distant.active() > 0);
    for (const auto& ped : distant.all()) if (ped.active) CHECK_TRUE(ped.position[2] > kHiddenDistance);
}

OPENUSM_TEST(Pedestrians, visible_walker_is_not_recycled_at_the_normal_sector_edge) {
    Rand rand;
    const auto graph=street();
    auto env=surroundings(graph,rand);
    env.visible=[](const Vec&) {return true;};
    Population people;
    people.create(env.rand);
    people.place(0,{0,0,10},0,env);
    Hero hero{{0,0,70},0,true,true};
    Zones zones;
    for (int i=0;i<12;++i) people.advance(1.0f/60,hero,zones,env);
    CHECK_TRUE(people.at(0).active);
    hero.position[2]=100;
    for (int i=0;i<12;++i) people.advance(1.0f/60,hero,zones,env);
    CHECK_FALSE(people.at(0).active);
}

OPENUSM_TEST(Pedestrians, looking_back_keeps_a_visible_walker_until_the_camera_turns_away) {
    Rand rand;
    const auto graph = street();
    auto env = surroundings(graph, rand);
    env.visible = [](const Vec&) { return true; };
    Population people;
    people.create(env.rand);
    people.place(0, {0, 0, 10}, 0, env);
    const Hero hero{{0, 0, 35}, 0, true, true};
    Zones zones;
    for (int i = 0; i < 12; ++i) people.advance(1.0f / 60, hero, zones, env);
    CHECK_TRUE(people.at(0).active);
    env.visible = [](const Vec&) { return false; };
    for (int i = 0; i < 12; ++i) people.advance(1.0f / 60, hero, zones, env);
    CHECK_FALSE(people.at(0).active);
}

OPENUSM_TEST(Pedestrians, disabling_civilians_empties_the_street) {
    Rand rand;
    auto graph = street();
    const Hero hero{{6, 0, 20}, 0, true, true};
    Zones zones;
    const auto filled = [&] {
        const auto env = surroundings(graph, rand);
        Population people;
        people.create(env.rand);
        for (int i = 0; i < 600; ++i) people.advance(1.0f / 60, hero, zones, env);
        return people;
    };
    // 0x6D06F0 counts the lanes down and seeds the even ones: a lone pavement
    // stays empty, a second one brings people.
    CHECK_EQ(filled().active(), std::size_t{0});
    graph.walkways.push_back(lane({{14, 0, 0}, {14, 0, 50}, {14, 0, 100}}));
    const auto env = surroundings(graph, rand);
    auto people = filled();
    CHECK_TRUE(people.active() > 0);
    people.enable(false);
    CHECK_EQ(people.active(), std::size_t{0});
    for (int i = 0; i < 60; ++i) people.advance(1.0f / 60, hero, zones, env);
    CHECK_EQ(people.active(), std::size_t{0});
}

// Arrival is 2 m from a node and the node is only passed at 1 m: a runner who
// comes to rest in between must not choose it again for ever.
OPENUSM_TEST(Pedestrians, a_runner_does_not_stop_just_short_of_a_node) {
    const auto graph = street();
    Rand rand;
    const auto env = surroundings(graph, rand);
    Zones zones;
    static_cast<void>(zones.add({{0, 0, 40}, static_cast<int>(ZoneType::flee), 1.0f, 15.0f, 1}));
    Population people;
    people.create(env.rand);
    people.place(0, {0, 0, 48.5f}, 0, env);
    for (int i = 0; i < 60; ++i) people.advance(1.0f / 60, far_hero(48), zones, env);
    CHECK_TRUE(people.counters().flees > 0);
    CHECK_TRUE(people.counters().flees < 30);
    CHECK_TRUE(people.at(0).position[2] > 51.0f);
}

OPENUSM_TEST(Pedestrians, nobody_is_set_down_where_there_is_no_floor) {
    const auto graph = street();
    Rand rand;
    auto env = surroundings(graph, rand);
    Population people;
    people.create(env.rand);
    people.place(0, {0, 0, 20}, 0, env);
    CHECK_TRUE(people.at(0).active);  // control: the same call over a floor
    people.remove(0);
    env.floor = [](const Vec&, float) { return std::optional<float>(); };
    people.place(0, {0, 0, 20}, 0, env);
    CHECK_TRUE(!people.at(0).active);
}

OPENUSM_TEST(Pedestrians, a_point_is_on_a_navigation_cell_or_on_none) {
    std::vector<openusm::format::PcQuadPathCell> cells(2);
    cells[0].corners = {{{0, 1, 0}, {4, 1, 0}, {4, 3, 4}, {0, 3, 4}}};
    cells[1].corners = {{{4, 5, 0}, {8, 5, 0}, {8, 5, 4}, {4, 5, 4}}};
    CHECK_EQ(peds::cell_height(cells, {1, 50, 1}).value_or(-1), 2.0f);  // the mean of its corners
    CHECK_EQ(peds::cell_height(cells, {6, 0, 3}).value_or(-1), 5.0f);
    CHECK_FALSE(peds::cell_height(cells, {9, 5, 1}).has_value());
}

OPENUSM_TEST(Pedestrians, a_held_pedestrian_stops_until_he_is_released) {
    const auto graph = street();
    Rand rand;
    const auto env = surroundings(graph, rand);
    Population people;
    people.create(env.rand);
    people.place(0, {0, 0, 40}, 0, env);
    people.hold(0);
    CHECK_TRUE(!available(people.at(0)));
    const auto at = people.at(0).position;
    const float clip_time = people.at(0).clip_time;
    Zones zones;
    for (int i = 0; i < 60; ++i) people.advance(1.0f / 60, far_hero(40), zones, env);
    CHECK_TRUE(people.at(0).position == at);
    CHECK_EQ(people.at(0).clip_time, clip_time);  // the caller owns the clip
    people.release(0, env);
    CHECK_TRUE(available(people.at(0)));
    for (int i = 0; i < 180; ++i) people.advance(1.0f / 60, far_hero(40), zones, env);
    CHECK_TRUE(std::abs(people.at(0).position[2] - at[2]) > 1.0f);
}

// Every state the population can ask for decodes on both bodies. Ten of the 28
// clips were made on ped_male, not on ped_shared, and ped_fem plays them too.
OPENUSM_TEST(PedestriansCorpus, every_clip_decodes_on_both_bodies) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the pedestrian bank");
    const auto pack = fs::read_file(std::string(root) + "/CITY_ARENA.PCPACK");
    CHECK_TRUE(pack.has_value());
    const auto directory = format::parse_pcpack_directory(pack->data(), pack->size());
    CHECK_TRUE(directory.has_value());
    const auto resource = [&](unsigned type, const char* name) {
        for (const auto& row : directory->tl_entries)
            if (row.tl_type == type && row.name_hash == retail_hash(name) && row.payload_size)
                if (const auto view = format::pcpack_payload_view(pack->data(), pack->size(), row))
                    return format::PcmeshBytes{view->data, view->size};
        return format::PcmeshBytes{};
    };
    const auto bank_bytes = resource(8, "city_arena"), shared = resource(11, "ped_shared"), male = resource(11, "ped_male");
    const auto bank = format::parse_pcanim(bank_bytes.data, bank_bytes.size);
    CHECK_TRUE(bank.has_value());
    std::size_t decoded = 0, crossed = 0;
    for (const char* body : {"ped_male", "ped_fem"}) {
        const auto rig = resource(11, body), mesh_bytes = resource(2, body);
        const auto mesh = format::parse_pcmesh(mesh_bytes.data, mesh_bytes.size);
        CHECK_TRUE(mesh.has_value());
        const auto geometry = format::decode_pcmesh_mesh(mesh_bytes.data, mesh_bytes.size, *mesh, 0);
        CHECK_TRUE(geometry.has_value());
        std::optional<als::AlsResource> logic;
        for (const auto& row : directory->generic_entries)
            if (row.key_type == 3 && row.name_hash == retail_hash(body) && row.payload_size)
                if (const auto view = format::pcpack_payload_view(pack->data(), pack->size(), row))
                    if (auto parsed = als::parse_als(view->data, view->size)) logic = std::move(*parsed);
        CHECK_TRUE(logic && logic->base);
        for (std::size_t i = 0; i < kClipCount; ++i) {
            const auto state = std::find_if(logic->base->states.begin(), logic->base->states.end(), [&](const auto& st) {
                return st.id == retail_hash(clip_state(static_cast<Clip>(i))); });
            CHECK_TRUE(state != logic->base->states.end());
            const auto clip = std::find_if(bank->clips.begin(), bank->clips.end(),
                                           [&](const auto& c) { return c.name.hash == state->anim; });
            CHECK_TRUE(clip != bank->clips.end());
            const bool on_male = bank->skeletons.at(clip->skeleton_index).hash == retail_hash("ped_male");
            crossed += on_male && std::string(body) == "ped_fem";
            const auto preview = format::build_pcanim_preview(bank_bytes, static_cast<std::size_t>(clip - bank->clips.begin()), rig,
                                                              mesh_bytes, mesh->meshes[0], *geometry, on_male ? male : shared);
            CHECK_TRUE(preview.has_value());
            CHECK_EQ(preview->positions.size(), preview->frames * geometry->vertices.size());
            decoded += preview->frames > 0;
        }
    }
    CHECK_EQ(decoded, kClipCount * 2);
    CHECK_EQ(crossed, std::size_t{10});
}

OPENUSM_TEST(PedestriansCorpus, ten_people_around_a_hero_walking_the_city) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the authored pavement graph");
    const auto pack = fs::read_file(std::string(root) + "/CITY_ARENA.PCPACK");
    CHECK_TRUE(pack.has_value());
    const auto directory = format::parse_pcpack_directory(pack->data(), pack->size());
    CHECK_TRUE(directory.has_value());
    std::optional<format::PcTrafficGraph> graph;
    for (const auto& row : directory->generic_entries) {
        const auto view = format::pcpack_payload_view(pack->data(), pack->size(), row);
        if (!view) continue;
        if (auto parsed = format::parse_pc_traffic_graph(view->data, view->size); parsed && !parsed->walkways.empty()) graph = std::move(*parsed);
        if (graph) break;
    }
    CHECK_TRUE(graph.has_value());

    // Geometry of the three choices: the lane that needs no crossing must start
    // at the same corner, the others across a street.
    std::size_t same = 0, across = 0, same_far = 0, across_near = 0, ends = 0, none = 0;
    for (std::size_t i = 0; i < graph->walkways.size(); ++i)
        for (const bool back : {false, true}) {
            const auto& nodes = graph->walkways[i].nodes;
            const auto here = back ? nodes.back() : nodes.front();
            const auto exits = sidewalk_exits(*graph, i, back);
            ++ends;
            none += exits.empty();
            for (const auto& exit : exits) {
                const auto& n = graph->walkways[exit.lane].nodes;
                const auto d = [&](const Vec& p) { return std::hypot(p[0] - here[0], p[2] - here[2]); };
                const float gap = std::min(d(n.front()), d(n.back()));
                (exit.needs_crossing ? across : same) += 1;
                if (exit.needs_crossing) across_near += gap < 8; else same_far += gap >= 8;
            }
        }
    std::printf("PEDESTRIAN_EXITS ends=%zu none=%zu same=%zu same_far=%zu across=%zu across_near=%zu\n",
                ends, none, same, same_far, across, across_near);

    Rand rand;
    auto env = surroundings(*graph, rand);
    env.floor = nullptr;
    TrafficSignalManager signals;
    signals.state = kTrafficSignalInitialState;
    env.signals = &signals;
    Population people;
    people.create(env.rand);
    Zones zones;
    // The hero walks one long pavement after another.
    std::size_t frames = 0, total = 0, seen_appear = 0, appeared = 0, far = 0;
    for (std::size_t start = 0; start < graph->walkways.size(); start += 60) {
        const auto& nodes = graph->walkways[start].nodes;
        Hero hero;
        hero.position = nodes.front();
        hero.facing = std::atan2(nodes.back()[0] - nodes.front()[0], nodes.back()[2] - nodes.front()[2]);
        for (std::size_t i = 0; i < kPoolSize; ++i) if (people.at(i).active) people.remove(i);
        for (int f = 0; f < 60 * 20; ++f) {
            hero.position[0] += std::sin(hero.facing) * 2.0f / 60;
            hero.position[2] += std::cos(hero.facing) * 2.0f / 60;
            bool before[kPoolSize];
            for (std::size_t i = 0; i < kPoolSize; ++i) before[i] = people.at(i).active;
            static_cast<void>(advance_traffic_signals(signals, 1.0f / 60));
            people.advance(1.0f / 60, hero, zones, env);
            static_cast<void>(people.take_gabs());
            for (std::size_t i = 0; i < kPoolSize; ++i) {
                const auto& p = people.at(i);
                if (!p.active) continue;
                const float dx = p.position[0] - hero.position[0], dz = p.position[2] - hero.position[2], d = std::hypot(dx, dz);
                far += d > 78;
                if (before[i]) continue;
                ++appeared;
                seen_appear += d < 34 && (dx * std::sin(hero.facing) + dz * std::cos(hero.facing)) / d > 0.67f;
            }
            if (f > 60) ++frames, total += people.active();
        }
    }
    const auto& c = people.counters();
    std::printf("PEDESTRIAN_CORPUS average=%.2f appeared=%zu in_view=%zu far=%zu lanes=%zu despawns=%zu waits=%zu crossings=%zu followed=%zu\n",
                double(total) / double(frames), appeared, seen_appear, far, c.lane_spawns, c.despawns, c.waits, c.crossings, c.lanes_followed);
    CHECK_TRUE(appeared > 100);
    CHECK_EQ(seen_appear, std::size_t{0});
    CHECK_EQ(far, std::size_t{0});
    CHECK_TRUE(double(total) / double(frames) > 3.0);
    CHECK_TRUE(c.waits > 0 && c.crossings > 0 && c.crossings <= c.waits);
    CHECK_TRUE(same > 1000 && across > same);
    CHECK_TRUE(same_far * 20 < same && across_near * 20 < across);
}

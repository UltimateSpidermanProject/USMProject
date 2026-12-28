// The cars the scripts drive: orders, values and the route to a point.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/pc_scene.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "resource/directory_index.h"
#include "test_harness.h"
#include "world/script_traffic.h"

using namespace openusm;
using namespace openusm::format;
using namespace openusm::world;

namespace {

std::optional<PcTrafficGraph> city_graph() {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) return std::nullopt;
    const auto pack = fs::read_file(std::string(root) + "/CITY_ARENA.PCPACK");
    if (!pack) return std::nullopt;
    const auto directory = parse_pcpack_directory(pack->data(), pack->size());
    if (!directory) return std::nullopt;
    const resource::DirectoryIndex index(*directory);
    const auto& rows = index.generic_matches({retail_hash("CITY_ARENA"), 11});
    if (rows.size() != 1) return std::nullopt;
    const auto payload = pcpack_payload_view(pack->data(), pack->size(), directory->generic_entries[rows.front()]);
    if (!payload) return std::nullopt;
    auto graph = parse_pc_traffic_graph(payload->data, payload->size);
    if (!graph) return std::nullopt;
    return std::move(*graph);
}

float flat(const ScriptVector3& a, const ScriptVector3& b) { return std::hypot(a.x - b.x, a.z - b.z); }

ScriptTraffic::World quiet() {
    ScriptTraffic::World world;
    world.rand15 = [state = 1u]() mutable {
        state = state * 214013u + 2531011u;
        return static_cast<int>(state >> 16 & 0x7FFFu);
    };
    return world;
}

constexpr EntityHandle kCar = 7;

}  // namespace

OPENUSM_TEST(ScriptTraffic, values_are_the_retail_ones) {
    ScriptTraffic traffic;
    traffic.add(kCar, {1, 2, 3}, {0, 0, 1});
    CHECK_EQ(traffic.value(kCar, 1), 1.0f);
    CHECK_EQ(traffic.value(kCar, 8), 6.0f);  // stops when it arrives
    traffic.set_value(kCar, 0, 200.9f);
    CHECK_EQ(traffic.value(kCar, 0), 200.0f);
    traffic.set_value(kCar, 3, 1);
    CHECK_EQ(traffic.value(kCar, 3), 1.0f);
    traffic.set_value(kCar, 2, 1);
    CHECK_EQ(traffic.value(kCar, 2), 1.0f);
    CHECK_EQ(traffic.value(kCar, 3), 0.0f);
    traffic.set_value(kCar, 2, 0);
    CHECK_EQ(traffic.value(kCar, 2), 0.0f);
    traffic.set_value(kCar, 4, 2);
    CHECK_EQ(traffic.value(kCar, 4), 2.0f);
    traffic.set_value(kCar, 12, 4);
    CHECK_EQ(traffic.value(kCar, 12), 0.0f);  // 0x6C45F3
    CHECK_EQ(traffic.value(99, 1), 0.0f);
    CHECK_EQ(script_car_speed(1, 0, false, TrafficTurn::plus_two, true), 20.0f * 1.33f);
    CHECK_EQ(script_car_speed(1, 0, true, TrafficTurn::plus_one, false), 15.0f * 1.33f);
}

OPENUSM_TEST(ScriptTraffic, getaway_comes_stops_and_flees) {
    const auto graph = city_graph();
    if (!graph) SKIP_AT("set OPENUSM_CORPUS for the city's lanes");
    ScriptTraffic traffic;
    traffic.set_graph(&*graph);
    const auto world = quiet();
    // endless_getaway of auditor_getaway_vehicle, from several places.
    std::size_t fled = 0, tried = 0;
    for (std::size_t lane = 40; lane < graph->lanes.size(); lane += 160) {
        const auto& node = graph->lanes[lane].nodes.front();
        const ScriptVector3 at{node[0], node[1], node[2]};
        traffic.add(kCar, at, {0, 0, 1});
        traffic.set_value(kCar, 0, 200);
        traffic.set_value(kCar, 1, 1);
        traffic.set_value(kCar, 4, 2);
        traffic.spawn_near(kCar, at);
        CHECK_TRUE(flat(traffic.car(kCar)->position, at) < 1.0f);
        CHECK_TRUE(traffic.advance(1.0f / 30, world).empty());
        CHECK_EQ(traffic.value(kCar, 2), 1.0f);  // it arrived where it stands
        traffic.set_value(kCar, 2, 0);
        float fastest = 0, travelled = 0;
        auto last = traffic.car(kCar)->position;
        for (int i = 0; i < 30 * 40; ++i) {
            CHECK_TRUE(traffic.advance(1.0f / 30, world).empty());
            const auto& car = *traffic.car(kCar);
            CHECK_TRUE(flat(car.position, last) < 1.2f);  // never jumps
            travelled += flat(car.position, last);
            last = car.position;
            fastest = std::max(fastest, car.speed);
        }
        ++tried;
        fled += travelled > 200.0f;
        std::printf("    [script_traffic] lane=%zu travelled=%.0f away=%.0f fastest=%.1f\n", lane,
                    static_cast<double>(travelled), static_cast<double>(flat(last, at)), static_cast<double>(fastest));
        CHECK_TRUE(fastest <= 20.0f * 1.33f + 0.01f);
        traffic.erase(kCar);
    }
    CHECK_TRUE(tried >= 8 && fled * 10 >= tried * 7);
}

OPENUSM_TEST(ScriptTraffic, goto_reaches_its_point) {
    const auto graph = city_graph();
    if (!graph) SKIP_AT("set OPENUSM_CORPUS for the city's lanes");
    ScriptTraffic traffic;
    traffic.set_graph(&*graph);
    const auto world = quiet();
    std::size_t reached = 0, tried = 0;
    for (std::size_t lane = 0; lane < graph->lanes.size() && tried < 12; lane += 97) {
        // A place a few lanes ahead.
        std::size_t end = lane;
        for (int hop = 0; hop < 4; ++hop)
            for (const auto turn : {TrafficTurn::plus_two, TrafficTurn::plus_one, TrafficTurn::minus_one})
                if (const auto next = traffic_next_lane(*graph, end, turn)) {
                    end = *next;
                    break;
                }
        if (end == lane) continue;
        const auto& a = graph->lanes[lane].nodes.front();
        const auto& b = graph->lanes[end].nodes.back();
        ++tried;
        traffic.add(kCar, {a[0], a[1], a[2]}, {0, 0, 1});
        traffic.set_value(kCar, 4, 2);
        traffic.set_value(kCar, 8, 3);  // raise the signal and stop
        traffic.go_to(kCar, {b[0], b[1], b[2]}, 15);
        const auto planned = traffic.car(kCar)->route.size();
        bool signal = false;
        for (int i = 0; i < 30 * 90 && !signal; ++i) signal = !traffic.advance(1.0f / 30, world).empty();
        reached += signal;
        if (signal) {
            CHECK_TRUE(flat(traffic.car(kCar)->position, {b[0], b[1], b[2]}) < 17.1f);
            CHECK_EQ(traffic.value(kCar, 2), 1.0f);
        }
        if (!signal) {
            const auto& car = *traffic.car(kCar);
            std::printf("    [script_traffic] lost planned=%zu lane=%zu end=%zu now=%zu node=%zu of %zu stop=%d route=%zu away=%.0f\n", planned, lane, end,
                        car.path->lane, car.path->node, graph->lanes[car.path->lane].nodes.size(), car.path->stopped,
                        car.route.size(), static_cast<double>(flat(car.position, {b[0], b[1], b[2]})));
        }
        traffic.erase(kCar);
    }
    std::printf("    [script_traffic] goto reached=%zu of %zu\n", reached, tried);
    CHECK_TRUE(tried >= 8 && reached == tried);
}

// S10's hummer: the entity goes with its car and hears that it arrived.
OPENUSM_TEST(ScriptTraffic, the_car_takes_its_entity_and_tells_it_arrived) {
    PcTrafficGraph graph;
    graph.lanes.resize(1);
    for (int i = 0; i <= 10; ++i) graph.lanes[0].nodes.push_back({static_cast<float>(i) * 10.0f, 0.0f, 0.0f});
    MissionWorld world;
    const auto car = world.create_entity({}, "vehicles\\entities\\vcl_hummer", std::string("HUMMER"));
    ScriptTraffic traffic;
    traffic.set_graph(&graph);
    traffic.add(car, {0, 0, 0}, {1, 0, 0});
    traffic.spawn_near(car, {5, 0, 0});
    traffic.set_value(car, 8, 3);  // raise the signal and stop
    traffic.go_to(car, {80, 0, 0}, 5);
    const auto arrived = [&] {
        for (const auto& [name, who] : world.raised())
            if (name == retail_signal_hash("entity::FINISHED_TRAFFIC_GOTO") && who == car) return true;
        return false;
    };
    for (int i = 0; i < 30 * 60 && !arrived(); ++i) drive_script_cars(world, traffic, 1.0f / 30, {});
    CHECK_TRUE(arrived());
    CHECK_TRUE(world.entity(car)->position.x > 60.0f);
    // The script destroys it: the traffic lets it go.
    world.destroy_entity({}, car);
    drive_script_cars(world, traffic, 1.0f / 30, {});
    CHECK_TRUE(!traffic.car(car));
}

OPENUSM_TEST(ScriptTraffic, spawns_out_of_sight_and_comes) {
    const auto graph = city_graph();
    if (!graph) SKIP_AT("set OPENUSM_CORPUS for the city's lanes");
    ScriptTraffic traffic;
    traffic.set_graph(&*graph);
    const auto world = quiet();
    const auto& node = graph->lanes[600].nodes.front();
    const ScriptVector3 at{node[0], node[1], node[2]};
    traffic.add(kCar, at, {0, 0, 1});
    traffic.set_value(kCar, 4, 2);
    traffic.spawn_away_from(kCar, at, 100, {});
    const float away = flat(traffic.car(kCar)->position, at);
    CHECK_TRUE(away >= 50.0f && away <= 200.0f);
    traffic.come_on_camera(kCar, traffic.car(kCar)->position, at, 25);
    for (int i = 0; i < 30 * 90 && traffic.value(kCar, 2) == 0.0f; ++i) traffic.advance(1.0f / 30, world);
    const float left = flat(traffic.car(kCar)->position, at);
    std::printf("    [script_traffic] spawned %.0f m away, stopped %.0f m away\n", static_cast<double>(away),
                static_cast<double>(left));
    CHECK_TRUE(left < 27.1f);
}

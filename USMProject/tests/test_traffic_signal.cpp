// Tests for engine/world/traffic_signal (N28) and its use by traffic_drive.
//
// Synthetic cases test the software. The corpus cases (OPENUSM_CORPUS) read
// every district SCN named by the city SIN for traffic-light actors, and
// drive cars over the authored CITY_ARENA graph under the retail cycle; each
// count is printed beside its positive control (reference 22).

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/conglomerate_nodes.h"
#include "format/pc_scene.h"
#include "format/pcmesh.h"
#include "format/pcmesh_decode.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "resource/directory_index.h"
#include "test_harness.h"
#include "world/traffic_drive.h"
#include "world/traffic_signal.h"

using namespace openusm::format;
using namespace openusm::world;

namespace {

int frames_seen(TrafficSignalManager s, int group, float seconds, float dt, std::vector<int>& out) {
    int switches = 0;
    for (float t = 0; t < seconds; t += dt) {
        switches += advance_traffic_signals(s, dt) ? 1 : 0;
        out.push_back(traffic_light_frame(s, group));
    }
    return switches;
}

}  // namespace

OPENUSM_TEST(TrafficSignal, groups_follow_retail_reductions) {
    CHECK_EQ(traffic_light_group(0), 0);
    CHECK_EQ(traffic_light_group(1), 1);
    CHECK_EQ(traffic_light_group(2), 1);   // stored as (value != 0) first (0x54E15C)
    CHECK_EQ(traffic_road_group(0), 0);
    CHECK_EQ(traffic_road_group(2), 0);
    CHECK_EQ(traffic_road_group(1), 1);
    CHECK_EQ(traffic_road_group(3), 1);
}

OPENUSM_TEST(TrafficSignal, frame_table_over_all_states) {
    TrafficSignalManager s;
    s.green_axis = 0;
    // Same axis: state 2 green, 1 yellow, 0 red. Other axis: 2 red, 1 red, 0 yellow.
    const int same[3] = {kTrafficLightRed, kTrafficLightYellow, kTrafficLightGreen};
    const int other[3] = {kTrafficLightYellow, kTrafficLightRed, kTrafficLightRed};
    for (int state = 0; state < 3; ++state) {
        s.state = state;
        CHECK_EQ(traffic_light_frame(s, 0), same[state]);
        CHECK_EQ(traffic_light_frame(s, 1), other[state]);
        // 0x6BCCA0 is "not green"; 0x6BCCF0 the yellow test of the same table.
        CHECK_EQ(traffic_signal_not_green(s, 0), same[state] != kTrafficLightGreen);
        CHECK_EQ(traffic_signal_not_green(s, 1), other[state] != kTrafficLightGreen && state != 0);
        CHECK_EQ(traffic_signal_yellow(s, 1), state == 0);
    }
}

OPENUSM_TEST(TrafficSignal, cycle_is_30_green_4_yellow_then_the_other_axis) {
    TrafficSignalManager s;
    CHECK_EQ(s.state, 1);
    // First frame: timer 0 -> switch: state 2, 30 s, axis 0 -> 1.
    CHECK_TRUE(advance_traffic_signals(s, 0.1f));
    CHECK_EQ(s.state, 2);
    CHECK_EQ(s.green_axis, 1);
    CHECK_EQ(s.timer, 30.0f);
    std::vector<int> g0, g1;
    const float dt = 0.25f;
    const int switches = frames_seen(s, 1, 68.0f, dt, g1);
    frames_seen(s, 0, 68.0f, dt, g0);
    // 68 s = green 30 + yellow 4 on axis 1, then the same on axis 0: four
    // switches (t = 30, 34, 64, 68).
    CHECK_EQ(switches, 4);
    const auto count = [&](const std::vector<int>& v, int frame) {
        return static_cast<int>(std::count(v.begin(), v.end(), frame));
    };
    // Samples are taken after each step: group 1 is green on steps 1..119
    // and again on step 272 (the fourth switch), yellow on 120..135.
    CHECK_EQ(count(g1, kTrafficLightGreen), int(30.0f / dt));
    CHECK_EQ(count(g1, kTrafficLightYellow), int(4.0f / dt));
    CHECK_EQ(count(g0, kTrafficLightGreen), int(30.0f / dt));
    CHECK_EQ(count(g0, kTrafficLightYellow), int(4.0f / dt));
    CHECK_EQ(count(g0, kTrafficLightRed), int(34.0f / dt));
    for (std::size_t i = 0; i < g0.size(); ++i)
        CHECK_FALSE(g0[i] == kTrafficLightGreen && g1[i] == kTrafficLightGreen);
}

OPENUSM_TEST(TrafficSignal, state_zero_never_switches) {
    TrafficSignalManager s;
    s.state = 0;
    CHECK_TRUE(advance_traffic_signals(s, 1.0f));
    CHECK_EQ(s.state, 0);
    CHECK_EQ(s.timer, 0.0f);
}

OPENUSM_TEST(TrafficSignal, approach_speed_and_brake_limits) {
    TrafficSpeedInput in;
    in.target_is_last_node = true;
    in.turn = TrafficTurn::plus_two;
    in.current_speed = 12;                      // radius max(10, 24) = 24
    in.target_distance = 20;
    CHECK_EQ(traffic_speed_command(in).desired, 15.0f);
    CHECK_EQ(traffic_speed_command(in).brake_limit, kTrafficDefaultBrakeLimit);
    in.signal_not_green = true;
    CHECK_EQ(traffic_speed_command(in).desired, 5.0f);
    CHECK_EQ(traffic_speed_command(in).brake_limit, kTrafficDefaultBrakeLimit);
    in.target_distance = 11;                    // 0.5 * 24 > 11
    CHECK_EQ(traffic_speed_command(in).brake_limit, kTrafficSignalBrake);
    in.target_distance = 5;                     // 0.25 * 24 > 5 and 12 > 10
    CHECK_EQ(traffic_speed_command(in).brake_limit, kTrafficSignalHardBrake);
    in.current_speed = 10;                      // not > 10, radius 20
    CHECK_EQ(traffic_speed_command(in).brake_limit, kTrafficSignalBrake);
    in.ambient = false;                         // +0x1C4 != 0: the light is not read
    CHECK_EQ(traffic_speed_command(in).desired, 15.0f);
    in.ambient = true;
    in.signal_not_green = false;
    in.signal_yellow = true;
    CHECK_TRUE(std::abs(traffic_speed_command(in).desired - 20.0f * 0.33f) < 1e-5f);
    in.signal_yellow = false;
    in.target_distance = 20;                    // exactly the radius: outside (0x6D4FB1)
    CHECK_EQ(traffic_speed_command(in).desired, 20.0f);
    in.target_distance = 1;
    in.waiting = true;
    CHECK_EQ(traffic_speed_command(in).desired, 0.0f);
}

OPENUSM_TEST(TrafficSignal, follower_waits_on_the_lane_end_until_released) {
    PcTrafficGraph graph;
    graph.junctions.resize(1);
    graph.lanes.resize(2);
    graph.lanes[0].nodes = {{0, 0, 0}, {10, 0, 0}};
    graph.lanes[0].end_intersection = 0;
    graph.lanes[0].end_road = 0;
    graph.lanes[1].nodes = {{14, 0, 0}, {30, 0, 0}};
    graph.junctions[0].entering[0] = {0};
    graph.junctions[0].leaving[2] = {1};
    graph.junctions[0].road_flags[2] = 0x04;
    auto car = start_traffic_follower(0);
    const auto rand0 = [] { return 0; };
    car.hold_at_signal = true;
    CHECK_FALSE(advance_traffic_follower(graph, car, 25.0f, rand0));
    CHECK_TRUE(car.waiting_signal);
    CHECK_FALSE(car.stopped);
    CHECK_FALSE(car.crossing);
    const auto at = traffic_position(graph, car);
    CHECK_TRUE(std::abs(at[0] - 10.0f) < 1e-4f);
    CHECK_FALSE(advance_traffic_follower(graph, car, 5.0f, rand0));
    CHECK_TRUE(std::abs(traffic_position(graph, car)[0] - 10.0f) < 1e-4f);
    car.hold_at_signal = false;
    CHECK_TRUE(advance_traffic_follower(graph, car, 1.0f, rand0));
    CHECK_TRUE(car.crossing);
    CHECK_FALSE(car.waiting_signal);
    CHECK_TRUE(std::abs(traffic_position(graph, car)[0] - 11.0f) < 1e-4f);
}

OPENUSM_TEST(TrafficSignal, scene_traffic_light_marker_is_a_tight_conjunction) {
    // Build a minimal SCN prefix: one group, one class-5 image carrying the
    // flag, and one carrying the same markers with flag byte 0.
    std::vector<std::uint8_t> scn;
    const auto u32 = [&](std::uint32_t v) { for (int i = 0; i < 4; ++i) scn.push_back(std::uint8_t(v >> (8 * i))); };
    const auto align = [&](std::size_t a) { while (scn.size() % a) scn.push_back(0); };
    const auto image = [&](bool header, std::uint8_t flag, std::uint32_t value) {
        std::vector<std::uint8_t> img(header ? 0x10 : 0, 0);
        if (header) {
            // generic mash header, classed (flag), class 5, with a valid key.
            const std::uint32_t f4 = 0x40000000u, f8 = 0x10u;  // kFlagClassed
            const std::uint16_t cls = 5, fe = 0;
            const std::uint32_t key = ((f8 + 0x7BADBA5Du - (f4 & 0xFFFFFFFu) + cls + fe) & 0xFFFFFFFu) | 0x70000000u;
            std::memcpy(img.data(), &key, 4);
            std::memcpy(img.data() + 4, &f4, 4);
            std::memcpy(img.data() + 8, &f8, 4);
            std::memcpy(img.data() + 12, &cls, 2);
        }
        const std::size_t base = img.size();
        img.resize(base + 0x100, 0);
        const std::uint32_t magic = 0x7ACE5BADu, name = 0x1234u;
        std::memcpy(img.data() + base, &magic, 4);
        std::memcpy(img.data() + base + 0x10, &name, 4);
        // Pose at +0x40 (yaw 90), markers at +0x80.
        const float pose[16] = {0, 0, 1, 0, 0, 1, 0, 0, -1, 0, 0, 0, 100, 2, -50, 1};
        std::memcpy(img.data() + base + 0x40, pose, 64);
        const std::uint8_t marks[] = {0x0D, 0xF0, 0xAD, 0x5B, 0, 0, 0, 0, flag, 0xE3, 0xE3, 0xE3};
        std::memcpy(img.data() + base + 0x80, marks, sizeof(marks));
        std::size_t at = base + 0x8C;
        if (flag) { std::memcpy(img.data() + at, &value, 4); at += 4; }
        const std::uint8_t close[] = {0x0D, 0xF0, 0xAD, 0x6B};
        std::memcpy(img.data() + at, close, 4);
        return img;
    };
    u32(13); u32(0); align(16); u32(0); u32(0); u32(1); u32(2);
    for (int i = 0; i < 2; ++i) {
        const auto img = image(i == 0, std::uint8_t(i == 0 ? 1 : 0), 1);
        u32(static_cast<std::uint32_t>(img.size()));
        align(16);
        scn.insert(scn.end(), img.begin(), img.end());
        align(4);
        u32(0);
        align(8);
    }
    const auto parsed = parse_pc_scene_entities(scn.data(), scn.size());
    CHECK_OK(parsed, "synthetic scene");
    CHECK_EQ(parsed->size(), std::size_t{2});
    CHECK_TRUE((*parsed)[0].traffic_light && *(*parsed)[0].traffic_light == 1u);
    CHECK_TRUE((*parsed)[0].traffic_light_transform && (*(*parsed)[0].traffic_light_transform)[12] == 100.0f);
    CHECK_FALSE((*parsed)[1].traffic_light.has_value());   // flag byte 0: no light
}

namespace {

openusm::Result<std::vector<std::uint8_t>> read_pack(const std::string& root, const std::string& name) {
    return openusm::fs::read_file(root + "/" + name + ".PCPACK");
}

}  // namespace

OPENUSM_TEST(TrafficSignalCorpus, city_lights_and_their_groups) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the district scenes");
    using namespace openusm;
    const auto city = read_pack(root, "CITY_ARENA");
    CHECK_OK(city, "city pack");
    const auto directory = parse_pcpack_directory(city->data(), city->size());
    CHECK_OK(directory, "city directory");
    const resource::DirectoryIndex index(*directory);
    const auto& sin_rows = index.generic_matches({retail_hash("CITY_ARENA"), 41});
    CHECK_EQ(sin_rows.size(), std::size_t{1});
    const auto sin_bytes = pcpack_payload_view(city->data(), city->size(), directory->generic_entries[sin_rows.front()]);
    CHECK_OK(sin_bytes, "SIN");
    const auto sin = parse_pc_sin(sin_bytes->data, sin_bytes->size);
    CHECK_OK(sin, "SIN parse");
    std::size_t districts = 0, entities = 0, class5 = 0, lights = 0, group[2] = {0, 0}, axis_agree = 0;
    std::map<std::uint32_t, std::size_t> values;
    std::vector<std::pair<int, std::array<float, 16>>> poses;
    for (const auto& strip : sin->strips) {
        for (const auto& district : strip.districts) {
            const auto pack = read_pack(root, district.name);
            if (!pack) continue;
            const auto dir = parse_pcpack_directory(pack->data(), pack->size());
            CHECK_OK(dir, "district directory");
            const resource::DirectoryIndex dindex(*dir);
            const auto& rows = dindex.generic_matches({retail_hash(district.name), 10});
            if (rows.size() != 1) continue;
            const auto scn = pcpack_payload_view(pack->data(), pack->size(), dir->generic_entries[rows.front()]);
            CHECK_OK(scn, "district SCN");
            const auto parsed = parse_pc_scene_entities(scn->data, scn->size);
            CHECK_OK(parsed, "district entities");
            ++districts;
            for (const auto& entity : *parsed) {
                ++entities;
                class5 += entity.class_id == 5;
                if (!entity.traffic_light) continue;
                ++lights;
                CHECK_EQ(entity.class_id, std::uint16_t{5});
                CHECK_TRUE(entity.traffic_light_transform.has_value());
                ++values[*entity.traffic_light];
                const int g = traffic_light_group(*entity.traffic_light);
                ++group[g];
                const auto& m = *entity.traffic_light_transform;
                // Light axis: the pose x row along world x (yaw 0/180) or z.
                const bool along_x = std::abs(m[0]) >= std::abs(m[2]);
                axis_agree += along_x == (g == 0);
                poses.emplace_back(g, m);
            }
        }
    }
    std::printf("TRAFFIC_LIGHTS districts=%zu entities=%zu class5=%zu lights=%zu group0=%zu group1=%zu "
                "values=%zu axis_agrees=%zu\n",
                districts, entities, class5, lights, group[0], group[1], values.size(), axis_agree);
    // Positive control first: the walk found the districts and their actors.
    CHECK_TRUE(districts > 50);
    CHECK_TRUE(class5 > lights);
    CHECK_TRUE(lights > 500);
    CHECK_TRUE(group[0] > 200 && group[1] > 200);
    for (const auto& [value, n] : values) CHECK_TRUE(value <= 1u);
    // Group <-> facing axis is a measurement, not a rule: most, not all.
    CHECK_TRUE(axis_agree * 10 > lights * 9);

    // The signal head LIGHT01 sits at bone 2's translation (6.176, 8.019,
    // 0.146) of the TRAFFICLIGHTA entity and its quad faces local z. For
    // every authored lane END (where 0x6D2647 stops a car) within 20 m of a
    // head, split by whether the lane runs along the head's facing axis or
    // across it, and count how often the light group equals the lane's road
    // group (the group the car reads). The crossing lanes are the control.
    const auto& graph_rows = index.generic_matches({retail_hash("CITY_ARENA"), 11});
    CHECK_EQ(graph_rows.size(), std::size_t{1});
    const auto graph_bytes = pcpack_payload_view(city->data(), city->size(), directory->generic_entries[graph_rows.front()]);
    CHECK_OK(graph_bytes, "traffic graph payload");
    const auto graph = parse_pc_traffic_graph(graph_bytes->data, graph_bytes->size);
    CHECK_OK(graph, "traffic graph");
    std::size_t lit = 0, along = 0, along_same = 0, across = 0, across_same = 0, toward = 0;
    for (const auto& [g, m] : poses) {
        const float hx = 6.176f * m[0] + 8.019f * m[4] + 0.146f * m[8] + m[12];
        const float hz = 6.176f * m[2] + 8.019f * m[6] + 0.146f * m[10] + m[14];
        bool any = false;
        for (const auto& lane : graph->lanes) {
            if (lane.nodes.size() < 2) continue;
            const auto& a = lane.nodes[lane.nodes.size() - 2];
            const auto& b = lane.nodes.back();
            if (std::hypot(b[0] - hx, b[2] - hz) > 20.0f) continue;
            const float dx = b[0] - a[0], dz = b[2] - a[2], len = std::hypot(dx, dz);
            if (len < 1e-3f) continue;
            const float facing = (m[8] * dx + m[10] * dz) / len;   // local z . lane direction
            const bool same = traffic_road_group(lane.end_road) == g;
            any = true;
            if (std::abs(facing) > 0.9f) {
                ++along;
                along_same += same;
                toward += facing < 0;   // the car drives against the face normal
            } else if (std::abs(facing) < 0.1f) {
                ++across;
                across_same += same;
            }
        }
        lit += any;
    }
    std::printf("TRAFFIC_LIGHT_LANES lights=%zu with_lane_end=%zu along=%zu along_same_group=%zu "
                "along_toward_face=%zu across=%zu across_same_group=%zu\n",
                poses.size(), lit, along, along_same, toward, across, across_same);
    CHECK_TRUE(lit * 2 > poses.size());          // positive control: heads sit at junctions
    CHECK_TRUE(along > 100 && across > 100);
    CHECK_TRUE(along_same * 10 > along * 9);     // the lane the head faces has the light's group
    CHECK_TRUE(across_same * 10 < across);       // the crossing road has the other group
}

OPENUSM_TEST(TrafficSignalCorpus, traffic_light_mesh_children) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the traffic light mesh");
    using namespace openusm;
    const auto city = read_pack(root, "CITY_ARENA");
    CHECK_OK(city, "city pack");
    const auto directory = parse_pcpack_directory(city->data(), city->size());
    CHECK_OK(directory, "city directory");
    const auto hash = retail_hash("TRAFFICLIGHTA");
    const auto mesh_row = std::find_if(directory->tl_entries.begin(), directory->tl_entries.end(),
        [=](const auto& e) { return e.tl_type == 2 && e.name_hash == hash && e.payload_size; });
    CHECK_TRUE(mesh_row != directory->tl_entries.end());
    const auto bytes = pcpack_payload_view(city->data(), city->size(), *mesh_row);
    CHECK_OK(bytes, "mesh payload");
    const auto mesh = parse_pcmesh(bytes->data, bytes->size);
    CHECK_OK(mesh, "mesh");
    const resource::DirectoryIndex index(*directory);
    const auto& ent_rows = index.generic_matches({hash, 4});
    CHECK_EQ(ent_rows.size(), std::size_t{1});
    const auto ent = pcpack_payload_view(city->data(), city->size(), directory->generic_entries[ent_rows.front()]);
    CHECK_OK(ent, "entity");
    const auto drawn = conglomerate_mesh_nodes(parse_conglomerate_nodes(ent->data, ent->size));
    CHECK_OK(drawn, "drawn children");
    const auto bound = bind_conglomerate_meshes(*drawn, *mesh);
    CHECK_OK(bound, "child meshes");
    std::size_t signal_sections = 0, walk_sections = 0;
    for (std::size_t i = 0; i < drawn->size(); ++i) {
        const auto decoded = decode_pcmesh_mesh(bytes->data, bytes->size, *mesh, (*bound)[i]);
        CHECK_OK(decoded, "child geometry");
        std::string materials;
        for (const auto& section : decoded->sections) {
            materials += std::string(section.material_name.text()) + ",";
            signal_sections += section.material_name.text() == "obj_trffc_signal_01";
            walk_sections += section.material_name.text() == "obj_trffc_walk_01";
        }
        const auto& b = *decoded->bounds;
        std::printf("TRAFFIC_LIGHT_CHILD name=%08X bone=%u mesh=%zu min=%.3f,%.3f,%.3f max=%.3f,%.3f,%.3f materials=%s\n",
                    (*drawn)[i].name_hash, (*drawn)[i].bone, (*bound)[i], double(b.min[0]), double(b.min[1]),
                    double(b.min[2]), double(b.max[0]), double(b.max[1]), double(b.max[2]), materials.c_str());
    }
    CHECK_EQ(drawn->size(), std::size_t{3});   // TRAFFICLIGHTA, LIGHT01, PEDLIGHT01
    CHECK_TRUE(signal_sections > 0);
    CHECK_TRUE(walk_sections > 0);
}

OPENUSM_TEST(TrafficSignalCorpus, cars_stop_on_red_and_go_on_green) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the authored traffic graph");
    using namespace openusm;
    const auto pack = read_pack(root, "CITY_ARENA");
    CHECK_OK(pack, "city pack");
    const auto directory = parse_pcpack_directory(pack->data(), pack->size());
    CHECK_OK(directory, "city directory");
    const resource::DirectoryIndex index(*directory);
    const auto& rows = index.generic_matches({retail_hash("CITY_ARENA"), 11});
    CHECK_EQ(rows.size(), std::size_t{1});
    const auto payload = pcpack_payload_view(pack->data(), pack->size(), directory->generic_entries[rows.front()]);
    CHECK_OK(payload, "traffic graph payload");
    const auto graph = parse_pc_traffic_graph(payload->data, payload->size);
    CHECK_OK(graph, "traffic graph");
    // Road parity against the heading of the lane's last segment.
    std::size_t parity_x[2] = {0, 0}, parity_z[2] = {0, 0};
    for (const auto& lane : graph->lanes) {
        const auto& a = lane.nodes[lane.nodes.size() - 2 < lane.nodes.size() ? lane.nodes.size() - 2 : 0];
        const auto& b = lane.nodes.back();
        const bool along_x = std::abs(b[0] - a[0]) >= std::abs(b[2] - a[2]);
        (along_x ? parity_x : parity_z)[traffic_road_group(lane.end_road)]++;
    }
    std::printf("TRAFFIC_ROAD_PARITY along_x=(g0 %zu, g1 %zu) along_z=(g0 %zu, g1 %zu)\n",
                parity_x[0], parity_x[1], parity_z[0], parity_z[1]);

    std::uint32_t seed = 0x2468ACEu;
    const auto retail_rand = [&] { seed = seed * 214013u + 2531011u; return int((seed >> 16) & 0x7fffu); };
    TrafficSignalManager signals;
    constexpr float dt = 0.05f;
    struct Car { TrafficFollower f; float speed = 0; };
    std::vector<Car> cars;
    for (std::size_t lane = 0; lane < graph->lanes.size(); lane += 3) cars.push_back({start_traffic_follower(lane), 0});
    std::size_t holds = 0, releases = 0, entered_on_green = 0, entered_not_green = 0, held_frames = 0;
    std::size_t hold_moved = 0;
    for (int frame = 0; frame < int(150.0f / dt); ++frame) {
        advance_traffic_signals(signals, dt);
        for (auto& car : cars) {
            auto& f = car.f;
            const auto& lane = graph->lanes[f.lane];
            const int group = traffic_road_group(lane.end_road);
            f.hold_at_signal = traffic_signal_not_green(signals, group);
            const auto target = traffic_segment_end(*graph, f);
            const auto nose = traffic_point_ahead(*graph, f, kTrafficNoseOffset);
            TrafficSpeedInput in;
            in.lane_flags = lane.flags;
            in.crossing = f.crossing;
            in.turn = f.turn;
            in.target_is_last_node = !f.crossing && f.node + 1 >= lane.nodes.size();
            in.target_distance = std::hypot(target[0] - nose[0], target[2] - nose[2]);
            in.current_speed = car.speed;
            in.signal_not_green = f.hold_at_signal;
            in.waiting = f.waiting_signal || f.stopped;
            car.speed = traffic_speed_command(in).desired;
            const bool was_waiting = f.waiting_signal, was_crossing = f.crossing;
            const auto before = traffic_position(*graph, f);
            advance_traffic_follower(*graph, f, car.speed * dt, retail_rand);
            if (f.waiting_signal) {
                ++held_frames;
                const auto now = traffic_position(*graph, f);
                if (std::hypot(now[0] - before[0], now[2] - before[2]) > 1e-3f && was_waiting) ++hold_moved;
            }
            if (f.waiting_signal && !was_waiting) ++holds;
            if (was_waiting && !f.waiting_signal) ++releases;
            if (f.crossing && !was_crossing) {
                if (traffic_signal_not_green(signals, group)) ++entered_not_green;
                else ++entered_on_green;
            }
        }
    }
    std::printf("TRAFFIC_SIGNAL_RUN cars=%zu holds=%zu releases=%zu held_frames=%zu entered_green=%zu "
                "entered_not_green=%zu moved_while_held=%zu\n",
                cars.size(), holds, releases, held_frames, entered_on_green, entered_not_green, hold_moved);
    CHECK_TRUE(holds > 50);            // positive control: cars do reach red lights
    CHECK_TRUE(releases > 50);         // and go again on green
    CHECK_TRUE(entered_on_green > 100);
    CHECK_EQ(entered_not_green, std::size_t{0});
    CHECK_EQ(hold_moved, std::size_t{0});
}

// Tests for engine/world/traffic_drive (retail lane following, U18).
//
// Synthetic cases test the software (hand-built graphs, scripted rand values),
// never the format. The corpus case (OPENUSM_CORPUS) drives a car from every
// vehicle lane of CITY_ARENA and checks that no step of its path crosses a
// sidewalk walkway of the same authored graph, with a positive control proving
// the crossing detector fires on a car pushed off its lane.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/pc_scene.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "resource/directory_index.h"
#include "test_harness.h"
#include "world/traffic_drive.h"
#include "world/traffic_motion.h"

using namespace openusm::format;
using namespace openusm::world;

namespace {

// One junction with four roads; road k has one entering lane (k) and one
// leaving lane (4 + k). Lanes are 2-node polylines along +x/-x/+z/-z.
PcTrafficGraph cross_junction(std::uint16_t flags = 0x80) {
    PcTrafficGraph graph;
    graph.intersections = 1;
    graph.junctions.resize(1);
    graph.lanes.resize(8);
    const float in[4][2][3] = {{{-50, 0, -2}, {-10, 0, -2}}, {{2, 0, -50}, {2, 0, -10}},
                               {{50, 0, 2}, {10, 0, 2}}, {{-2, 0, 50}, {-2, 0, 10}}};
    const float out[4][2][3] = {{{-10, 0, 2}, {-50, 0, 2}}, {{-2, 0, -10}, {-2, 0, -50}},
                                {{10, 0, -2}, {50, 0, -2}}, {{2, 0, 10}, {2, 0, 50}}};
    for (std::size_t k = 0; k < 4; ++k) {
        auto& lane = graph.lanes[k];
        lane.nodes = {{in[k][0][0], in[k][0][1], in[k][0][2]}, {in[k][1][0], in[k][1][1], in[k][1][2]}};
        lane.flags = flags;
        lane.end_intersection = 0;
        lane.end_road = static_cast<std::uint8_t>(k);
        lane.end_slot = 0;
        auto& leaving = graph.lanes[4 + k];
        leaving.nodes = {{out[k][0][0], out[k][0][1], out[k][0][2]}, {out[k][1][0], out[k][1][1], out[k][1][2]}};
        leaving.flags = flags;
        graph.junctions[0].entering[k] = {k};
        graph.junctions[0].leaving[k] = {4 + k};
        graph.junctions[0].road_flags[k] = 0x0d;
        graph.junctions[0].vehicle_first[k] = true;
    }
    return graph;
}

bool segments_cross(float px, float pz, float qx, float qz, float rx, float rz, float sx, float sz) {
    const auto cross = [](float ox, float oz, float ax, float az, float bx, float bz) {
        return (ax - ox) * (bz - oz) - (az - oz) * (bx - ox);
    };
    const float d1 = cross(rx, rz, sx, sz, px, pz), d2 = cross(rx, rz, sx, sz, qx, qz);
    const float d3 = cross(px, pz, qx, qz, rx, rz), d4 = cross(px, pz, qx, qz, sx, sz);
    return d1 * d2 < 0 && d3 * d4 < 0;
}

} // namespace

OPENUSM_TEST(TrafficDrive, junction_weights_follow_retail_cases) {
    auto graph = cross_junction(0);
    auto w = traffic_junction_weights(graph, 0);
    // Case 1: +1 and +2 compete, -1 is only a fallback.
    CHECK_EQ(w.minus_one, 0.0f);
    CHECK_TRUE(std::abs(w.plus_two - 0.4f) < 1e-6f && std::abs(w.plus_one - 0.1f) < 1e-6f);
    graph.lanes[0].flags = 0x0140;            // +1 and +2 forbidden -> -1 fallback
    w = traffic_junction_weights(graph, 0);
    CHECK_TRUE(std::abs(w.minus_one - 0.1f) < 1e-6f && w.plus_two == 0 && w.plus_one == 0);
    graph.lanes[0].flags = 0x01c0;            // -1 also forbidden -> no turn
    CHECK_FALSE(traffic_has_turn(graph, 0));
    graph.lanes[0].flags = 0x0080;
    graph.junctions[0].road_flags[2] = 0x09;  // road +2 has no vehicle lane leaving
    graph.junctions[0].road_flags[1] = 0x09;  // nor road +1
    CHECK_FALSE(traffic_has_turn(graph, 0));  // -1 exists but bit 7 forbids it
    graph.lanes[0].flags = 0;
    CHECK_TRUE(traffic_junction_weights(graph, 0).minus_one > 0);
    // Case 2: -1 and +2 compete, +1 is the fallback.
    graph = cross_junction(0);
    graph.junctions[0].vehicle_first[0] = false;
    w = traffic_junction_weights(graph, 0);
    CHECK_TRUE(w.minus_one > 0 && w.plus_two > 0 && w.plus_one == 0);
}

// 0x6D2789: a turn heads first for where the two lanes meet.
OPENUSM_TEST(TrafficDrive, a_turn_goes_by_the_corner) {
    auto graph = cross_junction();
    // Lane 0 ends at (-10,-2) going +x; lane 5 starts at (-2,-10) going -z:
    // they meet at (-2,-2), rounded 0.5 m on; the whole way for a wheelbase of 2.26.
    const auto whole = traffic_turn_corner(graph, 0, TrafficTurn::minus_one, 5, 2.0f);
    CHECK_TRUE(whole && std::abs((*whole)[0] + 1.5f) < 1e-3f && std::abs(std::abs((*whole)[2] + 2.0f) - 0.5f) < 1e-3f);
    const auto longer = traffic_turn_corner(graph, 0, TrafficTurn::minus_one, 5, 3.2f);  // half way
    CHECK_TRUE(longer && std::abs((*longer)[0] + 5.75f) < 1e-3f);
    CHECK_FALSE(traffic_turn_corner(graph, 0, TrafficTurn::plus_two, 5, 2.7f).has_value());
    TrafficFollower car = start_traffic_follower(0);
    car.wheelbase = 2.7f;
    car.decided = true;
    car.next_lane = 5;
    car.turn = TrafficTurn::minus_one;
    CHECK_TRUE(advance_traffic_follower(graph, car, 40.0f + 3.0f, [] { return 0; }));
    CHECK_TRUE(car.crossing && car.corner);
    CHECK_TRUE(traffic_position(graph, car)[2] > -2.6f);  // still ahead, not across the corner
    graph.lanes[5].nodes.front() = {-3, 0, -6};  // 8 m away: straight there
    CHECK_FALSE(traffic_turn_corner(graph, 0, TrafficTurn::minus_one, 5, 2.7f).has_value());
}

// 0x5C9710: a +1 needs the junction empty; the others only wait for a +1.
OPENUSM_TEST(TrafficDrive, who_waits_for_whom_at_a_junction) {
    for (const auto inside : {TrafficTurn::minus_one, TrafficTurn::plus_one, TrafficTurn::plus_two}) {
        TrafficJunctionUse use;
        for (const auto turn : {TrafficTurn::minus_one, TrafficTurn::plus_one, TrafficTurn::plus_two})
            CHECK_FALSE(traffic_turn_waits(turn, use));
        use.enter(inside);
        CHECK_TRUE(traffic_turn_waits(TrafficTurn::plus_one, use));
        CHECK_EQ(traffic_turn_waits(TrafficTurn::minus_one, use), inside == TrafficTurn::plus_one);
        CHECK_EQ(traffic_turn_waits(TrafficTurn::plus_two, use), inside == TrafficTurn::plus_one);
    }
    // Seven of one turn at most; the others' places are their own.
    TrafficJunctionUse full;
    for (int i = 0; i < 6; ++i) full.enter(TrafficTurn::minus_one);
    CHECK_FALSE(traffic_turn_waits(TrafficTurn::minus_one, full));
    full.enter(TrafficTurn::minus_one);
    CHECK_TRUE(traffic_turn_waits(TrafficTurn::minus_one, full));
    CHECK_FALSE(traffic_turn_waits(TrafficTurn::plus_two, full));
}

OPENUSM_TEST(TrafficDrive, turn_draw_order_is_straight_then_minus_then_plus) {
    const TrafficTurnWeights w{0.1f, 0.4f, 0.1f};
    // r = rand * 3.0518509e-05 * 0.6: straight up to rand ~21845.3 (the float
    // product at 21845 itself lands a hair above 0.4), -1 up to ~27306.
    CHECK_TRUE(choose_traffic_turn(w, 0) == TrafficTurn::plus_two);
    CHECK_TRUE(choose_traffic_turn(w, 21800) == TrafficTurn::plus_two);
    CHECK_TRUE(choose_traffic_turn(w, 21900) == TrafficTurn::minus_one);
    CHECK_TRUE(choose_traffic_turn(w, 27300) == TrafficTurn::minus_one);
    CHECK_TRUE(choose_traffic_turn(w, 27400) == TrafficTurn::plus_one);
    CHECK_TRUE(choose_traffic_turn(w, 32767) == TrafficTurn::plus_one);
    CHECK_TRUE(choose_traffic_turn(TrafficTurnWeights{}, 100) == TrafficTurn::none);
}

// PC 0x6B9C50, 0x6D540F, 0x6D7FB1. Synthetic camera and poses.
OPENUSM_TEST(TrafficDrive, camera_flags_and_placement_radius) {
    float r = kTrafficInitialPhysicsRadius;
    CHECK_EQ(r,10.0f);
    const PcWorldPoint eye{10,300,-100};
    const PcWorldPoint forward{0,0,1};
    CHECK_EQ(traffic_motion_mode({10,0,-99},eye,forward,r),TrafficMotion::nearby);
    CHECK_EQ(traffic_motion_mode({10,300,-100},eye,forward,r),TrafficMotion::behind);
    CHECK_EQ(traffic_motion_mode({10,300,-101},eye,forward,r),TrafficMotion::behind);
    CHECK_EQ(traffic_motion_mode({10,300,-90},eye,forward,r),TrafficMotion::distant);
    CHECK_EQ(traffic_motion_mode({10,0,-99},eye,{0,1,1},r),TrafficMotion::behind);
    CHECK_EQ(traffic_physics_radius(r,false),r);
    r = traffic_physics_radius(r,true);
    CHECK_EQ(r,11.0f);
    CHECK_EQ(traffic_motion_mode({10,300,-90},eye,forward,r),TrafficMotion::nearby);
    for (int i = 0; i < 80; ++i) r = traffic_physics_radius(r,true);
    CHECK_EQ(r,40.0f);
}

// PC 0x6C22B0 versus 0x6D3917. The light branch has no time factor in its speed.
OPENUSM_TEST(TrafficDrive, acceleration_and_dead_band) {
    constexpr auto mode = TrafficMotion::nearby;
    const TrafficSpeedCommand cruise{20.0f};
    CHECK_EQ(traffic_motion_speed(TrafficMotion::behind,4,cruise,0.1f),20.0f);
    CHECK_EQ(traffic_motion_speed(TrafficMotion::distant,4,cruise,0.1f),8.0f);
    CHECK_EQ(traffic_motion_speed(TrafficMotion::distant,4,cruise,0.01f),8.0f);
    CHECK_TRUE(std::abs(traffic_motion_speed(mode,0,cruise,0.1f)-0.99f) < 1e-5f);
    CHECK_TRUE(std::abs(traffic_motion_speed(mode,18,cruise,0.1f)-18.6f) < 1e-5f);
    CHECK_EQ(traffic_motion_speed(mode,19.5f,cruise,0.1f),19.5f);
    CHECK_EQ(traffic_motion_speed(mode,20.5f,cruise,0.1f),20.5f);
    CHECK_EQ(traffic_pedal(0.75f,{0.8f}),0.1f);
    CHECK_EQ(traffic_pedal(0.75f,{0.7f}),-0.1f);
    CHECK_EQ(traffic_pedal(0.75f,{0.75f}),0.0f);
    CHECK_EQ(traffic_motion_speed(mode,0.2f,{0},0.01f),0.0f);
    CHECK_EQ(traffic_motion_speed(mode,0.25f,{0},0.1f),0.0f);
    CHECK_EQ(traffic_motion_speed(mode,49.8f,{60},0.1f),50.0f);
}

OPENUSM_TEST(TrafficDrive, signal_brake_limits_are_consumed) {
    TrafficSpeedInput in;
    in.current_speed = 20;
    in.target_is_last_node = true;
    in.signal_not_green = true;
    // At v=20 the radii are 40, 20 and 10. Both cutoffs are strict.
    const auto speed = [&](float distance, TrafficMotion mode = TrafficMotion::nearby) {
        in.target_distance = distance;
        return traffic_motion_speed(mode,in.current_speed,traffic_speed_command(in),0.1f);
    };
    CHECK_TRUE(std::abs(speed(20)-18.7625f) < 1e-5f);
    CHECK_TRUE(std::abs(speed(10)-17.525f) < 1e-5f);
    CHECK_TRUE(std::abs(speed(9)-16.25f) < 1e-5f);
    CHECK_EQ(speed(9,TrafficMotion::distant),16.25f);
    CHECK_EQ(speed(9,TrafficMotion::behind),5.0f);
    in.signal_not_green = false;
    in.signal_yellow = true;
    CHECK_TRUE(std::abs(speed(9)-17.525f) < 1e-5f);
    CHECK_EQ(traffic_pedal(20,{5},0.5f),-0.165f);
}

OPENUSM_TEST(TrafficDrive, steering_is_signed_and_rate_limited) {
    // PC 0x6D52F0: ignore a 5 degree error at 12 m (threshold 6 degrees).
    CHECK_EQ(traffic_steering(0,0.08726646f,12,false,0.1f),0.0f);
    CHECK_TRUE(traffic_steering(0,0.08726646f,20,false,0.1f) > 0);
    CHECK_EQ(traffic_steering(0,0.01f,30,false,0.1f),0.0f);
    CHECK_TRUE(traffic_steering(0,0.01f,30,true,0.1f) > 0);
    CHECK_EQ(traffic_steering(0,1,30,false,0.1f),0.75f);
    CHECK_EQ(traffic_steering(0,-1,30,false,0.1f),-0.75f);
    CHECK_EQ(traffic_steering(-1,0,30,false,0.1f),-0.25f);
    const auto step = [](TrafficMotion m, PcWorldPoint target, float wheelbase = 2.5f) {
        return traffic_motion_heading(m,{},target,10,wheelbase,false,0.1f);
    };
    const auto right = step(TrafficMotion::nearby,{10,0,12});
    const auto left = step(TrafficMotion::nearby,{-10,0,12});
    CHECK_TRUE(right && left);
    // 10 m/s * 0.1 s * sin(40 deg * 0.75) / 2.5 m = 0.2 rad.
    CHECK_TRUE(std::abs(right->yaw-0.2f) < 1e-5f);
    CHECK_TRUE(std::abs(left->yaw+0.2f) < 1e-5f);
    CHECK_TRUE(!step(TrafficMotion::nearby,{0,0,1}));
    CHECK_TRUE(!step(TrafficMotion::nearby,{0,0,10},0));
    CHECK_TRUE(std::abs(step(TrafficMotion::distant,{10,0,0})->yaw-0.32175055f) < 1e-5f);
    CHECK_TRUE(std::abs(step(TrafficMotion::behind,{10,0,0})->yaw-1.5707963f) < 1e-5f);
    CHECK_EQ(step(TrafficMotion::behind,{0.05f,0,0})->yaw,0.0f);
}

OPENUSM_TEST(TrafficDrive, active_target_changes_at_the_corner) {
    TrafficFollower follower;
    follower.crossing = true;
    follower.corner = PcWorldPoint{0,0,10};
    const auto from = [&](float z) {
        follower.progress = z;
        return traffic_lane_heading(TrafficMotion::behind,{},follower,{0,0,0},{10,0,10},{0,0,z},10,0.1f);
    };
    CHECK_EQ(from(5)->yaw,0.0f);
    CHECK_TRUE(std::abs(from(10)->yaw-1.5707963f) < 1e-5f);
}

OPENUSM_TEST(TrafficDrive, desired_speed_rule) {
    TrafficSpeedInput in;
    in.target_distance = 100;
    in.turn = TrafficTurn::plus_two;
    CHECK_EQ(traffic_desired_speed(in), 20.0f);
    in.lane_flags = kTrafficLaneFlagSlow;
    CHECK_TRUE(std::abs(traffic_desired_speed(in) - 13.0f) < 1e-5f);
    in.lane_flags = 0;
    in.target_is_last_node = true;
    in.target_distance = 9;
    CHECK_EQ(traffic_desired_speed(in), 15.0f);                // straight approach 0.75
    in.turn = TrafficTurn::plus_one;
    CHECK_EQ(traffic_desired_speed(in), 10.0f);                // turn approach 0.5
    in.current_speed = 8;                                      // radius 16
    in.target_distance = 15;
    CHECK_EQ(traffic_desired_speed(in), 10.0f);
    in.target_distance = 17;
    CHECK_EQ(traffic_desired_speed(in), 20.0f);
    in.target_distance = 1;
    in.red_signal = true;
    CHECK_TRUE(std::abs(traffic_desired_speed(in) - 4.4f) < 1e-5f);
    in.crossing = true;
    CHECK_EQ(traffic_desired_speed(in), 15.0f);                // turning through a junction
    in.turn = TrafficTurn::plus_two;
    CHECK_EQ(traffic_desired_speed(in), 20.0f);
}

OPENUSM_TEST(TrafficDrive, follower_walks_nodes_then_a_straight_connector) {
    const auto graph = cross_junction(0);
    auto car = start_traffic_follower(0);
    int calls = 0;
    const auto rand_straight = [&] { ++calls; return 0; };
    CHECK_TRUE(advance_traffic_follower(graph, car, 1.0f, rand_straight));
    CHECK_EQ(calls, 3);  // one per open road (0x5D6432) and the draw (0x5D69B8)
    CHECK_TRUE(car.turn == TrafficTurn::plus_two);
    CHECK_TRUE(car.next_lane && *car.next_lane == std::size_t{6});
    const auto p = traffic_position(graph, car);
    CHECK_TRUE(std::abs(p[0] + 49.0f) < 1e-4f && std::abs(p[2] + 2.0f) < 1e-4f);
    CHECK_TRUE(advance_traffic_follower(graph, car, 40.0f, rand_straight));
    CHECK_TRUE(car.crossing);
    const auto end = graph.lanes[0].nodes.back(), start = graph.lanes[6].nodes.front();
    const auto q = traffic_position(graph, car);
    // On the straight connector from lane 0's end to lane 6's start.
    const float cross = (start[0] - end[0]) * (q[2] - end[2]) - (start[2] - end[2]) * (q[0] - end[0]);
    CHECK_TRUE(std::abs(cross) < 1e-3f);
    CHECK_TRUE(advance_traffic_follower(graph, car, 30.0f, rand_straight));
    CHECK_FALSE(car.crossing);
    CHECK_EQ(car.lane, std::size_t{6});
    CHECK_EQ(car.node, std::size_t{1});
}

OPENUSM_TEST(TrafficDrive, dead_end_waits_on_the_lane_end_and_resumes) {
    auto graph = cross_junction(0x80);
    graph.junctions[0].road_flags[1] = graph.junctions[0].road_flags[2] = 0x09;
    auto car = start_traffic_follower(0);
    int draws = 0;
    const auto rand = [&] { ++draws; return 0; };
    CHECK_FALSE(advance_traffic_follower(graph, car, 100.0f, rand));
    CHECK_TRUE(car.stopped);
    CHECK_EQ(draws, 0);                        // no rand when every weight is 0
    const auto p = traffic_position(graph, car);
    CHECK_TRUE(std::abs(p[0] + 10.0f) < 1e-4f);
    CHECK_FALSE(advance_traffic_follower(graph, car, 5.0f, rand));   // still waiting
    graph.junctions[0].road_flags[2] = 0x0d;   // the retry sees an open road
    CHECK_TRUE(advance_traffic_follower(graph, car, 1.0f, rand));
    CHECK_TRUE(car.crossing && car.next_lane && *car.next_lane == std::size_t{6});
}

OPENUSM_TEST(TrafficDriveCorpus, no_car_leaves_its_lane_onto_the_sidewalk) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the authored traffic graph");
    using namespace openusm;
    const auto pack = fs::read_file(std::string(root) + "/CITY_ARENA.PCPACK");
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
    CHECK_EQ(graph->junctions.size(), std::size_t{429});
    CHECK_EQ(graph->lanes.size(), std::size_t{1676});
    CHECK_EQ(graph->walkways.size(), std::size_t{1225});
    // Which group is the road and which the sidewalk (0x5C0190): at its middle,
    // a car lane has a sidewalk to its left AND right; a sidewalk never lies
    // between two car lanes. The two counts are each other's control.
    struct Line { float ax, az, bx, bz; };
    const auto lines = [](const auto& group) {
        std::vector<Line> out;
        for (const auto& lane : group)
            for (std::size_t i = 0; i + 1 < lane.nodes.size(); ++i)
                out.push_back({lane.nodes[i][0], lane.nodes[i][2], lane.nodes[i + 1][0], lane.nodes[i + 1][2]});
        return out;
    };
    const auto flanked = [](const std::vector<Line>& group, const std::vector<Line>& other) {
        std::size_t both = 0, one = 0;
        for (const auto& s : group) {
            const float mx = (s.ax + s.bx) / 2, mz = (s.az + s.bz) / 2, length = std::hypot(s.bx - s.ax, s.bz - s.az);
            if (length < 8) continue;
            const float dx = (s.bx - s.ax) / length, dz = (s.bz - s.az) / length;
            bool left = false, right = false;
            for (const auto& t : other) {
                const float tx = t.bx - t.ax, tz = t.bz - t.az, tl = std::hypot(tx, tz);
                if (tl < 1 || std::abs((tx * dx + tz * dz) / tl) < 0.97f) continue;
                const float k = ((mx - t.ax) * tx + (mz - t.az) * tz) / (tl * tl);
                if (k < 0 || k > 1) continue;
                const float side = (t.ax + tx * k - mx) * dz - (t.az + tz * k - mz) * dx;
                if (std::abs(side) < 25) (side > 0 ? left : right) = true;
            }
            both += left && right;
            one += left != right;
        }
        return std::pair{both, one};
    };
    const auto car_lines = lines(graph->lanes), walk_lines = lines(graph->walkways);
    const auto cars_between = flanked(car_lines, walk_lines), walks_between = flanked(walk_lines, car_lines);
    std::size_t linked[2] = {0, 0}, listed = 0;
    for (const auto& walk : graph->walkways)
        for (std::size_t end = 0; end < 2; ++end) linked[end] += walk.ends[end].has_value();
    for (const auto& junction : graph->junctions)
        for (const auto& road : junction.walkways) listed += road.size();
    std::printf("TRAFFIC_GROUPS cars_between_walks=%zu one_side=%zu walks_between_cars=%zu one_side=%zu "
                "walk_starts=%zu walk_ends=%zu listed=%zu\n",
                cars_between.first, cars_between.second, walks_between.first, walks_between.second,
                linked[0], linked[1], listed);
    CHECK_TRUE(cars_between.first > 1700 && cars_between.first > 20 * cars_between.second);
    CHECK_TRUE(walks_between.first < 10 && walks_between.second > 1300);
    // Bit 7 of lane +0xE is also what the graph destructor (0x5D5CEC: test al,al
    // / js) reads to skip freeing the node array, i.e. "nodes live in the pack".
    // Every packed lane carries it, which is why 0x5D6962 never allows -1 for an
    // ambient car.
    std::size_t no_turn = 0, no_exit = 0, flag_bit2_agrees = 0, flag_bit3_agrees = 0, records = 0, bit7 = 0;
    for (std::size_t lane = 0; lane < graph->lanes.size(); ++lane) {
        const auto& l = graph->lanes[lane];
        const auto& junction = graph->junctions[*l.end_intersection];
        const auto& entering = junction.entering[l.end_road];
        CHECK_TRUE(l.end_slot < entering.size() && entering[l.end_slot] == lane);
        no_turn += !traffic_has_turn(*graph, lane);
        bit7 += (l.flags & 0x80u) != 0;
        bool exit = false;
        for (std::size_t road = 0; road < 4; ++road)
            exit = exit || (road != l.end_road && !junction.leaving[road].empty());
        no_exit += !exit;
    }
    std::vector<std::array<bool, 4>> walk_leaves(graph->junctions.size());
    for (const auto& walk : graph->walkways) walk_leaves[walk.ends[0]->junction][walk.ends[0]->road] = true;
    for (std::size_t junction = 0; junction < graph->junctions.size(); ++junction)
        for (std::size_t road = 0; road < 4; ++road, ++records) {
            const auto& node = graph->junctions[junction];
            flag_bit2_agrees += ((node.road_flags[road] & 4u) != 0) == !node.leaving[road].empty();
            flag_bit3_agrees += ((node.road_flags[road] & 8u) != 0) == walk_leaves[junction][road];
        }
    std::printf("TRAFFIC_TURNS records=%zu bit2_agrees=%zu bit3_agrees=%zu lanes_without_turn=%zu lanes_without_exit=%zu bit7_lanes=%zu\n",
                records, flag_bit2_agrees, flag_bit3_agrees, no_turn, no_exit, bit7);
    CHECK_EQ(flag_bit2_agrees, records);
    CHECK_EQ(flag_bit3_agrees, records);
    CHECK_TRUE(linked[0] == graph->walkways.size() && linked[1] == linked[0] && listed == 2 * linked[0]);
    CHECK_EQ(no_exit, std::size_t{0});
    CHECK_EQ(no_turn, std::size_t{68});
    CHECK_EQ(bit7, graph->lanes.size());

    // Sidewalks: every type 1 lane.
    struct Seg { float ax, az, bx, bz; };
    std::vector<Seg> sidewalk;
    for (const auto& walk : graph->walkways) {
        for (std::size_t i = 0; i + 1 < walk.nodes.size(); ++i)
            sidewalk.push_back({walk.nodes[i][0], walk.nodes[i][2], walk.nodes[i + 1][0], walk.nodes[i + 1][2]});
    }
    CHECK_TRUE(sidewalk.size() > 1000);
    constexpr float cell = 20.0f;
    std::map<std::pair<int, int>, std::vector<std::size_t>> grid;
    for (std::size_t i = 0; i < sidewalk.size(); ++i) {
        const auto& s = sidewalk[i];
        for (int gx = int(std::floor(std::min(s.ax, s.bx) / cell)); gx <= int(std::floor(std::max(s.ax, s.bx) / cell)); ++gx)
            for (int gz = int(std::floor(std::min(s.az, s.bz) / cell)); gz <= int(std::floor(std::max(s.az, s.bz) / cell)); ++gz)
                grid[{gx, gz}].push_back(i);
    }
    const auto crosses = [&](float px, float pz, float qx, float qz) {
        for (int gx = int(std::floor(std::min(px, qx) / cell)); gx <= int(std::floor(std::max(px, qx) / cell)); ++gx)
            for (int gz = int(std::floor(std::min(pz, qz) / cell)); gz <= int(std::floor(std::max(pz, qz) / cell)); ++gz) {
                const auto found = grid.find({gx, gz});
                if (found == grid.end()) continue;
                for (const auto i : found->second) {
                    const auto& s = sidewalk[i];
                    if (segments_cross(px, pz, qx, qz, s.ax, s.az, s.bx, s.bz)) return true;
                }
            }
        return false;
    };

    // Some authored lanes and junction connectors cross a sidewalk line. A car
    // may only do so there: collect every such place from the data alone.
    std::vector<std::array<float, 2>> authored;
    const auto collect = [&](const auto& a, const auto& b) {
        for (const auto& s : sidewalk) {
            if (!segments_cross(a[0], a[2], b[0], b[2], s.ax, s.az, s.bx, s.bz)) continue;
            const float rx = b[0] - a[0], rz = b[2] - a[2], sx = s.bx - s.ax, sz = s.bz - s.az;
            const float d = rx * sz - rz * sx;
            if (d == 0) continue;
            const float t = ((s.ax - a[0]) * sz - (s.az - a[2]) * sx) / d;
            authored.push_back({a[0] + rx * t, a[2] + rz * t});
        }
    };
    std::size_t paths = 0;
    for (const auto& lane : graph->lanes) {
        for (std::size_t i = 0; i + 1 < lane.nodes.size(); ++i, ++paths) collect(lane.nodes[i], lane.nodes[i + 1]);
        for (const auto next : lane.next) collect(lane.nodes.back(), graph->lanes[next].nodes.front()), ++paths;
    }
    const auto authored_near = [&](const auto& at) {
        return std::any_of(authored.begin(), authored.end(), [&](const auto& p) {
            return std::hypot(p[0] - at[0], p[1] - at[2]) < 2.0f;
        });
    };

    // Every turn there is: how near its way comes to where the cars of the
    // other roads wait, straight across the corner and by it.
    for (const auto turn : {TrafficTurn::minus_one, TrafficTurn::plus_two, TrafficTurn::plus_one}) {
        std::size_t turns = 0, near = 0, corners = 0;
        std::array<std::size_t, 2> through{}, walked{};
        for (std::size_t lane = 0; lane < graph->lanes.size(); ++lane) {
            const auto next = traffic_next_lane(*graph, lane, turn);
            const auto& from = graph->lanes[lane];
            if (!next || !from.end_intersection) continue;
            ++turns;
            const auto &b = from.nodes.back(), &c = graph->lanes[*next].nodes.front();
            near += std::hypot(b[0] - c[0], b[2] - c[2]) < kTrafficNearTurn;
            for (const std::size_t by : {0u, 1u}) {
                TrafficFollower car = start_traffic_follower(lane);
                car.next_lane = next;
                car.turn = turn;
                car.wheelbase = by ? 2.7f : 0.0f;
                traffic_begin_crossing(*graph, car);
                corners += car.corner.has_value();
                bool hits = false, walks = false;
                auto last = traffic_position(*graph, car);
                for (const float length = traffic_segment_length(*graph, car); car.progress < length; car.progress += 0.5f) {
                    const auto at = traffic_position(*graph, car);
                    walks |= crosses(last[0], last[2], at[0], at[2]);
                    last = at;
                    for (const auto& road : graph->junctions[*from.end_intersection].entering)
                        for (const auto other : road)
                            if (graph->lanes[other].end_road != from.end_road) {
                                const auto& stop = graph->lanes[other].nodes.back();
                                hits |= std::hypot(stop[0] - at[0], stop[2] - at[2]) < 2.0f;
                            }
                }
                through[by] += hits;
                walked[by] += walks;
            }
        }
        std::printf("TRAFFIC_TURN %+d turns=%zu near=%zu corners=%zu over_a_waiting_car=%zu/%zu sidewalk=%zu/%zu\n", static_cast<int>(turn), turns,
                    near, corners, through[0], through[1], walked[0], walked[1]);
    }

    std::uint32_t seed = 0x1234567u;
    const auto retail_rand = [&] { seed = seed * 214013u + 2531011u; return int((seed >> 16) & 0x7fffu); };
    std::size_t steps = 0, crossings = 0, lane_crossings = 0, junctions = 0, control_crossings = 0, dead_ends = 0;
    std::size_t unexplained = 0, control_unexplained = 0;
    constexpr float dt = 0.05f, lateral = 12.0f;
    for (std::size_t lane = 0; lane < graph->lanes.size(); ++lane) {
        auto car = start_traffic_follower(lane);
        car.wheelbase = 2.7f;
        auto previous = traffic_position(*graph, car);
        float speed = 0;
        for (int frame = 0; frame < 1200; ++frame) {
            const auto target = traffic_segment_end(*graph, car);
            const auto nose = traffic_point_ahead(*graph, car, kTrafficNoseOffset);
            TrafficSpeedInput in;
            in.lane_flags = graph->lanes[car.lane].flags;
            in.crossing = car.crossing;
            in.turn = car.turn;
            in.target_is_last_node = !car.crossing && car.node + 1 >= graph->lanes[car.lane].nodes.size();
            in.target_distance = std::hypot(target[0] - nose[0], target[2] - nose[2]);
            in.current_speed = speed;
            speed = traffic_desired_speed(in);
            const bool was_crossing = car.crossing;
            if (!advance_traffic_follower(*graph, car, speed * dt, retail_rand)) {
                // State 9: the car waits on the lane end. Only a lane whose
                // retail weights are all zero may hold it there.
                ++dead_ends;
                CHECK_FALSE(traffic_has_turn(*graph, car.lane));
                const auto end = graph->lanes[car.lane].nodes.back(), at = traffic_position(*graph, car);
                CHECK_TRUE(std::hypot(end[0] - at[0], end[2] - at[2]) < 1e-3f);
                break;
            }
            if (car.crossing && !was_crossing) ++junctions;
            const auto now = traffic_position(*graph, car);
            ++steps;
            if (crosses(previous[0], previous[2], now[0], now[2])) {
                ++crossings;
                lane_crossings += !car.crossing && !was_crossing;
                unexplained += !authored_near(now);
            }
            // Positive control: the same step pushed 12 m sideways off the lane.
            const float dx = now[0] - previous[0], dz = now[2] - previous[2], len = std::hypot(dx, dz);
            if (len > 0) {
                const float ox = -dz / len * lateral, oz = dx / len * lateral;
                if (crosses(previous[0] + ox, previous[2] + oz, now[0] + ox, now[2] + oz)) {
                    ++control_crossings;
                    control_unexplained += !authored_near(PcWorldPoint{now[0] + ox, now[1], now[2] + oz});
                }
            }
            previous = now;
        }
    }
    std::printf("TRAFFIC_LANES lanes=%zu sidewalk_segments=%zu steps=%zu junctions=%zu dead_ends=%zu "
                "crossings=%zu on_lane=%zu control_offset12m=%zu paths=%zu authored=%zu unexplained=%zu control_unexplained=%zu\n",
                graph->lanes.size(), sidewalk.size(), steps, junctions, dead_ends, crossings, lane_crossings, control_crossings,
                paths, authored.size(), unexplained, control_unexplained);
    CHECK_TRUE(steps > 100000);
    CHECK_TRUE(junctions > 1000);
    // The detector fires on an off-lane car, and those crossings are not
    // excused by the authored ones.
    CHECK_TRUE(control_crossings > 0 && control_unexplained * 2 > control_crossings);
    CHECK_EQ(unexplained, std::size_t{0});
}

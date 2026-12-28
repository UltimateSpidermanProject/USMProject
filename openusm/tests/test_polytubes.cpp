// engine/world/polytube: the webs, cables and strings of the scripts, their
// natives, how they hang and where their curve ends.

#include <cmath>
#include <cstring>
#include <vector>

#include "test_harness.h"
#include "world/mission_world.h"
#include "world/polytube.h"

namespace {

using namespace openusm::world;
namespace tube = openusm::world::polytube;
using P = tube::Point;

std::uint32_t cell(float value) {
    std::uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof bits);
    return bits;
}
LibraryCall call(const char* signature, std::vector<std::uint32_t> args) {
    LibraryCall c;
    c.library_class = 23;
    c.signature = signature;
    c.strings.resize(args.size());
    c.args = std::move(args);
    return c;
}
bool near(const P& a, const P& b, float eps = 1e-3f) {
    return std::fabs(a[0] - b[0]) < eps && std::fabs(a[1] - b[1]) < eps && std::fabs(a[2] - b[2]) < eps;
}

}  // namespace

OPENUSM_TEST(Polytubes, natives_keep_the_state_of_each_tube) {
    MissionWorld world;
    MissionHost& host = world;
    const auto first = host.create_entity({}, "polytube", std::nullopt), second = host.create_entity({}, "polytube", std::nullopt);
    const auto other = host.create_entity({}, "a_box", std::nullopt);
    const auto send = [&](LibraryCall c) {
        std::vector<std::uint32_t> results;
        return host.library_call({}, c, results);
    };
    CHECK_EQ(world.polytubes().size(), std::size_t{2});
    CHECK_TRUE(send(call("build(num,num)", {first, cell(4), cell(2)})));
    CHECK_TRUE(send(call("set_tube_radius(num)", {first, cell(0.1f)})));
    CHECK_TRUE(send(call("set_additive(num)", {first, cell(1)})));
    CHECK_TRUE(send(call("set_force_start(num)", {first, cell(0)})));
    auto material = call("set_material(str)", {first, 0});
    material.strings[1] = "webs\\spideywebstring";
    CHECK_TRUE(send(material));
    const auto& look = world.polytubes().at(first);
    CHECK_EQ(look.subdivisions, 4);
    CHECK_EQ(look.spline, 2);
    CHECK_TRUE(look.additive && !look.open_ends && look.radius == 0.1f);
    CHECK_TRUE(look.material == "spideywebstring");
    // The other keeps what the constructor gives; a type out of 1..4 is refused.
    CHECK_TRUE(send(call("build(num,num)", {second, cell(9), cell(5)})));
    CHECK_EQ(world.polytubes().at(second).subdivisions, 5);
    CHECK_EQ(world.polytubes().at(second).spline, 3);
    // An entity that is not a tube does nothing.
    CHECK_TRUE(send(call("set_num_sides(num)", {other, cell(6)})));
    CHECK_EQ(world.polytubes().size(), std::size_t{2});
    host.destroy_entity({}, first);
    CHECK_EQ(world.polytubes().count(first), std::size_t{0});
}

OPENUSM_TEST(Polytubes, closed_ends_only_bend_the_curve) {
    const std::vector<P> points{{0, 0, 0}, {1, 2, 0}, {3, 2, 1}, {4, 0, 0}};
    // 0x5DC930: each stretch samples from its first point to its last.
    const auto open = tube::curve(points, 4, 2);
    CHECK_EQ(open.size(), std::size_t{12});
    CHECK_TRUE(near(open.front(), points[0]) && near(open[3], points[1]) && near(open[4], points[1]) && near(open.back(), points[3]));
    const auto closed = tube::curve(points, 4, 2, false);
    CHECK_EQ(closed.size(), std::size_t{4});
    CHECK_TRUE(near(closed.front(), points[1]) && near(closed.back(), points[2]));
    // Fewer than four points, two more counted with open ends (0x5DC8C3).
    const std::vector<P> two{{0, 0, 0}, {2, 0, 0}}, three{{0, 0, 0}, {2, 0, 0}, {4, 1, 0}};
    CHECK_EQ(tube::curve(two, 5, 3).size(), std::size_t{5});
    CHECK_EQ(tube::curve(three, 5, 3, false).size(), std::size_t{3});
}

OPENUSM_TEST(Polytubes, a_bezier_takes_four_points_and_steps_three) {
    const std::vector<P> points{{0, 0, 0}, {0, 3, 0}, {3, 3, 0}, {3, 0, 0}, {3, -3, 0}, {6, -3, 0}, {6, 0, 0}};
    const auto curve = tube::curve(points, 5, 4, false);
    CHECK_EQ(curve.size(), std::size_t{10});
    CHECK_TRUE(near(curve[0], points[0]) && near(curve[4], points[3]) && near(curve[5], points[3]) && near(curve[9], points[6]));
    CHECK_TRUE(near(curve[2], {1.5f, 2.25f, 0}) && near(curve[7], {4.5f, -2.25f, 0}));
}

OPENUSM_TEST(Polytubes, slack_and_tethers_hang_between_their_ends) {
    tube::Look look;
    std::vector<P> points(5);
    CHECK_TRUE(tube::call(look, &points, call("simulate_slack(vector3d,vector3d,num)",
                                              {7, cell(0), cell(10), cell(0), cell(4), cell(10), cell(0), cell(5)})));
    CHECK_TRUE(near(points.front(), {0, 10, 0}));
    CHECK_TRUE(near(points.back(), {4, 10, 0}));
    CHECK_TRUE(points[2][1] < 10 && points[2][1] < points[1][1]);
    // A tether keeps its entities until clear_simulations().
    CHECK_TRUE(tube::call(look, &points, call("simulate_tether(entity,entity,num)", {7, 1, 2, cell(2)})));
    CHECK_TRUE(look.tether && look.tether->from == 1 && look.tether->to == 2 && look.tether->length == 2.0f);
    CHECK_TRUE(tube::call(look, &points, call("clear_simulations()", {7})));
    CHECK_FALSE(look.tether.has_value());
    CHECK_FALSE(tube::call(look, &points, call("get_num_control_pts()", {7})));
    tube::hang(points, {0, 6, 0}, {3, 2, 0}, 1);  // too short to hang: a straight line
    CHECK_TRUE(near(points[2], {1.5f, 4, 0}));
}

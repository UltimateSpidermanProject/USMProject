#pragma once

// The polytube: a ribbon or tube along a curve of control points. The scripts
// build them (script class 23): lightning bolts, sparks, hanging cables.
//
// Everything is VERIFIED against USM.exe unless marked:
//   * the curve, spline::rebuild_helper 0x5DC830: with type 1, fewer than two
//     points or one subdivision it is the control points; else each pair of
//     points gives `subdivisions` samples at t = j/(subdivisions-1), type 2 by
//     the cubic 0x5C2C30, type 3 (the default) by the B-spline 0x5C2B20, with a
//     mirrored point before the first and after the last, type 4 a Bezier of
//     four points, three on for each stretch. Open ends count two more points,
//     and fewer than four are the control points too; with closed ends
//     (set_force_start(0)) the first and the last point only bend the curve;
//   * the cross section 0x5A29F0: two sides are a flat ribbon `radius` wide,
//     more are a closed ring of that radius;
//   * the skin 0x403BE0 (PolytubeCustomVertex::Iterator::Write) as the render
//     0x5A5B10 drives it: every section faces the camera, u crosses it and v
//     falls `tiles_per_meter` per metre along it;
//   * the point animations 0x59FB90 -> 0x593E60 (set_pt_anim 0x5AC140,
//     set_random_pt_anim 0x682B30);
//   * simulate_slack(a, b, num) 0x59FCB0: the first point goes to a, the last
//     to b, and num - |a - b| is what hangs. simulate_tether(e, e, num)
//     0x5A01C0 does it with two entities until clear_simulations() 0x674F50.
//     INFERENCE: the points hang on a parabola of that length (retail swings
//     them).

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace openusm::world {
struct LibraryCall;
}

namespace openusm::world::polytube {

using Point = std::array<float, 3>;

// polytube_pt_anim (0x2C bytes): a control point that swings or wanders.
struct PointAnim {
    enum Flag : std::uint32_t { Active = 1, Repeats = 2, Swings = 4, Random = 8 };
    std::uint32_t flags = 0;
    Point centre{}, direction{};
    float reach = 0, seconds = 0, left = 0, speed = 0;
};

// Two entities it hangs between.
struct Tether {
    std::uint32_t from = 0, to = 0;
    float length = 0;
};

// The part of the object the scripts set. Defaults: ctor 0x5A3960, spline().
struct Look {
    float radius = 0.025f;           // +0xF0
    int sides = 2;                   // +0xF4
    float tiles_per_meter = 1.0f;    // +0xF8
    float max_length = -1.0f;        // +0xFC, below 0 = all of it
    int subdivisions = 5;            // spline +0x30
    int spline = 3;                  // spline +0x38
    std::string material = "c_alpha";
    bool additive = false;           // +0x7A
    int blend_mode = 2;              // material +0x24: 0 opaque, 2 blended, 3 additive
    std::vector<PointAnim> anims;    // one per control point once there is one
    bool open_ends = true;           // spline +0x3C
    std::optional<Tether> tether;
};

// The natives of class 23 that take no single point; `control` are the tube's,
// null without a script. False when the call is not one of them.
bool call(Look& look, std::vector<Point>* control, const LibraryCall& call);
void hang(std::vector<Point>& control, const Point& from, const Point& to, float length);

[[nodiscard]] std::vector<Point> curve(const std::vector<Point>& control, int subdivisions, int spline, bool open_ends = true);

struct Vertex {
    Point position{};
    float u = 0, v = 0;
};
// One triangle strip per stretch between two points of the curve.
[[nodiscard]] std::vector<std::vector<Vertex>> skin(const std::vector<Point>& curve, const Look& look, const Point& eye);

// 0x593C80. `amplitude`: which way and how far; with the Random flag its first
// value is the reach. `crt_rand` answers 0..32767.
void animate_point(Look& look, std::size_t points, std::size_t index, const Point& centre, const Point& amplitude,
                   float seconds, std::uint32_t flags, const std::function<std::int32_t()>& crt_rand);
void advance(Look& look, std::vector<Point>& control, float seconds, const std::function<std::int32_t()>& crt_rand);

}  // namespace openusm::world::polytube

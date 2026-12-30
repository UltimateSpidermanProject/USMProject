#pragma once

// The web of the swing as retail draws it and drops it: the curve of the line
// (spline type 3 of polytube), the end he holds, which curls below his hand
// while he swings (ai_tentacle_web_curly), and the webs that stay hanging
// after he lets go (ai::SpidermanLocoSwingBack). Both loose pieces are the
// same rope, `dangler`. PC addresses are next to each rule.

#include "world/collision_surface.h"
#include "world/swing_state.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <random>
#include <vector>

namespace openusm::world {

// The PC radius covers the whole textured ribbon. Use a narrower strip for
// traversal, leaving the wider combat strands and the simulation alone.
[[nodiscard]] constexpr float traversal_web_radius(bool textured) noexcept {
    return textured ? WebLineStyle::tube_radius*0.4f : 0.010f;
}

// The HAND joint sits at the wrist. Both the live line and the loose tail
// should meet inside the fist and clear the forearm below it.
struct WebGrip {
    Point wrist{}, elbow{}, outside{};
    [[nodiscard]] Point hand() const noexcept;
    void clear_forearm(std::vector<Point>& curve) const;
};

// spline type 3 (0x5CE910 -> 0x5C2B20, 0x5DC830 -> 0x5C2510): a uniform cubic
// B-spline, `samples` points per piece with t = j/(samples-1). The swing tubes
// set spline+0x3C (0x487800, 0x4879F2, 0x481C58): one more control point at
// each end, 2*P0-P1 (0x5DC9BE), so the curve starts and ends on the end points
// but only leans towards the inner ones. Equal neighbours are left out.
[[nodiscard]] std::vector<Point> web_tube_curve(const std::vector<Point>& controls, int samples);

// 0x477FA4..0x478328 and web_polytube::rebuild_web 0x4775A0: hand, two sagging
// points and the anchor on the wall.
[[nodiscard]] std::vector<Point> swing_line_controls(const SwingState& swing, const Point& hand);

// polytube::render 0x5A5DB2 / 0x5A60CA..0x5A61E9: with a max_length the tube
// ends that far along its curve. A negative one draws it all.
void cut_web_curve(std::vector<Point>& curve, float max_length);

// `dangler` (constructor 0x57DD70, frame_advance 0x57DE30).
struct WebDangler {
    struct Particle {
        Point position{}, previous{}, velocity{};
        float rest = 0;       // +0x34, distance to the one before
        bool fixed = false;   // +0x38
        bool moved = false;   // +0x39, placed by set_position (0x48F0E0)
    };
    std::vector<Particle> particles;
    Point gravity{0,-10,0};   // +0x10
    int iterations = 4;       // +0x1C
    float drag = 0;           // +0x08, m/s2
    bool collide = false;     // +0x20

    void set_position(std::size_t index, const Point& to);
    void frame_advance(CollisionSurface surface, float seconds);
};

// 0x481650 -> 0x5805E0: the released web. Particle 0 is the anchor and stays;
// the others start with a share of his velocity that falls to 0 at the hand.
[[nodiscard]] WebDangler released_web(const std::vector<Point>& controls, const Point& velocity);

// ai_tentacle_web_curly: setup 0x487470, advance 0x47A600.
struct WebTail {
    static constexpr std::size_t points = 10;  // control points, 0x487A3C
    WebDangler rope;
    std::array<Point,points> shape{};          // what is drawn
    int curl = -1;                             // +0x50: 0 loops, 1 bulge, 2 cone
    float turns = 0;                           // +0x4C
    float blend = 0;                           // +0x48, 1 = the rope alone
    Point axis{0,0,1};                         // +0x3C

    void place(const Point& hand);
    void advance(CollisionSurface surface, const Point& hand, const Point& velocity, float seconds,
                 std::minstd_rand& random);
};

struct SwingWebs {
    std::array<WebDangler,3> hanging;  // 0x481A00: a ring of three
    std::size_t next = 0;
    WebTail tail;
    bool swinging = false;
    std::vector<Point> line;           // control points of the web he is on
    std::minstd_rand random;

    // Once per step of the hero. `velocity` is his own.
    void step(CollisionSurface surface, const SwingState& swing, const Point& hand,
              const Point& velocity, float seconds);
};

}  // namespace openusm::world

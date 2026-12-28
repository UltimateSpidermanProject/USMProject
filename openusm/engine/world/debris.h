// U20: the pieces of what breaks (engine/format/breakable.h).
//
// VERIFIED, USM.exe:
//   * start 0x4F7D50 (the death of an object 0x4FACA0, and the script's
//     physical_ifc_start_prop_physics 0x681800): ten slots at 0x95A780 (0x14
//     bytes: used, priority, seconds left, bodies, entity) and 32 bodies in
//     all. While there is no slot or no room, the one of least priority, and of
//     those the one with least time left, is stopped; if that one's priority is
//     3 nothing starts. A negative time means 20 s (0x882698).
//   * 0x59BF90 / 0x59C030: a body for the entity and one for every member with a
//     mesh collision.
//   * 0x59BC30, each body: speed = the given one + r*spread on every axis and a
//     turn of r*spread rad/s, r = (rand()-0x4000)/16384 (0x888998), six draws in
//     the order z y x, z y x; no more than 20 rad/s (+0x138, 0x7ADB6D).
//   * 0x7ADC82: gravity 9.8 (0x8C0444) times the entity's own multiplier, 1.
//   * 0x7ABDAC: it rests once |v|^2+|w|^2 stays at or under 0.1225 (0x8C0440)
//     for 0.5 s with three contacts or more (+0x160).
//   * 0x4FB6B7: the time runs out and the pieces stay where they are (0x4E3880).
// NATIVE: the contact. The retail solver (0x7A0000..0x7AF000: polytopes, joint
// friction) is not ported; here the eight corners of each piece's box meet the
// ground without rebound and with kFriction, and a wall stops its centre.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

namespace openusm::world::debris {

using Vec3 = std::array<float, 3>;
using Pose = std::array<float, 16>;  // rows, row 3 the place

inline constexpr std::size_t kSlots = 10, kBodies = 32;
inline constexpr float kGravity = 9.8f, kMaxTurn = 20.0f, kDefaultSeconds = 20.0f;
inline constexpr float kRestSpeedSquared = 0.1225f, kRestSeconds = 0.5f;
inline constexpr std::size_t kRestContacts = 3;
inline constexpr float kFriction = 0.6f;  // NATIVE

// The first solid thing between two points: where, and its normal.
struct Contact {
    Vec3 point{}, normal{0, 1, 0};
};
using Trace = std::function<std::optional<Contact>(const Vec3& from, const Vec3& to)>;

struct Shape {  // of one piece, in its own space
    Pose pose{};     // where the original stood
    Vec3 center{};   // of its box
    Vec3 half{};
};

// The piece's box from its vertices.
template<class Vertices>
[[nodiscard]] Shape shape_of(const Pose& pose, const Vertices& vertices) {
    Shape shape;
    shape.pose = pose;
    if (vertices.empty()) return shape;
    Vec3 low = vertices.front().position, high = low;
    for (const auto& v : vertices)
        for (std::size_t axis = 0; axis < 3; ++axis) {
            low[axis] = v.position[axis] < low[axis] ? v.position[axis] : low[axis];
            high[axis] = v.position[axis] > high[axis] ? v.position[axis] : high[axis];
        }
    for (std::size_t axis = 0; axis < 3; ++axis) {
        shape.center[axis] = (low[axis] + high[axis]) * 0.5f;
        shape.half[axis] = (high[axis] - low[axis]) * 0.5f;
    }
    return shape;
}

struct Body {
    Shape shape;
    Vec3 position{}, velocity{}, spin{};       // of the box centre; rad/s about the world's axes
    std::array<Vec3, 3> axes{};                // the piece's own, in the world
    float calm = 0;
    std::size_t contacts = 0;
    bool resting = false;

    [[nodiscard]] Pose pose() const noexcept;  // of the piece's own origin
};

struct Prop {
    std::uint32_t id = 0;
    int priority = 0;
    float seconds = 0;
    bool moving = true;  // false: the time ran out, or its slot was taken
    std::vector<Body> bodies;
};

class Debris {
public:
    // `rand` is the C library's (0..0x7FFF). False when nothing could start:
    // the pieces are still there, standing.
    bool start(std::uint32_t id, const std::vector<Shape>& shapes, const Vec3& velocity, float spread, float seconds,
               int priority, const std::function<int()>& rand);
    void step(float dt, const Trace& trace);
    void remove(std::uint32_t id);
    void clear() noexcept { props_.clear(); }
    [[nodiscard]] const std::vector<Prop>& props() const noexcept { return props_; }
    [[nodiscard]] const Prop* find(std::uint32_t id) const noexcept;

private:
    std::vector<Prop> props_;
};

}  // namespace openusm::world::debris

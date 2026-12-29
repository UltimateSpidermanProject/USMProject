#pragma once

// Carnage's third phase in V12, on the floor of Trask's laboratory: the attack
// in circles round the hero (carnage_circle_attack, states 0x3A and 0x38), the
// way he goes to a point (carnage_goto_point, 0x43, 0x44, 0x42) and the places
// he heals at (carnage_safe_heal, 0x50, 0x4E).
//
// VERIFIED by reading unless a line says otherwise. Every point is the origin
// of a body, not its feet.

#include <array>
#include <optional>

namespace openusm::world::ai {

struct CarnageArena {
    using Vec3 = std::array<float, 3>;

    // The five rings, 0x938760 and 0x93847C: a segment and a radius.
    static constexpr int kRings = 5;
    // The three platforms over the floor, 0x938714 and 0x938738: centre and
    // half size of a box.
    static constexpr int kPlatforms = 3;
    [[nodiscard]] static Vec3 platform(int which) noexcept;
    // 0x704980: the platform that holds a point, -1 for none.
    [[nodiscard]] static int platform_under(const Vec3& at, float margin_x = 0.0f, float margin_y = 0.0f, float margin_z = 0.0f) noexcept;
    // 0x7046D0: the point of a ring's segment nearest to `at`.
    [[nodiscard]] static Vec3 ring_centre(int ring, const Vec3& at) noexcept;
    // 0x6E3FF0: square of the distance to the segment less that of the radius.
    [[nodiscard]] static float ring_excess(int ring, const Vec3& at) noexcept;
    // 0x6E4030: the ring he is deepest in, no more than `reach` out of it.
    [[nodiscard]] static int nearest_ring(const Vec3& at, float reach) noexcept;
    // 0x6E5530: of the platforms and the ends of the first two rings, the
    // farthest from the hero.
    [[nodiscard]] static Vec3 safe_point(const Vec3& hero) noexcept;
    // 0x704BC0: the platform within `reach` of the straight way, -1 for none.
    [[nodiscard]] static int platform_on_the_way(const Vec3& from, const Vec3& to, float reach) noexcept;

    // Inode carnage_circle_attack.
    int ring = 0;              // +0x1C
    int sequences = 0;         // +0x24, num_sequence_max of them at most
    int whips = 0;             // +0x28, since he last moved
    Vec3 centre{};             // +0x30, follows the hero while he waits
    float radius = 0.0f;       // +0x2C
    float circling = 0.0f;     // the state's own time, safe_timeout
    float health_at_start = 1.0f;
    void circle_start(const Vec3& self, float health_ratio) noexcept;    // 0x7070F0
    void follow(const Vec3& hero) noexcept;                              // 0x7072E0
    // 0x707420: 1 when it is over, 2 when he has lost too much, 0 to go on.
    [[nodiscard]] int circle_over(float health_ratio, int most, float timeout, float loss) const noexcept;
    // 0x707730: across the ring or a third of the way round, to one side or
    // the other: the place some 15 m from the hero that does not pass close to
    // him. Where he stands when there is none.
    [[nodiscard]] Vec3 next_place(const Vec3& self, const Vec3& hero) const noexcept;

    // 0x720C40, the idle 0x38. The code it answers with and where he goes.
    struct Choice {
        int code = 0;
        Vec3 to{};
    };
    [[nodiscard]] std::optional<Choice> choose(const Vec3& self, const Vec3& hero) noexcept;

    // Inode carnage_goto_point.
    Vec3 goal{};               // +0x20
    float done_radius = 3.0f;  // +0x2C, radius_done
    bool done = false;         // +0x1C
    Vec3 waypoint{};           // state 0x43 +0x34
    bool by_platform = false;  // +0x30
    void leg_start(const Vec3& self) noexcept;                           // 0x706960
    // 0x706AB0: how he goes on. `stuck`: the walk has given up.
    [[nodiscard]] int leg_check(const Vec3& self, float time, bool stuck) const noexcept;

    // Inode carnage_safe_heal.
    int heals = 0, heals_most = 1;  // +0x1C, +0x20 max_attempt
};

}  // namespace openusm::world::ai

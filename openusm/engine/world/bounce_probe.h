#pragma once

// The wall of a Bounce_Punch1 / Bounce_Kick1 (combo move class 13), ported from
// the hero's combat inode vt+0x8C (USM.exe 0x454EF0, image base 0x400000).
// VERIFIED: read from the disassembly, except where noted.
//
// choose_move calls it once with the alternative target. Five rays 12 m long
// follow the world stick from the actor; a wall one of them hits serves when
// the target can see the same spot from the other side of the leap.

#include <array>
#include <functional>
#include <optional>

namespace openusm::world::bounce {

using Vec3 = std::array<float, 3>;  // x, y (up), z

struct Hit {
    Vec3 point{}, normal{};
};
using Cast = std::function<std::optional<Hit>(const Vec3& from, const Vec3& to)>;

inline constexpr float kReach = 12.0f;           // 0x87EA40, and the target's own limit
inline constexpr float kMinNormalDot = 0.75f;
inline constexpr float kHighRay = 0.5f;          // 0x870D44, of the actor's height
inline constexpr float kLowRay = 0.125f;         // 0x871C94

// `actor` and `target` are actor positions (the pelvis). Empty with the stick
// at rest. INFERENCE: the first ray that serves is kept. Not ported: the edge
// case 0x68ADF0, and the test that both rays hit the same entity.
[[nodiscard]] std::optional<Hit> find_wall(const Vec3& actor, const Vec3& stick, float height,
                                           const Vec3& target, const Cast& cast);

}  // namespace openusm::world::bounce

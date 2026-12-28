#pragma once

// The hero's body on foot: a capsule that slides along what it meets, and a
// standing test that puts it on the ground under its axis. Between the two a
// low kerb is climbed by sliding over its edge and a waist-high wall stops him.
//
// Ported from the PC executable (USM.exe, image base 0x400000). VERIFIED:
//   * the capsule: base = (calves + 2.5 pelvis) / 3.5 for Spider-Man
//     (0x687B70) and (calves + pelvis) / 2 for Venom (0x68A440), end at the
//     head; radius 0.5 (his collision_capsule) and 0.65 (0x68A484);
//   * the frame (0x558370): the clip moves the actor, manage_standing
//     (0x4F11F0) sets it on the ground, and collide_all_moved_entities
//     (0x605470) then sweeps the capsule from last frame's collision-free pose
//     to there: at most 4 contacts (0x604F88), each one taking the approaching
//     part of the motion away (0x6035D0; under an overhang, horizontal and
//     vertical apart);
//   * standing: the ground is looked for from 0.1 over the actor origin
//     (0x544430; a normal.y under 0.7 is no ground, 0x5444C1) and he is put on it when his feet are less than 1.0 over it
//     (standing already) or 0.2 (0x4F1B7C..0x4F1BDE), whatever its height;
//   * running, on ground with a normal.y of 0.7324219 or less (0x4739DF), the
//     capsule is the thin one of a jump (0x68A5F0): base = (half a calf +
//     pelvis) / 1.5, radius 0.3 and 0.5. Off it again he takes the other back.
// INFERENCE: the heights of the bones are those of the standing pose, and the
// axis is upright.

#include <optional>

#include "world/collision_surface.h"
#include "world/world_types.h"

namespace openusm::world {

struct FootCapsule {
    float base = 0, end = 0, radius = 0;  // heights over the feet
};

inline constexpr float kStandingSnap = 1.0f;     // 0x4F1B9F
inline constexpr float kStandingProbe = 0.1f;    // 0x8820A4

inline constexpr float kFlatGround = 0.732421875f;  // 0x87EB68

[[nodiscard]] FootCapsule foot_capsule(bool venom, float floor_offset, bool steep = false) noexcept;

// Moves the feet from `from` toward `to`; returns where they end.
// `momentum` loses its part into every surface met, `touched` gets the first.
[[nodiscard]] Point sweep_foot_capsule(CollisionSurface surface, const FootCapsule& body, const Point& from,
                                       const Point& to, Point* momentum = nullptr,
                                       std::optional<Point>* touched = nullptr);

// One frame of a standing hero moved by `step`. Empty: no ground within
// kStandingSnap under him, he falls (from the swept position in `position`).
// `normal_y` gets that of the ground.
bool walk_foot_capsule(CollisionSurface surface, const FootCapsule& body, float floor_offset, Point& position,
                       const Point& step, float seconds, Point* momentum, float* normal_y = nullptr);

}  // namespace openusm::world

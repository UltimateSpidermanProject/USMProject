#pragma once

// The stick as a direction in the world: ai_player_controller 0x457C20, run
// every controller update (0x468E80) into +0x3E0, which is axis 0 of
// get_axis (hero controller vf+0x50, 0x4560A0). On the ground it is the
// camera-relative stick; on a wall "forward" is up the face; and it keeps its
// course over an edge, so a stick held through a corner goes on past it.

#include "world/walk_controller.h"

#include <optional>

namespace openusm::world {

struct WorldStick {
    // 0x958328 (one static for the player): the last direction, unit length.
    Point direction{};
    Point last_up{};              // +0x400
    float last_x = 0, last_y = 0; // +0x3F8 / +0x3FC

    // `x` right and `y` forward on the stick; `look` from the camera to the
    // hero; `up` the actor's y row, or on a surface (locomotion modes 2 crawl
    // and 7 wall run, 0x457DFD) camera_root's (0x4A8990). The result's length
    // is the stick's. INFERENCE: it turns 0.025 a frame whatever the
    // frame lasts (0x458203); it is taken as a 60 Hz frame here.
    Point update(float x, float y, const Point& look, const Point& up, bool surface, float seconds) noexcept;
};

// camera_root's y row while a Crawl_Transition plays, `progress` 0..1 through
// its clip: from the surface being left to the one ahead, about the actor's x.
// INFERENCE: the clip's own curve is not sampled, the turn is taken as even.
[[nodiscard]] Point ledge_up(const WalkController::Ledge& ledge, float progress) noexcept;

}  // namespace openusm::world

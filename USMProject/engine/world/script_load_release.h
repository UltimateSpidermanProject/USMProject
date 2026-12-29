// suspension during the initial load of a campaign script.
#pragma once

#include <string_view>
#include "world/mission_world.h"

namespace openusm::world {

// VERIFIED: the loader calls 0x514F00(false) at 0x557F5F. It is the
// same suspension as freeze_hero (0x679A81). OpenCity already releases it
// after running its first script frame. PK_S05_SKY_CHASE @591B calls
// lock_and_load (@8580), moves the hero @5950, then fades in @5A1C.
// Unlike the other starts this path never calls wait_for_load @8597.
// INFERENCE: end of this viewer's load is the end of the initial fade.
// Only arm after the actual scripted move. A cut or an explicit thaw owns
// its own suspension. Never release a later freeze or enable_controls(0).
class ScriptLoadRelease {
    bool pending_ = false;
public:
    void placed(std::string_view script, const MissionWorld& world, bool during_load) {
        pending_ = during_load && world.hero_frozen() && script=="s05_sky_chase";
    }
    bool advance(MissionWorld& world, bool covered, bool in_scene) {
        if (!pending_) return false;
        if (in_scene || !world.hero_frozen()) {
            pending_ = false;
            return false;
        }
        if (covered) return false;
        pending_ = false;
        world.freeze_hero(false);
        return true;
    }
};

}  // namespace openusm::world

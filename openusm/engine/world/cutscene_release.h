#pragma once

#include <cstdint>
#include "core/retail_string_hash.h"
#include "world/cut_scene_cast.h"
#include "world/mission_world.h"

namespace openusm::world::cut_cast {

// VERIFIED on PC. freeze_hero(1) 0x679A81 -> 0x514F00 calls the actor's
// +0x1B8 at 0x514F6F. suspend() uses the same slot (0x668EDB).
// Actor vtable 0x8841A0: 0x4C120D sets flag 0x40000000 at actor+4.
// A pre-existing cast member detached at 0x7402A7 receives +0x21C
// at 0x7402E6 or, even without a CUT entry, 0x74036B. That slot is
// 0x4E2750: 0x4E2786 clears that same flag, as unsuspend does at
// 0x4C1240. Independent of segment+6 (separate check at 0x7403F4).
// INFERENCE: the host's hero_frozen models this actor suspension. Sync
// its two mirrors through the virtual setter. Do not run a script native
// or change invulnerability (a distinct actor+8 flag, 0x6666F6).
[[nodiscard]] inline bool release_cast_hero(MissionWorld& world,std::uint32_t instance,
                                            bool spawned_by_cut,const ActorRelease& release) {
    if (!world.hero_frozen() || spawned_by_cut || release.destroy || !release.detach ||
        instance!=openusm::retail_hash("hero")) return false;
    world.freeze_hero(false);
    return true;
}

}  // namespace openusm::world::cut_cast

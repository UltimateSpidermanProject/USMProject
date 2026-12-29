#pragma once

// Interactions between two characters of a script (sh03's tug of war over a
// purse, pn04's beatings): the same machine the hero runs (world/interaction),
// started by the state 0x134 of a puppet instead of by a button. He takes the
// nearest interface whose interaction has the "scripted" button 4 and holds
// him in a trigger; the script ends it with entity::FORCE_INTERACTION_SUCCESS
// or _FAILURE on the owner.

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <vector>

#include "world/interaction.h"
#include "world/mission_world.h"
#include "world/script_actors.h"

namespace openusm::world {

class NpcInteractions {
public:
    using Interfaces = std::map<EntityHandle, interaction::Interface>;
    struct Play {
        EntityHandle entity = 0;
        std::uint32_t anim = 0;  // 0: the interaction let go of him
    };
    // Where the interactor belongs (interaction::interact_place). He has
    // `seconds` left to get there, 0 puts him there (0x4E1100). INFERENCE: the
    // retail walk (PRE_INTERACT_MOTION) covers the way evenly.
    struct Placing {
        EntityHandle entity = 0;
        interaction::Place at;
        float seconds = 0;
    };
    // Whether the animation an entity plays for its interaction is over; a
    // looping one never is. Unset: every one takes a second.
    std::function<bool(EntityHandle entity)> anim_done;

    // The animations to start this frame.
    std::vector<Play> step(MissionWorld& world, const ScriptActors& actors, Interfaces& interfaces, float seconds);
    [[nodiscard]] bool running(EntityHandle interactor) const { return sessions_.count(interactor) != 0; }
    // The moves of the last step.
    [[nodiscard]] const std::vector<Placing>& placings() const noexcept { return placings_; }

private:
    struct Running {
        interaction::Session session;
        EntityHandle owner = 0;
        float played = 0;
        bool placed = false;
    };
    std::vector<Placing> placings_;
    std::map<EntityHandle, Running> sessions_;
    std::map<EntityHandle, EntityHandle> served_;  // interactor -> owner, until his state changes
    std::size_t seen_ = 0;                         // of MissionWorld::raised()
};

}  // namespace openusm::world

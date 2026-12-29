#pragma once

// Combat clip roles for campaign actors that have no decoded ALS combat
// table (thugs, police, mercenaries, bosses outside S01).
//
// PCANIM_REAL_CORPUS: the actor packs carry their own clip banks, and the clip
// names follow one scheme: a skeleton prefix and an action ("gss_lftpch",
// "gbs_hitfd1", "gbs_knockdwpch1", "gmu_smlieground"). The role of a clip is
// read from that action word. INFERENCE: the retail game reaches these clips
// through its ALS graphs; until those are executed (TECH-08), the native
// combat state picks the clip of the matching role.

#include <optional>
#include <string_view>

namespace openusm::world {

enum class ActorClipRole { Idle, Move, Attack, Hit, Knockdown, Down };

struct ActorClipMatch {
    ActorClipRole role;
    // Lower is preferred within a role.
    int rank;
    bool ranged = false;
};

// Role of a clip from its name, or nothing for clips no role uses (transitions,
// reactions to a particular hero move, interactions, vehicles).
std::optional<ActorClipMatch> actor_clip_role(std::string_view clip_name);

struct ActorPoseInput {
    bool defeated = false;
    bool finished_falling = false;
    bool can_lie_down = false;
    bool hurt = false;
    bool reacting = false;
    bool attacking = false;
    bool moving = false;
};

// Pose priority for native combat actors. 'reacting' describes the remaining
// playback of a hit clip after the hurt timer has expired.
ActorClipRole actor_pose_role(const ActorPoseInput& input);

}  // namespace openusm::world

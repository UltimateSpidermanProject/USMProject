#pragma once

// A policeman arrests who lies knocked out: AI_ARREST_INODE and the graph
// arrest_thug_layer of universal_soldier_cop (CITY_FAT_COP, CITY_THIN_COP, the
// four CITY_*_GANG_COP, S02_SHOCKER_PACK, S03_COPS_PACK). VERIFIED:
//   * Nobody hands him the thug: "assigned_thug" (0x46C980) is written by no
//     pack. He looks for one whenever he has no enemy (0x6DE090), 180 degrees
//     and 75 m round (0x45FB70). ai_arrest_inode/arrest_enabled, 1 at first
//     (0x45FA40), forbids it; only pn06's chase does.
//   * Whom (0x46CA30): alive, with AI_ARRESTED_INODE free or already his
//     (0x460390), and his base animation in the category "Unconscious".
//   * State 0xFC (0x46CAF0, frame 0x46CE70): the thug's inode +0x1C names the
//     policeman, who runs to him at 3.5 m/s and stops at 2 m. The thug gets the
//     interaction "arrest" (0x45FFE0: ArrestBk, button 4, a sphere of 5 m, once,
//     from any side). When the thug has one already the state gives up after
//     0.5 s and lets go of him.
//   * The interaction itself (0x47E660) says SH09_COPARREST.
//   * State 0xFB (0x4601E0): TGT_ARRESTED on the policeman, and 0.5 of subdual
//     for the thug (0x4C8AF0), whose inode keeps the policeman: he ends subdued,
//     in "Arrested_Idle" (world/victim_reaction).
// INFERENCE: he sees as the common soldier does (rank 4, near by, counts), and
// a hit or a fright leaves him in the state he was in (previous_state).

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <vector>

#include "format/ai_interaction.h"
#include "world/interaction.h"
#include "world/mission_world.h"
#include "world/street_ai.h"

namespace openusm::world {

inline constexpr float kArrestRange = 75.0f;       // 0x45FB70
inline constexpr float kArrestWalkSpeed = 3.5f;    // 0x46CD9A
inline constexpr float kArrestWalkRadius = 2.0f;   // 0x46CD95
inline constexpr float kArrestReach = 5.0f;        // 0x4600D9
inline constexpr float kArrestGiveUp = 0.5f;       // 0x870D44
inline constexpr float kArrestSubdual = 0.5f;      // 0x4602A9

// 0x45FFE0. False when he has an "arrest" already. `cop` alone may use it
// (NATIVE: retail lets any policeman near by start it).
bool add_arrest(interaction::Interface& thug, std::shared_ptr<const format::AiInteractionData> data, EntityHandle cop);

class Arrests {
public:
    struct Host {
        // ArrestBk of the policeman's own pack; null for whoever arrests nobody.
        std::function<std::shared_ptr<const format::AiInteractionData>(EntityHandle cop)> data;
        std::function<bool(EntityHandle thug)> unconscious;  // the category of his base animation
        std::function<interaction::Interface&(EntityHandle)> interface_of;
        std::function<bool(EntityHandle cop)> interacting;   // NpcInteractions::running
        std::function<void(EntityHandle thug, float subdual)> subdue;
    };
    struct Cop {
        EntityHandle handle = 0;
        bool idle = false;  // no enemy, no fright, no order: he may look for a thug
    };
    struct Order {
        EntityHandle cop = 0;
        ScriptVector3 to{};
        float speed = 0.0f;  // 0: there already
    };

    void set_host(Host host) { host_ = std::move(host); }
    // The orders of this frame. `cops` are the living policemen, `thugs` who may
    // be arrested (every soldier of a gang).
    std::vector<Order> step(MissionWorld& world, float seconds, const std::vector<Cop>& cops,
                            const std::vector<EntityHandle>& thugs, const ai::ClearLine& clear);
    // AI_ARRESTED_INODE +0x1C: who arrests or has arrested him, 0 for nobody.
    [[nodiscard]] EntityHandle arrester_of(EntityHandle thug) const;
    // The thug he is after, 0 for none.
    [[nodiscard]] EntityHandle target_of(EntityHandle cop) const;
    // The interaction is there for him to start (NpcInteractions).
    [[nodiscard]] bool ready(EntityHandle cop) const;

private:
    struct Arrest {
        EntityHandle thug = 0;
        float time = 0.0f;
        bool created = false;  // the state's +0x30
        bool started = false;
    };
    Host host_;
    std::map<EntityHandle, Arrest> arrests_;       // by policeman
    std::map<EntityHandle, EntityHandle> arrested_;  // thug -> policeman
    std::size_t seen_ = 0;                         // of MissionWorld::raised()
};

}  // namespace openusm::world

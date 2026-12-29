#include "world/npc_interactions.h"

#include <algorithm>

#include "world/script_actors.h"

namespace openusm::world {
namespace {

interaction::Pose pose_of(const WorldEntity& e) {
    interaction::Pose pose;
    pose.position = {e.position.x, e.position.y, e.position.z};
    pose.forward = {e.facing.x, e.facing.y, e.facing.z};
    pose.right = {e.facing.z, 0, -e.facing.x};
    return pose;
}

}  // namespace

std::vector<NpcInteractions::Play> NpcInteractions::step(MissionWorld& world, const ScriptActors& actors, Interfaces& interfaces,
                                                         float seconds) {
    std::vector<Play> out;
    placings_.clear();
    std::map<EntityHandle, bool> forced;
    const auto& raised = world.raised();
    if (seen_ > raised.size()) seen_ = 0;
    const auto success = retail_signal_hash("FORCE_INTERACTION_SUCCESS"), failure = retail_signal_hash("FORCE_INTERACTION_FAILURE");
    for (; seen_ < raised.size(); ++seen_) {
        if (raised[seen_].first == success) forced[raised[seen_].second] = true;
        if (raised[seen_].first == failure) forced[raised[seen_].second] = false;
    }
    constexpr std::uint32_t kScripted = 4;
    for (const auto& [handle, e] : world.entities()) {
        if (!actors.wants_interaction(handle)) {
            served_.erase(handle);
            continue;
        }
        if (sessions_.count(handle) || served_.count(handle)) continue;
        std::vector<interaction::Owner> owners;
        for (auto& [owner, ifc] : interfaces)
            if (const auto* at = owner == handle ? nullptr : world.entity(owner)) owners.push_back({owner, pose_of(*at), &ifc});
        const auto found = interaction::find_for_button(owners, kScripted, pose_of(e), 0xF, handle);
        if (!found || !found->interaction->data) continue;
        served_[handle] = found->entity;
        sessions_.emplace(handle, Running{interaction::Session(*found->interaction, found->entity), found->entity, 0, false});
    }
    for (auto it = sessions_.begin(); it != sessions_.end();) {
        const auto interactor = it->first;
        auto& run = it->second;
        if (!world.entity(interactor) || !world.entity(run.owner)) {
            out.push_back({interactor, 0});
            out.push_back({run.owner, 0});
            it = sessions_.erase(it);
            continue;
        }
        run.played += seconds;
        const auto force = forced.find(run.owner);
        // A thing (V12's doors) has no animation of its own here: his counts.
        const bool person = world.entity(run.owner)->type_name.rfind("characters\\", 0) == 0;
        const auto events = run.session.step(seconds, anim_done ? anim_done(person ? run.owner : interactor) : run.played > 1.0f,
                                             force == forced.end() ? std::nullopt : std::optional(force->second), 0);
        for (const auto& [anim, on_target] : events.anims) {
            out.push_back({on_target ? run.owner : interactor, anim});
            run.played = 0;
        }
        const auto owner = run.owner;
        const bool over = events.finished;
        if (const auto& used = run.session.interaction(); !run.placed) {
            const bool waits = !over && run.session.phase() == interaction::Phase::PreAnims;
            run.placed = !waits;
            placings_.push_back({interactor, interaction::interact_place(*used.data, pose_of(*world.entity(owner))),
                                 waits ? std::max(0.0f, interaction::kApproachSeconds - run.session.phase_time()) + seconds : 0.0f});
        }
        if (over) {
            out.push_back({interactor, 0});
            out.push_back({owner, 0});
            it = sessions_.erase(it);
        } else ++it;
        for (const char* signal : events.target_signals) world.raise(signal, owner);
    }
    return out;
}

}  // namespace openusm::world

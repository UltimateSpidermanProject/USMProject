#include "world/arrest.h"

#include <set>

#include "core/retail_string_hash.h"

namespace openusm::world {

bool add_arrest(interaction::Interface& thug, std::shared_ptr<const format::AiInteractionData> data, EntityHandle cop) {
    const auto name = retail_hash("arrest");
    if (thug.find(name)) return false;
    auto& i = thug.create(name, 0, std::move(data));
    i.button = 4;                                                      // 0x4600C7
    i.triggers.push_back({kArrestReach * kArrestReach, {0, 0, 0}, true});  // 0x4600D9
    i.one_shot = true;                                                 // 0x460118
    i.nondirectional = true;                                           // 0x460129
    i.exclusive = cop;
    return true;
}

EntityHandle Arrests::arrester_of(EntityHandle thug) const {
    const auto found = arrested_.find(thug);
    return found == arrested_.end() ? 0 : found->second;
}

EntityHandle Arrests::target_of(EntityHandle cop) const {
    const auto found = arrests_.find(cop);
    return found == arrests_.end() ? 0 : found->second.thug;
}

bool Arrests::ready(EntityHandle cop) const {
    const auto found = arrests_.find(cop);
    return found != arrests_.end() && found->second.created;
}

std::vector<Arrests::Order> Arrests::step(MissionWorld& world, float seconds, const std::vector<Cop>& cops,
                                          const std::vector<EntityHandle>& thugs, const ai::ClearLine& clear) {
    std::vector<Order> out;
    if (!host_.data || !host_.unconscious || !host_.interface_of) return out;
    for (auto it = arrested_.begin(); it != arrested_.end();)
        it = world.entity(it->first) && world.entity(it->second) ? std::next(it) : arrested_.erase(it);
    std::set<EntityHandle> alive;
    for (const auto& cop : cops) alive.insert(cop.handle);
    // 0x46D050: whoever falls lets go of his target; the thug's inode does not.
    for (auto it = arrests_.begin(); it != arrests_.end();)
        it = alive.count(it->first) && world.entity(it->second.thug) ? std::next(it) : arrests_.erase(it);

    std::map<EntityHandle, bool> over;  // thug -> the interaction worked
    const auto& raised = world.raised();
    if (seen_ > raised.size()) seen_ = 0;
    const auto success = retail_signal_hash("INTERACTION_SUCCESS"), failure = retail_signal_hash("INTERACTION_FAILURE");
    const auto until = raised.size();
    for (; seen_ < until; ++seen_) {
        if (raised[seen_].first == success) over[raised[seen_].second] = true;
        if (raised[seen_].first == failure) over[raised[seen_].second] = false;
    }

    for (const auto& cop : cops) {
        const auto* e = world.entity(cop.handle);
        if (!e || e->suspended) continue;
        const auto vec = [](const ScriptVector3& v) { return ai::StreetVec{v.x, v.y + 1.0f, v.z}; };
        auto at = arrests_.find(cop.handle);
        if (at == arrests_.end()) {
            const auto allowed = e->inode_float.find("ai_arrest_inode/arrest_enabled");
            if (!cop.idle || (allowed != e->inode_float.end() && allowed->second == 0.0f)) continue;
            std::vector<ai::SightTarget> seen;
            for (const auto thug : thugs) {
                const auto* his = world.entity(thug);
                const auto mine = arrester_of(thug);
                if (his && !his->suspended && (!mine || mine == cop.handle) && host_.unconscious(thug)) seen.push_back({thug, vec(his->position)});
            }
            if (seen.empty() || !host_.data(cop.handle)) continue;
            ai::Sight sight;
            sight.vision_angle = 180.0f;
            sight.vision_range = sight.viable_radius = sight.aware_radius = kArrestRange;
            const auto pick = ai::pick_target(sight, vec(e->position), {e->facing.x, e->facing.y, e->facing.z}, seen, clear, 4);
            if (!pick) continue;
            at = arrests_.emplace(cop.handle, Arrest{pick->id, 0.0f, false, false}).first;
            arrested_[pick->id] = cop.handle;  // 0x46CE0A
        }
        auto& arrest = at->second;
        if (const auto ended = over.find(arrest.thug); arrest.started && ended != over.end()) {
            const auto thug = arrest.thug;
            arrests_.erase(at);
            if (ended->second) {
                world.raise("entity::TGT_ARRESTED", cop.handle);
                if (host_.subdue) host_.subdue(thug, kArrestSubdual);
            }
            continue;
        }
        if (!arrest.created) arrest.created = add_arrest(host_.interface_of(arrest.thug), host_.data(cop.handle), cop.handle);
        if (!arrest.created && arrest.time > kArrestGiveUp) {  // 0x46CF9B
            arrested_.erase(arrest.thug);
            arrests_.erase(at);
            continue;
        }
        arrest.time += seconds;
        if (host_.interacting && host_.interacting(cop.handle)) {
            if (!std::exchange(arrest.started, true)) world.say_gab(cop.handle, "SH09_COPARREST", 0, 0);  // 0x47E764
            continue;
        }
        const auto& to = world.entity(arrest.thug)->position;
        const float x = to.x - e->position.x, z = to.z - e->position.z;
        out.push_back({cop.handle, to, x * x + z * z > kArrestWalkRadius * kArrestWalkRadius ? kArrestWalkSpeed : 0.0f});
    }
    return out;
}

}  // namespace openusm::world

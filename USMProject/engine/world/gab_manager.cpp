#include "world/gab_manager.h"

#include <algorithm>

namespace openusm::world {

void GabManager::advance(float seconds) {
    for (auto& said : recent_) said.remaining -= seconds;
    // 0x5D1DC9: clamped at zero and removed when it reaches it.
    recent_.erase(std::remove_if(recent_.begin(), recent_.end(), [](const auto& said) { return said.remaining <= 0; }),
                  recent_.end());
}

std::optional<format::GabLine> GabManager::pick(std::string_view speaker, RetailStringHash expression, const Rand& rand,
                                                 const Available& available) {
    const auto* found = database_ ? database_->find(speaker, expression) : nullptr;
    if (!found) return std::nullopt;
    std::vector<const format::GabLine*> free;
    for (const auto& line : found->lines)  // 0x5D989F..0x5D9959
        if ((!available || available(line.sound)) &&
            std::none_of(recent_.begin(), recent_.end(), [&](const auto& said) { return said.line == line.line; }))
            free.push_back(&line);
    if (free.empty()) return std::nullopt;
    // 0x5D9984..0x5D99AF: index = rand * (count - 1) / 32768, no draw for one
    // line. The last free line is therefore never chosen when there are more.
    std::size_t index = 0;
    if (free.size() > 1)
        index = static_cast<std::size_t>(static_cast<std::uint64_t>(rand() & 0x7FFF) * (free.size() - 1) >> 15);
    const auto line = *free[index];
    recent_.push_back({line.line, found->cooldown});  // 0x5D99E9
    return line;
}

GabManager::Verdict GabManager::judge(const VoiceBox& box, const GabRequest& request) noexcept {
    if (box.hushed) return request.mode == GabMode::wait ? Verdict::wait : Verdict::drop;  // 0x6D1220..0x6D1296
    if (box.remaining <= 0) return Verdict::play;                               // 0x6D124C
    if (request.mode == GabMode::wait) return Verdict::wait;                    // 0x6D1258
    if (request.priority == GabPriority::high && box.priority == GabPriority::high)
        return Verdict::wait;                                                   // 0x6D125E: logged, stays queued
    if (request.mode == GabMode::interrupt && request.priority > box.priority) return Verdict::play;          // 0x6D1313
    if (request.mode == GabMode::interrupt_lequal && request.priority >= box.priority) return Verdict::play;  // 0x6D1321
    return Verdict::drop;                                                       // 0x6D150E
}

std::optional<GabManager::Turn> GabManager::next(VoiceBox& box) {
    if (box.queue.empty()) return std::nullopt;
    const auto verdict = judge(box, box.queue.front());
    if (verdict == Verdict::wait) return std::nullopt;
    Turn turn{std::move(box.queue.front()), box.remaining > 0};
    box.queue.pop_front();
    if (verdict == Verdict::drop) return std::nullopt;
    // 0x6D132A..0x6D135D: stop the old line and take the new priority even if
    // no line can be found.
    box.remaining = 0;
    box.priority = turn.request.priority;
    return turn;
}

std::optional<GabPlay> GabManager::run(VoiceBox& box, const Rand& rand) {
    const auto turn = next(box);
    if (!turn) return std::nullopt;
    GabPlay play;
    play.interrupts = turn->interrupts;
    if (turn->request.kind == GabKind::gab) {
        const auto line = pick(box.speaker, turn->request.name, rand);
        if (line) play.sound = line->sound;
    } else {
        play.sound = turn->request.name;
    }
    if (!play.sound && !play.interrupts) return std::nullopt;
    return play;
}

std::optional<GabPlay> GabManager::say(VoiceBox& box, const GabRequest& request, const Rand& rand) {
    box.queue.push_back(request);
    return run(box, rand);
}

std::optional<GabPlay> GabManager::advance_box(VoiceBox& box, float seconds, bool able, const Rand& rand) {
    box.remaining = std::max(0.0f, box.remaining - seconds);
    box.bark_cooldown = std::max(0.0f, box.bark_cooldown - seconds);
    if (!able) {  // 0x6D1568 -> 0x6CD960: stop the line and forget the queue
        const bool speaking = box.remaining > 0;
        box.queue.clear();
        box.remaining = 0;
        if (speaking) return GabPlay{0, true};
        return std::nullopt;
    }
    return run(box, rand);
}

std::optional<GabPlay> GabManager::bark(VoiceBox& box, RetailStringHash expression, const Rand& rand) {
    if (box.bark_cooldown > 0 || box.speaker.empty()) return std::nullopt;
    box.bark_cooldown = kEnemyBarkCooldown;
    return say(box, {expression, GabMode::interrupt, GabPriority::low, GabKind::gab}, rand);
}

}  // namespace openusm::world

#include "world/message_log.h"

#include <algorithm>

namespace openusm::world::pause {

bool MessageLog::record(std::int32_t title, std::int32_t body) {
    if (entries_.size() >= kLogCapacity) return false;
    if (std::any_of(entries_.begin(), entries_.end(), [&](const Entry& e) { return e.body == body; })) return false;
    entries_.push_back({title, body});
    return true;
}

const MessageLog::Entry* MessageLog::row(int row) const noexcept {
    if (row < 0 || row >= count()) return nullptr;
    return &entries_[entries_.size() - 1 - static_cast<std::size_t>(row)];
}

void MessageLog::load(const Get& at) {
    entries_.clear();
    const auto next = std::clamp(at(kLogNextVariable, 0), 0.0f, static_cast<float>(kLogCapacity));
    for (std::size_t i = 0; i < static_cast<std::size_t>(next); ++i)
        entries_.push_back({static_cast<std::int32_t>(at(kLogTitleVariable, i)),
                            static_cast<std::int32_t>(at(kLogBodyVariable, i))});
}

void MessageLog::store(const Set& at) const {
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        at(kLogTitleVariable, i, static_cast<float>(entries_[i].title));  // 0x611E70
        at(kLogBodyVariable, i, static_cast<float>(entries_[i].body));    // 0x611F00
    }
    at(kLogNextVariable, 0, static_cast<float>(entries_.size()));
}

}  // namespace openusm::world::pause

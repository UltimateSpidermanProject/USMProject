#include "world/district_streaming.h"

#include <algorithm>
#include <cmath>
#include <deque>

namespace openusm::world {
namespace {

float dot(const format::PcWorldPoint& a, const format::PcWorldPoint& b) noexcept {
    return a[0]*b[0] + a[1]*b[1] + a[2]*b[2];
}

}  // namespace

float district_streaming_distance(const format::PcDistrict& district,
                                  const format::PcWorldPoint& point) noexcept {
    const format::PcWorldPoint relative{point[0]-district.center[0], point[1]-district.center[1],
                                        point[2]-district.center[2]};
    // The OBB is the DSG centre plus three half-axis vectors (PcDistrict::contains).
    // Walking from the point (t = 0) to the centre (t = 1), the segment is
    // inside the box once (1 - t) * |s_i| <= 1 on every axis.
    float enter = 0;
    for (const auto& axis : district.half_axes) {
        const float extent = dot(axis, axis);
        if (!(extent > 0)) return 0;
        const float s = std::abs(dot(relative, axis)) / extent;
        if (s > 1) enter = std::max(enter, 1 - 1/s);
    }
    // 0x53A809: no crossing (the point is inside) -> 0x871780 = 0.0.
    return enter * std::sqrt(dot(relative, relative));
}

std::vector<DistrictPriority> ideal_districts(const std::vector<format::PcDistrict>& districts,
                                              const std::vector<bool>& eligible, std::size_t center,
                                              const format::PcWorldPoint& point, float max_distance,
                                              const std::vector<std::size_t>& forced,
                                              const std::vector<bool>* unlocked) {
    std::vector<DistrictPriority> result;
    if (center >= districts.size()) return result;
    const auto ok = [&](std::size_t i) { return i < eligible.size() && eligible[i]; };
    std::vector<bool> visited(districts.size(), false);
    // 0x54ED03: the centre gets priority 0 when it may load.
    visited[center] = true;
    if (ok(center)) result.push_back({center, 0.0f});
    std::deque<std::size_t> queue;
    // 0x54EDBF..0x54EEB5: direct neighbours, no range test.
    for (const auto neighbor : districts[center].neighbors) {
        if (neighbor >= districts.size() || visited[neighbor]) continue;
        visited[neighbor] = true;
        if (!ok(neighbor)) continue;
        result.push_back({neighbor, district_streaming_distance(districts[neighbor], point)});
        queue.push_back(neighbor);
    }
    // 0x54EEBA..0x54F04D: breadth-first, kept only below MAX_STREAMING_DISTANCE.
    while (!queue.empty()) {
        const auto from = queue.front();
        queue.pop_front();
        for (const auto neighbor : districts[from].neighbors) {
            if (neighbor >= districts.size() || visited[neighbor]) continue;
            visited[neighbor] = true;
            if (!ok(neighbor)) continue;
            const float distance = district_streaming_distance(districts[neighbor], point);
            if (!(max_distance > distance)) continue;
            result.push_back({neighbor, distance});
            queue.push_back(neighbor);
        }
    }
    // 0x54F050..0x54F08C: the forced regions, priority 0 over any other.
    for (const auto district : forced) {
        if (district >= districts.size()) continue;
        if (unlocked ? district >= unlocked->size() || !(*unlocked)[district] : !ok(district)) continue;
        const auto listed = std::find_if(result.begin(), result.end(),
                                         [&](const auto& item) { return item.district == district; });
        if (listed == result.end()) result.push_back({district, 0.0f});
        else listed->priority = 0;
    }
    std::stable_sort(result.begin(), result.end(),
                     [](const auto& a, const auto& b) { return a.priority < b.priority; });
    return result;
}

std::vector<std::size_t> resident_districts(const std::vector<format::PcDistrict>& districts,
                                            const std::vector<bool>& eligible, std::size_t center,
                                            const format::PcWorldPoint& point, std::size_t slots,
                                            float max_distance) {
    const auto ideal = ideal_districts(districts, eligible, center, point, max_distance);
    std::vector<std::size_t> result;
    for (std::size_t i = 0; i < ideal.size() && i < slots; ++i) result.push_back(ideal[i].district);
    return result;
}

bool DistrictStreamer::ranking_due(const format::PcWorldPoint& point) const noexcept {
    if (!ranked_at_) return true;
    const auto& last = *ranked_at_;
    const format::PcWorldPoint moved{point[0]-last[0], point[1]-last[1], point[2]-last[2]};
    return dot(moved, moved) > kRankAgainDistanceSquared;
}

std::vector<DistrictPriority> DistrictStreamer::prefer_resident(
    std::vector<DistrictPriority> ideal, const std::vector<format::PcDistrict>& districts,
    const std::vector<bool>& eligible, const format::PcWorldPoint& point, float margin) const {
    for (const auto& slot : slots_) {
        if (slot.state == State::Empty || slot.district >= districts.size() || slot.district >= eligible.size() ||
            !eligible[slot.district]) continue;
        auto listed = std::find_if(ideal.begin(), ideal.end(),
                                   [&](const auto& item) { return item.district == slot.district; });
        if (listed == ideal.end())
            listed = ideal.insert(ideal.end(), {slot.district, district_streaming_distance(districts[slot.district], point)});
        listed->priority = std::max(listed->priority - margin, 0.0f);
    }
    std::stable_sort(ideal.begin(), ideal.end(),
                     [](const auto& a, const auto& b) { return a.priority < b.priority; });
    return ideal;
}

void DistrictStreamer::prioritize(const format::PcWorldPoint& point, const std::vector<DistrictPriority>& ideal) {
    ranked_at_ = point;
    ideal_.clear();
    for (const auto& item : ideal) {
        if (ideal_.size() == slots_.size()) break;
        ideal_.push_back(item.district);
    }
}

bool DistrictStreamer::is_ideal(std::size_t district) const noexcept {
    return std::find(ideal_.begin(), ideal_.end(), district) != ideal_.end();
}

DistrictStreamer::Slot* DistrictStreamer::find(std::size_t district) noexcept {
    for (auto& slot : slots_)
        if (slot.state != State::Empty && slot.district == district) return &slot;
    return nullptr;
}

DistrictStreamer::State DistrictStreamer::state(std::size_t district) const noexcept {
    for (const auto& slot : slots_)
        if (slot.state != State::Empty && slot.district == district) return slot.state;
    return State::Empty;
}

DistrictStreamer::Action DistrictStreamer::advance(bool loader_idle) {
    const auto empty = std::find_if(slots_.begin(), slots_.end(),
                                    [](const Slot& slot) { return slot.state == State::Empty; });
    if (empty != slots_.end() && !ideal_.empty()) {
        if (!loader_idle) return {};
        for (const auto district : ideal_) {
            if (find(district)) continue;
            *empty = {State::Loading, district};
            return {Action::Kind::Load, district};
        }
        return {};
    }
    for (const auto wanted : {State::Ready, State::Loading})
        for (auto& slot : slots_) {
            if (slot.state != wanted || is_ideal(slot.district)) continue;
            slot.state = State::Empty;
            return {wanted == State::Ready ? Action::Kind::Evict : Action::Kind::Cancel, slot.district};
        }
    return {};
}

void DistrictStreamer::finish(std::size_t district) noexcept {
    if (auto* slot = find(district)) slot->state = State::Ready;
}

void DistrictStreamer::drop(std::size_t district) noexcept {
    if (auto* slot = find(district)) slot->state = State::Empty;
}

bool DistrictStreamer::adopt(std::size_t district) noexcept {
    if (auto* slot = find(district)) {
        slot->state = State::Ready;
        return true;
    }
    for (auto& slot : slots_)
        if (slot.state == State::Empty) {
            slot = {State::Ready, district};
            return true;
        }
    return false;
}

bool DistrictStreamer::settled() const noexcept {
    return std::all_of(ideal_.begin(), ideal_.end(),
                       [&](std::size_t district) { return state(district) == State::Ready; });
}

}  // namespace openusm::world

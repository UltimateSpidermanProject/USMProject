#include "world/city_audio.h"

#include <algorithm>
#include <cmath>

namespace openusm::world::city_audio {
namespace {

using format::AudioBox;

float distance(const Point& a, const Point& b) noexcept {
    return std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
}

// 0x538D60: where the segment from `start` to `end` enters the box.
std::optional<Point> entry(const AudioBox& box, const Point& start, const Point& end) noexcept {
    float near_t = 0, far_t = 1;
    for (std::size_t axis = 0; axis < 3; ++axis) {
        float from = 0, along = 0;
        for (std::size_t i = 0; i < 3; ++i) {
            from += (start[i] - box.center[i]) * box.axes[axis][i];
            along += (end[i] - start[i]) * box.axes[axis][i];
        }
        const float half = box.half_extents[axis];
        if (std::abs(along) < 1e-6f) {
            if (std::abs(from) > half) return std::nullopt;
            continue;
        }
        const float a = (-half - from) / along, b = (half - from) / along;
        near_t = std::max(near_t, std::min(a, b));
        far_t = std::min(far_t, std::max(a, b));
        if (near_t > far_t) return std::nullopt;
    }
    return Point{start[0] + (end[0] - start[0]) * near_t, start[1] + (end[1] - start[1]) * near_t,
                 start[2] + (end[2] - start[2]) * near_t};
}

Point beyond(const Point& from, const Point& through, float extra) noexcept {
    const float length = distance(from, through);
    Point out = through;
    for (std::size_t i = 0; i < 3; ++i) out[i] += (through[i] - from[i]) / length * extra;
    return out;
}

const format::AudioBoxAmbient* ambient_at(const AudioBox& box, std::uint32_t clock) noexcept {
    const std::uint32_t now = clock % 86400u;
    const format::AudioBoxAmbient* best = nullptr;
    std::uint32_t best_span = 0;
    for (const auto& row : box.ambients) {
        // Equal ends are the whole day; an interval may cross midnight.
        const bool all_day = row.start_seconds == row.end_seconds;
        const std::uint32_t span = all_day ? 86400u : (row.end_seconds + 86400u - row.start_seconds) % 86400u;
        if (!all_day && (now + 86400u - row.start_seconds) % 86400u >= span) continue;
        if (!best || span < best_span) best = &row, best_span = span;
    }
    return best;
}

void add(std::vector<BedWeight>& beds, std::uint32_t sound, float weight) {
    const auto same = std::find_if(beds.begin(), beds.end(), [&](const auto& bed) { return bed.sound == sound; });
    if (same == beds.end()) beds.push_back({sound, weight});
    else same->weight = std::min(1.0f, same->weight + weight);
}

}  // namespace

PairWeight pair_weight(const Point& listener, const AudioBox& a, const AudioBox& b) noexcept {
    if (&a == &b) return {1, 1};
    if (distance(a.center, b.center) < 0.0001f) return {};
    constexpr float kReach = 1024.0f;
    const Point past_a = beyond(b.center, a.center, kReach), past_b = beyond(a.center, b.center, kReach);
    const auto into_a = entry(a, past_b, past_a), into_b = entry(b, past_a, past_b);
    if (!into_a || !into_b) return {};
    const float span = distance(*into_a, *into_b);
    if (span < 0.0001f) return {};
    float along = 0;
    for (std::size_t i = 0; i < 3; ++i)
        along += (listener[i] - (*into_b)[i]) * ((*into_a)[i] - (*into_b)[i]);
    // 0 at b's entry (only a is heard), 1 at a's entry.
    const float t = std::clamp(along / (span * span), 0.0f, 1.0f);
    return {1 - t, t};
}

std::vector<BedWeight> select_beds(const std::vector<AudioBox>& boxes, const Point& listener,
                                   std::uint32_t clock_seconds) {
    struct Candidate {
        const AudioBox* box;
        std::uint32_t sound;
    };
    std::vector<Candidate> exterior, interior;
    for (const auto& box : boxes) {
        const auto* ambient = ambient_at(box, clock_seconds);
        if (!ambient || !ambient->sound || !box.contains(listener)) continue;
        (box.exterior ? exterior : interior).push_back({&box, ambient->sound});
    }
    std::vector<BedWeight> beds;
    if (exterior.size() == 1) {
        add(beds, exterior.front().sound, 1);
    } else if (exterior.size() > 1) {
        std::size_t first = 0, second = 0;
        float best = -1, next = -1;
        for (std::size_t i = 0; i < exterior.size(); ++i) {
            float score = 0;
            for (const auto& other : exterior) score += pair_weight(listener, *exterior[i].box, *other.box).a;
            if (score > best) {
                next = best, second = first;
                best = score, first = i;
            } else if (score > next) {
                next = score, second = i;
            }
        }
        const auto weight = pair_weight(listener, *exterior[first].box, *exterior[second].box);
        add(beds, exterior[first].sound, weight.a);
        add(beds, exterior[second].sound, weight.b);
    } else {
        for (const auto& candidate : interior) add(beds, candidate.sound, 1.0f / static_cast<float>(interior.size()));
    }
    return beds;
}

void BedMixer::update(float seconds, const std::vector<BedWeight>& wanted) {
    const auto fade = [](BedTrack& track, float target, float duration) {
        track.from = track.volume;
        track.target = target;
        track.duration = track.remaining = duration;
        if (!(duration > 0)) track.volume = target;
    };
    for (auto& track : tracks_) {
        if (!track.playing) continue;
        track.age += seconds;
        if (track.remaining <= 0) continue;
        track.remaining = std::max(0.0f, track.remaining - seconds);
        track.volume = track.target + (track.from - track.target) * (track.remaining / track.duration);
    }
    tracks_.erase(std::remove_if(tracks_.begin(), tracks_.end(), [](const auto& track) {
        return track.ending && track.remaining <= 0;
    }), tracks_.end());

    for (auto it = tracks_.begin(); it != tracks_.end();) {
        const bool keep = std::any_of(wanted.begin(), wanted.end(), [&](const auto& bed) {
            return bed.sound == it->sound && bed.weight > 0;
        });
        if (keep || it->ending) {
            ++it;
        } else if (!it->playing) {
            it = tracks_.erase(it);
        } else {
            it->ending = true;
            fade(*it, 0, kSlowFade);
            ++it;
        }
    }
    const auto playing = [&] {
        return static_cast<std::size_t>(std::count_if(tracks_.begin(), tracks_.end(),
                                                      [](const auto& track) { return track.playing; }));
    };
    for (const auto& bed : wanted) {
        if (!(bed.weight > 0)) continue;
        const float target = std::min(bed.weight, 1.0f);
        const auto found = std::find_if(tracks_.begin(), tracks_.end(),
                                        [&](const auto& track) { return track.sound == bed.sound; });
        if (found != tracks_.end()) {
            found->ending = false;
            if (!found->playing) found->target = target;
            else if (found->target != target)
                fade(*found, target, std::abs(target - found->volume) * (found->age < 0.25f ? kSlowFade : kFastFade));
            continue;
        }
        const bool waiting = std::any_of(tracks_.begin(), tracks_.end(), [](const auto& track) { return !track.playing; });
        if (!waiting && playing() >= kMaxPlaying) {
            BedTrack* lowest = nullptr;
            for (auto& track : tracks_)
                if (!track.ending && (!lowest || track.target < lowest->target)) lowest = &track;
            if (lowest) {
                lowest->ending = true;
                fade(*lowest, 0, kFastFade);
            }
        }
        BedTrack track;
        track.id = next_id_++;
        track.sound = bed.sound;
        track.target = target;
        tracks_.push_back(track);
    }
    for (auto& track : tracks_) {
        if (track.playing) continue;
        const auto live = playing();
        if (live >= kMaxPlaying) break;
        const float target = track.target;
        track.playing = true;
        track.age = 0;
        fade(track, target, live == 0 ? kSlowFade : kFastFade);
    }
}

std::optional<std::uint8_t> terrain_at(const std::vector<format::PcTerrainBox>& boxes, const Point& point,
                                       float reach) noexcept {
    std::optional<std::uint8_t> terrain;
    float nearest = reach;
    for (const auto& box : boxes) {
        std::size_t face = 0;
        float share = -1, outside = 0;
        for (std::size_t axis = 0; axis < 3; ++axis) {
            const auto& half = box.half_axes[axis];
            const float length = std::sqrt(half[0] * half[0] + half[1] * half[1] + half[2] * half[2]);
            if (!(length > 0)) {
                outside = reach + 1;
                break;
            }
            float along = 0;
            for (std::size_t i = 0; i < 3; ++i) along += (point[i] - box.center[i]) * half[i] / length;
            outside = std::max(outside, std::abs(along) - length);
            if (std::abs(along) / length <= share) continue;
            share = std::abs(along) / length;
            face = axis * 2 + (along > 0 ? 0u : 1u);
        }
        // Inside a box the distance is 0; overlapping boxes keep the first.
        if (outside >= nearest) continue;
        nearest = outside;
        terrain = box.terrain[face];
    }
    return terrain;
}

CityMusic::Step CityMusic::update(float seconds, bool allowed, const Random& random) {
    if (!allowed) {
        // The mission's own music has taken the slot; nothing fades here.
        phase_ = Phase::Idle;
        return {};
    }
    switch (phase_) {
    case Phase::Idle:
        timer_ = static_cast<float>(switch_ ? kMusicSwitchWait : kMusicWait + random(kMusicWaitRandom));
        switch_ = false;
        phase_ = Phase::Waiting;
        return {};
    case Phase::Waiting:
        timer_ -= seconds;
        if (timer_ > 0) return {};
        phase_ = Phase::Playing;
        timer_ = kMusicPlay;
        return {Action::Start, static_cast<std::size_t>(std::clamp(random(static_cast<int>(kCityLoops.size())), 0,
                                                                   static_cast<int>(kCityLoops.size()) - 1))};
    case Phase::Playing:
        timer_ -= seconds;
        if (timer_ > 0) return {};
        phase_ = Phase::Gap;
        timer_ = kMusicFade + kMusicGap;
        return {Action::FadeOut, 0};
    case Phase::Gap:
        timer_ -= seconds;
        if (timer_ <= 0) phase_ = Phase::Idle;
        return {};
    }
    return {};
}

CarLoops car_loops(float speed, float corner) noexcept {
    CarLoops loops;
    const float s = std::max(0.0f, speed) * 0.02f;
    loops.idle = s < 0.1f ? std::clamp(1 - 10 * s, 0.0f, 1.0f) : 0.0f;
    loops.driving = 1 - loops.idle;
    // The two gears: the pitch climbs over each 25 units per second.
    loops.driving_pitch = 0.6f + 0.65f * std::clamp(std::fmod(s, 0.5f) * 2, 0.0f, 1.0f);
    const float rolling = s < 0.11f ? 0.0f : std::clamp((s - 0.11f) * 7.14286f, 0.0f, 1.0f);
    const float bend = std::clamp(corner, 0.0f, 1.0f);
    loops.tire_straight = (1 - bend) * rolling;
    loops.tire_corner = bend * rolling;
    return loops;
}

float tire_skid(float steering, float speed, float brake, bool scripted) noexcept {
    if (!scripted || std::abs(speed) <= 1.0f) return 0.0f;
    const float drift = steering * steering * 1.25f * speed * 0.02f;
    return std::clamp(std::max(drift, (brake - 0.75f) * 4.0f), 0.0f, 1.0f);  // 0x6C2AC7: 0..1
}

float steering_of_turn(float radians_per_second, float speed, float wheelbase) noexcept {
    if (std::abs(speed) < 0.5f || wheelbase <= 0) return 0.0f;
    const float sine = std::min(1.0f, std::abs(radians_per_second * wheelbase / speed));
    return std::min(1.0f, std::asin(sine) / 0.6981317f);
}

HornAction update_horn(CarHorn& horn, float seconds, bool honk, const std::function<int()>& rand) {
    const auto unit = [&] { return static_cast<float>(rand()) / 32767.0f; };
    const auto keep = [&] { return rand() * 3 / 32768 != 0; };  // 0x6D027D, 0x6D045B
    if (!honk) {
        const bool was = horn.sounding;
        horn.armed = horn.sounding = false;
        horn.timer = std::max(0.0f, horn.timer - seconds);
        return was ? HornAction::Stop : HornAction::None;
    }
    if (horn.timer <= 0 && !horn.sounding) horn.armed = true;
    horn.timer = std::max(0.0f, horn.timer - seconds);
    if (horn.timer > 0) return HornAction::None;
    if (horn.sounding) {
        horn.sounding = false;
        if (!keep()) horn.pause = 2 + (2 * unit() - 1) * 1.25f;
        horn.timer = horn.pause;
        horn.armed = true;
        return HornAction::Stop;
    }
    if (!horn.armed) return HornAction::None;
    horn.armed = false;
    if (rand() * 20 / 32768 == 0) {
        horn.timer = 10;
        return HornAction::Shout;
    }
    if (unit() > 0.75f) return HornAction::None;
    horn.sounding = true;
    if (!keep()) horn.length = 0.75f + (2 * unit() - 1) * 0.5f;
    horn.timer = horn.length;
    return HornAction::Start;
}

}  // namespace openusm::world::city_audio

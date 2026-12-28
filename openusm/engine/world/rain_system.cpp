#include "world/rain_system.h"

#include <algorithm>
#include <cmath>

namespace openusm::world::rain {
namespace {

float distance(const Vec3& a, const Vec3& b, bool flat) noexcept {
    const float x = a[0] - b[0], y = flat ? 0.0f : a[1] - b[1], z = a[2] - b[2];
    return std::sqrt(x * x + y * y + z * z);
}
Vec3 lifted(const Floor& floor, float by) noexcept {
    return {floor.point[0] + floor.normal[0] * by, floor.point[1] + floor.normal[1] * by,
            floor.point[2] + floor.normal[2] * by};
}

}  // namespace

bool script_has_rain(std::string_view script) noexcept {
    constexpr std::array<std::string_view, 3> names{"s01_fathers_pride", "s13_final_battle", "s13_ending_igc"};
    return std::any_of(names.begin(), names.end(), [&](std::string_view name) {
        return name.size() == script.size() && std::equal(name.begin(), name.end(), script.begin(), [](char a, char b) {
            return a == (b >= 'A' && b <= 'Z' ? static_cast<char>(b - 'A' + 'a') : b);
        });
    });
}

RainSystem::RainSystem(std::uint32_t seed) : seed_(seed) {
    for (auto& puddle : puddles_) puddle.frame = static_cast<int>(random(kPuddleFrames)) % kPuddleFrames;
    // start_ground_splashing starts one thread per frame.
    for (std::size_t i = 0; i < threads_.size(); ++i) threads_[i].wait = static_cast<int>(i);
}

float RainSystem::random(float limit) noexcept {
    seed_ = seed_ * 214013u + 2531011u;  // msvcr71 rand()
    return limit * static_cast<float>((seed_ >> 16) & 0x7fffu) / 32768.0f;
}

Vec3 RainSystem::emitter_box(const View& view) noexcept {
    Vec3 box = view.camera;  // local (0, range / 4, range / 3) of the camera
    for (std::size_t i = 0; i < 3; ++i) box[i] += view.up[i] * kRange / 4 + view.forward[i] * kRange / 3;
    return box;
}

void RainSystem::advance(float seconds, const View& view) {
    if (!view.cast) return;
    time_ += std::min(seconds, 4.0f);
    while (time_ >= kStep) {
        time_ -= kStep;
        for (std::size_t i = 0; i < threads_.size(); ++i) step(threads_[i], i * kSplashesPerThread, view);
    }
}

void RainSystem::step(Thread& thread, std::size_t first, const View& view) {
    if (thread.wait > 0) {
        --thread.wait;
        return;
    }
    switch (thread.phase) {
    case Phase::Place: {
        // The script retries at once while a drop lands on the hero; the
        // retries are bounded here so a blocked box cannot hang the frame.
        for (int attempt = 0; attempt < 8; ++attempt) {
            const auto box = emitter_box(view);
            const Vec3 from{box[0] + random(2 * kRange) - kRange, box[1] + 20, box[2] + random(2 * kRange) - kRange};
            Vec3 point{};
            if (const auto hit = view.cast(from, {from[0], from[1] + kDrop, from[2]})) point = lifted(*hit, 0.04f);
            if (distance(point, view.hero, true) <= 1.0f) continue;  // avoid_spidey(point, 1)
            splashes_[first + thread.index] = {point, true};
            thread.point = point;
            thread.phase = Phase::Occluded;
            break;
        }
        return;  // wait_frame()
    }
    case Phase::Occluded:
        thread.corner = 0;
        // An occluded splash is thrown again; the index only moves on after
        // wait_place_puddle, which wants street level (y < 1).
        if (view.seen && !view.seen(thread.point)) {
            thread.phase = Phase::Place;
            return;
        }
        if (thread.point[1] >= 1.0f) {
            thread.phase = Phase::Place;
            thread.index = (thread.index + 1) % kSplashesPerThread;
            return;
        }
        thread.phase = Phase::Flatness;
        [[fallthrough]];
    case Phase::Flatness: {
        // check_ground_flatness(point, 1.8): four corners, one per frame.
        constexpr float r = 1.8f;
        constexpr std::array<std::array<float, 2>, 4> corners{{{r, r}, {-r, -r}, {r, -r}, {-r, r}}};
        const auto& corner = corners[thread.corner];
        const Vec3 at{thread.point[0] + corner[0], thread.point[1], thread.point[2] + corner[1]};
        const auto hit = view.cast({at[0], at[1] + 2, at[2]}, {at[0], at[1] - 2, at[2]});
        if (!hit || !(lifted(*hit, 0.026f)[1] - thread.point[1] < 0.01f)) {
            thread.phase = Phase::Next;
            thread.wait = 30;  // delay(1)
            return;
        }
        if (++thread.corner == corners.size()) {
            thread.phase = Phase::Next;
            place_puddle(thread, view);
        }
        return;
    }
    case Phase::Fade: {
        // adv_wait_fade_alpha_in(puddle, 30, 0.5)
        auto& puddle = puddles_[thread.puddle];
        puddle.alpha = kPuddleAlpha * static_cast<float>(++thread.faded) / 30.0f;
        if (thread.faded >= 30) thread.phase = Phase::Next;
        return;
    }
    case Phase::Next:
        thread.index = (thread.index + 1) % kSplashesPerThread;
        thread.phase = Phase::Place;
        return;
    }
}

void RainSystem::place_puddle(Thread& thread, const View& view) {
    const auto free = std::find_if(puddles_.begin(), puddles_.end(), [](const Puddle& p) { return !p.visible; });
    if (free == puddles_.end()) {  // recycle_puddles()
        for (auto& puddle : puddles_)
            if (distance(view.hero, puddle.position, false) > kRange) puddle.visible = false;
        return;
    }
    free->scale = std::max(random(2.25f), 0.75f);
    free->rotation = random(6.2832f);
    free->position = thread.point;
    free->alpha = 0;
    free->visible = true;
    thread.puddle = static_cast<std::size_t>(free - puddles_.begin());
    thread.faded = 0;
    thread.phase = Phase::Fade;
}

}  // namespace openusm::world::rain

#include "world/rumble.h"

#include <algorithm>
#include <cmath>

namespace openusm::world {

void RumbleManager::vibrate(float magnitude, float duration, float attack, float release, int repeat, float gap) {
    if (!enabled_) return;
    magnitude_ = std::clamp(magnitude, 0.0f, 1.0f);
    duration_ = std::clamp(duration, 0.0f, 1.0f);
    attack_ = attack;
    release_ = release;
    repeat_ = repeat;
    gap_ = gap;
    elapsed_ = waiting_ = 0;
    safety_ = kSafetySeconds;
    continuous_ = false;
    active_ = magnitude_ > 0 && duration_ > 0;
    level_ = active_ && !(attack_ > 0) ? magnitude_ : 0;
}

void RumbleManager::hold(float level) {
    if (!enabled_) return;
    level = std::clamp(level, 0.0f, 1.0f);
    if (!(level > 0)) return stop();
    magnitude_ = level_ = level;
    active_ = continuous_ = true;
}

void RumbleManager::stop() noexcept {
    active_ = continuous_ = false;
    magnitude_ = level_ = 0;
}

void RumbleManager::enable(bool enabled) noexcept {
    enabled_ = enabled;
    if (!enabled) stop();
}

float RumbleManager::update(float seconds) noexcept {
    if (!enabled_ || !active_) return level();
    if (continuous_) return level_;
    safety_ -= seconds;
    if (safety_ <= 0) {
        stop();
        return 0;
    }
    if (waiting_ > 0) {
        waiting_ -= seconds;
        if (waiting_ > 0) return level_ = 0;
        elapsed_ = 0;
    } else {
        elapsed_ += seconds;
    }
    if (elapsed_ >= duration_) {
        if (--repeat_ <= 0) {
            stop();
            return 0;
        }
        waiting_ = gap_;
        elapsed_ = 0;
        if (waiting_ > 0) return level_ = 0;
    }
    const float rise = duration_ * attack_, hold = duration_ - duration_ * release_;
    level_ = magnitude_;
    if (rise > 0 && elapsed_ < rise) level_ = magnitude_ * elapsed_ / rise;
    // 0x5D9727 divides by the time before the release, not by the release.
    else if (release_ > 0 && hold > 0 && elapsed_ >= hold) level_ = magnitude_ - magnitude_ * (elapsed_ - hold) / hold;
    return level_ = std::clamp(level_, 0.0f, 1.0f);
}

void rumble_damage(RumbleManager& manager, float damage) {
    if (!(damage > 0)) return;
    const float magnitude = damage / 20.0f + 0.5f;                  // 0x91FD14, 0x91FD18
    const float duration = std::min(1.0f, damage / 20.0f + 0.1f);  // 0x91FD20, 0x91FD1C
    if (!manager.active() || manager.magnitude() < magnitude) manager.vibrate(magnitude, duration, 0, 0, 1, 0.3f);
}

void rumble_landing(RumbleManager& manager, float height, float medium_height, float large_height) {
    if (height >= large_height) manager.vibrate(1.0f, 0.5f, 0, 0, 1, 0.3f);
    else if (height >= medium_height) manager.vibrate(0.5f, 0.4f, 0, 0, 1, 0.3f);
}

std::uint16_t motor_speed(float level) noexcept {
    return static_cast<std::uint16_t>(std::lround(std::clamp(level, 0.0f, 1.0f) * 65535.0f));
}

}  // namespace openusm::world

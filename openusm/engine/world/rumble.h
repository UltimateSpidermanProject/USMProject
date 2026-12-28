#pragma once

// Controller vibration: rumble_manager of the PC executable (constructor
// fields at 0x5BA4E0..0x5D9590, image base 0x400000). One level drives the
// device (its vtable +0x38 takes a single float), so both XInput motors get it.
// Evidence labels; every rule is VERIFIED unless marked.

#include <cstdint>

namespace openusm::world {

class RumbleManager {
public:
    static constexpr float kSafetySeconds = 5.0f;  // manager +0x54

    // 0x5D7980: magnitude and duration are clamped to 0..1. The level climbs
    // over the first `attack` share of the duration and falls over the last
    // `release` share; `repeat` runs are `gap` seconds apart.
    void vibrate(float magnitude, float duration, float attack = 0, float release = 0, int repeat = 1, float gap = 0);
    // 0x5D7830: hold a level until stop().
    void hold(float level);
    void stop() noexcept;  // 0x5BA4E0
    // Options row PM_OPT_TEXT_LEFT_05_CONTROLLERVIBRATION (0x5C5430 / 0x5C5440
    // on input manager +0x20 bit 1). Turning it off also stops the motors.
    void enable(bool enabled) noexcept;
    [[nodiscard]] bool enabled() const noexcept { return enabled_; }
    // 0x5D9590. Returns the motor level for this frame.
    float update(float seconds) noexcept;
    [[nodiscard]] float level() const noexcept { return enabled_ ? level_ : 0; }
    [[nodiscard]] bool active() const noexcept { return active_; }
    [[nodiscard]] float magnitude() const noexcept { return active_ ? magnitude_ : 0; }

    // 0x61E1F7: switching the option on answers with this one.
    void confirm_enabled() { vibrate(0.5f, 0.5f, 0, 0, 1, 0.3f); }

private:
    float magnitude_ = 0, duration_ = 0, attack_ = 0, release_ = 0, gap_ = 0;
    float elapsed_ = 0, waiting_ = 0, safety_ = 0, level_ = 0;
    int repeat_ = 0;
    bool active_ = false, continuous_ = false, enabled_ = true;
};

// Not here: 0x5DAB20 also holds 0.4, 0.7 or 1.0 for the animation signals
// RUMBLE_LOW, RUMBLE_MEDIUM and RUMBLE_HIGH. No clip or script of the 621 packs
// carries one (SOUND_GROUP, the control, appears 52 times per hero).

// 0x4FE18B: the hero takes damage. Magnitude damage / 20 + 0.5, duration
// damage / 20 + 0.1 (1 at most); it does not replace a stronger vibration.
void rumble_damage(RumbleManager& manager, float damage);

// 0x6942E0: a landing `height` below the take-off (0x4736A6, 0x4587ED), for an
// actor whose BASE_AI sets takes_fall_damage (Spider-Man 1, Venom 0). The two
// limits are its fall_medium_height and fall_large_height (60 and 90).
void rumble_landing(RumbleManager& manager, float height, float medium_height, float large_height);

// 0..1 to an XInput motor speed.
[[nodiscard]] std::uint16_t motor_speed(float level) noexcept;

}  // namespace openusm::world

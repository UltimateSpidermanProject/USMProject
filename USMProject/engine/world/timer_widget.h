#pragma once

// N20: the mission timer (timer_widget, IGOFrontEnd +0x00, panel "timer" of
// GAME.PCPACK), ported from USM.exe. VERIFIED, PC_EXE:
//  * constructor 0x615B50: stopped, counts down, hidden, limit 540 s;
//  * set_time 0x615BF0, start 0x615C30, stop 0x615C40, count_up 0x615C50;
//  * turn on / off 0x6280F0: restarts panel group 0 (1/6 s), forwards or
//    backwards, with the sound FE_TIMER_START or FE_TIMER_STOP; no effect
//    when it already is in that state;
//  * update 0x633750: the clock, and the digits M ":" SS ";" T of
//    trunc(time * 10), the minutes modulo nothing and unpadded.
// The step is scaled by TIMER_WIDGET_TIME_DELTA_PERCENT (int option 0x45,
// 100 in the executable).

#include <array>
#include <optional>
#include <string>

namespace openusm::world {

class TimerWidget {
public:
    static constexpr float kLimit = 540.0f;              // +0x2C
    static constexpr float kSlideSeconds = 1.0f / 6.0f;  // group 0
    static constexpr const char* kStartSound = "FE_TIMER_START";
    static constexpr const char* kStopSound = "FE_TIMER_STOP";

    // True when the state changed: the caller plays the sound.
    bool turn(bool on) noexcept;
    void start() noexcept { running_ = true; }
    void stop() noexcept { running_ = false; }
    void set_count_up(bool up) noexcept { count_up_ = up; }
    void set_time(float seconds) noexcept;
    void step(float seconds) noexcept;

    [[nodiscard]] float time() const noexcept { return time_; }
    [[nodiscard]] bool on() const noexcept { return on_; }
    [[nodiscard]] bool running() const noexcept { return running_; }
    [[nodiscard]] bool count_up() const noexcept { return count_up_; }
    // Draw 0x615B90: while it is on, or still leaves.
    [[nodiscard]] bool visible() const noexcept { return on_ || slide_ < kSlideSeconds; }
    // The time to read panel group 0 at.
    [[nodiscard]] float panel_time() const noexcept { return on_ ? slide_ : kSlideSeconds - slide_; }
    // The texts timer_01 .. timer_06.
    [[nodiscard]] std::array<std::string, 6> texts() const;

private:
    float time_ = 0, slide_ = kSlideSeconds;
    bool on_ = false, running_ = false, count_up_ = false;
};

}  // namespace openusm::world

#include "world/timer_widget.h"

#include <algorithm>

namespace openusm::world {

bool TimerWidget::turn(bool on) noexcept {
    if (on_ == on) return false;
    on_ = on;
    slide_ = 0;
    return true;
}

void TimerWidget::set_time(float seconds) noexcept {
    time_ = seconds < 0 ? 0.0f : seconds > kLimit ? kLimit : seconds;
}

void TimerWidget::step(float seconds) noexcept {
    if (running_) time_ = count_up_ ? std::min(time_ + seconds, kLimit) : std::max(time_ - seconds, 0.0f);
    slide_ = std::min(slide_ + seconds, kSlideSeconds);
}

std::array<std::string, 6> TimerWidget::texts() const {
    const int tenths = static_cast<int>(time_ * 10.0f);  // 0x871D34
    return {std::to_string(tenths / 600), ":", std::to_string(tenths % 600 / 100),
            std::to_string(tenths % 100 / 10), ";", std::to_string(tenths % 10)};
}

}  // namespace openusm::world

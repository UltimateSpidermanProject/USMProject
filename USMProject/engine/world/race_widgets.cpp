#include "world/race_widgets.h"

#include <algorithm>

namespace openusm::world {

void RaceMeter::set_types(int hero, int rival) noexcept {
    hero_ = hero == 1 ? Hero::Venom : Hero::SpiderMan;
    rival_ = rival == 1 ? Rival::Torch : rival == 2 ? Rival::Venom : Rival::SpiderMan;
}

void RaceMeter::set_hero_pos(float share) noexcept { hero_pos_ = std::clamp(share, 0.0f, 1.0f); }
void RaceMeter::set_rival_pos(float share) noexcept { rival_pos_ = std::clamp(share, 0.0f, 1.0f); }
void RaceMeter::step(float seconds) noexcept { slide_ = std::min(slide_ + seconds, kSlideSeconds); }

// 0x643860: the tables at +0x38 / +0x40 (hero) and +0x48 / +0x54 (rival).
const char* RaceMeter::hero_icon() const noexcept {
    return hero_ == Hero::Venom ? "rm_venom_player_icon" : "rm_spidey_player_icon";
}
const char* RaceMeter::hero_back() const noexcept {
    return hero_ == Hero::Venom ? "rm_venom_player_back" : "rm_spidey_player_back";
}
const char* RaceMeter::rival_icon() const noexcept {
    return rival_ == Rival::Torch ? "rm_torch_comp_icon"
         : rival_ == Rival::Venom ? "rm_venom_comp_icon" : "rm_spidey_comp_icon";
}
const char* RaceMeter::rival_back() const noexcept {
    return rival_ == Rival::Torch ? "rm_torch_comp_back"
         : rival_ == Rival::Venom ? "rm_venom_comp_back" : "rm_spidey_comp_back";
}

void RaceAnnouncer::step(float seconds) noexcept {
    if (!running_) return;
    time_ += seconds;
    if (time_ > kSeconds) running_ = false;
}

void PursuitMeter::show(bool on) noexcept {
    slide_ = 0;
    backwards_ = !on;
    (on ? on_ : leaving_) = true;
}
void PursuitMeter::step(float seconds) noexcept {
    if (!on_) return;
    if (leaving_ && slide_ >= kSlideSeconds) on_ = leaving_ = false;
    slide_ = std::min(slide_ + seconds, kSlideSeconds);
}
float PursuitMeter::fill() const noexcept { return std::clamp(static_cast<float>(level_) * 0.2f, 0.0f, 1.0f); }

void ScoreWidget::show(bool on) noexcept {
    slide_ = 0;
    backwards_ = !on;
    if (on) shown_ = target_ = from_ = 0;
    (on ? on_ : leaving_) = true;
}
void ScoreWidget::set(int score) noexcept {
    if (!on_ || score < 0 || score > kLimit) return;
    target_ = score;
    from_ = shown_;
}
void ScoreWidget::step(float seconds) noexcept {
    if (!on_) return;
    if (leaving_ && slide_ >= kSlideSeconds) on_ = leaving_ = false;
    // At least one point per frame, up or down.
    const int span = target_ > shown_ ? target_ - from_ : from_ - target_;
    const int change = std::max(static_cast<int>(static_cast<float>(span) * seconds * kCountRate), 1);
    shown_ = target_ > shown_ ? std::min(shown_ + change, target_) : std::max(shown_ - change, target_);
    slide_ = std::min(slide_ + seconds, kSlideSeconds);
}

bool MedalBox::open(int medal) noexcept {
    if (medal < 0 || medal > 3) return false;
    medal_ = medal;
    running_ = true;
    closing_ = false;
    slide_ = 0;
    press_ = kPressSeconds;
    return true;
}

bool MedalBox::step(float seconds, bool accept) noexcept {
    if (!visible()) return false;
    slide_ += seconds;
    press_ = std::max(press_ - seconds, 0.0f);
    if (closing_ && slide_ >= kSlideSeconds) closing_ = false;
    slide_ = std::min(slide_, kSlideSeconds);
    if (!running_ || !accept) return false;
    running_ = false;
    closing_ = true;
    slide_ = 0;
    return true;
}

const char* MedalBox::image() const noexcept {
    static constexpr const char* kImages[]{"medal_image_bronze", "medal_image_silver", "medal_image_gold",
                                           "medal_image_ultimate"};
    return kImages[medal_];
}

}  // namespace openusm::world

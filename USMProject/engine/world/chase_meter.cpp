#include "world/chase_meter.h"

#include <algorithm>

namespace openusm::world {

void ChaseMeter::load(std::size_t panel) noexcept {
    if (panel >= kPanels.size()) return;
    loaded_[panel] = true;
    panel_ = panel;
    venom_ = false;
    pos_ = 0;
}

void ChaseMeter::unload(std::size_t panel) noexcept {
    if (panel >= kPanels.size()) return;
    loaded_[panel] = false;
    if (panel != panel_) return;
    on_ = false;
    slide_ = kSlideSeconds;
    panel_ = kPanels.size();
}

bool ChaseMeter::turn_on(int hero, int quarry) noexcept {
    if (!on_ && quarry >= 0 && loaded(static_cast<std::size_t>(quarry))) {
        panel_ = static_cast<std::size_t>(quarry);
        venom_ = hero == 1;
    }
    return turn(true);
}

bool ChaseMeter::turn(bool on) noexcept {
    if (!loaded(panel_)) return false;
    on_ = on;
    slide_ = 0;
    return true;
}

void ChaseMeter::set_pos(float share) noexcept {
    if (loaded(panel_)) pos_ = std::clamp(share, 0.0f, 1.0f);
}

void ChaseMeter::step(float seconds) noexcept { slide_ = std::min(slide_ + seconds, kSlideSeconds); }

}  // namespace openusm::world

#pragma once

// N20: the distance_chase widget (IGOFrontEnd +0x18), which story missions show
// while the hero follows somebody: S03 to S07, S11, V07 and V10. Ported from
// USM.exe. VERIFIED, PC_EXE:
//  * one panel per quarry, loaded with the pack that holds it (0x571FFD ..
//    0x5721B4, 0x6437B0) and dropped with it (0x5729AC .., 0x60CE30);
//  * distance_chase_widget_turn_on(hero, quarry) 0x672980: types 0x63B260,
//    then turn(1) 0x61A6B0; turn_off() 0x6729D0: turn(0);
//  * set_pos 0x60CE50, update 0x62FDE0, draw 0x635A0D.

#include <array>
#include <cstddef>

namespace openusm::world {

class ChaseMeter {
public:
    static constexpr std::array<const char*, 7> kPanels{
        "CHASE_METER_RHINO", "CHASE_METER_BEETLE", "CHASE_METER_GOBLIN", "CHASE_METER_ELECTRO",
        "CHASE_METER_SABLE", "CHASE_METER_VENOM", "CHASE_METER_QUESTION"};
    static constexpr std::size_t kQuestionPanel = 6;
    static constexpr const char* kOpenSound = "FE_CHASE_METER_OPEN";    // 0x8950D0
    static constexpr const char* kCloseSound = "FE_CHASE_METER_CLOSE";  // 0x8950B8
    static constexpr float kSlideSeconds = 0.4f;                        // panel group 0
    // The hero's icon runs from its rest place to the centre of kTarget.
    static constexpr const char* kSpiderIcon = "dm_spider_icon";
    static constexpr const char* kVenomIcon = "dm_venom_icon_chase";
    static constexpr const char* kTarget = "dm_burst";  // 0x897DB8

    // Loading a panel also selects it, with Spider-Man's icon at the start.
    void load(std::size_t panel) noexcept;
    void unload(std::size_t panel) noexcept;
    [[nodiscard]] bool loaded(std::size_t panel) const noexcept { return panel < kPanels.size() && loaded_[panel]; }

    // Both return true when the caller must play the matching sound. A quarry
    // without a loaded panel, or a call while the meter is on, keeps the types
    // it has.
    bool turn_on(int hero, int quarry) noexcept;
    bool turn_off() noexcept { return turn(false); }
    void set_pos(float share) noexcept;  // clamped to 0..1
    void step(float seconds) noexcept;

    [[nodiscard]] bool on() const noexcept { return on_; }
    [[nodiscard]] bool visible() const noexcept { return loaded(panel_) && (on_ || slide_ < kSlideSeconds); }
    [[nodiscard]] float panel_time() const noexcept { return on_ ? slide_ : kSlideSeconds - slide_; }
    [[nodiscard]] std::size_t panel() const noexcept { return panel_; }
    [[nodiscard]] bool unknown_quarry() const noexcept { return panel_ == kQuestionPanel; }
    [[nodiscard]] const char* hero_icon() const noexcept { return venom_ ? kVenomIcon : kSpiderIcon; }
    [[nodiscard]] float pos() const noexcept { return pos_; }

private:
    bool turn(bool on) noexcept;
    std::array<bool, 7> loaded_{};
    std::size_t panel_ = 7;  // none
    bool on_ = false, venom_ = false;
    float slide_ = kSlideSeconds, pos_ = 0;
};

}  // namespace openusm::world

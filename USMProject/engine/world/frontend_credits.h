#pragma once

// N22: the retail PC end credits (CHUCK PK_CREDITS / script "credits").
//
// The script: _credits() runs blackscreen_off(0.5) and create_credits()
// (0x672630 -> [0x937B18]+0x40 -> 0x615A20, a no-op); main() runs
// play_credits() (0x672670 -> 0x62DF80); kill_this_mission() runs
// stop_credits() (0x672690 -> 0x615A30) and destroy_credits().
//
// play_credits 0x62DF80 (VERIFIED, PC_EXE):
//  * builds a text widget (0x629250) at x 320 (0x43A00000), centred,
//    colour (200,200,200,255), scale 1.0, and puts it in scroll mode
//    (vtbl+0x138 = 0x60A2D0 with window 480 = 0x1E0, flag 1);
//  * sets its text from the key "__BX_CREDITS__" (vtbl+0x164 = 0x633DB0,
//    width 500 = 0x1F4), which 0x633E70 replaces with the bytes of the file
//    data\packs\bcfusm.dat (0x8959E8), turning the two-character escapes
//    "\2" into byte 0x02 and "\f" into byte 0x0C (0x633F00 loop);
//  * plays FE_MUSIC_CREDITS (0x895860, sound group 0x1A).
// The text widget's line height is the height of "!" in its font at scale 1
// (0x629360 -> +0x74), the same for every line.
//
// The per-frame update 0x633500(dt): the stick axis 0x6A (0x6E when |0x6A|
// <= 0.0001) picks the rate: -75 (0x8959C8) normally, -350 (0x8959C4) when
// it is above 0.3 (0x87F0A4) and +350 (0x8959C0) below -0.3 (0x8813A0); the
// widget scrolls by rate*dt (vtbl+0x134 = 0x60A1A0). Buttons 0x72 or 0x60
// pressed (> 1.0) set "skip" (+0x14). The credits end when the widget's
// progress (vtbl+0x13C = 0x60A360) reaches 1 or skip is set.
//
// The scroll (0x60A2D0 / 0x60A1A0 / 0x60A360, window flag set): the text
// top starts at +480 (the bottom of the 640x480 screen); a positive scroll
// is clamped to 480; progress = clamp(-scroll / (lines*line_height), 0, 1).

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace openusm::world::credits {

inline constexpr float kCenterX = 320.0f;           // 0x43A00000
inline constexpr float kWindow = 480.0f;             // 0x1E0
inline constexpr float kWrapWidth = 500.0f;          // 0x1F4
inline constexpr float kRate = -75.0f;               // 0x8959C8
inline constexpr float kFastForward = -350.0f;       // 0x8959C4
inline constexpr float kRewind = 350.0f;             // 0x8959C0
inline constexpr float kStickThreshold = 0.3f;       // 0x87F0A4 / 0x8813A0
inline constexpr float kPrimaryAxisDeadzone = 1e-4f; // 0x8711FC
inline constexpr unsigned kColor = 0xffc8c8c8u;      // (200,200,200,255) ARGB
inline constexpr const char* kFile = "bcfusm.dat";   // data\packs\bcfusm.dat
inline constexpr const char* kMusic = "FE_MUSIC_CREDITS";

struct Line {
    std::string text;
    unsigned font = 1;   // "\f[n]"
    float scale = 1.0f;  // "\2[s]"
};

// 0x633F00: "\2" -> 0x02 and "\f" -> 0x0C; every other byte copied.
[[nodiscard]] std::string unescape(std::string_view raw);
// Lines of an unescaped (or raw) credits text. A line may carry any number
// of leading 0x0C[font] / 0x02[scale] codes; CR is dropped.
[[nodiscard]] std::vector<Line> parse(std::string_view text);

// 0x633500's rate choice from the two stick axes.
[[nodiscard]] float rate(float primary_axis, float secondary_axis) noexcept;

class Scroll {
public:
    Scroll() noexcept = default;
    explicit Scroll(std::size_t lines, float line_height) noexcept
        : total_(static_cast<float>(lines) * line_height), line_height_(line_height) {}
    // 0x60A1A0: positive offsets are clamped to the window.
    void advance(float delta) noexcept;
    void skip() noexcept { skipped_ = true; }
    // Top of line i in 640x480 layout units.
    [[nodiscard]] float line_top(std::size_t i) const noexcept {
        return offset_ + static_cast<float>(i) * line_height_;
    }
    [[nodiscard]] float offset() const noexcept { return offset_; }
    // 0x60A360.
    [[nodiscard]] float progress() const noexcept;
    // 0x615AB0 / 0x6335DC: done when progress reaches 1 or skip was asked.
    [[nodiscard]] bool finished() const noexcept { return skipped_ || progress() >= 1.0f; }

private:
    float offset_ = kWindow, total_ = 0, line_height_ = 0;
    bool skipped_ = false;
};

}  // namespace openusm::world::credits

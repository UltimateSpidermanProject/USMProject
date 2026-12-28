// N05: the tracking panels of a CUT segment (+0x70): a comic panel over the
// running game with a "glamour" camera that follows an entity or one of its
// bones. The four cuts that have them (VENOM_FEED_CLOSEUP, S07_GOBLIN_CLOSEUP,
// BOSS_ENCOUNTER_IGC1, SableVO_01) have nothing else, and the game goes on.
#pragma once

#include <array>
#include <cstdint>

#include "format/cut_scene.h"

namespace openusm::world::tracking {

using Vec3 = std::array<float, 3>;
using Vec2 = std::array<float, 2>;

// The page the record's positions and sizes are in (y goes down).
inline constexpr float kPageWidth = 640.0f, kPageHeight = 480.0f;
// 0x73B3F0 / 0x73AFD0: the border's vertex colour, over a white texture.
inline constexpr std::uint32_t kBorderColour = 0x969696;

// The record from +0x20 (VERIFIED uses: 0x732AB0, 0x732BA0, 0x732BF0,
// 0x738440, 0x739EE0, 0x733B20).
struct Panel {
    std::uint32_t camera_slot = 0;  // +0x1C "GLAMCAM%d" 0..3
    float open = 0, hold = 0, close = 0;  // +0x20 +0x24 +0x28 seconds
    float ease = 0;                 // +0x2C
    float border = 0;               // +0x30 page units, times the factor
    Vec2 center{}, size{}, first_size{};  // +0x40 +0x4C +0x54
    float angle_x = 0, angle_y = 0;  // +0x5C about the target's row X, +0x60 about its row Y
    float distance = 0;             // +0x64 metres
    float field_of_view = 0;        // +0x68
};
[[nodiscard]] Panel panel_from_record(const format::CutTrackingPanel& record) noexcept;

// The three clocks of a panel object (+0x04 +0x08 +0x0C).
class Clock {
public:
    Clock() = default;
    explicit Clock(const Panel& panel) noexcept
        : panel_(panel), opening_(panel.open), holding_(panel.hold), closing_(panel.close) {}
    void step(float seconds) noexcept;          // 0x732AB0
    [[nodiscard]] float factor() const noexcept;  // 0x732BA0: 0 = small, 1 = in place
    [[nodiscard]] bool active() const noexcept { return opening_ > 0 || holding_ > 0 || closing_ > 0; }  // 0x732C40
    [[nodiscard]] Vec2 size() const noexcept;   // 0x732BF0
    // 0x739EE0: from where the target is on the page to the panel's own place
    // and back.
    [[nodiscard]] Vec2 center(const Vec2& target_on_page) const noexcept;
    [[nodiscard]] float border() const noexcept { return panel_.border * factor(); }  // 0x738440

private:
    Panel panel_;
    float opening_ = 0, holding_ = 0, closing_ = 0;
};

// The target's world matrix (row vectors): its rows X, Y, Z and position.
struct Target {
    Vec3 x{1, 0, 0}, y{0, 1, 0}, z{0, 0, 1}, position{};
};
struct GlamourCamera {
    Vec3 position{}, forward{};
};
// 0x733B20: from -Z of the target, turned about its X and then its Y.
[[nodiscard]] GlamourCamera glamour_camera(const Panel& panel, const Target& target) noexcept;

// The ink lines of a panel's border: 0x73B3F0 outside the picture and 0x73BBB0
// outside the frame, each four edges of us_i_gutter and four corners of
// us_i_gutter_corn (0x7315A0), 2 page units wide (0x9391E8) and drawn with the
// last quarter of the texture (0x85DE90). Both lines are on for a panel of a
// cut (0x7361A4 pushes 1, 1, 1).
inline constexpr float kInkWidth = 2.0f, kInkTexture = 0.25f;
struct InkQuad {
    bool corner = false;                          // us_i_gutter_corn, not us_i_gutter
    std::array<std::array<float, 4>, 4> points{};  // x, y, u, v as a strip
};
// `box` is left, top, right, bottom; `unit` is a page unit in its measure.
[[nodiscard]] std::array<InkQuad, 8> ink_line(const std::array<float, 4>& box, float unit) noexcept;

// A cut that is only tracking panels: no scene anim to play in any segment.
[[nodiscard]] bool only_panels(const format::CutScene& cut) noexcept;

}  // namespace openusm::world::tracking

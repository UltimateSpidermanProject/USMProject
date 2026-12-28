#pragma once

#include "format/pcmesh.h"

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace openusm::format {

struct PcPanelVertex {
    float x, y, u, v;
    std::uint32_t color;
};

struct PcPanelSection {
    std::array<PcPanelVertex,4> vertices;
    // PanelQuadSection +0x0 / +0x8: the corners about the quad's pivot, which
    // a PanelAnim key moves, scales and turns (0x608D70). The pivot need not
    // be the centre: text_box_small grows from its right edge.
    std::array<std::array<float,2>,4> local{};
    std::string texture;
};

struct PcPanelQuad {
    std::string name;
    std::array<float,2> center;
    // PanelQuad +0x08 (also each section's +0x64): the quad's depth. Larger
    // is further back. INFERENCE: drawing far to near reproduces every nested
    // frame of the unlockables panels (bkg 1000, slot frame 950, icon 940,
    // main icon 700, nav bar 120..130), while panel file order does not.
    float depth = 0;
    std::vector<PcPanelSection> sections;
    std::optional<std::array<float,16>> mesh_transform;
};

struct PcPanelText {
    std::string name;
    std::uint32_t font, color, flags, max_width;
    float x, y, scale_x, scale_y, line_height, button_scale, button_offset;
    // femultilinetext +0x84: the most lines MakeBox (0x62EAD0) stores; the
    // getter 0x43D9C0 returns it. 0 for a single-line text.
    std::uint32_t max_lines;
    // femultilinetext scroll window: +0x8C height, +0x94 visible lines and
    // the +0x9C enable byte; Draw 0x60A070 shows lines [+0x90, +0x90 +
    // +0x94) when +0x9C is set (0x60A2D0 sets them at run time).
    std::uint32_t scroll_height, scroll_lines;
    bool scroll;
    // FEText +0x2C/+0x30: the anchor relative to the animation position. A
    // PanelAnim key moves the text so that anchor = key + offset (U22: the
    // pause splash texts key x 736 -> 486 with offset 104 rest at x 590).
    // INFERENCE: only the x offset is applied; +0x30 is -1.33 on every pause
    // text while the y keys equal the static y.
    float anim_offset_x = 0, anim_offset_y = 0;
};

struct PcPanelKeyframe {
    float x, y, scale_x, scale_y, angle, seconds, opacity;
};

struct PcPanelTrack {
    std::size_t target;
    bool quad;
    std::vector<PcPanelKeyframe> keys;
};

struct PcPanelAnimation {
    float duration;
    std::vector<PcPanelTrack> tracks;
};

struct PcPanel {
    std::vector<PcPanelQuad> quads;
    std::vector<PcPanelText> texts;
    std::vector<PcPanelAnimation> animations;
};

// Bounded PC PanelFile vectors from a generic type-18 payload.
[[nodiscard]] Result<PcPanel> parse_pc_panel(PcmeshBytes data, bool read_text = false,
                                           bool read_animations = false) noexcept;

} // namespace openusm::format

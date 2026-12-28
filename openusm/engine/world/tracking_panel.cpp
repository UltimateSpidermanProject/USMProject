#include "world/tracking_panel.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace openusm::world::tracking {
namespace {

float word(const format::CutTrackingPanel& record, std::size_t offset) noexcept {
    float value = 0;
    std::memcpy(&value, &record.words_1c[(offset - 0x1c) / 4], sizeof value);
    return value;
}

// 0x597D50 (axis, angle) applied by 0x55DCB0 (row vector).
Vec3 turn(const Vec3& v, const Vec3& k, float angle) noexcept {
    const float s = std::sin(angle), c = std::cos(angle);
    const float along = (v[0] * k[0] + v[1] * k[1] + v[2] * k[2]) * (1.0f - c);
    return {v[0] * c + (k[1] * v[2] - k[2] * v[1]) * s + k[0] * along,
            v[1] * c + (k[2] * v[0] - k[0] * v[2]) * s + k[1] * along,
            v[2] * c + (k[0] * v[1] - k[1] * v[0]) * s + k[2] * along};
}

}  // namespace

Panel panel_from_record(const format::CutTrackingPanel& record) noexcept {
    Panel out;
    out.camera_slot = record.words_1c[0];
    out.open = word(record, 0x20);
    out.hold = word(record, 0x24);
    out.close = word(record, 0x28);
    out.ease = word(record, 0x2c);
    out.border = word(record, 0x30);
    out.center = {word(record, 0x40), word(record, 0x44)};
    out.size = {word(record, 0x4c), word(record, 0x50)};
    out.first_size = {word(record, 0x54), word(record, 0x58)};
    out.angle_x = word(record, 0x5c);
    out.angle_y = word(record, 0x60);
    out.distance = word(record, 0x64);
    out.field_of_view = word(record, 0x68);
    return out;
}

void Clock::step(float seconds) noexcept {
    float left = seconds;
    if (opening_ > 0) {
        const float base = panel_.ease + opening_, taken = seconds / (base * base);
        if (taken < opening_) {
            opening_ -= taken;
            left = 0;
        } else {
            left = taken - opening_;
            opening_ = 0;
        }
    }
    if (holding_ > 0 && left > 0) {
        if (left < holding_) {
            holding_ -= left;
            left = 0;
        } else {
            left -= holding_;
            holding_ = 0;
        }
    }
    if (closing_ > 0 && left > 0) {
        const float base = panel_.close - closing_ + panel_.ease;
        closing_ = std::max(0.0f, closing_ - left / (base * base));
    }
}

float Clock::factor() const noexcept {
    if (opening_ > 0) return (panel_.open - opening_) / panel_.open;
    if (holding_ <= 0 && closing_ > 0) return closing_ / panel_.close;
    return 1.0f;
}

Vec2 Clock::size() const noexcept {
    const float f = factor();
    return {panel_.first_size[0] + (panel_.size[0] - panel_.first_size[0]) * f,
            panel_.first_size[1] + (panel_.size[1] - panel_.first_size[1]) * f};
}

Vec2 Clock::center(const Vec2& target_on_page) const noexcept {
    const float f = factor();
    return {target_on_page[0] + (panel_.center[0] - target_on_page[0]) * f,
            target_on_page[1] + (panel_.center[1] - target_on_page[1]) * f};
}

GlamourCamera glamour_camera(const Panel& panel, const Target& target) noexcept {
    const Vec3 back{-target.z[0], -target.z[1], -target.z[2]};
    const auto v = turn(turn(back, target.x, panel.angle_x), target.y, panel.angle_y);
    GlamourCamera out;
    for (std::size_t i = 0; i < 3; ++i) {
        out.position[i] = target.position[i] + v[i] * panel.distance;
        out.forward[i] = -v[i];
    }
    return out;
}

std::array<InkQuad, 8> ink_line(const std::array<float, 4>& box, float unit) noexcept {
    const auto [l, t, r, b] = box;
    const float w = kInkWidth * unit, a = l - w, c = t - w, d = r + w, e = b + w, s = 1.0f - kInkTexture;
    return {{
        {false, {{{l, c, 0, s}, {l, t, 0, 1}, {r, c, 1, s}, {r, t, 1, 1}}}},
        {false, {{{l, b, 0, 1}, {l, e, 0, s}, {r, b, 1, 1}, {r, e, 1, s}}}},
        {false, {{{r, t, 1, 1}, {r, b, 0, 1}, {d, t, 1, s}, {d, b, 0, s}}}},
        {false, {{{a, t, 0, s}, {a, b, 1, s}, {l, t, 0, 1}, {l, b, 1, 1}}}},
        {true, {{{a, c, s, s}, {a, t, s, 1}, {l, c, 1, s}, {l, t, 1, 1}}}},
        {true, {{{r, b, 1, 1}, {r, e, s, 1}, {d, b, 1, s}, {d, e, s, s}}}},
        {true, {{{a, b, s, 1}, {a, e, s, s}, {l, b, 1, 1}, {l, e, 1, s}}}},
        {true, {{{r, c, 1, s}, {r, t, 1, 1}, {d, c, s, s}, {d, t, s, 1}}}},
    }};
}

bool only_panels(const format::CutScene& cut) noexcept {
    bool any = false;
    for (const auto& segment : cut.segments) {
        if (!format::segment_scene_anim_hashes(cut, segment).empty()) return false;
        any = any || !segment.panels.empty();
    }
    return any;
}

}  // namespace openusm::world::tracking

#include "world/comic_page.h"

#include <algorithm>
#include <cmath>

#include "core/retail_string_hash.h"
#include "world/tracking_panel.h"

namespace openusm::world::comic_page {
namespace {

using Point = std::array<float, 2>;

// NATIVE: cameras and actors are evaluated between 30 Hz keys. Sample only
// continuous values of the same panel at the same instant. A slot changing
// flags, camera, or image is an edit, not a transition. In particular, the S01
// word panels jump from a hidden position 512 units outside the page.
float blend(float a, float b, float t) noexcept { return a + (b - a) * t; }

template<std::size_t N>
void blend_track(std::array<float, N>& a, const std::array<float, N>& b, float t) noexcept {
    for (std::size_t i = 0; i < N; ++i) a[i] = blend(a[i], b[i], t);
}

void blend_rotation(std::array<float, 4>& a, std::array<float, 4> b, float t) noexcept {
    float dot = 0;
    for (std::size_t i = 0; i < a.size(); ++i) dot += a[i] * b[i];
    if (dot < 0) for (auto& v : b) v = -v;
    blend_track(b, a, 1 - t);
    float length2 = 0;
    for (float v : b) length2 += v * v;
    if (length2 < 1e-8f) return;
    const float norm = std::sqrt(length2);
    for (std::size_t i = 0; i < a.size(); ++i) a[i] = b[i] / norm;
}

void tween(format::PcanimPanelSample& a, const format::PcanimPanelSample& b, float t) noexcept {
    blend_track(a.position, b.position, t);
    blend_rotation(a.rotation, b.rotation, t);
    blend_track(a.size, b.size, t);
    a.opacity = blend(a.opacity, b.opacity, t);
}
void tween(format::PcanimPanelImage::Sample& a, const format::PcanimPanelImage::Sample& b, float t) noexcept {
    if (a.index != b.index) return;
    blend_track(a.rect, b.rect, t);
    a.opacity = blend(a.opacity, b.opacity, t);
}
void tween(format::PcanimPanelQuad::Sample& a, const format::PcanimPanelQuad::Sample& b, float t) noexcept {
    blend_track(a.value, b.value, t);
}
void tween(format::PcanimPanelScissor::Sample& a, const format::PcanimPanelScissor::Sample& b, float t) noexcept {
    blend_track(a.rect, b.rect, t);
    blend_track(a.inner, b.inner, t);
}
void tween(format::PcanimPanelCast::Sample& a, const format::PcanimPanelCast::Sample& b, float t) noexcept {
    blend_track(a.outline, b.outline, t);
    blend_track(a.fill, b.fill, t);
    a.outline_width = blend(a.outline_width, b.outline_width, t);
}

template<class Sample>
Sample sample_at(const std::vector<Sample>& track, std::size_t frame, float fraction) noexcept {
    auto value = track[frame];
    if (fraction > 0 && frame + 1 < track.size() && value.flags == track[frame + 1].flags)
        tween(value, track[frame + 1], fraction);
    return value;
}

struct Placed {
    const format::PcanimPanel* panel = nullptr;
    format::PcanimPanelSample pose{};
    float fraction = 0;
    float depth = 0, x = 0, y = 0, unit_x = 0, unit_y = 0;  // pixels, pixels per page unit
    float cosine = 1, sine = 0;
    float page_unit_x = 0;  // pixels per page unit of the page itself

    // Panel units, y up, turned with the panel (0x743660).
    [[nodiscard]] Point point(float px, float py) const noexcept {
        return {x + (px * cosine - py * sine) * unit_x, y - (px * sine + py * cosine) * unit_y};
    }
};

std::uint32_t argb(const std::array<float, 4>& rgba, float opacity) noexcept {
    const auto byte = [](float v) { return static_cast<std::uint32_t>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f)); };
    return byte(rgba[3] * opacity) << 24 | byte(rgba[0]) << 16 | byte(rgba[1]) << 8 | byte(rgba[2]);
}

Box bounds(const Placed& p, const std::array<float, 4>& r) noexcept {
    Box out{1e9f, 1e9f, -1e9f, -1e9f};
    for (const auto& c : {p.point(r[0], r[1]), p.point(r[2], r[1]), p.point(r[0], r[3]), p.point(r[2], r[3])})
        out = {std::min(out[0], c[0]), std::min(out[1], c[1]), std::max(out[2], c[0]), std::max(out[3], c[1])};
    return out;
}

Box common(const Box& a, const Box& b) noexcept {
    return {std::max(a[0], b[0]), std::max(a[1], b[1]), std::min(a[2], b[2]), std::min(a[3], b[3])};
}
bool empty(const Box& b) noexcept { return b[2] - b[0] < 0.5f || b[3] - b[1] < 0.5f; }

// A component's rect in panel units: a fraction of the panel, or units already
// (0x743E80 with the unit rect).
std::array<float, 4> panel_rect(const std::array<float, 4>& rect, bool units,
                                const format::PcanimPanelSample& pose) noexcept {
    const float w = pose.size[0], h = pose.size[1];
    if (units) return rect;
    return {(rect[0] - 0.5f) * w, (rect[1] - 0.5f) * h, (rect[2] - 0.5f) * w, (rect[3] - 0.5f) * h};
}

void quad(std::vector<Step>& steps, const Placed& p, const std::array<float, 4>& r, const std::array<float, 4>& uv,
          std::uint32_t colour, const Box& clip, const std::string& texture = {}) {
    if (!(colour >> 24)) return;
    Step step;
    const auto a = p.point(r[0], r[1]), b = p.point(r[0], r[3]), c = p.point(r[2], r[1]), d = p.point(r[2], r[3]);
    step.quad.points = {{{a[0], a[1], uv[0], uv[3]}, {b[0], b[1], uv[0], uv[1]},  // 0x732F10
                         {c[0], c[1], uv[2], uv[3]}, {d[0], d[1], uv[2], uv[1]}}};
    step.quad.texture = texture;
    step.quad.argb = colour;
    step.quad.clip = clip;
    if (!empty(common(bounds(p, r), clip))) steps.push_back(std::move(step));
}

// A picture smaller than its panel repeats its last row or column over the
// rest (material flags 0xC2 at 0x73C73F: clamped); split so any sampler does.
void picture(std::vector<Step>& steps, const Placed& p, const std::array<float, 4>& r, const std::array<float, 4>& uv,
             std::uint32_t colour, const Box& clip, const std::string& texture) {
    static constexpr float edge = 1.0f / 512;
    const auto cuts = [](float a, float b) {
        std::array<float, 4> out{0, 0, 1, 1};
        const float zero = std::clamp(a / (a - b), 0.0f, 1.0f), one = std::clamp((1 - a) / (b - a), 0.0f, 1.0f);
        out[1] = std::min(zero, one), out[2] = std::max(zero, one);
        return out;
    };
    const auto across = cuts(uv[0], uv[2]), along = cuts(uv[3], uv[1]);  // from the panel's low x, low y
    const auto mix = [](float a, float b, float t) { return a + (b - a) * t; };
    const auto held = [](float v) { return std::clamp(v, edge, 1 - edge); };
    for (std::size_t i = 0; i < 3; ++i)
        for (std::size_t j = 0; j < 3; ++j) {
            if (across[i + 1] - across[i] < 1e-4f || along[j + 1] - along[j] < 1e-4f) continue;
            const std::array<float, 4> part{mix(r[0], r[2], across[i]), mix(r[1], r[3], along[j]),
                                            mix(r[0], r[2], across[i + 1]), mix(r[1], r[3], along[j + 1])};
            const std::array<float, 4> shown{held(mix(uv[0], uv[2], across[i])), held(mix(uv[3], uv[1], along[j + 1])),
                                             held(mix(uv[0], uv[2], across[i + 1])), held(mix(uv[3], uv[1], along[j]))};
            quad(steps, p, part, shown, colour, clip, texture);
        }
}

// 0x73C370: the border grows out of the panel by `grow` (left and lower
// widths are negative), with an ink line at each of its two edges.
void gutter(std::vector<Step>& steps, const Placed& p, const format::PcanimPanelQuad::Sample& sample, float opacity,
            const Box& clip) {
    namespace tracking = world::tracking;
    const float w = p.pose.size[0] * 0.5f, h = p.pose.size[1] * 0.5f;
    const auto& grow = sample.value;
    const auto colour = tracking::kBorderColour |
        static_cast<std::uint32_t>(std::lround(std::clamp(opacity, 0.0f, 1.0f) * 255.0f)) << 24;
    const std::array<float, 4> in{-w, -h, w, h}, out{-w + grow[0], -h - grow[3], w + grow[2], h - grow[1]};  // 0x73AFD0
    const std::array<float, 4> whole{0, 0, 1, 1};
    const bool wide = std::any_of(grow.begin(), grow.end(), [](float v) { return std::abs(v) > 0.001f; });  // 0x560880
    if ((sample.flags & 2u) && wide) {
        quad(steps, p, {out[0], in[3], out[2], out[3]}, whole, colour, clip);
        quad(steps, p, {out[0], out[1], out[2], in[1]}, whole, colour, clip);
        quad(steps, p, {out[0], in[1], in[0], in[3]}, whole, colour, clip);
        quad(steps, p, {in[2], in[1], out[2], in[3]}, whole, colour, clip);
    }
    const auto line = [&](const std::array<float, 4>& r) {
        // ink_line works with y going down; turn its points back into the panel's.
        for (const auto& part : tracking::ink_line({r[0], -r[3], r[2], -r[1]}, 1.0f)) {
            Step step;
            for (std::size_t i = 0; i < 4; ++i) {
                const auto at = p.point(part.points[i][0], -part.points[i][1]);
                step.quad.points[i] = {at[0], at[1], part.points[i][2], part.points[i][3]};
            }
            step.quad.ink = part.corner ? Ink::Corner : Ink::Edge;
            step.quad.argb = 0x00ffffffu | (colour & 0xff000000u);
            step.quad.clip = clip;
            steps.push_back(std::move(step));
        }
    };
    if (sample.flags & 1u) line(in);           // 0x73B3F0
    if ((sample.flags & 4u) && wide) line(out);  // 0x73BBB0
}

// 0x735E80 reads the sample, 0x733750 writes it into the lists it names.
std::array<render::CastLook, 5> looks_of(const format::PcanimPanel& panel, std::size_t frame,
                                       float fraction) {
    using render::CastLook;
    std::array<CastLook, 5> out{};
    for (const auto& cast : panel.casts) {
        if (frame >= cast.samples.size()) continue;
        const auto s = sample_at(cast.samples, frame, fraction);
        if (!(s.flags & 1u)) continue;
        CastLook look{CastLook::On, s.outline, s.fill, s.outline_width};
        if (s.flags & 2u) look.flags |= CastLook::Ink;
        if ((s.flags & 4u) && s.outline_width > 0) look.flags |= CastLook::Line;  // 0x4D2909
        if (s.flags & 0x18u) look.flags |= CastLook::Silhouette;
        if (s.flags & 0x10u) look.fill = {0, 0, 1};  // 0x91E578
        for (std::size_t list = 0; list < out.size(); ++list)
            if (s.flags >> (6 + list) & 1u) out[list] = look;
    }
    return out;
}

}  // namespace

std::uint8_t cast_list(std::uint32_t name, bool in_cut, const std::vector<std::vector<std::string>>& groups) noexcept {
    if (name == retail_hash("hero")) return 1;
    for (std::size_t i = 0; i < groups.size() && i < 4; ++i) {
        if (i == 0 && groups[0].empty() && in_cut) return 2;
        for (const auto& one : groups[i])
            if (retail_hash(one) == name) return static_cast<std::uint8_t>(i + 2);
    }
    return 0;
}

float animation_frame(double elapsed) noexcept {
    // Packet lengths and events use integer ticks. Keep a 30 or 60 Hz step
    // at the intended key even after several minutes of float time steps.
    const double ticks = std::max(0.0, elapsed) * 30.0;
    const double key = std::round(ticks);
    return static_cast<float>(std::abs(ticks - key) < 0.001 ? key : ticks);
}

format::PcanimPageSample sample_page(const std::vector<format::PcanimPageSample>& pages, std::size_t frame,
                                    float fraction) noexcept {
    if (frame >= pages.size()) return {};
    auto page = pages[frame];
    if (!(fraction > 0) || frame + 1 == pages.size()) return page;
    const auto& next = pages[frame + 1];
    if (page.orthographic != next.orthographic) return page;
    const float t = std::min(1.0f, fraction);
    blend_track(page.position, next.position, t);
    blend_rotation(page.rotation, next.rotation, t);
    blend_track(page.background, next.background, t);
    page.field_of_view = blend(page.field_of_view, next.field_of_view, t);
    page.aspect = blend(page.aspect, next.aspect, t);
    page.near_plane = blend(page.near_plane, next.near_plane, t);
    page.far_plane = blend(page.far_plane, next.far_plane, t);
    return page;
}

View page_view(const format::PcanimPageSample& page, float width, float height) noexcept {
    View out;
    // It always looks straight at the page, upright or rolled (all 61969 samples).
    const auto& q = page.rotation;
    const float cosine = 2 * (q[1] * q[1] - q[0] * q[0]), sine = -4 * q[0] * q[1], length = std::hypot(cosine, sine);
    if (std::abs(q[0] + q[3]) > 0.01f || std::abs(q[1] + q[2]) > 0.01f || !(std::abs(length - 1) < 0.05f) ||
        page.aspect <= 0 || page.field_of_view <= 0 || page.field_of_view >= 3)
        return out;
    out.cosine = cosine / length;
    out.sine = sine / length;
    out.width = width;
    out.height = height;
    out.eye_x = -100 * page.position[0];
    out.eye_y = -100 * page.position[2];
    out.eye_z = 100 * page.position[1];
    out.tangent = std::tan(page.field_of_view * 0.5f);
    out.aspect = page.aspect;
    out.near_plane = page.near_plane;
    out.far_plane = page.far_plane;
    out.orthographic = page.orthographic;
    out.page_height = std::min(height, width / page.aspect);
    return out;
}

Page compose(const View& view, const std::vector<format::PcanimPanel>& panels, std::size_t frame,
             float fraction) {
    Page out;
    if (!view.valid()) return out;
    std::vector<Placed> placed;
    for (const auto& panel : panels) {
        if (frame >= panel.samples.size() || panel.first_frame >= panel.last_frame || frame < panel.first_frame ||
            frame > panel.last_frame)  // 0x736683
            continue;
        Placed p;
        p.panel = &panel;
        if (frame < panel.last_frame && frame + 1 < panel.samples.size() &&
            panel.samples[frame].flags == panel.samples[frame + 1].flags)
            p.fraction = std::clamp(fraction, 0.0f, 1.0f);
        p.pose = sample_at(panel.samples, frame, p.fraction);
        const auto& pose = p.pose;
        if (pose.opacity <= 0.002f || pose.size[0] == 0 || pose.size[1] == 0) continue;
        p.depth = view.eye_z - pose.position[2];
        if (p.depth <= view.near_plane || p.depth > view.far_plane) continue;
        // 0x731CC0 uses the middle of the clip range for the orthographic
        // scale, and 0x73685E sets the perspective lens.
        const float half = view.tangent * (view.orthographic ? (view.near_plane + view.far_plane) * 0.5f : p.depth);
        // NATIVE: a window wider than the page spreads it sideways, keeping the
        // authored height. Small stills and words keep their own shape.
        p.page_unit_x = view.width / (2 * half);
        p.unit_y = view.page_height * view.aspect / (2 * half);
        const bool still = panel.camera_count == 0 && (panel.slots & 0x18u) != 0;
        const bool small = std::abs(pose.size[0]) * p.page_unit_x < view.width * 0.45f;
        p.unit_x = still && small ? p.unit_y : p.page_unit_x;
        const float dx = pose.position[0] - view.eye_x, dy = pose.position[1] - view.eye_y;
        p.x = view.width * 0.5f + (dx * view.cosine - dy * view.sine) * p.page_unit_x;
        p.y = view.height * 0.5f - (dx * view.sine + dy * view.cosine) * p.unit_y;
        const auto& q = pose.rotation;
        const float cosine = 1 - 2 * (q[1] * q[1] + q[2] * q[2]), sine = 2 * (q[0] * q[1] + q[2] * q[3]);
        p.cosine = cosine * view.cosine - sine * view.sine;
        p.sine = sine * view.cosine + cosine * view.sine;
        placed.push_back(p);
    }
    std::stable_sort(placed.begin(), placed.end(), [](const auto& a, const auto& b) { return a.depth > b.depth; });
    const float margin = (view.height - view.page_height) * 0.5f;
    for (const auto& p : placed) {
        const auto& panel = *p.panel;
        const auto& pose = p.pose;
        Box clip{0, margin, view.width, view.height - margin};
        const std::array<float, 4> full{-pose.size[0] * 0.5f, -pose.size[1] * 0.5f, pose.size[0] * 0.5f,
                                        pose.size[1] * 0.5f};
        const auto before = out.steps.size();
        for (const auto slot : panel.order) {
            if (slot == 1 && frame < panel.scissor.samples.size()) {
                const auto s = sample_at(panel.scissor.samples, frame, p.fraction);
                if (s.flags & 1u) continue;  // UNKNOWN: a page rect through 0x735280, ten panels
                const auto& in = s.inner;
                clip = common(clip, bounds(p, {in[0] + s.rect[0] * (in[2] - in[0]), in[1] + s.rect[1] * (in[3] - in[1]),
                                               in[0] + s.rect[2] * (in[2] - in[0]), in[1] + s.rect[3] * (in[3] - in[1])}));
            } else if (slot == 2 && frame < panel.gutter.samples.size()) {
                gutter(out.steps, p, sample_at(panel.gutter.samples, frame, p.fraction), pose.opacity, clip);
            } else if ((slot == 3 || slot == 4) && frame < panel.images[slot - 3u].samples.size()) {
                const auto& image = panel.images[slot - 3u];
                const auto s = sample_at(image.samples, frame, p.fraction);
                if (!(s.flags & 1u) || s.index >= image.names.size() || image.names[s.index].empty()) continue;  // 0x735750
                // The picture lies in `at`; the quad is the whole panel (0x7357F0).
                const auto at = panel_rect(s.rect, s.flags & 2u, pose);
                const float w = at[2] - at[0], h = at[3] - at[1];
                if (std::abs(w) < 1e-6f || std::abs(h) < 1e-6f) continue;
                const std::array<float, 4> uv{(full[0] - at[0]) / w, 1 - (full[3] - at[1]) / h, (full[2] - at[0]) / w,
                                              1 - (full[1] - at[1]) / h};
                picture(out.steps, p, full, uv, argb({1, 1, 1, 1}, s.opacity * pose.opacity), clip, image.names[s.index]);
            } else if ((slot == 7 || slot == 8) && frame < panel.colours[slot - 7u].samples.size()) {
                const auto s = sample_at(panel.colours[slot - 7u].samples, frame, p.fraction);
                if (s.flags & 2u) quad(out.steps, p, full, {0, 0, 1, 1}, argb(s.value, pose.opacity), clip);
            } else if (slot == 9 && frame < panel.grade.samples.size()) {
                const auto& s = panel.grade.samples[frame];
                if (!(s.flags & 1u) || s.opacity <= 0 || s.index != 0 || panel.grade.texture.empty() ||
                    panel.grade.technique != 4)  // the only one of the packs
                    continue;
                const auto count = out.steps.size();
                quad(out.steps, p, full, {0, 0, 1, 1}, 0xffffffffu, clip);
                for (auto i = count; i < out.steps.size(); ++i) {
                    out.steps[i].quad.texture = panel.grade.texture;
                    out.steps[i].quad.grade = true;
                }
            } else if ((slot == 5 || slot == 6) && frame < panel.views[slot - 5u].size()) {
                const auto s = sample_at(panel.views[slot - 5u], frame, p.fraction);
                const auto first = panel.camera_first[slot - 5u];
                const auto end = slot == 5 && (panel.slots & 0x40u) ? panel.camera_first[1] : panel.camera_count;
                if (!(s.flags & 1u) || s.opacity <= 0 || first + s.index >= end) continue;  // 0x735B20
                // Flag bit 9: a place of the page, so the panel is a window onto a
                // larger picture (0x735C15; 0x742E00 adds the panel's position).
                const bool on_page = (s.flags & 0x200u) != 0;
                auto at = panel_rect(s.rect, on_page, pose);
                if (on_page)
                    at = {at[0] - pose.position[0], at[1] - pose.position[1], at[2] - pose.position[0],
                          at[3] - pose.position[1]};
                Step step;
                step.picture = true;
                step.view.camera = panel.cameras[first + s.index];
                step.view.shows = shows(s.flags);
                step.view.looks = looks_of(panel, frame, p.fraction);
                if (s.flags & 2u) step.view.hold = std::uint64_t{panel.name} << 4 | slot;
                step.view.box = bounds(p, at);
                step.view.clip = common(clip, bounds(p, full));
                step.view.height_over_width = std::abs((at[3] - at[1]) / (at[2] - at[0]));
                if (empty(step.view.clip) || !std::isfinite(step.view.height_over_width)) continue;
                out.steps.push_back(std::move(step));
            }
        }
        out.panels += out.steps.size() != before;
    }
    return out;
}

}  // namespace openusm::world::comic_page

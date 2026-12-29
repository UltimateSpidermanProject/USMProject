#include "world/hud_widgets.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>

#include "world/mission_natives.h"

namespace openusm::world::hud {

ThugHealthDraw thug_health_draw(const ThugHealthInput& input, int blink_counter) noexcept {
    ThugHealthDraw out;
    const auto on = [&](ThugIcon icon) { out.on[static_cast<std::size_t>(icon)] = true; };
    // 0x61B85D..0x61B882: fucompp hit_points vs 0.0 (0x871780); only an
    // exact zero takes the knocked-out branch.
    if (input.hit_points == 0.0f) {
        // 0x61B888: subdual > 0 -> the skull alone.
        if (input.subdual > 0.0f) {
            on(ThugIcon::Skull);
            return out;
        }
        // 0x61B8CC..0x61B96F: colours and skull off, the web blinks. Its
        // period shortens while the unconscious state runs out:
        // ftol((1 - t / T) * 20), at least 4; otherwise 20.
        int period = kThugWebBlinkDefaultPeriod;
        if (input.unconscious) {
            const float t = input.unconscious_duration != 0.0f
                ? input.unconscious_time / input.unconscious_duration : 0.0f;
            period = std::max(kThugWebBlinkMinimumPeriod, retail_ftol((1.0f - t) * kThugWebBlinkPeriodScale));
        }
        out.blink_period = period;
        // 0x61B951..0x61B967: TurnOn(counter < period / 2), C integer halving.
        if (blink_counter < period / 2) on(ThugIcon::Web);
        return out;
    }
    // 0x61B97A..0x61BA13: the colour from hit_points / max_hit_points.
    const double ratio = static_cast<double>(input.hit_points / input.max_hit_points);
    if (ratio < kThugRedBelow) on(ThugIcon::Red);
    else if (ratio < kThugYellowBelow) on(ThugIcon::Yellow);
    else on(ThugIcon::Green);
    return out;
}

int ThugHealthSlots::allocate() noexcept {
    for (int i = 0; i < kThugHealthSlotCount; ++i) {
        auto& s = slots_[static_cast<std::size_t>(i)];
        if (s.active) continue;
        s = ThugHealthSlot{};
        s.active = true;
        s.visible = true;
        s.blink_period = kThugWebBlinkDefaultPeriod;
        return i;
    }
    return -1;
}

void ThugHealthSlots::release(int slot) noexcept {
    if (auto* s = this->slot(slot)) s->active = false;
}

void ThugHealthSlots::set_entity(int slot, std::uint32_t entity) noexcept {
    if (auto* s = this->slot(slot); s && entity) s->entity = entity;
}

void ThugHealthSlots::set_visible(int slot, bool visible) noexcept {
    if (auto* s = this->slot(slot)) s->visible = visible;
}

void ThugHealthSlots::update() noexcept {
    for (auto& s : slots_) {
        if (!s.visible || !s.active) continue;
        const int previous = s.blink_counter++;
        if (previous >= s.blink_period) s.blink_counter = 0;
    }
}

ThugHealthSlot* ThugHealthSlots::slot(int index) noexcept {
    if (index < 0 || index >= kThugHealthSlotCount) return nullptr;
    auto& s = slots_[static_cast<std::size_t>(index)];
    return s.active ? &s : nullptr;
}

const ThugHealthSlot* ThugHealthSlots::slot(int index) const noexcept {
    if (index < 0 || index >= kThugHealthSlotCount) return nullptr;
    const auto& s = slots_[static_cast<std::size_t>(index)];
    return s.active ? &s : nullptr;
}

int ThugHealthSlots::active_count() const noexcept {
    return static_cast<int>(std::count_if(slots_.begin(), slots_.end(), [](const auto& s) { return s.active; }));
}

float thug_health_scale(float distance, const ThugHealthScaleOptions& options) noexcept {
    float min_distance = static_cast<float>(options.min_distance);
    float max_distance = static_cast<float>(options.max_distance);
    float min_scale = static_cast<float>(options.min_percent) * 0.01f;  // 0x870F1C
    // 0x61B606..0x61B658: an invalid set falls back to 1, 11 and 0.5.
    if (min_distance < 1.0f || max_distance <= min_distance || min_scale <= 0.0f || min_scale > 1.0f) {
        min_distance = 1.0f;
        max_distance = 11.0f;
        min_scale = 0.5f;
    }
    const float d = std::clamp(distance, min_distance, max_distance);
    // 0x61B6FD..0x61B70C divides by the maximum distance, not the span.
    const float t = (d - min_distance) / max_distance;
    return (1.0f - t) * (1.0f - min_scale) + min_scale;
}

Vec3 thug_health_anchor(const Vec3& origin, const std::optional<Vec3>& head,
                        const std::optional<float>& radius) noexcept {
    if (head) return {(*head)[0], (*head)[1] + 0.9f, (*head)[2]};
    if (radius) return {origin[0], origin[1] + *radius * 0.5f, origin[2]};
    return {origin[0], origin[1] + 1.2f, origin[2]};
}

bool thug_health_visible(const Vec3& eye, const Vec3& anchor, const std::optional<Vec3>& head,
                         const std::function<bool(const Vec3&, const Vec3&)>& line_clear) {
    return line_clear(eye, anchor) && (!head || line_clear(eye, *head));
}

Rgb poi_icon_color(int type) noexcept {
    switch (type) {
        case 0: return {0x52, 0x7A, 0xB7};
        case 1: return {0xE6, 0xD0, 0x3F};
        case 2: return {0x96, 0x28, 0x26};
        case 3: case 4: return {0x6D, 0x31, 0xC7};
        case 5: return {0xE5, 0x89, 0xEB};
        case 6: return {0xC9, 0x36, 0xA8};
        case 7: return {0xD9, 0xED, 0x6C};
        case 8: return {0xEF, 0xD8, 0x41};
        case 9: return {0x60, 0x57, 0x1A};
        case 10: return {0x74, 0xC5, 0xC4};
        case 11: case 12: return {0xE5, 0x79, 0x18};
        case 13: case 14: return {0x24, 0xDD, 0x26};
        case 15: case 16: return {0xD5, 0x3B, 0x3B};
        case 17: case 18: return {0x20, 0xD2, 0xCE};
        case 19: return {0xD1, 0xBA, 0xBA};
        default: return {0xC8, 0xC8, 0xC8};  // 0x63ABEE (type > 19, ja 0x63AD29)
    }
}

std::string_view poi_icon_quad(int type) noexcept {
    return type == 0 ? std::string_view("map_icon_spidey") : std::string_view("map_icon_others");
}

bool poi_icon_has_ring(int type) noexcept { return type == 15 || type == 16; }

bool poi_icon_grants_health_widget(int type) noexcept { return type == 2; }

std::uint32_t EntityTrackers::create(std::uint32_t entity) {
    const auto id = next_++;
    EntityTracker tracker;
    tracker.entity = entity;
    trackers_.emplace_back(id, tracker);
    return id;
}

void EntityTrackers::destroy(std::uint32_t tracker) {
    const auto it = std::find_if(trackers_.begin(), trackers_.end(), [&](const auto& t) { return t.first == tracker; });
    if (it == trackers_.end()) return;
    if (it->second.health_slot >= 0) slots_->release(it->second.health_slot);
    trackers_.erase(it);
}

EntityTracker* EntityTrackers::get(std::uint32_t tracker) {
    const auto it = std::find_if(trackers_.begin(), trackers_.end(), [&](const auto& t) { return t.first == tracker; });
    return it == trackers_.end() ? nullptr : &it->second;
}

const EntityTracker* EntityTrackers::find(std::uint32_t tracker) const {
    const auto it = std::find_if(trackers_.begin(), trackers_.end(), [&](const auto& t) { return t.first == tracker; });
    return it == trackers_.end() ? nullptr : &it->second;
}

// 0x618E60: only a poi of type 2 holds a health slot. Turning on allocates a
// slot the first time and binds the entity (0x60E3B0, 0x60E410), then sets
// its visible byte; turning off releases the slot (0x60E3F0).
void EntityTrackers::health_widget(EntityTracker& tracker, bool on) {
    if (!poi_icon_grants_health_widget(tracker.poi_type)) return;
    if (on) {
        if (tracker.health_slot < 0) {
            tracker.health_slot = slots_->allocate();
            slots_->set_entity(tracker.health_slot, tracker.entity);
        }
        slots_->set_visible(tracker.health_slot, true);
        return;
    }
    if (tracker.health_slot >= 0) {
        slots_->release(tracker.health_slot);
        tracker.health_slot = -1;
    }
}

void EntityTrackers::set_poi_icon(std::uint32_t tracker, int type) {
    auto* t = get(tracker);
    if (!t) return;
    // 0x641120: a different type rebuilds the poi object, enabled again, then
    // 0x641225 always calls 0x618E60(1).
    if (t->poi_type != type) t->mini_map_active = true;
    t->poi_type = type;
    health_widget(*t, true);
}

void EntityTrackers::set_poi_active(std::uint32_t tracker, bool on) {
    if (auto* t = get(tracker)) t->poi_active = on;
}

void EntityTrackers::set_mini_map_active(std::uint32_t tracker, bool on) {
    if (auto* t = get(tracker)) t->mini_map_active = on;
}

void EntityTrackers::set_health_widget_active(std::uint32_t tracker, bool on) {
    if (auto* t = get(tracker)) health_widget(*t, on);
}

std::optional<std::uint32_t> EntityTrackers::arrow_target(const std::function<bool(std::uint32_t)>& alive) const {
    for (const auto& [id, tracker] : trackers_)
        if (tracker.poi_active && alive(tracker.entity)) return tracker.entity;
    return std::nullopt;
}

Vec3 us_arrow_position(const Vec3& hero, const Vec3& hero_up, const Vec3& hero_forward) noexcept {
    Vec3 out{};
    for (std::size_t i = 0; i < 3; ++i)
        out[i] = hero[i] + hero_forward[i] * kUsArrowForward + hero_up[i] * kUsArrowUp;
    return out;
}

float us_arrow_spin(float angle, float dt, bool paused) noexcept {
    if (paused) return angle;
    angle += dt * kUsArrowSpinRate;
    // 0x63559D..0x6355AA: fcomp 2pi; test ah,0x41; jne keeps the angle while
    // it is <= 2pi, otherwise it is stored as 0.
    return angle <= kUsArrowSpinWrap ? angle : 0.0f;
}

std::array<float, 16> us_arrow_transform(const Vec3& position, const Vec3& target, float spin) noexcept {
    Vec3 z{target[0] - position[0], target[1] - position[1], target[2] - position[2]};
    const float length_squared = z[0] * z[0] + z[1] * z[1] + z[2] * z[2];
    // 0x5BDFE0 normalizes above the length-squared threshold at 0x86F854.
    // Use a stable orientation when two native positions coincide.
    if (length_squared <= 1e-10f || !std::isfinite(length_squared)) {
        z = {0, 0, 1};
    } else {
        const float length = std::sqrt(length_squared);
        for (auto& component : z) component /= length;
    }
    Vec3 x{}, y{};
    // PC 0x5BE054..0x5BE0F3 uses a fixed basis within 0.0001 of either pole.
    if (std::abs(z[1]) > 0.9999f) {
        const float direction = std::copysign(1.0f,z[1]);
        x = {1, 0, 0};
        y = {0, 0, -direction};
        z = {0, direction, 0};
    } else {
        const float horizontal = std::hypot(z[0],z[2]);
        x = {z[2]/horizontal, 0, -z[0]/horizontal};
        y = {z[1]*x[2], z[2]*x[0]-z[0]*x[2], -z[1]*x[0]};
    }
    // 0x5BD480: rotation of angle `spin` in the local x/y plane.
    const float c = std::cos(spin), s = std::sin(spin);
    Vec3 rx{}, ry{};
    for (std::size_t i = 0; i < 3; ++i) {
        rx[i] = c * x[i] - s * y[i];
        ry[i] = s * x[i] + c * y[i];
    }
    return {rx[0], rx[1], rx[2], 0, ry[0], ry[1], ry[2], 0, z[0], z[1], z[2], 0,
            position[0], position[1], position[2], 1};
}

namespace {

void trim(std::string& s) {
    constexpr std::string_view blanks = " \n\t\r";  // 0x891264
    const auto first = s.find_first_not_of(blanks);
    if (first == std::string::npos) {
        s.clear();
        return;
    }
    s = s.substr(first, s.find_last_not_of(blanks) - first + 1);
}

}  // namespace

WrappedText make_box_lines(std::string_view text, float max_width, int font,
                           const std::function<float(std::string_view, int)>& measure) {
    WrappedText out;
    out.final_font = font;
    if (font == 6) return out;  // 0x62EAEB
    std::string line;
    float line_width = 0.0f;
    std::size_t pos = 0;
    while (pos < text.size()) {
        const auto rest = text.substr(pos);
        const auto len = std::min(rest.find_first_of(" -\n\r"), rest.size());  // strcspn 0x895888
        std::string word(rest.substr(0, len));
        pos += len;
        const char c = pos < text.size() ? text[pos] : '\0';
        if (c) ++pos;
        bool newline = false;
        if (c == '-') word += '-';
        else if (c == ' ') word += ' ';
        else if (c == '\n') newline = true;
        // 0x62EBCE: strncmp(word, "\f[", 2) == 0 -> font switch.
        if (word.size() >= 2 && word[0] == '\f' && word[1] == '[') {
            font = std::atoi(word.c_str() + 2);
            word = word.size() > 4 ? word.substr(4) : std::string();
        }
        float width = measure(word, font);
        const float candidate = line_width + width;
        if (candidate <= max_width) {
            if (!newline) {
                line += word;            // 0x41FC00
                line_width = candidate;
                continue;
            }
            // 0x62EDEE: the word ends the line, the next one starts empty.
            line += word;
            word.clear();
            line_width = 0.0f;
        } else {
            if (newline) {
                word += ' ';
                width = measure(word, font);
            }
            line_width = width;
        }
        // 0x62ECA0..0x62ED1F: commit the trimmed line, start with the word.
        trim(line);
        out.lines.push_back(line);
        line = word;
    }
    // 0x62ED34..0x62EDB1: the last line counts only when it is not empty.
    trim(line);
    if (!line.empty()) out.lines.push_back(line);
    out.final_font = font;
    return out;
}

std::size_t make_box_kept_lines(std::size_t lines, std::uint32_t max_lines) noexcept {
    return std::min<std::size_t>(lines, max_lines);
}

TextLineOrigin text_line_origin(std::size_t index, std::size_t count, float line_width, float x0, float y0,
                                float spacing, float glyph_height, std::uint32_t flags) noexcept {
    TextLineOrigin out{};
    // 0x618396..0x6183CF
    if (flags & 0x10u) out.x = x0;
    else if (flags & 0x20u) out.x = x0 - line_width;
    else out.x = x0 - line_width * 0.5f;
    const auto i = static_cast<float>(index);
    const auto n = static_cast<float>(count);
    // 0x6183D3..0x61844B
    if (flags & 0x40u) out.y = i * spacing + y0;
    else if (flags & 0x80u) out.y = (i - n + 1.0f) * spacing + y0 - glyph_height;
    else out.y = ((i + 0.5f) - n * 0.5f) * spacing + y0 - glyph_height * 0.5f;
    // 0x965BDC is a global; its file-image value is used (INFERENCE: not
    // seen written at run time).
    out.y -= 3.223851672373712e-05f;
    return out;
}

bool dialog_uses_scroll_text(std::size_t lines, std::uint32_t generic_max_lines) noexcept {
    return lines > generic_max_lines;  // 0x60D9FB..0x60DA03: jle takes the generic text
}

float dialog_scroll_move(float at, int direction, float frames, float travel) noexcept {
    return std::clamp(at + static_cast<float>(direction) * kDialogScrollStep * frames, 0.0f, std::max(travel, 0.0f));
}

float dialog_scroll_offset(float at, float travel, float text_height, float window) noexcept {
    return travel > 0 ? -(text_height - window) * (at / travel) : 0.0f;
}

float threat_meter_scale(float distance) noexcept {
    constexpr float nearest = 1, furthest = 11, smallest = 0.5f;
    const float gone = (std::clamp(distance, nearest, furthest) - nearest) / furthest;
    return (1 - gone) * (1 - smallest) + smallest;
}

int threat_meter_tick(float state) noexcept {
    const int step = static_cast<int>((1 - state) * 25);  // 0x87F1BC
    return step == 25 ? 2 * step - 2 : 2 * step;
}

ThreatGauge threat_meter_gauge(float state, std::size_t gauge) noexcept {
    const float low = 0.75f - 0.25f * static_cast<float>(gauge), half = low + 0.125f;
    if (state >= low + 0.25f) return {};
    if (state <= low) return {ThreatGauge::Shape::Hidden, 0};
    const bool outer = state > half;
    // 0x64A650 with (state - start) * 2 pi (0x87EE00).
    return {outer ? ThreatGauge::Shape::Outer : ThreatGauge::Shape::Trailing,
            std::clamp(1 - std::tan((state - (outer ? half : low)) * 6.2831855f), 0.0f, 1.0f)};
}

ThreatPlace threat_meter_place(float right, float up, float ahead, float tan_x, float tan_y, float extra) noexcept {
    constexpr float pi = 3.1415927f, r = 15;  // half of +0x134
    const float left = 50 + r - extra, far_right = 590 - r + extra;
    const auto screen = [&](float x, float y, float z) {
        return std::array<float, 2>{320 + x / z / tan_x * (320 + extra), 240 - y / z / tan_y * 240};
    };
    ThreatPlace out;
    bool inside = ahead > 0;
    if (inside) {
        const auto at = screen(right, up, ahead);
        out.x = at[0], out.y = at[1];
        inside = out.x >= left && out.x <= far_right;
    }
    if (!inside) {
        // Turned about the camera's up until 0.84 (0x895078) of half the lens from ahead.
        const float flat = std::max(std::hypot(right, ahead), 1e-4f), limit = std::atan(tan_x) * 0.84f;
        const bool to_left = right < 0;
        const auto at = screen((to_left ? -1.0f : 1.0f) * flat * std::sin(limit), up, flat * std::cos(limit));
        out.x = at[0], out.y = at[1];
        out.arrow = to_left ? 0.0f : pi;
    }
    if (out.y < 40 + r) out.y = 40 + r, out.arrow = pi / 2;
    else if (out.y > 440 - r) out.y = 440 - r, out.arrow = 4.7123890f;
    return out;
}

}  // namespace openusm::world::hud

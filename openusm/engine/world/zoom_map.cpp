#include "world/zoom_map.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace openusm::world::zoom_map {
namespace {

float distance2(const Vec3& a, const Vec3& b) noexcept {
    const float x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
    return x * x + y * y + z * z;
}

}  // namespace

std::string icon_quad(Icon icon, bool small) {
    static constexpr const char* kNames[]{"hero", "citizen", "enemy", "mission_start", "mission_waypoint",
        "race_start", "race_waypoint", "storm_start", "storm_waypoint", "hospital", "boss", "venom", "combat",
        "combat_waypoint", "medal_indicator"};
    return std::string(small ? "zm_icon_2000_" : "zm_icon_0500_") + kNames[static_cast<std::size_t>(icon)];
}

std::optional<Icon> dot_icon(int type) noexcept {
    switch (type) {  // 0x636A40: type - 1 -> case
        case 1: return Icon::Boss;
        case 2: return Icon::Enemy;
        case 4: return Icon::RaceWaypoint;
        case 6: return Icon::Citizen;
        case 12: return Icon::StormWaypoint;
        case 13: return Icon::MissionStart;
        case 14: return Icon::MissionWaypoint;
        case 18: return Icon::CombatWaypoint;
        case 19: return Icon::Hospital;
        default: return std::nullopt;
    }
}

std::optional<Icon> token_icon(int token_type) noexcept {
    switch (token_type) {
        case 4: case 5: return Icon::RaceStart;
        case 6: return Icon::Combat;
        case 8: return Icon::StormStart;
        default: return std::nullopt;
    }
}

Filter icon_filter(Icon icon) noexcept {
    switch (icon) {
        case Icon::Citizen: return Filter::Citizen;
        case Icon::Enemy: return Filter::Enemy;
        case Icon::MissionStart: case Icon::MissionWaypoint: return Filter::Mission;
        case Icon::RaceStart: case Icon::RaceWaypoint: case Icon::MedalIndicator: return Filter::Race;
        case Icon::StormStart: case Icon::StormWaypoint: return Filter::Storm;
        case Icon::Hospital: return Filter::Hospital;
        case Icon::Boss: return Filter::Boss;
        case Icon::Combat: case Icon::CombatWaypoint: return Filter::Combat;
        case Icon::Hero: case Icon::Venom: break;
    }
    return Filter::Hero;
}

float icon_scale(float height) noexcept {
    return height > kLevelHeight ? 1.0f - kIconShrink * (height / kLevelHeight - 1.0f) : 1.0f;
}

std::optional<Icon> activity_start(std::string_view script) noexcept {
    if (script == "lm_storm_races") return Icon::StormStart;
    if (script == "trick_race" || script == "venom_trick_race") return Icon::RaceStart;
    if (script.find("combat_tour") != std::string_view::npos) return Icon::Combat;
    return std::nullopt;
}

LegendState roam_legend(bool venom, std::string_view script, int type, int status, bool mapped_objective) noexcept {
    if (script.empty() || status == 2 || script == "ca01_moving_civs" || script == "ca03_vehicles")
        return {venom,false,-1};
    // The pause menu and the map use different numbers for some activities.
    // Use the actual activity, including the time before its first checkpoint.
    const auto activity = activity_start(script);
    if (activity == Icon::StormStart) type = 7;
    else if (activity == Icon::RaceStart) type = 3;
    else if (activity == Icon::Combat) type = 5;
    else if (!mapped_objective) return {venom,false,-1};
    return {venom,true,type};
}

std::vector<LegendRow> legend(const LegendState& state) {
    std::vector<LegendRow> rows{{kTextAll, std::nullopt, Filter::All}};
    const auto add = [&](unsigned text, Icon icon) { rows.push_back({text, icon, icon_filter(icon)}); };
    const int type = state.mission_type;
    if (state.venom) {  // 0x621860
        add(kTextVenom, Icon::Venom);
        if (!state.mission) {
            add(kTextRace, Icon::RaceStart);
        } else if (type == 4) {
            add(kTextMission, Icon::MissionWaypoint);
            add(kTextEnemy, Icon::Enemy);
            add(kTextBoss, Icon::Boss);
        } else {
            add(kTextEnemy, Icon::Enemy);
            if (type == 3 || type == 6) add(kTextRace, Icon::RaceWaypoint);
        }
        return rows;
    }
    add(kTextSpiderMan, Icon::Hero);  // 0x621410
    if (!state.mission) {
        add(kTextMission, Icon::MissionStart);
        add(kTextRace, Icon::RaceStart);
        add(kTextCombat, Icon::Combat);
        add(kTextStorm, Icon::StormStart);
    } else if (type == 4) {
        add(kTextMission, Icon::MissionWaypoint);
        add(kTextCitizen, Icon::Citizen);
        add(kTextEnemy, Icon::Enemy);
        add(kTextBoss, Icon::Boss);
    } else {
        add(kTextCitizen, Icon::Citizen);
        add(kTextEnemy, Icon::Enemy);
        if (type == 3 || type == 6) add(kTextRace, Icon::RaceWaypoint);
        else if (type == 7) add(kTextStorm, Icon::StormWaypoint);
        else if (type == 5 || type == 2) add(kTextCombat, Icon::CombatWaypoint);
        else if (type == 1) add(kTextHospital, Icon::Hospital);
    }
    return rows;
}

int Destination::minimap_type() const noexcept {
    switch (icon) {
        case Icon::RaceStart: return 4;
        case Icon::StormStart: return 12;
        case Icon::Combat: return 18;
        default: return 0;
    }
}

bool ZoomMap::tracking(const Destination& d) const noexcept {
    return destination_ && destination_->icon == d.icon && destination_->position == d.position;
}

bool ZoomMap::toggle_destination(const Destination& d) noexcept {
    if (!open() || !shows_starts_ || !d.minimap_type()) return false;
    if (tracking(d)) destination_.reset();
    else destination_ = d;
    return true;
}

void ZoomMap::update_destination(const Vec3& hero, bool activity_started) noexcept {
    if (!destination_) return;
    // Match the city's three-dimensional token trigger, including its height.
    if (activity_started || distance2(hero,destination_->position) < 1.75f*1.75f) destination_.reset();
}

void ZoomMap::start(const Pose& game_camera, const Vec3& hero, const LegendState& state) {
    if (active()) return;
    pose_ = saved_ = game_camera;
    // 0x6192B5..0x6193A4: the look point lies on the view line, as far from
    // the camera as the hero is.
    Vec3 forward{};
    for (std::size_t i = 0; i < 3; ++i) forward[i] = game_camera.look[i] - game_camera.eye[i];
    const float length = std::sqrt(distance2(forward, {}));
    const float reach = std::sqrt(distance2(hero, game_camera.eye));
    if (length > 0)
        for (std::size_t i = 0; i < 3; ++i) saved_.look[i] = saved_.eye[i] + forward[i] / length * reach;
    pose_.look = look_target_ = saved_.look;
    open_ = true;
    returning_ = false;
    speed_ = 5.0f;
    sounds_.push_back(kSlideIn);
    set_level(0);
    rows_ = legend(state);
    shows_starts_ = !state.mission;
    legend_visible_ = false;
    selected_ = 0;
    repeat_ = highlight_time_ = accumulator_ = 0;
    pending_ = {};
    splash_time_.reset();
    shown_height_ = -1;
}

void ZoomMap::set_level(int level) {
    level = std::clamp(level, kMinLevel, kMaxLevel);
    if (level != level_) sounds_.push_back(kZoomSound);
    level_ = level;
    target_ = {pose_.eye[0], static_cast<float>(level) * kLevelHeight, pose_.eye[2]};
    moving_ = true;
}

void ZoomMap::close() {
    sounds_.push_back(kSlideOut);
    open_ = false;
    look_target_ = saved_.look;
    target_ = {saved_.eye[0], target_[1], saved_.eye[2]};
    moving_ = returning_ = true;
}

void ZoomMap::toggle_row() {
    if (selected_ == 1 || selected_ >= rows_.size()) return;  // the hero's row stays on
    auto& flag = filters_[static_cast<std::size_t>(rows_[selected_].filter)];
    flag = !flag;
    if (selected_ == 0)
        for (std::size_t i = 2; i < rows_.size(); ++i) filters_[static_cast<std::size_t>(rows_[i].filter)] = flag;
}

void ZoomMap::scroll_legend(float axis) {
    if (std::abs(axis) < 0.25f) {
        repeat_ = 0;
        return;
    }
    if (repeat_ == 0 || repeat_ >= 0.2f) {
        const auto count = rows_.size();
        selected_ = axis < 0 ? (selected_ + 1) % count : (selected_ + count - 1) % count;
        highlight_time_ = 0;
    }
    repeat_ = repeat_ < 0.2f ? repeat_ + kFrame : 0.0001f;  // 0x8930E4
}

bool ZoomMap::approach() {
    const float step = 1.0f / speed_;
    const float left = std::sqrt(distance2(target_, pose_.eye));
    const float eye_step = left > 0 && left * step < 0.5f ? std::min(1.0f, 0.5f / left) : step;
    for (std::size_t i = 0; i < 3; ++i) {
        pose_.eye[i] += (target_[i] - pose_.eye[i]) * eye_step;
        pose_.look[i] += (look_target_[i] - pose_.look[i]) * step;
    }
    return distance2(target_, pose_.eye) < 0.001f * 0.001f && distance2(look_target_, pose_.look) < 0.01f * 0.01f;
}

void ZoomMap::frame(const Input& input, const Vec3& right, const Vec3& up) {
    if (open_) {
        if (input.toggle || input.close) close();
        else if (legend_visible_ && input.zoom_in) toggle_row();
        else if (!legend_visible_ && input.zoom_in) set_level(level_ - 1);
        else if (!legend_visible_ && input.zoom_out) set_level(level_ + 1);
        if (open_ && input.legend) legend_visible_ = !legend_visible_;
        if (open_ && legend_visible_) scroll_legend(input.pan_y);
    }
    if (moving_) {
        const bool arrived = approach();
        if (returning_) {
            const float left = distance2(target_, pose_.eye);
            if (left < 10000.0f) {          // 0x871B3C
                returning_ = false;
                target_ = saved_.eye;
                speed_ = 5.0f;
            } else if (left < 250000.0f) {  // 0x895C24
                target_[1] -= 10.0f;
                speed_ = 2.5f;
            }
        } else if (arrived) {
            moving_ = false;
        }
    } else if (open_) {
        const float scale = static_cast<float>(level_);
        const float x = (legend_visible_ ? 0.0f : input.pan_x * kPan) - input.drag_x;
        const float y = (legend_visible_ ? 0.0f : input.pan_y * kPan) + input.drag_y;
        Vec3 next = pose_.eye;
        for (std::size_t i = 0; i < 3; ++i) next[i] += (right[i] * x + up[i] * y) * scale;
        next[0] = std::clamp(next[0], -1300.0f, 600.0f);
        next[1] = target_[1];
        next[2] = std::clamp(next[2], -1600.0f, 1600.0f);
        for (std::size_t i = 0; i < 3; i += 2) {
            pose_.look[i] += next[i] - pose_.eye[i];
            look_target_[i] = pose_.look[i];
        }
        pose_.eye = target_ = next;
    }
    highlight_time_ += kFrame;
    if (splash_time_) *splash_time_ += kFrame;
    const int height = static_cast<int>(std::floor(pose_.eye[1] + 0.5f));
    if (height != shown_height_) {
        const bool level = height == 500 || height == 1000 || height == 1500 || height == 2000;
        splash_time_ = level ? std::optional<float>(0.0f) : std::nullopt;
        shown_height_ = height;
    }
}

void ZoomMap::step(const Input& input, float seconds, const Vec3& right, const Vec3& up) {
    if (!active()) return;
    pending_.toggle |= input.toggle;
    pending_.close |= input.close;
    pending_.zoom_in |= input.zoom_in;
    pending_.zoom_out |= input.zoom_out;
    pending_.legend |= input.legend;
    pending_.drag_x += input.drag_x;
    pending_.drag_y += input.drag_y;
    accumulator_ = std::min(accumulator_ + seconds, 0.25f);
    while (accumulator_ >= kFrame && active()) {
        accumulator_ -= kFrame;
        auto now = std::exchange(pending_, {});
        now.pan_x = input.pan_x;
        now.pan_y = input.pan_y;
        frame(now, right, up);
    }
}

std::vector<std::string_view> ZoomMap::take_sounds() { return std::exchange(sounds_, {}); }

}  // namespace openusm::world::zoom_map

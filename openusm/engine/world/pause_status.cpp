#include "world/pause_status.h"

#include <cmath>
#include <cstdio>

namespace openusm::world::pause {

const std::array<StatusField,17> kAwardFields{{
    {"SPEED_DEMON",0x6E}, {"YOURE_AMAZING",0x6F}, {"ERRAND_BOY",0x70}, {"BETTER_TO_DO",0x71},
    {"FANBOY",0x72}, {"ANGSTY",0x73}, {"SECRET_IDENTITY",0x74}, {"STYLE",0x75}, {"FASHION",0x76},
    {"PICTURES",0x77}, {"BUNNY",0x78}, {"CLOBBER",0x79}, {"SCRAP_HEAP",0x7A}, {"SILVER_SPOON",0x7B},
    {"KUNG_FU_FIGHTING",0x7C}, {"BIG_TIME_SUPER_HERO",0x7D}, {"ENJOY_THE_SUNSHINE",0x7E},
}};

const std::array<StatusField,21> kStatFields{{
    {"TIME_PLAYED",0x80}, {"STORY_PERCENT_COMPLETE",0x84}, {"STORY_MISSION_FAILURES",0x88},
    {"STORY_MISSIONS_COMPLETED",0x8C}, {"SPIDEY_RACES_COMPLETED",0x90}, {"MILES_RUN_SPIDEY",0x94},
    {"MILES_CRAWLED_SPIDEY",0x98}, {"MILES_WEB_SWINGING",0x9C}, {"MILES_WEB_ZIPPING",0xA0},
    {"WEB_FLUID_USED",0xA4}, {"YANCY_DEFEATED",0xA8}, {"DIE_CASTEDEFEATED",0xAC},
    {"HIGH_ROLLERSDEFEATED",0xB0}, {"FOU_TOU_BANGDEFEATED",0xB4}, {"VENOM_RACES_COMPLETED",0xB8},
    {"MILES_RUN_VENOM",0xBC}, {"MILES_CRAWLED_VENOM",0xC0}, {"MILES_LOCOMOTION_JUMPED",0xC4},
    {"PEOPLE_EATEN",0xC8}, {"CARS_THROWN",0xCC}, {"VENOM_HOT_PERSUIT",0xD0},
}};

const std::array<StatusField,4> kGoalCounts{{
    {"TOKENS_COLLECTED_COUNT",0xD4}, {"RACE_POINTS_EARNED_COUNT",0xD8},
    {"COMBAT_TOURS_COMPLETED_COUNT",0xDC}, {"CITY_EVENTS_COMPLETED_COUNT",0xE0},
}};
const std::array<StatusField,4> kGoalMaxima{{
    {"TOKENS_COLLECTED_MAX",0xE4}, {"RACE_POINTS_EARNED_MAX",0xE8},
    {"COMBAT_TOURS_COMPLETED_MAX",0xEC}, {"CITY_EVENTS_COMPLETED_MAX",0xF0},
}};
const std::array<StatusField,4> kGoalTotalCounts{{
    {"TOKENS_COLLECTED_TOT_COUNT",0xF4}, {"RACE_POINTS_EARNED_TOT_COUNT",0xF8},
    {"COMBAT_TOURS_COMPLETED_TOT_COUNT",0xFC}, {"CITY_EVENTS_COMPLETED_TOT_COUNT",0x100},
}};
const std::array<StatusField,4> kGoalTotalMaxima{{
    {"TOKENS_COLLECTED_TOT_MAX",0x104}, {"RACE_POINTS_EARNED_TOT_MAX",0x108},
    {"COMBAT_TOURS_COMPLETED_TOT_MAX",0x10C}, {"CITY_EVENTS_COMPLETED_TOT_MAX",0x110},
}};

float SuperJumpDistance::step(bool jumping, int jump_type, const Vec3& position, const Vec3& up) noexcept {
    float metres = 0;
    if (jumping && !jumping_) first_ = position;
    if (!jumping && jumping_ && type_ >= 15 && type_ <= 18) {
        Vec3 d{first_[0]-position[0],first_[1]-position[1],first_[2]-position[2]};
        const float along = d[0]*up[0]+d[1]*up[1]+d[2]*up[2];  // 0x58FFE0
        for (std::size_t i = 0; i < 3; ++i) d[i] -= along*up[i];
        metres = std::sqrt(d[0]*d[0]+d[1]*d[1]+d[2]*d[2]);
    }
    if (jumping) type_ = jump_type;
    jumping_ = jumping;
    return metres;
}

bool stat_is_float(int row) noexcept { return (row >= 5 && row <= 9) || (row >= 15 && row <= 17); }

bool StatusCursor::up(int rows, int visible) noexcept {
    if (rows <= 0) return false;  // an empty log
    const int before = nav ? -1 : row;
    if (nav) {  // 0x61D159: back from the bar to the last row
        nav = false;
        row = rows - 1;
        first = rows > visible ? rows - visible : 0;
    } else if (row > first) {
        --row;
    } else if (first > 0) {  // 0x61D88D
        --first;
        --row;
    } else {
        nav = true;          // 0x61D13A
        return false;        // element unchanged: no sound (0x61D1CB)
    }
    return row != before;
}

bool StatusCursor::down(int rows, int visible) noexcept {
    if (rows <= 0) return false;
    const int before = nav ? -1 : row;
    if (nav) {  // 0x61D2FC: from the bar to the first row
        nav = false;
        row = first = 0;
    } else if (row >= rows - 1) {
        nav = true;          // 0x61D2DD
        return false;
    } else {
        ++row;
        if (row >= first + visible) ++first;  // 0x61D91F
    }
    return row != before;
}

int StatusPage::rows(StatusMode mode) noexcept {
    return mode == StatusMode::Awards ? 17 : mode == StatusMode::Stats ? 21 : 4;  // 0x610180
}

std::string StatusPage::header() const {
    return text(mode == StatusMode::Awards ? 151u : mode == StatusMode::Stats ? 223u : 275u);
}

std::string StatusPage::left(int row) const {
    if (row < 0 || row >= rows(mode)) return {};
    const auto r = static_cast<unsigned>(row);
    if (mode == StatusMode::Awards) return text(154u + r);                   // 0x60EB90
    if (mode == StatusMode::Stats) return text(r < 4 ? 224u + r : 185u + r);  // 0x60F1A0: 224..227, 189..205
    return text(276u + r);                                                    // 0x60F980
}

std::string StatusPage::right(int row) const {
    if (row < 0 || row >= rows(mode)) return {};
    const auto r = static_cast<std::size_t>(row);
    if (mode == StatusMode::Awards) return text(value(kAwardFields[r]) != 0 ? 152u : 153u);  // 0x60EEA0
    char out[64];
    if (mode == StatusMode::Stats) {
        std::snprintf(out, sizeof out, "%d", static_cast<int>(value(kStatFields[r])));
        return out;
    }
    const auto& counts = episode_goals ? kGoalCounts : kGoalTotalCounts;
    const auto& maxima = episode_goals ? kGoalMaxima : kGoalTotalMaxima;
    std::snprintf(out, sizeof out, "%d / %d", static_cast<int>(value(counts[r])),  // 0x894098
                  static_cast<int>(value(maxima[r])));
    return out;
}

std::string StatusPage::description(int row) const {
    if (row < 0 || row >= rows(mode)) return {};
    const auto r = static_cast<unsigned>(row);
    if (mode == StatusMode::Awards) return text(171u + r);
    if (mode == StatusMode::Stats) return text(r < 4 ? 230u + r : 202u + r);  // 230..233, 206..222
    // 0x60FCD0 always reads the totals.
    const int left_over = static_cast<int>(value(kGoalTotalMaxima[r])) - static_cast<int>(value(kGoalTotalCounts[r]));
    if (left_over <= 0) return text(288u + r);
    if (left_over == 1) return text(284u + r);
    auto format = text(280u + r);
    if (const auto at = format.find("%d"); at != std::string::npos) format.replace(at, 2, std::to_string(left_over));
    return format;
}

bool StatusPage::goal_complete(int row) const {
    if (mode != StatusMode::Goals || row < 0 || row >= 4) return false;
    const auto r = static_cast<std::size_t>(row);
    return value(kGoalCounts[r]) >= value(kGoalMaxima[r]);  // 0x60FE80
}

float StatusPage::scroll_fraction(int row) const noexcept {
    const int last = rows(mode) - 1;
    return last > 0 ? static_cast<float>(row) / static_cast<float>(last) : 0.0f;
}

}  // namespace openusm::world::pause

#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace openusm::world {

// Every chapter is SCRIPT-DRIVEN: its own CHUCK script (world/mission_world)
// creates the entities, triggers, objectives and dialog and ends the chapter
// with RAISE_EVENT MISSION_END / MISSION_END_FAIL.
// CITY_ARENA progression steps without a playable story chapter. These are
// the city breaks, not the cuts or combat phases of the same encounter.
constexpr int city_break_after(std::string_view script) noexcept {
    return script=="s02_workout" ? 35 : script=="v02_wolverine" ? 40 :
           script=="s05_opening_igc" ? 34 : 0;
}

struct CampaignChapter {
    const char* script;
    const char* title;
    bool venom;
    const char* interior;
};

const std::vector<CampaignChapter>& campaign_chapters();
const CampaignChapter* find_campaign_chapter(std::string_view script);
// The hour (g_TOD: 0 day, 1 night, 2 rain, 3 sunset) the city has when a chapter
// starts, before its script or its cut sets another.
[[nodiscard]] int chapter_start_hour(std::string_view script);

// Boss health bar of a chapter: the retail HUD panel (HG_BOSS_*) and the pack
// that carries it; the script shows it for `actor` (turn_on_boss_health).
struct CampaignBossGauge {
    const char* pack;
    const char* panel;
    const char* actor;
};
const CampaignBossGauge* campaign_boss_gauge(std::string_view script);

// How a chapter's CHUCK script ends its boss fight: a thread polls
// get_ifc_num("HIT_POINTS") (slot 7:88, 0x67D3F0) once per frame, and the fight
// is over at `hit_points` or less, whatever the boss's reaction is doing.
// `delay` is the script's own delay() before it moves on (the boss stays on
// screen that long).
struct CampaignBossDefeat {
    int hit_points;
    float delay;
};
// Null where the script does not end the fight on the boss's hit points (S04,
// S06 and S08) or the chapter has no boss.
const CampaignBossDefeat* campaign_boss_defeat(std::string_view script);

struct CampaignInput {
    bool player_alive = true;
    // The script raised MISSION_END (ended) or MISSION_END_FAIL (failed).
    bool script_ended = false;
    bool script_failed = false;
};

struct CampaignProgress {
    float elapsed = 0;
    bool failed = false, complete = false;

    // Returns true once when the mission finishes or fails.
    bool step(const CampaignInput& input, float seconds);
    void retry();
};

} // namespace openusm::world

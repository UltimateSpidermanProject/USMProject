#include "world/campaign.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace openusm::world {

bool campaign_needs_objective(const CampaignChapter& current, const CampaignChapter& next) noexcept {
    using Kind = CampaignChapter::Kind;
    const std::string_view from = current.script, to = next.script;
    // These mission boundaries stay in the story. Use the same rule when
    // restoring old saves that planned a city objective between them.
    if ((from == "s01_fathers_pride" && to == "s02_workout") ||
        (from == "v01_feeding_time" && to == "v02_wolverine") ||
        (from == "s03_rhino_rampage_enc" && to == "s04_rhino_beatdown")) return false;
    return city_break_after(current.script) || (current.kind != Kind::Opening && next.kind != Kind::Closing);
}

CampaignObjective::CampaignObjective(unsigned saved_centimetres) noexcept
    : metres_(static_cast<double>(std::min(saved_centimetres,kPatrolCentimetres)) / 100.0) {}

void CampaignObjective::walk(float east, float north, float seconds) noexcept {
    if (ready()) return;
    if (!std::isfinite(east) || !std::isfinite(north) || !std::isfinite(seconds) || seconds <= 0 || seconds > 0.25f) {
        interrupt();
        return;
    }
    const auto previous = std::exchange(last_position_,std::array{east,north});
    if (!previous) return;
    const auto distance = std::hypot(static_cast<double>(east)-static_cast<double>((*previous)[0]),static_cast<double>(north)-static_cast<double>((*previous)[1]));
    // Respawns and streaming corrections can move the hero across districts in one step.
    if (distance <= 140.0 * static_cast<double>(seconds))
        metres_ = std::min(static_cast<double>(kPatrolMetres),metres_+distance);
}

unsigned CampaignObjective::remaining_metres() const noexcept {
    return static_cast<unsigned>(std::ceil(kPatrolMetres-metres_));
}

unsigned CampaignObjective::saved_centimetres() const noexcept {
    if (ready()) return kPatrolCentimetres;
    return std::min(static_cast<unsigned>(std::lround(metres_*100.0)),kPatrolCentimetres-1);
}

const std::vector<CampaignChapter>& campaign_chapters() {
    // SOURCE_CODE, PCPACK_DIRECTORY: chapter identities were read from
    // CITY_ARENA MSN and its type-16 data.
    //
    // Order (VERIFIED, PCPACK_DIRECTORY + SOURCE_CODE): each CITY_ARENA MSN
    // story condition tests gv_num_current_story == N, and the chapters are
    // sorted by convert_to_progression_step(N) from the S01 CHUCK (the same
    // mapping the episode selector uses): s02 2->1, v01_opening_igc 36->3,
    // v01 3->4, v02 4->5, s03 5->7, s04 6->8, v03_opening_igc 30->9, v03
    // 7->10, s08 11->11, s09_igc1 38->12, v07_opening_igc 31->13, v07 15->14,
    // v08 16->15, s05_opening_igc 25->16, s05 8->18, s06 9->19,
    // v09_opening_igc 32->20, v09 17->21, v09_ending_igc 33->22,
    // s07_opening_igc 27->23, s07 10->24, s07_ending_igc 28->25, v10 18->26,
    // s10 19->27, s11 20->28, v12 23->29, s13 22->30, s13_ending_igc 41 (the
    // step-31 bucket, numbered after s13). Steps 2, 6 and 17 (stories 35, 40,
    // 34) have no story condition in CITY_ARENA (UNKNOWN).
    using Kind = CampaignChapter::Kind;
    static const std::vector<CampaignChapter> chapters{
        {"s01_fathers_pride","Father's Pride",false,""},
        // S02 is script-driven (docs/audits/S02_AUDITORIA.md): the s02_workout script
        // runs the beacon route, the Shocker fight, the muggers and the second
        // wave, and raises MISSION_END itself.
        {"s02_workout","Workout",false,""},
        // N01: the IGC scripts play their own cuts and raise MISSION_END.
        {"v01_opening_igc","Feeding Time: Opening",true,"",Kind::Opening},
        {"v01_feeding_time","Feeding Time",true,""},
        // V02's script runs the Wolverine fight, the wolverine_grapple strength
        // test of world/interaction and the second bar.
        {"v02_wolverine","Wolverine",true,"DG_INT_A"},
        {"s03_rhino_rampage_enc","Rhino Rampage",false,""},
        {"s04_rhino_beatdown","Rhino Beatdown",false,""},
        {"v03_opening_igc","Throw Down: Opening",true,"",Kind::Opening},
        {"v03_throw_down","Throw Down",true,""},
        // Venom at 400 hit points, two cuts, the movie.
        {"s08_class_trip","Class Trip",false,""},
        {"s09_igc1","Riot",false,"",Kind::Closing},
        {"v07_opening_igc","Electro Chase: Opening",true,"",Kind::Opening},
        {"v07_electro_chase","Electro Chase",true,""},
        {"v08_electro_finale","Electro Finale",true,""},
        {"s05_opening_igc","Sky Chase: Opening",false,"",Kind::Opening},
        {"s05_sky_chase","Sky Chase",false,""},
        {"s06_skyscraper_battle","Skyscraper Battle",false,""},
        {"v09_opening_igc","Great Escape: Opening",true,"",Kind::Opening},
        {"v09_great_escape","Great Escape",true,""},
        {"v09_ending_igc","Great Escape: Ending",true,"",Kind::Closing},
        {"s07_opening_igc","Green Goblin: Opening",false,"",Kind::Opening},
        {"s07_gg_vs_spidey","Green Goblin vs. Spider-Man",false,""},
        {"s07_ending_igc","Green Goblin: Ending",false,"",Kind::Closing},
        // V10's script (stage3_init, damage_watcher_p3) is one fight in the pit:
        // graph beetle_v10_phase_3, _4 from 60 % and _6 from 40 % of 225 hit
        // points. It has no objective about BEETLE_DEVICE, a 0.13 m prop the
        // script never names.
        {"v10_beetle_battle","Beetle Battle",true,"CE_INT_A"},
        {"s10_spidey_vs_sable","Spider-Man vs. Silver Sable",false,""},
        {"s11_defend_sable","Defend Sable",false,""},
        {"v12_venvscar","Venom vs. Carnage",true,"ZG_INT_A"},
        {"s13_final_battle","Final Battle",false,""},
        {"s13_ending_igc","Final Battle: Ending",false,"",Kind::Closing}
    };
    return chapters;
}

int chapter_start_hour(std::string_view script) {
    // VERIFIED, CITY_ARENA mission_success @44xx: it sets gv_current_city_tod with
    // the next story number and prepare_open_city_vars() applies it (story 32 at
    // night, 31 and 38 by day). 28 (S07's ending) and 23 (V12) start at once, with
    // no set_time_of_day, so they keep the hour of S07 (1) and of S11 (3).
    if (script == "s01_fathers_pride") return 2;
    if (script == "v09_opening_igc" || script == "s07_ending_igc") return 1;
    if (script == "v12_venvscar") return 3;
    return 0;
}

const CampaignChapter* find_campaign_chapter(std::string_view script) {
    const auto& chapters = campaign_chapters();
    const auto found = std::find_if(chapters.begin(),chapters.end(),
        [&](const auto& chapter) { return script == chapter.script; });
    return found == chapters.end() ? nullptr : &*found;
}

bool CampaignProgress::step(const CampaignInput& input, float seconds) {
    if (failed || complete || !std::isfinite(seconds) || seconds < 0) return false;
    // The script owns the objectives. INFERENCE: the hero's death fails the
    // chapter here as well (hero_death / handle_respawn is the retail path;
    // world/hero_vitals).
    elapsed += seconds;
    if (!input.player_alive || input.script_failed) {
        failed = true;
        return true;
    }
    if (!input.script_ended) return false;
    complete = true;
    return true;
}

const CampaignBossGauge* campaign_boss_gauge(std::string_view script) {
    // SOURCE_CODE + PCPACK_DIRECTORY: each of these mission scripts calls
    // turn_on_boss_health(num,entity) (docs/raw/MISSION_SCRIPT_CONTRAST.md), and
    // the named pack is the one that carries the starting HG_boss_<name> panel.
    // The V08 viewer also loads the panel for its second fight.
    static const std::vector<std::pair<const char*,CampaignBossGauge>> table{
        {"s01_fathers_pride",{"S01_GAMEPLAY_PACK","HG_BOSS_VENOM","VENOM"}},
        {"s02_workout",{"S02_SHOCKER_PACK","HG_BOSS_SHOCKER","SHOCKER"}},
        {"s04_rhino_beatdown",{"PK_S04_RHINO_BEATDOWN","HG_BOSS_RHINO","RHINO"}},
        {"s06_skyscraper_battle",{"PK_S06_SKYSCRAPER_BATTLE","HG_BOSS_BEETLE","beetle"}},
        {"s07_gg_vs_spidey",{"PK_S07_GG_VS_SPIDEY","HG_BOSS_GOBLIN","GREEN_GOBLIN"}},
        {"s08_class_trip",{"S08_GAMEPLAY_PACK","HG_BOSS_VENOM","VENOM"}},
        {"s10_spidey_vs_sable",{"S10_P2","HG_BOSS_SABLE","sable"}},
        {"s11_defend_sable",{"S11_P2","HG_BOSS_VENOM","VENOM"}},
        {"s13_final_battle",{"PK_S13_FINAL_BATTLE","HG_BOSS_VENOM","VENOM"}},
        {"v02_wolverine",{"PK_V02_WOLVERINE","HG_BOSS_WOLVERINE","WOLVERINE"}},
        {"v08_electro_finale",{"ELECTRO_SUIT_PACK","HG_BOSS_ELECTRO_SUIT","ELECTRO_SUIT"}},
        {"v09_great_escape",{"V09_EXTRA_PACK","HG_BOSS_SABLE","sable"}},
        {"v10_beetle_battle",{"PK_V10_BEETLE_BATTLE","HG_BOSS_BEETLE","beetle"}},
        {"v12_venvscar",{"PK_V12_VENVSCAR","HG_BOSS_CARNAGE","CARNAGE"}},
    };
    for (const auto& [name, gauge] : table)
        if (script == name) return &gauge;
    return nullptr;
}

const CampaignBossDefeat* campaign_boss_defeat(std::string_view script) {
    // PCPACK_DIRECTORY: the scripts' own bytecode (resource type 15).
    static const std::vector<std::pair<const char*,CampaignBossDefeat>> table{
        // wolverine_death_watch @2488: while (HIT_POINTS > 1) wait_frame();
        // freeze_hero(1), blackscreen_on(1), delay(1).
        {"v02_wolverine",{1,1.0f}},
        // watch_for_mission_win @4457: while (> 0), then MISSION_END.
        {"s07_gg_vs_spidey",{0,0.0f}},
        // watch_electro_death @2947: while (> 0) delay(0.2), then mission_win().
        {"v08_electro_finale",{0,0.0f}},
        // damage_watcher_p3 @3997: < 0.0001, stage3_complete() with delay(1).
        {"v10_beetle_battle",{0,1.0f}},
        // check_for_battle_over @413C: not > 0, sable_defeated().
        {"s10_spidey_vs_sable",{0,0.0f}},
        // venom_defeated @3D65: not > 0, play_ending_igc().
        {"s11_defend_sable",{0,0.0f}},
        // setup_rhino_lab @2BB3: while (>= 1), final_blow() with delay(2).
        {"v12_venvscar",{0,2.0f}},
        // watch_for_mission_win @30CB: while (> 0), delay(1).
        {"s13_final_battle",{0,1.0f}},
    };
    for (const auto& [name, defeat] : table)
        if (script == name) return &defeat;
    return nullptr;
}

void CampaignProgress::retry() {
    elapsed = 0;
    failed = complete = false;
}

} // namespace openusm::world

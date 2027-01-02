#include <cmath>
#include <iterator>
#include <limits>
#include <set>
#include <string>
#include <string_view>

#include "test_harness.h"
#include "world/actor_clips.h"
#include "world/campaign.h"

OPENUSM_TEST(Campaign, objectives_go_between_playable_chapters) {
    using namespace openusm::world;
    using Kind = CampaignChapter::Kind;
    const CampaignChapter play{"play","Play",false,""};
    const CampaignChapter opening{"opening","Opening",false,"",Kind::Opening};
    const CampaignChapter closing{"closing","Closing",false,"",Kind::Closing};
    CHECK_TRUE(campaign_needs_objective(play,play));
    CHECK_TRUE(campaign_needs_objective(play,opening));
    CHECK_TRUE(campaign_needs_objective(closing,opening));
    CHECK_FALSE(campaign_needs_objective(opening,play));
    CHECK_FALSE(campaign_needs_objective(play,closing));
}

OPENUSM_TEST(Campaign, rhino_chase_goes_straight_to_the_tank_before_venom) {
    using namespace openusm::world;
    const auto* chase = find_campaign_chapter("s03_rhino_rampage_enc");
    const auto* tank = find_campaign_chapter("s04_rhino_beatdown");
    const auto* venom = find_campaign_chapter("v03_opening_igc");
    CHECK_TRUE(chase && tank && venom);
    CHECK_EQ(city_break_after(chase->script),0);
    CHECK_FALSE(campaign_needs_objective(*chase,*tank));
    CHECK_TRUE(campaign_needs_objective(*tank,*venom));
}

OPENUSM_TEST(Campaign, intro_and_fight_continue_before_the_city_breaks) {
    using namespace openusm::world;
    const auto* intro = find_campaign_chapter("s01_fathers_pride");
    const auto* workout = find_campaign_chapter("s02_workout");
    const auto* feeding_opening = find_campaign_chapter("v01_opening_igc");
    const auto* feeding = find_campaign_chapter("v01_feeding_time");
    const auto* wolverine = find_campaign_chapter("v02_wolverine");
    const auto* rhino = find_campaign_chapter("s03_rhino_rampage_enc");
    CHECK_TRUE(intro && workout && feeding_opening && feeding && wolverine && rhino);
    CHECK_FALSE(campaign_needs_objective(*intro,*workout));
    CHECK_TRUE(campaign_needs_objective(*workout,*feeding_opening));
    CHECK_FALSE(campaign_needs_objective(*feeding,*wolverine));
    CHECK_TRUE(campaign_needs_objective(*wolverine,*rhino));
}

OPENUSM_TEST(Campaign, a_city_objective_restores_progress_and_ignores_teleports) {
    using openusm::world::CampaignObjective;
    CampaignObjective task;
    CHECK_EQ(task.remaining_metres(),200u);
    task.walk(0,0,0.1f);
    task.walk(10,0,0.1f);
    task.walk(300,0,0.1f);
    task.interrupt();
    task.walk(800,0,0.1f);
    CHECK_EQ(task.saved_centimetres(),1000u);
    CampaignObjective resumed(task.saved_centimetres());
    CHECK_EQ(resumed.remaining_metres(),190u);
    resumed.walk(1000,0,0.1f);
    for (int metre = 1010; metre <= 1190; metre += 10) resumed.walk(static_cast<float>(metre),0,0.1f);
    CHECK_TRUE(resumed.ready());
    CHECK_EQ(resumed.saved_centimetres(),CampaignObjective::kPatrolCentimetres);
    task.collect();
    CHECK_TRUE(task.ready());
    CHECK_TRUE(CampaignObjective(task.saved_centimetres()).ready());
}

OPENUSM_TEST(Campaign, each_chapter_ends_only_by_its_script) {
    using namespace openusm::world;
    const auto& chapters = campaign_chapters();
    // 20 mission chapters plus the 9 story-gated IGC scripts between them
    // (CITY_ARENA MSN gv_num_current_story conditions), in story order.
    constexpr const char* order[] = {
        "s01_fathers_pride","s02_workout","v01_opening_igc","v01_feeding_time","v02_wolverine","s03_rhino_rampage_enc","s04_rhino_beatdown",
        "v03_opening_igc","v03_throw_down","s08_class_trip","s09_igc1","v07_opening_igc","v07_electro_chase",
        "v08_electro_finale","s05_opening_igc","s05_sky_chase","s06_skyscraper_battle","v09_opening_igc","v09_great_escape",
        "v09_ending_igc","s07_opening_igc","s07_gg_vs_spidey","s07_ending_igc","v10_beetle_battle","s10_spidey_vs_sable",
        "s11_defend_sable","v12_venvscar","s13_final_battle","s13_ending_igc"};
    CHECK_EQ(chapters.size(),std::size(order));
    CHECK_EQ(chapters.size(),std::size_t{29});
    std::set<std::string> scripts;
    for (std::size_t i = 0; i < chapters.size(); ++i) {
        const auto& chapter = chapters[i];
        CHECK_MSG(std::string_view(chapter.script) == order[i],chapter.script);
        CHECK_TRUE(scripts.insert(chapter.script).second);
        CHECK_TRUE(find_campaign_chapter(chapter.script) == &chapter);
    }
    CHECK_TRUE(find_campaign_chapter("credits") == nullptr);
    CampaignProgress progress;
    CHECK_FALSE(progress.step({},10));
    CampaignInput ended;
    ended.script_ended = true;
    CHECK_TRUE(progress.step(ended,0.5f));
    CHECK_TRUE(progress.complete);
    CHECK_FALSE(progress.step(ended,1));
}

OPENUSM_TEST(Campaign, boss_bar_follows_the_retail_scripts) {
    // docs/raw/MISSION_SCRIPT_CONTRAST.md: 14 campaign scripts call
    // turn_on_boss_health; that call picks the entity.
    using namespace openusm::world;
    std::size_t gauges = 0;
    for (const auto& chapter : campaign_chapters()) gauges += campaign_boss_gauge(chapter.script) != nullptr;
    CHECK_EQ(gauges,std::size_t{14});
    CHECK_TRUE(campaign_boss_gauge("v02_wolverine") != nullptr);
    CHECK_TRUE(!campaign_boss_gauge("s03_rhino_rampage_enc") && !campaign_boss_gauge("v07_electro_chase"));
    const auto* gauge = campaign_boss_gauge("s02_workout");
    CHECK_TRUE(gauge != nullptr && std::string_view(gauge->panel) == "HG_BOSS_SHOCKER");
}

OPENUSM_TEST(Campaign, a_boss_fight_ends_on_the_scripts_hit_point_poll) {
    using namespace openusm::world;
    const auto rule = [](const char* script, int hit_points, float delay) {
        const auto* defeat = campaign_boss_defeat(script);
        CHECK_MSG(defeat && defeat->hit_points == hit_points && std::fabs(defeat->delay-delay) < 1e-6f,script);
    };
    rule("v02_wolverine",1,1);
    rule("s07_gg_vs_spidey",0,0);
    rule("v08_electro_finale",0,0);
    rule("v10_beetle_battle",0,1);
    rule("s10_spidey_vs_sable",0,0);
    rule("s11_defend_sable",0,0);
    rule("v12_venvscar",0,2);
    rule("s13_final_battle",0,1);
    std::size_t polled = 0;
    for (const auto& chapter : campaign_chapters()) polled += campaign_boss_defeat(chapter.script) != nullptr;
    CHECK_EQ(polled,std::size_t{8});
    // Bosses whose script reads no final hit points, and a chapter of henchmen.
    CHECK_TRUE(!campaign_boss_defeat("s04_rhino_beatdown") && !campaign_boss_defeat("s06_skyscraper_battle") &&
               !campaign_boss_defeat("s08_class_trip") && !campaign_boss_defeat("v03_throw_down"));
}

OPENUSM_TEST(Campaign, chapter_fails_on_the_script_or_the_hero_and_retries) {
    using namespace openusm::world;
    CampaignProgress progress;
    CampaignInput input;
    input.script_failed = true;
    CHECK_TRUE(progress.step(input,0.1f));
    CHECK_TRUE(progress.failed);
    CHECK_FALSE(progress.complete);
    CHECK_FALSE(progress.step(input,1));
    progress.retry();
    CHECK_FALSE(progress.failed);
    input = {};
    input.player_alive = false;
    CHECK_TRUE(progress.step(input,0.1f));
    CHECK_TRUE(progress.failed);
    progress.retry();
    CHECK_FALSE(progress.step({},std::numeric_limits<float>::quiet_NaN()));
    CHECK_FALSE(progress.step({},-1));
    CHECK_EQ(progress.elapsed,0.0f);
    input = {};
    input.script_ended = true;
    CHECK_TRUE(progress.step(input,0.1f));
    CHECK_TRUE(progress.complete);
    CHECK_FALSE(progress.failed);
}

OPENUSM_TEST(ActorClips, retail_clip_names_map_to_combat_roles) {
    // Clip names copied from the PC packs S02_SHOCKER_PACK, S02_GANG_PACK and
    // PK_V03_THROW_DOWN (PCANIM_REAL_CORPUS).
    using namespace openusm::world;
    const auto role = [](const char* name) { return actor_clip_role(name); };
    const auto is = [&](const char* name, ActorClipRole expected) {
        const auto found = role(name);
        return found && found->role == expected;
    };
    CHECK_TRUE(is("sh_idl",ActorClipRole::Idle));
    CHECK_TRUE(is("gmu_smidl",ActorClipRole::Idle));
    CHECK_TRUE(is("gbs_run",ActorClipRole::Move));
    CHECK_TRUE(is("gmu_ctwalk",ActorClipRole::Move));
    CHECK_TRUE(is("gss_lftpch",ActorClipRole::Attack));
    CHECK_TRUE(is("gss_knifeattack1",ActorClipRole::Attack));
    CHECK_TRUE(is("sh_aimedgunshoot",ActorClipRole::Attack));
    CHECK_TRUE(role("sh_aimedgunshoot")->ranged);
    CHECK_TRUE(role("gmu_smgunfireautodnlt")->ranged);
    CHECK_TRUE(!role("gss_lftpch")->ranged);
    CHECK_TRUE(!role("gss_knifeattack1")->ranged);
    CHECK_TRUE(is("gbs_hitfd1",ActorClipRole::Hit));
    CHECK_TRUE(is("gbs_kicked2",ActorClipRole::Hit));
    CHECK_TRUE(is("gbs_knockdwpch1",ActorClipRole::Knockdown));
    CHECK_TRUE(is("gss_lieground",ActorClipRole::Down));
    // Transitions, reactions to one hero move, scripted and web states.
    for (const char* name : {"gbs_idlcmbt2cwr","gbs_webpchusm","gbs_backsnapven","gss_strength_interact_anim",
                             "gbs_strafebk","gmu_smcarb_idl_df","gbs_webgun2idl","gss_getupb","sh_gunholsterdnlt"})
        CHECK_MSG(!role(name),name);
    // A numbered first variant outranks the others.
    CHECK_TRUE(role("gbs_hitfd1")->rank < role("gbs_hitfd3")->rank);
    CHECK_TRUE(role("gss_lftpch")->rank < role("gss_charge")->rank);
}

OPENUSM_TEST(ActorClips, native_combat_prioritizes_reactions_and_finishes_the_fall) {
    using namespace openusm::world;
    ActorPoseInput state;
    CHECK_TRUE(actor_pose_role(state) == ActorClipRole::Idle);
    state.moving = true;
    CHECK_TRUE(actor_pose_role(state) == ActorClipRole::Move);
    state.attacking = true;
    state.reacting = true;
    CHECK_TRUE(actor_pose_role(state) == ActorClipRole::Attack);
    state.hurt = true;
    CHECK_TRUE(actor_pose_role(state) == ActorClipRole::Hit);
    state.hurt = state.attacking = false;
    CHECK_TRUE(actor_pose_role(state) == ActorClipRole::Hit);
    state.reacting = false;
    CHECK_TRUE(actor_pose_role(state) == ActorClipRole::Move);
    state.defeated = state.can_lie_down = true;
    CHECK_TRUE(actor_pose_role(state) == ActorClipRole::Knockdown);
    state.finished_falling = true;
    CHECK_TRUE(actor_pose_role(state) == ActorClipRole::Down);
    state.can_lie_down = false;
    CHECK_TRUE(actor_pose_role(state) == ActorClipRole::Knockdown);
}

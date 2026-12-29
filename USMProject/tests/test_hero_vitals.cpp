// Hero vitals: regeneration (0x4C9130 / 0x4C9220 / 0x4EC4A0), Venom's hunger
// (VENOM drain_management) and the hero_death / handle_respawn timeline.
// Synthetic tests exercise the port; corpus tests (OPENUSM_CORPUS) re-read
// the constants from the retail VENOM and CITY_ARENA scripts.

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <string>
#include <vector>

#include "core/chuck_vm.h"
#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/pc_script.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "test_harness.h"
#include "world/hero_vitals.h"

using namespace openusm::world::vitals;
using openusm::retail_hash;

// ---------------------------------------------------------------------------
// Regeneration.
// ---------------------------------------------------------------------------

OPENUSM_TEST(HeroRegen, native_rate_is_zero_so_hp_never_rises_on_its_own) {
    const HitPoints hp{40.0f, 0.0f, 100.0f};
    CHECK_EQ(kNativeHitPointRegenPerSecond, 0.0f);
    CHECK_EQ(meter_frame_advance(hp, 10.0f), 40.0f);
    // The same frame advance with a non-zero rate clamps to [min, max].
    CHECK_EQ(meter_frame_advance(hp, 10.0f, 10.0f), 100.0f);
    CHECK_EQ(meter_frame_advance(hp, 10.0f, -10.0f), 0.0f);
    CHECK_EQ(meter_frame_advance({40.0f, 20.0f, 100.0f}, 10.0f, -10.0f), 20.0f);
}

OPENUSM_TEST(HeroRegen, instant_regenerate_clamps_and_tiny_amounts_do_nothing) {
    ScriptRegen regen;
    const HitPoints hp{50.0f, 0.0f, 100.0f};
    CHECK_EQ(regen.start(hp, 0.00005f, 0.0f), 50.0f);
    CHECK_EQ(regen.start(hp, 30.0f, 0.0f), 80.0f);
    CHECK_EQ(regen.start(hp, 80.0f, 0.0f), 100.0f);
    CHECK_EQ(regen.start(hp, -80.0f, 0.0f), 0.0f);
    CHECK_EQ(regen.start({50.0f, 10.0f, 100.0f}, -80.0f, 0.0f), 10.0f);
    CHECK_FALSE(regen.active());
}

OPENUSM_TEST(HeroRegen, timed_regenerate_drains_a_pool_at_amount_over_seconds) {
    ScriptRegen regen;
    HitPoints hp{50.0f, 0.0f, 100.0f};
    hp.value = regen.start(hp, 30.0f, 3.0f);
    CHECK_EQ(hp.value, 50.0f);
    CHECK_TRUE(regen.active());
    hp.value = regen.advance(hp, 1.0f);
    CHECK_EQ(hp.value, 60.0f);
    CHECK_EQ(regen.remaining(), 20.0f);
    hp.value = regen.advance(hp, 1.0f);
    hp.value = regen.advance(hp, 1.0f);
    CHECK_EQ(hp.value, 80.0f);
    CHECK_FALSE(regen.active());
    CHECK_EQ(regen.advance(hp, 1.0f), 80.0f);
    // Reaching max ends the pool early (0x4C931A).
    hp.value = 95.0f;
    regen.start(hp, 30.0f, 3.0f);
    hp.value = regen.advance(hp, 1.0f);
    CHECK_EQ(hp.value, 100.0f);
    CHECK_FALSE(regen.active());
    // A negative pool drains; zero ends it (0x4C92E1).
    hp.value = 15.0f;
    regen.start(hp, -30.0f, 3.0f);
    hp.value = regen.advance(hp, 1.0f);
    CHECK_EQ(hp.value, 5.0f);
    CHECK_TRUE(regen.active());
    hp.value = regen.advance(hp, 1.0f);
    CHECK_EQ(hp.value, 0.0f);
    CHECK_FALSE(regen.active());
}

// ---------------------------------------------------------------------------
// Venom's hunger.
// ---------------------------------------------------------------------------

OPENUSM_TEST(VenomHunger, drains_one_hit_point_per_tick_with_health_dependent_delay) {
    VenomHunger hunger(100.0f);
    float hp = 100.0f;
    auto s = hunger.advance(0.0f, hp, false);  // the thread's first iteration
    CHECK_EQ(s.drains, 1u);
    CHECK_EQ(s.hit_points, 99.0f);
    hp = s.hit_points;
    s = hunger.advance(0.5f, hp, false);       // above 75 %: one second
    CHECK_EQ(s.drains, 0u);
    s = hunger.advance(0.5f, hp, false);
    CHECK_EQ(s.drains, 1u);
    // 60 % is the two-second band.
    VenomHunger mid(100.0f);
    s = mid.advance(0.0f, 60.0f, false);
    CHECK_EQ(s.hit_points, 59.0f);
    CHECK_EQ(mid.advance(1.5f, s.hit_points, false).drains, 0u);
    CHECK_EQ(mid.advance(0.5f, s.hit_points, false).drains, 1u);
    // 50 % or less: three seconds.
    VenomHunger low(100.0f);
    s = low.advance(0.0f, 45.0f, false);
    CHECK_EQ(low.advance(2.5f, s.hit_points, false).drains, 0u);
    CHECK_EQ(low.advance(0.5f, s.hit_points, false).drains, 1u);
}

OPENUSM_TEST(VenomHunger, never_drains_below_twenty_percent) {
    VenomHunger hunger(150.0f);
    float hp = 150.0f;
    for (int i = 0; i < 2000; ++i) hp = hunger.advance(0.5f, hp, false).hit_points;
    CHECK_EQ(hp, 30.0f);  // 31 > 0.2*150 drains to 30; 30 is not > 30
}

OPENUSM_TEST(VenomHunger, feeding_and_cut_scenes_pause_the_drain) {
    VenomHunger hunger(100.0f);
    CHECK_EQ(hunger.advance(0.0f, 90.0f, true).drains, 0u);
    hunger.advance(0.5f, 90.0f, false);
    hunger.started_feed();
    CHECK_TRUE(hunger.feeding());
    CHECK_EQ(hunger.advance(0.5f, 90.0f, false).drains, 0u);  // the 1 s wake while feeding
    // watch_feed: no pulse within a second ends the feed.
    hunger.advance(0.5f, 90.0f, false);
    CHECK_FALSE(hunger.feeding());
    hunger.started_feed();
    hunger.advance(0.5f, 90.0f, false);
    hunger.feed_pulse();
    hunger.advance(0.5f, 90.0f, false);
    CHECK_TRUE(hunger.feeding());   // the pulse renewed the watch
    hunger.advance(1.0f, 90.0f, false);
    CHECK_FALSE(hunger.feeding());
    hunger.started_feed();
    hunger.stopped_feed();
    CHECK_FALSE(hunger.feeding());
}

OPENUSM_TEST(VenomHunger, hint_and_voice_cues_with_their_reset_timers) {
    VenomHunger hunger(150.0f);
    auto s = hunger.advance(0.0f, 40.0f, false);   // 40 < 49.5 and < 75
    CHECK_TRUE(s.feed_hint);
    CHECK_TRUE(s.hungry_voice);
    CHECK_EQ(hunger.hints(), 1u);
    float hp = s.hit_points;
    unsigned hints = 1, voices = 1;
    float t = 0;
    float second_hint = -1;
    while (t < 40.0f) {
        s = hunger.advance(0.25f, hp, false);
        t += 0.25f;
        hp = s.hit_points;
        if (s.feed_hint && ++hints == 2) second_hint = t;
        if (s.hungry_voice) ++voices;
    }
    // First reset: 15 + 3*1 = 18 s, then the next 3-second wake.
    CHECK_TRUE(second_hint >= 18.0f && second_hint <= 21.0f);
    CHECK_EQ(hunger.hints(), hints);
    CHECK_TRUE(voices >= 3u);  // voice resets every 10 s
    CHECK_TRUE(feed_hint_allowed(1.0f));
    CHECK_FALSE(feed_hint_allowed(23.0f));
    CHECK_FALSE(feed_hint_allowed(18.0f));
    CHECK_FALSE(feed_hint_allowed(4.0f));
}

OPENUSM_TEST(VenomHunger, two_second_band_clears_the_hint_count) {
    VenomHunger hunger(100.0f);
    hunger.advance(0.0f, 30.0f, false);
    CHECK_EQ(hunger.hints(), 1u);
    hunger.advance(3.0f, 60.0f, false);  // fed back up: 50..75 % resets the count
    CHECK_EQ(hunger.hints(), 0u);
}

// ---------------------------------------------------------------------------
// Death.
// ---------------------------------------------------------------------------

OPENUSM_TEST(HeroDeath, free_roam_dialog_after_three_seconds_then_respawn) {
    HeroDeath death(false, false);
    CHECK_EQ(death.dialog_text(), 267u);
    CHECK_TRUE(death.single_button());
    CHECK_FALSE(death.advance(1.4f).show_dialog);
    CHECK_FALSE(death.vibration_stopped());
    CHECK_FALSE(death.advance(1.5f).show_dialog);
    CHECK_TRUE(death.advance(0.2f).show_dialog);
    CHECK_TRUE(death.vibration_stopped());
    CHECK_TRUE(death.phase() == HeroDeath::Phase::Dialog);
    death.advance(5.0f);  // the dialog waits
    CHECK_TRUE(death.phase() == HeroDeath::Phase::Dialog);
    death.answer(false);  // a single button: any answer continues
    death.advance(0.0f);
    CHECK_TRUE(death.outcome() == HeroDeath::Outcome::Respawned);
    auto e = death.advance(0.5f);
    CHECK_EQ(death.black(), 0.5f);
    CHECK_FALSE(e.refill);
    e = death.advance(0.5f);
    CHECK_TRUE(e.refill && e.teleport && !e.finished);
    e = death.advance(1.0f);
    CHECK_TRUE(e.finished);
    CHECK_EQ(death.black(), 0.0f);
    CHECK_EQ(HeroDeath(true, false).dialog_text(), 268u);
}

OPENUSM_TEST(HeroDeath, mission_retry_and_quit) {
    HeroDeath retry(true, true);
    CHECK_EQ(retry.dialog_text(), 253u);
    CHECK_FALSE(retry.single_button());
    retry.advance(3.0f);
    retry.answer(true);
    retry.advance(0.0f);
    CHECK_TRUE(retry.outcome() == HeroDeath::Outcome::RetryMission);
    const auto e = retry.advance(1.0f);
    CHECK_TRUE(e.retry && e.refill && e.finished && !e.teleport);
    HeroDeath quit(false, true);
    CHECK_EQ(quit.dialog_text(), 252u);
    quit.advance(3.0f);
    quit.answer(false);
    CHECK_TRUE(quit.advance(0.0f).fail);
    CHECK_TRUE(quit.outcome() == HeroDeath::Outcome::MissionFailed);
    CHECK_TRUE(quit.advance(1.0f).teleport);
    CHECK_TRUE(quit.advance(1.0f).finished);
}

OPENUSM_TEST(HeroDeath, story_mission_dialog_then_unload_or_fail) {
    CHECK_TRUE(story_death_single_button(1.0f));
    CHECK_TRUE(story_death_single_button(2.0f));
    CHECK_FALSE(story_death_single_button(3.0f));
    // S01 (story 1): one button, the answer is the retry.
    HeroDeath s01(false, DeathFlow::Story, story_death_single_button(1.0f));
    CHECK_EQ(s01.dialog_text(), 252u);
    CHECK_TRUE(s01.single_button());
    CHECK_FALSE(s01.advance(2.9f).show_dialog);
    CHECK_TRUE(s01.advance(0.1f).show_dialog);
    s01.answer(false);
    s01.advance(0.0f);
    CHECK_TRUE(s01.outcome() == HeroDeath::Outcome::RetryMission);
    auto e = s01.advance(0.5f);
    CHECK_FALSE(e.retry || e.refill);
    e = s01.advance(0.5f);
    CHECK_TRUE(e.retry && e.refill && e.finished && !e.teleport && !e.fail);
    CHECK_EQ(s01.black(), 1.0f);  // no blackscreen_off: the reload owns it
    // A later story mission: yes/no, and "no" fails after the black second.
    HeroDeath later(true, DeathFlow::Story, story_death_single_button(7.0f));
    CHECK_EQ(later.dialog_text(), 253u);
    CHECK_FALSE(later.single_button());
    later.advance(3.0f);
    later.answer(false);
    CHECK_FALSE(later.advance(0.0f).fail);
    e = later.advance(1.0f);
    CHECK_TRUE(e.fail && e.refill && e.finished && !e.retry && !e.teleport);
    CHECK_TRUE(later.outcome() == HeroDeath::Outcome::MissionFailed);
}

OPENUSM_TEST(HeroDeath, pursuit_leaves_without_a_question) {
    HeroDeath death(true, DeathFlow::Pursuit);
    bool dialog = false, refill = false, teleport = false;
    float time = 0;
    for (; time < 10 && death.phase() != HeroDeath::Phase::Done; time += 0.05f) {
        const auto events = death.advance(0.05f);
        dialog |= events.show_dialog;
        refill |= events.refill;
        teleport |= events.teleport;
        CHECK_FALSE(events.fail || events.retry);
    }
    CHECK_FALSE(dialog);
    CHECK_TRUE(refill && teleport);
    CHECK_TRUE(death.outcome() == HeroDeath::Outcome::Respawned);
    CHECK_TRUE(time > 4.9f && time < 5.3f);  // 3 s down, 1 s to black, 1 s back
}

OPENUSM_TEST(HeroDeath, neighborhood_table_and_respawn_points) {
    CHECK_EQ(neighborhood_of_district(20), 1);
    CHECK_EQ(neighborhood_of_district(73), 0);
    CHECK_EQ(neighborhood_of_district(143), 2);
    CHECK_EQ(neighborhood_of_district(272), 3);
    CHECK_EQ(neighborhood_of_district(0), 4);
    const auto queens = respawn_point(false, 0);
    CHECK_EQ(queens.x, -1280.0f);
    CHECK_EQ(respawn_point(false, 4).z, queens.z);
    CHECK_EQ(respawn_point(false, 1).z, -1222.5f);
    CHECK_EQ(respawn_point(false, 3).x, 128.0f);
    CHECK_EQ(respawn_point(true, 1).y, -6.8f);
}

// ---------------------------------------------------------------------------
// Corpus.
// ---------------------------------------------------------------------------

namespace {

std::optional<std::vector<std::uint8_t>> script_payload(const std::string& path, const char* name) {
    const auto pack = openusm::fs::read_file(path);
    if (!pack) return std::nullopt;
    const auto dir = openusm::format::parse_pcpack_directory(pack->data(), pack->size());
    if (!dir) return std::nullopt;
    for (const auto& e : dir->generic_entries) {
        if (e.name_hash != retail_hash(name) || e.key_type != 15u || e.payload_size == 0) continue;
        const auto view = openusm::format::pcpack_payload_view(pack->data(), pack->size(), e);
        if (!view) return std::nullopt;
        return std::vector<std::uint8_t>(view->data, view->data + view->size);
    }
    return std::nullopt;
}

struct Op {
    std::string name;
    std::uint8_t type = 0;
    std::vector<std::uint16_t> args;
    float num = 0;
};

std::optional<std::vector<Op>> body_of(const openusm::format::PcScriptExecutable& s, const char* signature) {
    for (const auto& f : s.functions) {
        if (f.full_name != retail_hash(signature)) continue;
        const auto ins = openusm::format::decode_pc_script_function(s, f);
        if (!ins) return std::nullopt;
        std::vector<Op> out;
        for (const auto& w : *ins) {
            Op op;
            op.name = openusm::chuck::opcode_name(w.opcode);
            op.type = static_cast<std::uint8_t>(w.argument_type);
            op.args.assign(w.arguments.begin(), w.arguments.end());
            if (w.argument_type == 1) {
                const std::uint32_t bits = (std::uint32_t{w.arguments[0]} << 16) | w.arguments[1];
                std::memcpy(&op.num, &bits, 4);
            }
            out.push_back(std::move(op));
        }
        return out;
    }
    return std::nullopt;
}

std::vector<float> nums_of(const std::vector<Op>& body) {
    std::vector<float> out;
    for (const auto& op : body)
        if (op.type == 1) out.push_back(op.num);
    return out;
}

bool contains(const std::vector<float>& values, float v) {
    for (const auto x : values)
        if (x == v) return true;
    return false;
}

OPENUSM_TEST(HeroDeath, a_loaded_game_starts_by_its_story_point) {
    CHECK_EQ(hero_start_point(3).x, -1280.0f);   // S03: Peter's house
    CHECK_EQ(hero_start_point(7).z, -1222.5f);   // ESU
    CHECK_EQ(hero_start_point(24).x, 128.0f);    // after the story: the Daily Bugle
    CHECK_EQ(hero_start_point(42).x, -1280.0f);  // not in the table
}
}  // namespace

OPENUSM_TEST(HeroVitalsCorpus, venom_hunger_and_death_constants) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the VENOM script");
    const auto payload = script_payload(std::string(root) + "/VENOM.PCPACK", "VENOM");
    CHECK_TRUE(payload.has_value());
    const auto script = openusm::format::parse_pc_script(payload->data(), payload->size());
    CHECK_OK(script, "VENOM");

    const auto drain = body_of(*script, "drain_management()");
    CHECK_TRUE(drain.has_value());
    const std::vector<float> expected{
        0.0f, 0.0f, 1.0f, 1.0f, kHungerDrainFloor, kHungerDrainAmount, kHungerHintBelow, 0.0f,
        kHintResetBase, kHintResetPerHint, kHungerVoiceBelow, 0.0f, kVoiceReset,
        kHungerFastAbove, kHungerFastDelay, kHungerSlowAbove, 0.0f, kHungerMediumDelay, kHungerSlowDelay};
    CHECK_TRUE(nums_of(*drain) == expected);

    const auto hint = body_of(*script, "venom_feed_hint()");
    CHECK_TRUE(hint.has_value());
    const std::vector<float> hint_expected{kFeedHintSuppressingGv40[0], kFeedHintSuppressingGv40[1],
                                           kFeedHintSuppressingGv40[2], 1.0f,
                                           static_cast<float>(kFeedHintText), 1.0f, kFeedHintSeconds};
    CHECK_TRUE(nums_of(*hint) == hint_expected);

    const auto vibration = body_of(*script, "cancel_vibrations()");
    CHECK_TRUE(vibration.has_value());
    CHECK_TRUE(nums_of(*vibration) == std::vector<float>{kVibrationStopDelay});

    const auto respawn = body_of(*script, "handle_respawn(num)");
    CHECK_TRUE(respawn.has_value());
    const auto respawn_nums = nums_of(*respawn);
    CHECK_TRUE(respawn_nums.size() >= 2 && respawn_nums[0] == kBlackscreenFade && respawn_nums[1] == kRespawnHold);
    CHECK_EQ(respawn_nums.back(), kRespawnHold);

    const auto death = body_of(*script, "hero_death()");
    CHECK_TRUE(death.has_value());
    const auto death_nums = nums_of(*death);
    CHECK_TRUE(contains(death_nums, kDeathDialogDelay));
    CHECK_TRUE(contains(death_nums, static_cast<float>(kDeathTitleText)));
    for (const bool venom : {false, true})
        for (const bool mission : {false, true})
            CHECK_TRUE(contains(death_nums, static_cast<float>(death_dialog_text(venom, mission))));
    // The four-argument dialog: (text, buttons, title 31, flavor 3).
    std::size_t dialogs = 0;
    for (std::size_t i = 0; i + 3 < death_nums.size(); ++i) {
        const float text = death_nums[i];
        if ((text == 267.0f || text == 268.0f) && death_nums[i + 1] == 1.0f && death_nums[i + 2] == 31.0f) ++dialogs;
        if ((text == 252.0f || text == 253.0f) && death_nums[i + 1] == 0.0f && death_nums[i + 2] == 31.0f) ++dialogs;
    }
    CHECK_TRUE(dialogs >= 4u);
    // The story branch: (252|253, b, 31, 3) with b = 1 for stories 1 and 2.
    std::size_t story = 0;
    for (std::size_t i = 0; i + 3 < death_nums.size(); ++i)
        if ((death_nums[i] == 252.0f || death_nums[i] == 253.0f) && death_nums[i + 1] == 1.0f &&
            death_nums[i + 2] == 31.0f)
            ++story;
    CHECK_EQ(story, std::size_t{2});
    // @023 shared +132 == 7, @029 store 3, @050 / @062 the story values 1 and 2.
    CHECK_TRUE(death_nums.size() > 6 && death_nums[2] == 7.0f && death_nums[3] == 3.0f);
    CHECK_TRUE(story_death_single_button(death_nums[5]) && story_death_single_button(death_nums[6]) &&
               death_nums[5] != death_nums[6]);
}

OPENUSM_TEST(HeroVitalsCorpus, respawn_points_from_city_arena) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for CITY_ARENA");
    const auto payload = script_payload(std::string(root) + "/CITY_ARENA.PCPACK", "CITY_ARENA");
    CHECK_TRUE(payload.has_value());
    const auto script = openusm::format::parse_pc_script(payload->data(), payload->size());
    CHECK_OK(script, "CITY_ARENA");
    const auto body = body_of(*script, "mission_handler()");
    CHECK_TRUE(body.has_value());
    // Evaluate NUM / NEG pushes and record each vector3d stored to a shared
    // variable (POP, argument type 17, block 0).
    std::vector<float> stack;
    std::vector<std::pair<std::uint16_t, Vec3>> stored;
    for (const auto& op : *body) {
        if (op.type == 1) stack.push_back(op.num);
        else if (op.name == "NEG" && !stack.empty()) stack.back() = -stack.back();
        else if (op.name == "POP" && op.type == 17 && op.args.size() >= 2 && op.args[1] == 0 && stack.size() >= 3) {
            const auto n = stack.size();
            stored.push_back({op.args[0], Vec3{stack[n - 3], stack[n - 2], stack[n - 1]}});
        }
    }
    const auto find = [&](std::uint16_t offset) -> std::optional<Vec3> {
        for (const auto& [o, v] : stored)
            if (o == offset) return v;
        return std::nullopt;
    };
    const std::pair<std::uint16_t, Vec3> cases[] = {
        {1344, respawn_point(false, 0)}, {1368, respawn_point(false, 1)},
        {1356, respawn_point(false, 2)}, {1380, respawn_point(true, 0)}};
    for (const auto& [offset, want] : cases) {
        const auto got = find(offset);
        CHECK_MSG(got.has_value(), "shared var " + std::to_string(offset));
        CHECK_EQ(got->x, want.x);
        CHECK_EQ(got->y, want.y);
        CHECK_EQ(got->z, want.z);
    }
}

// U22 pause menu (world/pause_menu): the retail PauseMenuSystem state
// machine. Synthetic cases test the ported rules (reference 13); the corpus case
// (OPENUSM_CORPUS) checks the panel the tables are written against and prints
// its own denominators first (reference 48).

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/pc_panel.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "test_harness.h"
#include "world/pause_menu.h"

using namespace openusm::world::pause;

namespace {
#define CHECK_NEAR(a, b, eps) CHECK_TRUE(std::fabs(static_cast<double>(a) - static_cast<double>(b)) <= static_cast<double>(eps))

// Runs 30 Hz frames until the condition holds (or 10 s pass).
template <class F>
int run_until(PauseMenu& menu, const Context& context, F done) {
    for (int frame = 0; frame < 300; ++frame) {
        if (done()) return frame;
        menu.update(1.0f / 30.0f, context);
    }
    return -1;
}

PauseMenu opened(const Context& context) {
    PauseMenu menu;
    menu.open(context);
    run_until(menu, context, [&] { return menu.active() == Menu::Root; });
    menu.take_sounds();
    menu.take_commands();
    return menu;
}

bool has(const std::vector<Command>& list, Command c) {
    return std::find(list.begin(), list.end(), c) != list.end();
}
bool has(const std::vector<Sound>& list, Sound s) {
    return std::find(list.begin(), list.end(), s) != list.end();
}

// 0x5C58D0, 0x5C5940 and 0x5C5920 over the running script and g_mission_type.
OPENUSM_TEST(PauseMenu, the_running_mission_decides_exit_save_and_goals) {
    const auto of = [](std::string_view script, int type) { Context c; c.set_mission(script, type); return c; };
    CHECK_TRUE(of("s03_rhino_rampage_enc", 0).in_mission && !of("s03_rhino_rampage_enc", 0).save_blocked);
    CHECK_TRUE(!of("s01_fathers_pride", 0).in_mission && of("s01_fathers_pride", 0).save_blocked);
    CHECK_TRUE(!of("s02_workout", 0).in_mission && of("s02_workout", 0).save_blocked);
    CHECK_TRUE(!of("sh01_gang_war", 1).in_mission && !of("sh01_gang_war", 1).save_blocked);
    CHECK_TRUE(of("lm_storm_races", 1).in_mission && of("trick_race", 3).in_mission);
    CHECK_TRUE(of("midtown_combat_tour", 4).goals_blocked && !of("trick_race", 3).goals_blocked);

    // S01 blocks saving and keeps the gallery available.
    const auto ctx = of("s01_fathers_pride", 0);
    auto menu = opened(ctx);
    CHECK_EQ(menu.root_texts(ctx)[7].label, 266u);
    CHECK_EQ(menu.root_texts(ctx)[1].color, kUnselected);
    const auto cross_at = [&](int slot) {
        while (menu.selected() != slot) menu.input(Button::Down, ctx);
        menu.input(Button::Cross, ctx);
    };
    cross_at(1);
    CHECK_TRUE(menu.active() == Menu::Root);
    cross_at(5);
    CHECK_TRUE(menu.active() == Menu::Unlockables && !menu.dialog() && has(menu.take_commands(), Command::Unlockables));
    menu = opened(ctx);
    cross_at(7);
    CHECK_TRUE(!menu.dialog() && has(menu.take_commands(), Command::ExitGame));

    // An active race can browse the gallery as well.
    const auto race = of("trick_race", 3);
    auto asked = opened(race);
    for (int i = 0; i < 5; ++i) asked.input(Button::Down, race);
    asked.input(Button::Cross, race);
    CHECK_TRUE(asked.active() == Menu::Unlockables && !asked.dialog() && has(asked.take_commands(),Command::Unlockables));
    const auto event = of("sh01_gang_war", 1);
    auto direct = opened(event);
    for (int i = 0; i < 5; ++i) direct.input(Button::Down, event);
    direct.input(Button::Cross, event);
    CHECK_TRUE(!direct.dialog() && has(direct.take_commands(), Command::Unlockables));
}
}  // namespace

OPENUSM_TEST(PauseAnim, tick_clamps_dt_and_samples_the_end_once) {
    AnimGroup g;
    g.duration = 0.5f;
    std::uint64_t clock = 0;
    g.start(false);
    g.tick(1.0f, clock);  // 0x628A40 clamps to 0x3DAAAA7E
    CHECK_NEAR(g.time, 0.083333f, 1e-5);
    CHECK_TRUE(g.playing && g.sampled);
    for (int i = 0; i < 5; ++i) g.tick(1.0f, clock);
    // 6 * 0.0833330 = 0.499998 < 0.5: still playing.
    CHECK_TRUE(g.playing);
    g.tick(1.0f, clock);  // crosses the end: samples the end exactly
    CHECK_TRUE(g.playing);
    CHECK_NEAR(g.sample, 0.5f, 1e-6);
    g.tick(1.0f, clock);  // already past: stops (0x617260)
    CHECK_TRUE(!g.playing);
}

OPENUSM_TEST(PauseAnim, reverse_maps_the_sample_and_loop_wraps) {
    AnimGroup g;
    g.duration = 1.0f;
    std::uint64_t clock = 0;
    g.start(true);
    g.tick(0.05f, clock);
    CHECK_NEAR(g.sample, 0.95f, 1e-6);
    AnimGroup band;
    band.duration = 0.1f;
    band.start(false, true);
    for (int i = 0; i < 10; ++i) band.tick(0.05f, clock);
    CHECK_TRUE(band.playing);
    CHECK_TRUE(band.time <= band.duration);
    CHECK_TRUE(band.stamp > g.stamp);
}

OPENUSM_TEST(PauseMenu, open_plays_the_splash_then_hands_over_to_the_root) {
    Context ctx;
    PauseMenu menu;
    CHECK_TRUE(!menu.is_open());
    menu.open(ctx);
    CHECK_TRUE(menu.active() == Menu::Transition && menu.target() == 0);
    CHECK_TRUE(menu.group(Group::Splash).playing);
    CHECK_TRUE(has(menu.take_sounds(), Sound::PsIn));
    CHECK_TRUE(menu.pages().root);
    const int frames = run_until(menu, ctx, [&] { return menu.active() == Menu::Root; });
    // 0.833 s splash at 30 Hz.
    CHECK_TRUE(frames >= 24 && frames <= 27);
    CHECK_TRUE(!menu.group(Group::Page).playing);
}

OPENUSM_TEST(PauseMenu, up_down_wrap_ten_slots_and_skip_the_hero_switch) {
    Context ctx;
    auto menu = opened(ctx);
    CHECK_EQ(menu.selected(), 0);
    menu.input(Button::Up, ctx);
    CHECK_EQ(menu.selected(), 9);
    CHECK_TRUE(!menu.hilite_visible());
    menu.input(Button::Down, ctx);
    CHECK_EQ(menu.selected(), 0);
    CHECK_TRUE(has(menu.take_sounds(), Sound::PsUdScroll));
    for (int i = 0; i < 7; ++i) menu.input(Button::Down, ctx);
    CHECK_EQ(menu.selected(), 7);
    menu.input(Button::Down, ctx);
    CHECK_EQ(menu.selected(), 8);
    Context blocked;
    blocked.hero_switch_blocked = true;
    menu.input(Button::Up, blocked);
    menu.input(Button::Down, blocked);
    CHECK_EQ(menu.selected(), 9);
    const auto texts = menu.root_texts(blocked);
    CHECK_TRUE(!texts[8].visible);
}

OPENUSM_TEST(PauseMenu, photo_mode_is_between_unlockables_and_credits) {
    Context ctx;
    ctx.photo_available = true;
    auto menu = opened(ctx);
    for (int i = 0; i < 5; ++i) menu.input(Button::Down,ctx);
    CHECK_EQ(menu.selected(), 5);
    menu.input(Button::Down,ctx);
    CHECK_EQ(menu.selected(), kPhotoSlot);
    menu.input(Button::Cross,ctx);
    CHECK_TRUE(has(menu.take_commands(),Command::PhotoMode));
    menu.input(Button::Down,ctx);
    CHECK_EQ(menu.selected(), 6);
    menu.input(Button::Up,ctx);
    CHECK_EQ(menu.selected(), kPhotoSlot);
    menu.input(Button::Up,ctx);
    CHECK_EQ(menu.selected(), 5);
}

OPENUSM_TEST(PauseMenu, recovery_only_uses_the_blank_slot_in_opted_in_free_roam) {
    Context ctx;
    ctx.offer_recovery = true;
    auto menu = opened(ctx);
    menu.input(Button::Up,ctx);
    menu.input(Button::Cross,ctx);
    CHECK_TRUE(has(menu.take_commands(),Command::ReturnToBugle));
    ctx.set_mission("s03_rhino_rampage",0);
    CHECK_TRUE(!ctx.can_recover());
    auto mission = opened(ctx);
    mission.input(Button::Up,ctx);
    mission.input(Button::Cross,ctx);
    CHECK_TRUE(!has(mission.take_commands(),Command::ReturnToBugle));
    CHECK_TRUE(mission.active() == Menu::Transition);
}

OPENUSM_TEST(PauseMenu, root_texts_follow_the_retail_colours_and_labels) {
    Context ctx;
    auto menu = opened(ctx);
    menu.input(Button::Down, ctx);
    auto texts = menu.root_texts(ctx);
    CHECK_EQ(texts[1].color, kSelected);
    CHECK_NEAR(texts[1].scale, 1.2f, 1e-6);
    CHECK_EQ(texts[0].color, kUnselected);
    CHECK_EQ(texts[7].label, 266u);  // EXIT GAME outside a mission
    ctx.in_mission = true;
    texts = menu.root_texts(ctx);
    CHECK_EQ(texts[7].label, 265u);
    CHECK_EQ(texts[0].label, 275u);
    CHECK_EQ(texts[8].label, 261u);
    ctx.goals_blocked = true;
    CHECK_EQ(menu.root_texts(ctx)[0].color, kDisabled);
}

OPENUSM_TEST(PauseMenu, city_goals_round_trip_through_the_transition) {
    Context ctx;
    auto menu = opened(ctx);
    menu.input(Button::Cross, ctx);
    CHECK_TRUE(menu.active() == Menu::Transition && menu.target() == 3);
    CHECK_EQ(menu.status_mode(), 2);
    CHECK_TRUE(menu.group(Group::Splash).playing && menu.group(Group::Splash).reverse);
    CHECK_TRUE(menu.group(Group::Frame).playing);
    CHECK_TRUE(menu.pages().root && menu.pages().page == Menu::Status);
    const int frames = run_until(menu, ctx, [&] { return menu.active() == Menu::Status; });
    CHECK_TRUE(frames > 20);
    // The frame finished, then the page slid in and the city band loops.
    CHECK_TRUE(menu.group(Group::CityBand).playing && menu.group(Group::CityBand).loop);
    CHECK_TRUE(!menu.pages().root && menu.pages().page == Menu::Status);
    menu.input(Button::Triangle, ctx);
    CHECK_EQ(menu.target(), 12);
    run_until(menu, ctx, [&] { return menu.active() == Menu::Root; });
    CHECK_TRUE(menu.active() == Menu::Root);
    CHECK_TRUE(!menu.group(Group::CityBand).playing);
    CHECK_EQ(menu.selected(), 0);  // OnActivate 0x6302D0 keeps +0xB0
}

OPENUSM_TEST(PauseMenu, start_on_a_sub_page_resumes_the_game) {
    Context ctx;
    auto menu = opened(ctx);
    for (int i = 0; i < 4; ++i) menu.input(Button::Down, ctx);
    menu.input(Button::Cross, ctx);
    CHECK_EQ(menu.target(), 7);
    run_until(menu, ctx, [&] { return menu.active() == Menu::MessageLog; });
    menu.input(Button::Start, ctx);
    CHECK_EQ(menu.target(), 20);
    CHECK_TRUE(menu.pages().page == Menu::MessageLog && !menu.pages().root);
    run_until(menu, ctx, [&] { return !menu.is_open(); });
    CHECK_TRUE(!menu.is_open());
    CHECK_TRUE(has(menu.take_commands(), Command::Resume));
}

OPENUSM_TEST(PauseMenu, exit_mission_asks_first_with_no_way_focused) {
    Context ctx;
    ctx.in_mission = true;
    auto menu = opened(ctx);
    for (int i = 0; i < 7; ++i) menu.input(Button::Down, ctx);
    menu.input(Button::Cross, ctx);
    CHECK_TRUE(menu.dialog() && !menu.dialog_okay());
    CHECK_EQ(menu.dialog_body(), 267u);
    CHECK_TRUE(menu.dialog_visible() && menu.group(Group::Dialog).playing);
    menu.input(Button::Up, ctx);  // blocked while the dialog is up
    CHECK_EQ(menu.selected(), 7);
    menu.input(Button::Cross, ctx);  // NO WAY
    CHECK_TRUE(!menu.dialog());
    CHECK_TRUE(menu.take_commands().empty());
    menu.input(Button::Cross, ctx);
    menu.input(Button::Right, ctx);
    CHECK_TRUE(menu.dialog_okay());
    CHECK_TRUE(has(menu.take_sounds(), Sound::WbLrScroll));
    menu.input(Button::Cross, ctx);
    CHECK_TRUE(has(menu.take_commands(), Command::ExitMission));
    CHECK_TRUE(menu.group(Group::Dialog).reverse);
}

OPENUSM_TEST(PauseMenu, story_break_needs_explicit_confirmation) {
    Context ctx;
    ctx.story_ready=true;
    auto menu=opened(ctx);
    for (int i=0;i<8;++i) menu.input(Button::Down,ctx);
    CHECK_TRUE(menu.take_commands().empty());
    menu.input(Button::Cross,ctx);
    CHECK_FALSE(menu.dialog());
    CHECK_TRUE(has(menu.take_commands(), Command::ContinueStory));
    ctx.hero_switch_blocked=true;
    menu.input(Button::Cross,ctx);
    CHECK_TRUE(menu.take_commands().empty());
}

OPENUSM_TEST(PauseMenu, exit_outside_a_mission_and_hero_switch) {
    Context ctx;
    auto menu = opened(ctx);
    for (int i = 0; i < 7; ++i) menu.input(Button::Down, ctx);
    menu.input(Button::Cross, ctx);
    CHECK_TRUE(!menu.dialog());
    CHECK_TRUE(has(menu.take_commands(), Command::ExitGame));
    menu.input(Button::Down, ctx);
    menu.input(Button::Cross, ctx);
    CHECK_TRUE(menu.dialog() && menu.dialog_okay());
    CHECK_EQ(menu.dialog_body(), 271u);
    menu.input(Button::Triangle, ctx);  // closes the dialog only
    CHECK_TRUE(!menu.dialog() && menu.active() == Menu::Root);
    ctx.hero = 2;
    menu.input(Button::Cross, ctx);
    CHECK_EQ(menu.dialog_body(), 272u);
    menu.input(Button::Cross, ctx);
    CHECK_TRUE(has(menu.take_commands(), Command::ToggleHero));
}

OPENUSM_TEST(PauseMenu, options_hand_off_to_the_pc_dialog_and_block_input) {
    Context ctx;
    auto menu = opened(ctx);
    for (int i = 0; i < 3; ++i) menu.input(Button::Down, ctx);
    menu.input(Button::Cross, ctx);
    CHECK_TRUE(has(menu.take_commands(), Command::PcOptions));
    CHECK_TRUE(menu.active() == Menu::Root);
    menu.input(Button::Down, ctx);
    CHECK_EQ(menu.selected(), 3);
    menu.set_external_block(false);
    menu.input(Button::Down, ctx);
    CHECK_EQ(menu.selected(), 4);
}

// Root slot 3 (table 0x6310F8[3] = 0x630B61) calls the modal PC options
// screen 0x5A6D70 and, once it returns, plays FE_PS_Accept (0x630BA5). The
// root never leaves: no transition, no splash replay, slot 3 kept.
OPENUSM_TEST(PauseMenu, pc_options_return_to_the_root_at_options) {
    Context ctx;
    auto menu = opened(ctx);
    for (int i = 0; i < 3; ++i) menu.input(Button::Down, ctx);
    (void)menu.take_sounds();
    menu.input(Button::Cross, ctx);
    CHECK_TRUE(has(menu.take_commands(), Command::PcOptions));
    // The accept sound plays after the call returns, not before.
    CHECK_TRUE(!has(menu.take_sounds(), Sound::PsAccept));
    const bool splash_was_playing = menu.group(Group::Splash).playing;
    for (int i = 0; i < 30; ++i) menu.update(1.0f / 30.0f, ctx);  // time spent in the options screen
    CHECK_TRUE(menu.active() == Menu::Root);
    CHECK_EQ(menu.selected(), 3);
    menu.input(Button::Up, ctx);           // still blocked (0x965C21)
    CHECK_EQ(menu.selected(), 3);
    menu.pc_options_closed();
    CHECK_TRUE(has(menu.take_sounds(), Sound::PsAccept));
    CHECK_TRUE(menu.active() == Menu::Root);
    CHECK_EQ(menu.selected(), 3);
    CHECK_TRUE(menu.pages().root && menu.pages().page == Menu::None);
    CHECK_TRUE(menu.group(Group::Splash).playing == splash_was_playing);
    CHECK_TRUE(menu.active() != Menu::Transition);
    menu.update(1.0f / 30.0f, ctx);
    CHECK_TRUE(menu.active() == Menu::Root);
    menu.input(Button::Down, ctx);
    CHECK_EQ(menu.selected(), 4);
    // A second close (no options screen open) does nothing.
    (void)menu.take_sounds();
    menu.pc_options_closed();
    CHECK_TRUE(menu.take_sounds().empty());
}

OPENUSM_TEST(PauseMenu, triangle_and_start_resume_through_target_21) {
    Context ctx;
    auto menu = opened(ctx);
    menu.input(Button::Triangle, ctx);
    CHECK_EQ(menu.target(), 21);
    CHECK_TRUE(menu.pages().root);
    CHECK_TRUE(has(menu.take_sounds(), Sound::PsOut));
    run_until(menu, ctx, [&] { return !menu.is_open(); });
    CHECK_TRUE(has(menu.take_commands(), Command::Resume));
    auto again = opened(ctx);
    again.input(Button::Start, ctx);
    CHECK_EQ(again.target(), 21);
}

OPENUSM_TEST(PauseMenu, controller_page_transitions) {
    Context ctx;
    auto menu = opened(ctx);
    menu.start_transition(9);
    CHECK_TRUE(menu.pages().page == Menu::Options && menu.pages().overlay == Menu::Controller);
    run_until(menu, ctx, [&] { return menu.active() == Menu::Controller; });
    CHECK_TRUE(menu.active() == Menu::Controller);
    menu.input(Button::Triangle, ctx);
    CHECK_EQ(menu.target(), 10);
    run_until(menu, ctx, [&] { return menu.active() == Menu::Options; });
    CHECK_TRUE(menu.active() == Menu::Options);
    CHECK_EQ(page_draw_list(Menu::Controller, 2).texts.size(), 15u);
    CHECK_EQ(page_draw_list(Menu::Controller, 1).texts.size(), 21u);
}

OPENUSM_TEST(PauseMenu, draw_lists_are_classified_and_unique) {
    std::set<std::string_view> seen;
    std::size_t total = 0;
    for (const auto list : {root_draw_list(), dialog_draw_list(), nav_draw_list()}) {
        for (const auto name : list.quads) { seen.insert(name); ++total; CHECK_TRUE(quad_use(name) != QuadUse::Unaccounted); }
    }
    for (const auto page : {Menu::Status, Menu::Options, Menu::Controller, Menu::SaveLoad, Menu::MessageLog})
        for (const auto name : page_draw_list(page, 1).quads) CHECK_TRUE(quad_use(name) != QuadUse::Unaccounted);
    CHECK_EQ(seen.size(), total);
    CHECK_TRUE(quad_use("pm_splash_back_01a") == QuadUse::Root);
    CHECK_TRUE(quad_use("pm_all_back_02") == QuadUse::Frame);
    CHECK_TRUE(quad_use("pm_opt_cont_XB_spidey_01a_line") == QuadUse::NotOnPc);
    CHECK_TRUE(quad_use("not_a_pause_quad") == QuadUse::Unaccounted);
    CHECK_TRUE(sound_name(Sound::PsUdScroll) == "FE_PS_UDScroll");
}

OPENUSM_TEST(PauseMenu, corpus_panel_has_175_quads_and_every_one_is_accounted) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root) { std::printf("    SKIP_AT: OPENUSM_CORPUS not set\n"); return; }
    namespace fs = std::filesystem;
    const auto path = (fs::path(root) / "GAME.PCPACK").string();
    auto bytes = openusm::fs::read_file(path);
    CHECK_TRUE(bytes.has_value());
    if (!bytes) return;
    auto dir = openusm::format::parse_pcpack_directory(bytes->data(), bytes->size());
    CHECK_TRUE(dir.has_value());
    if (!dir) return;
    const auto hash = openusm::retail_hash("pause_menu_interface");
    std::size_t candidates = 0;
    std::optional<openusm::format::PcPanel> panel;
    for (const auto& row : dir->generic_entries) {
        if (row.name_hash != hash || row.key_type != 18) continue;
        ++candidates;
        auto view = openusm::format::pcpack_payload_view(bytes->data(), bytes->size(), row);
        if (!view) continue;
        auto parsed = openusm::format::parse_pc_panel({view->data, view->size}, true, true);
        if (parsed) panel = std::move(*parsed);
    }
    std::printf("    generic_entries=%zu pause_panels=%zu\n", dir->generic_entries.size(), candidates);
    CHECK_EQ(candidates, 1u);
    CHECK_TRUE(panel.has_value());
    if (!panel) return;
    std::map<QuadUse, std::size_t> uses;
    for (const auto& q : panel->quads) ++uses[quad_use(q.name)];
    // Positive control: the same classifier over a fabricated name.
    const std::size_t control = quad_use("pm_fabricated_quad") == QuadUse::Unaccounted ? 1u : 0u;
    std::printf("    quads=%zu texts=%zu groups=%zu not_on_pc=%zu unaccounted=%zu control=%zu\n",
                panel->quads.size(), panel->texts.size(), panel->animations.size(),
                uses[QuadUse::NotOnPc], uses[QuadUse::Unaccounted], control);
    CHECK_EQ(panel->quads.size(), 175u);
    CHECK_EQ(panel->texts.size(), 170u);
    CHECK_EQ(panel->animations.size(), kGroupCount);
    CHECK_EQ(control, 1u);
    CHECK_EQ(uses[QuadUse::Unaccounted], 0u);
    CHECK_EQ(uses[QuadUse::NotOnPc], 60u);
    CHECK_EQ(panel->quads.size() - uses[QuadUse::NotOnPc], 115u);
    // Every name the tables draw exists in the panel (no typos).
    std::set<std::string> quad_names, text_names;
    for (const auto& q : panel->quads) quad_names.insert(q.name);
    for (const auto& t : panel->texts) text_names.insert(t.name);
    std::size_t missing = 0, checked = 0;
    const auto check_list = [&](const DrawList& list) {
        for (const auto n : list.quads) { ++checked; missing += quad_names.count(std::string(n)) ? 0u : 1u; }
        for (const auto n : list.texts) { ++checked; missing += text_names.count(std::string(n)) ? 0u : 1u; }
    };
    check_list(root_draw_list());
    check_list(dialog_draw_list());
    check_list(nav_draw_list());
    for (const auto page : {Menu::Status, Menu::Options, Menu::SaveLoad, Menu::MessageLog})
        check_list(page_draw_list(page, 1));
    check_list(page_draw_list(Menu::Controller, 1));
    check_list(page_draw_list(Menu::Controller, 2));
    std::printf("    table_names=%zu missing=%zu\n", checked, missing);
    CHECK_TRUE(checked > 200);
    CHECK_EQ(missing, 0u);
    // FEText +0x2C: the splash texts key x 736 -> 486 and rest at x 590.
    const auto text01 = std::find_if(panel->texts.begin(), panel->texts.end(),
                                     [](const auto& t) { return t.name == "pm_splash_text_01"; });
    CHECK_TRUE(text01 != panel->texts.end());
    if (text01 != panel->texts.end()) {
        CHECK_NEAR(text01->x, 590.0f, 1e-4);
        CHECK_NEAR(text01->anim_offset_x, 104.0f, 1e-4);
    }
    // The module's durations are the panel's.
    PauseMenu menu;
    for (std::size_t i = 0; i < kGroupCount; ++i)
        CHECK_NEAR(menu.groups()[i].duration, panel->animations[i].duration, 1e-6);
}

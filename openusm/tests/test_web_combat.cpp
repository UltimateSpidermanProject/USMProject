// Tests for engine/world/web_combat (Spider-Man's web moves and the victim's
// web states). Synthetic tests pin the ported rules; the corpus test decodes
// the retail Spider-Man combo table and checks the web rows and that the
// existing combo selection picks them.

#include <array>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/ai_state_graph.h"
#include "format/pcanim.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "test_harness.h"
#include "world/als_machine.h"
#include "world/combo_system.h"
#include "world/web_combat.h"

using namespace openusm::world;
using openusm::retail_hash;

OPENUSM_TEST(WebCombat, names_hash_to_the_retail_constants) {
    CHECK_EQ(retail_hash("Fd_Web_Tie"), web::kFdWebTie);
    CHECK_EQ(retail_hash("Air_Web"), web::kAirWeb);
    CHECK_EQ(retail_hash("Fd_Web_Punch"), web::kFdWebPunch);
    CHECK_EQ(retail_hash("Fd_Web_Kick"), web::kFdWebKick);
    CHECK_EQ(retail_hash("Fd_Web_Grab"), web::kFdWebGrab);
    CHECK_EQ(retail_hash("Web_To_Pole"), web::kWebToPole);
    CHECK_EQ(retail_hash("Fd_Web_Yank"), web::kFdWebYank);
    CHECK_EQ(retail_hash("Fd_Web_Tie_By_Spider"), web::kFdWebTieBySpider);
    CHECK_EQ(retail_hash("Web_Punch_By_Spider"), web::kWebPunchBySpider);
    CHECK_EQ(retail_hash("Web_Kick_By_Spider"), web::kWebKickBySpider);
    CHECK_EQ(retail_hash("Web_Grab_By_Spider"), web::kWebGrabBySpider);
    CHECK_EQ(retail_hash("Web_Pole_By_Spider"), web::kWebPoleBySpider);
    CHECK_EQ(retail_hash("Web_Yank_By_Spider"), web::kWebYankBySpider);
}

OPENUSM_TEST(WebCombat, strands_are_independent_and_end_does_not_spawn) {
    web::HandStrands strands;
    const auto start = retail_hash("WEB_START"), end = retail_hash("WEB_END");
    const auto l = retail_hash("BIP01 L HAND"), r = retail_hash("BIP01 R HAND");
    strands.signal(end,l);
    strands.signal(start,retail_hash("fakeroot"));
    CHECK_FALSE(strands.active());
    strands.signal(start,r);
    CHECK_TRUE(strands.right && !strands.left);
    strands.signal(start,l);
    strands.signal(start,r);
    strands.signal(retail_hash("ATTACK"),l);
    CHECK_TRUE(strands.left && strands.right);
    strands.signal(end,r);
    strands.step(web::kStrandSeconds,true,nullptr);  // the tail runs out
    CHECK_TRUE(strands.left && !strands.right);
    strands.signal(end,l);
    CHECK_TRUE(strands.active());
    strands.step(web::kStrandSeconds,true,nullptr);
    CHECK_FALSE(strands.active());
}

OPENUSM_TEST(WebCombat, a_strand_flies_to_the_target_and_its_tail_follows) {
    web::HandStrands strands;
    const auto start = retail_hash("WEB_START"), end = retail_hash("WEB_END");
    const auto l = retail_hash("BIP01 L HAND"), r = retail_hash("BIP01 R HAND");
    const std::array<float,3> hand{0,1,0};
    strands.signal(start,r,{10,1,0});
    CHECK_EQ(strands.right.line(hand)[1][0],0.0f);
    strands.step(web::kStrandSeconds/2,true,nullptr);
    CHECK_TRUE(std::abs(strands.right.line(hand)[1][0]-5.0f) < 1e-4f);
    const std::array<float,3> target{4,1,0};
    strands.step(web::kStrandSeconds,true,&target);  // it is there, and stays on him
    CHECK_EQ(strands.right.line(hand)[0][0],0.0f);
    CHECK_EQ(strands.right.line(hand)[1][0],4.0f);
    strands.signal(end,r);
    strands.step(web::kStrandSeconds/2,true,nullptr);
    CHECK_TRUE(std::abs(strands.right.line(hand)[0][0]-2.0f) < 1e-4f);
    CHECK_EQ(strands.right.line(hand)[1][0],4.0f);
    // The move ends without a WEB_END (usmwebsubdueloop2): let go by itself.
    strands.signal(start,l,target);
    strands.step(web::kStrandSeconds*2,true,nullptr);
    strands.step(0.01f,false,nullptr);
    CHECK_TRUE(strands.left && strands.left.released);
    CHECK_EQ(strands.left.line(hand)[0][0],0.0f);
}

OPENUSM_TEST(WebCombat, category_and_victim_mapping) {
    CHECK_TRUE(web::web_move_for_category(web::kFdWebTie) == web::WebMove::Tie);
    CHECK_TRUE(web::web_move_for_category(web::kAirWeb) == web::WebMove::AirWeb);
    CHECK_TRUE(web::web_move_for_category(retail_hash("Punch1")) == web::WebMove::None);
    CHECK_EQ(web::victim_category(web::WebMove::Tie), web::kFdWebTieBySpider);
    CHECK_EQ(web::victim_category(web::WebMove::AirWeb), web::kFdWebTieBySpider);
    CHECK_EQ(web::victim_category(web::WebMove::Yank), web::kWebYankBySpider);
    CHECK_EQ(web::victim_category(web::WebMove::None), 0u);
    CHECK_EQ(std::string(web::web_move_name(web::WebMove::Grab)), std::string("Fd_Web_Grab"));
}

OPENUSM_TEST(WebCombat, web_button_tap_then_held) {
    const auto word = [](const combo::ButtonSample& web_sample, bool allow_splat = true) {
        std::array<combo::ButtonSample, 6> buttons{};
        buttons[web::kWebButtonSlot] = web_sample;
        combo::InputFrame frame;
        frame.buttons = combo::sample_buttons(buttons);
        frame.smoothed_forward = {0.0f, 0.0f, 1.0f};
        frame.permissions.allow_web_splat = allow_splat;
        return combo::build_input_word(frame);
    };
    const auto tap = web::web_button(true, true, 0.0f);
    CHECK_TRUE(tap.triggered);
    CHECK_TRUE(tap.down);
    // The combo input word: tap -> 0x10 (web splat bit), held -> 0x100000.
    CHECK_EQ(word(tap) & 0x10u, 0x10u);
    CHECK_EQ(word(tap) & 0x100000u, 0u);
    CHECK_EQ(word(web::web_button(false, true, 0.19f)) & 0x100000u, 0u);
    CHECK_EQ(word(web::web_button(false, true, 0.2f)) & 0x100000u, 0x100000u);
    // The tap half is gated by loco_allow_web_splat.
    CHECK_EQ(word(tap, false) & 0x10u, 0u);
}

namespace {

web::WebbedVictim thug() {
    web::WebVictimCategories c;
    c.tie = c.punch = c.kick = c.grab = c.yank = c.pole = true;
    return {c, web::gang_skin_clips()};
}

void run(web::WebbedVictim& v, float seconds, float param54 = 0.0f) {
    const float dt = 1.0f / 30.0f;
    for (float t = 0; t < seconds; t += dt) v.step(dt, param54);
}

}  // namespace

OPENUSM_TEST(WebCombat, tie_timeline_start_loop_break_free) {
    auto v = thug();
    CHECK_TRUE(v.request(web::kFdWebTieBySpider));
    CHECK_TRUE(v.state() == web::WebVictimState::TieStart);
    run(v, 0.5f);
    CHECK_TRUE(v.state() == web::WebVictimState::TieStart);
    run(v, 0.1f);
    CHECK_TRUE(v.state() == web::WebVictimState::Trapped);
    // The loop needs one full pass (param 93 >= 1) before it may break.
    run(v, 2.7f);
    CHECK_TRUE(v.state() == web::WebVictimState::Trapped);
    run(v, 0.2f);
    CHECK_TRUE(v.state() == web::WebVictimState::Breaking);
    CHECK_TRUE(v.webbed());
    run(v, 1.1f);
    CHECK_TRUE(v.state() == web::WebVictimState::Free);
    CHECK_FALSE(v.webbed());
    const float total = web::tie_hold_seconds(web::gang_skin_clips());
    CHECK_TRUE(total > 4.46f && total < 4.47f);
}

OPENUSM_TEST(WebCombat, strike_reaction_returns_to_the_loop) {
    auto v = thug();
    v.request(web::kFdWebTieBySpider);
    run(v, 1.0f);
    CHECK_TRUE(v.state() == web::WebVictimState::Trapped);
    CHECK_TRUE(v.request(web::kWebPunchBySpider));
    CHECK_TRUE(v.state() == web::WebVictimState::Punched);
    run(v, 1.4f);
    CHECK_TRUE(v.state() == web::WebVictimState::Trapped);
    // The loop phase restarted: still tied a full loop later minus a frame.
    run(v, 2.7f);
    CHECK_TRUE(v.state() == web::WebVictimState::Trapped);
}

OPENUSM_TEST(WebCombat, param54_two_knocks_the_victim_out) {
    auto v = thug();
    v.request(web::kFdWebTieBySpider);
    run(v, 1.0f);
    v.step(1.0f / 30.0f, 2.0f);
    CHECK_TRUE(v.state() == web::WebVictimState::Unconscious);
    CHECK_FALSE(v.webbed());
    // A kick only knocks out late in its clip (phase >= 0.92).
    auto k = thug();
    k.request(web::kWebKickBySpider);
    run(k, 1.0f, 2.0f);
    CHECK_TRUE(k.state() == web::WebVictimState::Kicked);
    run(k, 1.1f, 2.0f);
    CHECK_TRUE(k.state() == web::WebVictimState::Unconscious);
}

OPENUSM_TEST(WebCombat, a_victim_without_the_category_ignores_the_request) {
    // VENOM: no Fd_Web_Tie_By_Spider, the strike reactions only.
    const auto cats = web::categories_from({web::kWebPunchBySpider, web::kWebKickBySpider, web::kWebGrabBySpider});
    web::WebbedVictim venom(cats, web::gang_skin_clips());
    CHECK_FALSE(venom.request(web::kFdWebTieBySpider));
    CHECK_TRUE(venom.state() == web::WebVictimState::Free);
    CHECK_FALSE(venom.request(retail_hash("Punch1")));
    // Its web punch reaction exists (VenHitFd) but is no web state.
    CHECK_TRUE(venom.request(web::kWebPunchBySpider));
    CHECK_TRUE(venom.state() == web::WebVictimState::Free);
    CHECK_FALSE(venom.request(web::kWebYankBySpider));
}

// ---------------------------------------------------------------------------
// Corpus: the web rows of the Spider-Man combo table and their selection.
// ---------------------------------------------------------------------------

namespace {

std::optional<combo::ComboTable> spidey_table(const char* root, const char* pack = "ULTIMATE_SPIDERMAN",
                                              const char* actor = "Spidey") {
    const auto bytes = openusm::fs::read_file(std::string(root) + "/" + pack + ".PCPACK");
    if (!bytes) return std::nullopt;
    const auto dir = openusm::format::parse_pcpack_directory(bytes->data(), bytes->size());
    if (!dir) return std::nullopt;
    for (const auto& row : dir->generic_entries) {
        if (row.name_hash != retail_hash(actor) || row.key_type != 56 || row.payload_size == 0) continue;
        const auto view = openusm::format::pcpack_payload_view(bytes->data(), bytes->size(), row);
        if (!view) continue;
        const auto ai = openusm::format::parse_base_ai(view->data, view->size);
        if (!ai || !ai->combo) continue;
        auto table = combo::decode_combo_table(view->data, view->size, *ai->combo);
        if (table) return std::move(*table);
    }
    return std::nullopt;
}

std::optional<std::size_t> pick(const combo::ComboTable& t, std::uint32_t triggered, std::uint32_t held_bits,
                                std::uint32_t current, float elapsed, bool target) {
    combo::ComboState s;
    combo::RetailRand rand;
    combo::ComboState::FrameContext f;
    f.input.buttons.triggered = triggered;
    f.input.buttons.held = held_bits;
    f.input.smoothed_forward = {0.0f, 0.0f, 1.0f};
    f.current_category = current;
    f.known_signal_category = current;
    f.known_signal_time = 100.0f;
    f.level_time = 100.0f + elapsed;
    if (target) {
        combo::TargetInfo thug;
        thug.present = true;
        thug.position = {0.0f, 0.0f, 4.0f};
        f.targeting_target_id = 7;
        f.targeting_target = thug;
        f.current_move_target = thug;
    }
    const auto r = s.frame(t, f, rand);
    if (!r) return std::nullopt;
    return r->move_index;
}

}  // namespace

OPENUSM_TEST(WebCombat, pole_needs_headroom_and_reach_and_holds_at_the_same_height_at_any_rate) {
    const web::Point from{0,1,0}, tip{4,7,0};
    CHECK_FALSE(web::pole_tether(from,{0,3,0},1).has_value());
    CHECK_FALSE(web::pole_tether(from,{9,7,0},1).has_value());
    for (const int fps : {30,60,120}) {
        auto tether = web::pole_tether(from,tip,1.0f);
        CHECK_TRUE(tether.has_value());
        if (!tether) return;
        auto at = from;
        for (int i = 0; i < fps/2; ++i) at = tether->pull(at,1.0f/static_cast<float>(fps));
        CHECK_TRUE(std::abs(at[0] - 2.0f) < 0.001f);
        CHECK_TRUE(std::abs(at[1] - 2.75f) < 0.001f);
        at = tether->pull(at,1.0f);
        CHECK_TRUE(at == tether->feet);
        CHECK_TRUE(tether->pull(at,0.5f) == at);
    }
}

OPENUSM_TEST(WebCombatCorpus, spidey_web_rows_and_selection) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for web combat evidence");
    const auto table = spidey_table(root);
    CHECK_TRUE(table.has_value());
    if (!table) return;
    const auto& t = *table;
    CHECK_EQ(t.moves.size(), std::size_t{52});
    struct Row { std::size_t i; std::uint32_t category, buttons, victim; float damage; std::int32_t kind, target_type; };
    const Row rows[] = {
        {26, web::kFdWebTie, 0x004, web::kFdWebTieBySpider, 10.0f, 3, 6},
        {27, web::kFdWebTie, 0x100, web::kFdWebTieBySpider, 10.0f, 3, 6},
        {28, web::kAirWeb, 0x004, web::kFdWebTieBySpider, 1.0f, 3, 6},
        {29, web::kFdWebPunch, 0x001, web::kWebPunchBySpider, 7.0f, 8, 0},
        {30, web::kFdWebKick, 0x002, web::kWebKickBySpider, 7.0f, 8, 0},
        {31, web::kFdWebGrab, 0x010, web::kWebGrabBySpider, 7.0f, 4, 0},
        {32, web::kWebToPole, 0x020, web::kWebPoleBySpider, 0.0f, 7, 6},
        {33, web::kFdWebYank, 0x100, web::kWebYankBySpider, 5.0f, 8, 0},
    };
    for (const auto& r : rows) {
        const auto& m = t.moves[r.i];
        CHECK_EQ(m.category_hash, r.category);
        CHECK_EQ(m.button_mask, r.buttons);
        CHECK_EQ(m.results_field_8, r.victim);
        CHECK_EQ(m.results_field_20, r.damage);
        CHECK_EQ(m.results_field_2c, r.kind);
        CHECK_EQ(m.target_type, r.target_type);
    }
    // Ties reach 20 m horizontally; ground ties 5 m and Air_Web 15 m vertically.
    CHECK_EQ(t.moves[26].range_horizontal_max, 20.0f);
    CHECK_EQ(t.moves[26].range_vertical_max, 5.0f);
    CHECK_EQ(t.moves[28].range_vertical_max, 15.0f);
    // The follow-ups link only from Fd_Web_Tie, window -1.33..0.12 s.
    CHECK_EQ(t.moves[29].links.size(), std::size_t{1});
    CHECK_EQ(t.moves[29].links[0].category_hash, web::kFdWebTie);

    const auto idle = retail_hash("Idle_Walk_Run");
    const auto name = [&](std::optional<std::size_t> i) {
        return i ? web::web_move_name(web::web_move_for_category(t.moves[*i].category_hash)) : "<none>";
    };
    // Web tap on a target from idle: Fd_Web_Tie. No target: nothing.
    CHECK_EQ(std::string(name(pick(t, 0x10, 0, idle, 0.0f, true))), std::string("Fd_Web_Tie"));
    CHECK_FALSE(pick(t, 0x10, 0, idle, 0.0f, false).has_value());
    // Punch / kick / grab / jump during the tie's window.
    CHECK_EQ(std::string(name(pick(t, 0x4, 0, web::kFdWebTie, -0.5f, true))), std::string("Fd_Web_Punch"));
    CHECK_EQ(std::string(name(pick(t, 0x8, 0, web::kFdWebTie, 0.0f, true))), std::string("Fd_Web_Kick"));
    CHECK_EQ(std::string(name(pick(t, 0x2, 0, web::kFdWebTie, 0.0f, true))), std::string("Fd_Web_Grab"));
    CHECK_EQ(std::string(name(pick(t, 0x1, 0, web::kFdWebTie, 0.0f, true))), std::string("Web_To_Pole"));
    // After the window closes a punch is no longer a web punch.
    CHECK_TRUE(name(pick(t, 0x4, 0, web::kFdWebTie, 0.5f, true)) != std::string("Fd_Web_Punch"));
}

OPENUSM_TEST(WebCombatCorpus, venom_combat_jumps_and_wall_links) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for Venom combat evidence");
    const auto table = spidey_table(root, "VENOM", "VENOM");
    CHECK_TRUE(table.has_value());
    CHECK_EQ(table->moves.size(), std::size_t{27});
    const auto press = [&](combo::ComboButton b, const char* from) {
        std::array<combo::ButtonSample, 6> buttons{};
        auto& sample = buttons[static_cast<std::size_t>(b)];
        sample.triggered = sample.down = true;
        return pick(*table, combo::sample_buttons(buttons).triggered, 0, retail_hash(from), 0, false);
    };
    using Button = combo::ComboButton;
    for (const auto button : {Button::Jump, Button::SuperJump}) {
        const bool normal = button == Button::Jump;
        const std::size_t index = normal ? 23 : 24;
        const auto& m = table->moves[index];
        CHECK_EQ(m.category_hash, retail_hash(normal ? "Combat_Jump" : "Loco_Combat_Jump"));
        CHECK_EQ(m.button_mask, normal ? 0x20u : 0x08u);
        CHECK_EQ(m.links.size(), std::size_t{13});
        for (const auto* from : {"Claw_1", "Tentacle_5", "Grab1", "Grab2"})
            CHECK_TRUE(press(button, from) == index);
        for (const auto* from : {"Idle_Walk_Run", "Grab3", "Fd_Feed", "Crawling"})
            CHECK_FALSE(press(button, from).has_value());
    }
    CHECK_TRUE(press(Button::Grab, "Idle_Walk_Run") == 11);
    CHECK_TRUE(press(Button::Punch, "Crawling") == 25);
    CHECK_TRUE(press(Button::Kick, "Crawling") == 26);
}

// BASE_AI VENOM (VENOM.PCPACK): the web and grab specials the viewer routes
// through choose_move (PCPACK_DIRECTORY).
OPENUSM_TEST(WebCombatCorpus, venom_feed_and_grab_rows_and_selection) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for Venom combat evidence");
    const auto table = spidey_table(root, "VENOM", "VENOM");
    CHECK_TRUE(table.has_value());
    if (!table) return;
    const auto& t = *table;
    CHECK_EQ(t.moves.size(), std::size_t{27});
    struct Row { std::size_t i; const char* category; std::uint32_t buttons; const char* victim; float damage; };
    const Row rows[] = {
        {12, "Grab1", 0x010, "Grab1_By_Venom", 20.0f},
        {13, "Grab2", 0x010, "Grab2_By_Venom", 0.0f},
        {14, "Grab3", 0x010, "Grab3_By_Venom", 0.0f},
        {15, "Grab3_Punch", 0x001, "Grab3_Punch_By_Venom", 20.0f},
        {16, "Grab3_Grab", 0x010, "Grab3_Grab_By_Venom", 10.0f},
        {17, "Fd_Feed", 0x004, "Fd_Feed_Close_By_Ven", 0.0f},
        {18, "Feed_Loop", 0x100, "Feed_Loop_By_Venom", 7.0f},
        {19, "Feed_Loop_Hack", 0x100, "Feed_Loop_By_Venom_Hack", 7.0f},
    };
    for (const auto& r : rows) {
        const auto& m = t.moves[r.i];
        CHECK_EQ(m.category_hash, retail_hash(r.category));
        CHECK_EQ(m.button_mask, r.buttons);
        CHECK_EQ(m.results_field_8, retail_hash(r.victim));
        CHECK_EQ(m.results_field_20, r.damage);
    }
    CHECK_EQ(t.moves[11].category_hash, retail_hash("Grab_Out_of_Range"));
    // Fd_Feed reaches 10 m, Feed_Loop 9 m within +-3 m vertically.
    CHECK_EQ(t.moves[17].results_string, std::string("feed_attack"));
    CHECK_EQ(t.moves[18].results_string, std::string("feed_loop"));
    CHECK_EQ(t.moves[19].results_string, std::string("feed_loop"));
    CHECK_EQ(t.moves[17].range_horizontal_max, 10.0f);
    CHECK_EQ(t.moves[18].range_horizontal_max, 9.0f);
    CHECK_EQ(t.moves[18].range_vertical_min, -3.0f);
    CHECK_EQ(t.moves[18].range_vertical_max, 3.0f);
    // Feed_Loop links Fd_Feed and Feed_Loop_Hack without a timed window
    // (its 0.01..0.2 s pair is not read: the link mode is not 3).
    bool from_feed = false, from_hack = false;
    for (const auto& link : t.moves[18].links) {
        from_feed |= link.category_hash == retail_hash("Fd_Feed") && link.mode != 3;
        from_hack |= link.category_hash == retail_hash("Feed_Loop_Hack") && link.mode != 3;
    }
    CHECK_TRUE(from_feed);
    CHECK_TRUE(from_hack);

    const auto idle = retail_hash("Idle_Walk_Run");
    const auto category = [&](std::optional<std::size_t> i) { return i ? t.moves[*i].category_hash : 0u; };
    // Web tap on a target: Fd_Feed. Held web during it: Feed_Loop.
    CHECK_EQ(category(pick(t, 0x10, 0, idle, 0.0f, true)), retail_hash("Fd_Feed"));
    CHECK_EQ(category(pick(t, 0, 0x10, retail_hash("Fd_Feed"), 0.5f, true)), retail_hash("Feed_Loop"));
    CHECK_EQ(category(pick(t, 0, 0x10, retail_hash("Feed_Loop"), 0.5f, true)), retail_hash("Feed_Loop_Hack"));
    // The grab button picks one of the grabs; a punch inside Grab3's window
    // is Grab3_Punch.
    const auto grab = category(pick(t, 0x2, 0, idle, 0.0f, true));
    CHECK_TRUE(grab == retail_hash("Grab1") || grab == retail_hash("Grab2") || grab == retail_hash("Grab3"));
    CHECK_EQ(category(pick(t, 0x4, 0, retail_hash("Grab3"), 0.0f, true)), retail_hash("Grab3_Punch"));
}

// ---------------------------------------------------------------------------
// U03: the web splat (Fd_Web_Splat_By_Spider) and the hit-react state's
// param 54 / end-of-reaction / bark rules (web_combat.h sections 5 and 6).
// ---------------------------------------------------------------------------

OPENUSM_TEST(WebSplat, names_hash_to_the_retail_constants) {
    CHECK_EQ(retail_hash("Fd_Web_Splat"), web::kFdWebSplat);
    CHECK_EQ(retail_hash("FdWebSplat"), web::kFdWebSplatHeroState);
    CHECK_EQ(retail_hash("Fd_Web_Splat_By_Spider"), web::kFdWebSplatBySpider);
    CHECK_EQ(retail_hash("FdWebSplatBySpiderStart"), web::kFdWebSplatBySpiderStart);
    CHECK_EQ(retail_hash("FdWebSplatBySpiderLoop"), web::kFdWebSplatBySpiderLoop);
    CHECK_EQ(retail_hash("FdWebSplatBySpiderEnd"), web::kFdWebSplatBySpiderEnd);
    CHECK_EQ(retail_hash("THUG_WBEY"), web::kThugWebbedBark);
    CHECK_EQ(retail_hash("THUG_TDMG"), web::kThugDamageBark);
    // No hero web move maps to the splat: it has no combo row (section 5).
    CHECK_TRUE(web::web_move_for_category(web::kFdWebSplat) == web::WebMove::None);
}

OPENUSM_TEST(WebSplat, blind_timeline_start_loop_break_free) {
    web::WebVictimCategories c;
    c.tie = c.splat = true;
    auto clips = web::gang_skin_clips();
    clips.splat_loop = 1.667f;  // gbs_webblindloop (GANG_SKIN_LT): a real loop
    web::WebbedVictim v(c, clips);
    CHECK_TRUE(v.request(web::kFdWebSplatBySpider));
    CHECK_TRUE(v.state() == web::WebVictimState::SplatStart);
    CHECK_TRUE(v.webbed());
    run(v, 0.45f);
    CHECK_TRUE(v.state() == web::WebVictimState::SplatStart);
    run(v, 0.1f);
    CHECK_TRUE(v.state() == web::WebVictimState::SplatLoop);
    // Param 54 ~ 2 does not knock a blinded victim out: no 54 rule.
    run(v, 0.7f, 2.0f);
    CHECK_TRUE(v.state() == web::WebVictimState::SplatLoop);
    // Phase 0.5 of 1.667 s = 0.83 s.
    run(v, 0.2f);
    CHECK_TRUE(v.state() == web::WebVictimState::SplatBreak);
    // The break began at most 0.1 s into that last run; it lasts 1.667 s.
    run(v, 1.5f);
    CHECK_TRUE(v.state() == web::WebVictimState::SplatBreak);
    run(v, 0.2f);
    CHECK_TRUE(v.state() == web::WebVictimState::Free);
    const auto hold = web::splat_hold_seconds(clips);
    CHECK_TRUE(hold.has_value() && *hold > 3.0f && *hold < 3.01f);
}

OPENUSM_TEST(WebSplat, unknown_loop_never_exits_and_a_tie_overrides) {
    web::WebVictimCategories c;
    c.tie = c.splat = true;
    web::WebbedVictim v(c, web::gang_skin_clips());  // gss_webblindloop: no pose samples
    CHECK_FALSE(web::splat_hold_seconds(web::gang_skin_clips()).has_value());
    CHECK_TRUE(v.request(web::kFdWebSplatBySpider));
    run(v, 30.0f);
    CHECK_TRUE(v.state() == web::WebVictimState::SplatLoop);
    CHECK_EQ(v.phase(), 0.0f);
    // The category's explicit rule: Fd_Web_Tie_By_Spider -> FdWebTieBySpiderStart.
    CHECK_TRUE(v.request(web::kFdWebTieBySpider));
    CHECK_TRUE(v.state() == web::WebVictimState::TieStart);
    // A machine without the category refuses the request.
    auto plain = thug();
    CHECK_FALSE(plain.request(web::kFdWebSplatBySpider));
    CHECK_TRUE(plain.state() == web::WebVictimState::Free);
    CHECK_TRUE(web::categories_from({web::kFdWebSplatBySpider}).splat);
    CHECK_FALSE(web::categories_from({web::kFdWebTieBySpider}).splat);
}

OPENUSM_TEST(WebSplat, hit_react_param54_writer) {
    web::ReactionParam54Input in;
    in.has_damage_interface = false;
    CHECK_FALSE(web::reaction_param54(in).has_value());
    in.has_damage_interface = true;
    in.hit_points = 0.0f;
    CHECK_EQ(*web::reaction_param54(in), 2.0f);
    in.hit_points = -3.0f;
    in.subdue_reaction = true;
    in.subdual = 10.0f;
    CHECK_EQ(*web::reaction_param54(in), 2.0f);  // hit points first
    in.hit_points = 50.0f;
    CHECK_EQ(*web::reaction_param54(in), 3.0f);  // tied and subdued
    in.ragdoll_ready = true;
    CHECK_EQ(*web::reaction_param54(in), 4.0f);
    in.subdual = 0.0f;
    CHECK_EQ(*web::reaction_param54(in), 0.0f);
    // Not a subdue reaction: the +0x1C test against 4.5.
    in.subdue_reaction = false;
    in.ragdoll_ready = false;
    in.state_1c = 4.49f;
    CHECK_EQ(*web::reaction_param54(in), 3.0f);
    in.state_1c = 4.5f;
    CHECK_EQ(*web::reaction_param54(in), 0.0f);
    // The tied victim's loop: 54 = 3 matches neither 54 rule of
    // FdWebTieBySpiderLoop, so it stays trapped while subdual > 0.
    auto v = thug();
    CHECK_TRUE(v.request(web::kFdWebTieBySpider));
    run(v, 10.0f, 3.0f);
    CHECK_TRUE(v.state() == web::WebVictimState::Trapped);
}

OPENUSM_TEST(WebSplat, reaction_end_and_bark) {
    CHECK_TRUE(web::reaction_end_state(false, 0.0f, 5.0f) == web::ReactionEnd::None);
    CHECK_TRUE(web::reaction_end_state(true, 0.0f, 5.0f) == web::ReactionEnd::Subdued);
    CHECK_TRUE(web::reaction_end_state(true, 0.0f, 0.0f) == web::ReactionEnd::Unconscious);
    CHECK_TRUE(web::reaction_end_state(true, 0.00005f, 0.0f) == web::ReactionEnd::None);   // alive, hp > 0
    CHECK_TRUE(web::reaction_end_state(true, 0.00005f, 1.0f) == web::ReactionEnd::Subdued); // hp < 1e-4
    CHECK_TRUE(web::reaction_end_state(true, 20.0f, 10.0f) == web::ReactionEnd::None);
    float cooldown = 0.0f;
    CHECK_EQ(web::reaction_bark(web::kFdWebSplatBySpider, cooldown), web::kThugWebbedBark);
    CHECK_EQ(cooldown, 5.0f);
    CHECK_EQ(web::reaction_bark(web::kFdWebTieBySpider, cooldown), 0u);
    cooldown = -0.1f;
    CHECK_EQ(web::reaction_bark(web::kFdWebTieBySpider, cooldown), web::kThugDamageBark);
}

namespace {

struct LoadedAls {
    std::optional<openusm::world::als::StateMachineData> machine;
    std::vector<std::pair<std::uint32_t, openusm::format::PcanimClip>> clips;
};

LoadedAls load_als(const char* root, const char* pack, std::uint32_t needed_category) {
    LoadedAls out;
    const auto bytes = openusm::fs::read_file(std::string(root) + "/" + pack);
    if (!bytes) return out;
    const auto dir = openusm::format::parse_pcpack_directory(bytes->data(), bytes->size());
    if (!dir) return out;
    for (const auto& row : dir->tl_entries) {
        if (row.tl_type != 8) continue;
        const auto v = openusm::format::pcpack_payload_view(bytes->data(), bytes->size(), row);
        if (!v) continue;
        const auto b = openusm::format::parse_pcanim(v->data, v->size);
        if (!b) continue;
        for (const auto& c : b->clips) out.clips.emplace_back(c.name.hash, c);
    }
    for (const auto& row : dir->generic_entries) {
        if (row.key_type != 3 || row.payload_size == 0) continue;
        const auto v = openusm::format::pcpack_payload_view(bytes->data(), bytes->size(), row);
        if (!v) continue;
        auto a = openusm::world::als::parse_als(v->data, v->size);
        if (!a || !a->base) continue;
        bool want = needed_category == 0;
        for (const auto& c : a->base->categories) want |= c.id == needed_category;
        if (want) { out.machine = std::move(*a->base); break; }
    }
    return out;
}

const openusm::world::als::State* find_state(const openusm::world::als::StateMachineData& m, std::uint32_t id) {
    for (const auto& s : m.states) if (s.id == id) return &s;
    return nullptr;
}

}  // namespace

OPENUSM_TEST(WebSplatCorpus, thug_blind_states_and_rules) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for web splat evidence");
    const auto loaded = load_als(root, "CITY_SKINHEAD_THUG.PCPACK", web::kFdWebSplatBySpider);
    CHECK_TRUE(loaded.machine.has_value());
    if (!loaded.machine) return;
    const auto& m = *loaded.machine;
    std::printf("SPLAT_CONTROL states=%zu categories=%zu clips=%zu\n", m.states.size(), m.categories.size(),
                loaded.clips.size());
    const auto clip = [&](std::uint32_t anim) -> const openusm::format::PcanimClip* {
        for (const auto& [hash, c] : loaded.clips) if (hash == anim) return &c;
        return nullptr;
    };
    // Category: incoming -> Start; explicit Fd_Web_Tie_By_Spider -> tie start.
    const openusm::world::als::Category* cat = nullptr;
    for (const auto& c : m.categories) if (c.id == web::kFdWebSplatBySpider) cat = &c;
    CHECK_TRUE(cat != nullptr);
    if (!cat) return;
    CHECK_EQ(cat->incoming_rules.size(), std::size_t{1});
    CHECK_EQ(cat->incoming_rules[0].action.dest, web::kFdWebSplatBySpiderStart);
    CHECK_EQ(cat->explicit_rules.size(), std::size_t{1});
    CHECK_EQ(cat->explicit_rules[0].signal, web::kFdWebTieBySpider);
    CHECK_EQ(cat->explicit_rules[0].action.dest, retail_hash("FdWebTieBySpiderStart"));
    const auto* start = find_state(m, web::kFdWebSplatBySpiderStart);
    const auto* loop = find_state(m, web::kFdWebSplatBySpiderLoop);
    const auto* end = find_state(m, web::kFdWebSplatBySpiderEnd);
    CHECK_TRUE(start && loop && end);
    if (!start || !loop || !end) return;
    CHECK_EQ(start->anim, retail_hash("gss_webblindhit"));
    CHECK_EQ(loop->anim, retail_hash("gss_webblindloop"));
    CHECK_EQ(end->anim, retail_hash("gss_webblindbreak"));
    CHECK_EQ(start->base_layer_field_54, 0x20Du);
    // Start -> Loop at clip end; Loop -> End on 93 in [0.5, 100]; End -> idle.
    CHECK_EQ(start->implicit_rules.size(), std::size_t{1});
    CHECK_EQ(start->implicit_rules[0].action.dest, web::kFdWebSplatBySpiderLoop);
    CHECK_EQ(start->implicit_rules[0].filters[0].param_id, 104u);
    CHECK_EQ(loop->implicit_rules.size(), std::size_t{1});
    CHECK_EQ(loop->implicit_rules[0].action.dest, web::kFdWebSplatBySpiderEnd);
    CHECK_EQ(loop->implicit_rules[0].filters.size(), std::size_t{1});
    CHECK_EQ(loop->implicit_rules[0].filters[0].param_id, 93u);
    CHECK_EQ(loop->implicit_rules[0].filters[0].min, web::kSplatLoopExitPhase);
    CHECK_EQ(end->implicit_rules[0].action.dest, retail_hash("idle"));
    // No param 54 rule anywhere in the three states.
    for (const auto* s : {start, loop, end})
        for (const auto& r : s->implicit_rules)
            for (const auto& f : r.filters) CHECK_TRUE(f.param_id != 54u);
    // Clip lengths, and the loop clip that has no pose samples.
    const auto clips = web::gang_skin_clips();
    const auto* hit = clip(start->anim);
    const auto* brk = clip(end->anim);
    const auto* lp = clip(loop->anim);
    CHECK_TRUE(hit && brk && lp);
    if (!hit || !brk || !lp) return;
    CHECK_TRUE(std::abs(hit->duration - clips.splat_start) < 0.002f);
    CHECK_TRUE(std::abs(brk->duration - clips.splat_break) < 0.002f);
    CHECK_TRUE(lp->has_no_pose_samples());
    CHECK_EQ(clips.splat_loop, 0.0f);
    // Trans groups 0 and 2 accept the splat from any state using them.
    int group_rules = 0;
    for (const auto& g : m.trans_groups)
        for (const auto& r : g.explicit_rules)
            if (r.signal == web::kFdWebSplatBySpider && r.action.dest == web::kFdWebSplatBySpiderStart) ++group_rules;
    CHECK_EQ(group_rules, 2);
}

OPENUSM_TEST(WebSplatCorpus, hero_has_no_splat_trigger) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for web splat evidence");
    const auto loaded = load_als(root, "ULTIMATE_SPIDERMAN.PCPACK", web::kFdWebTie);
    CHECK_TRUE(loaded.machine.has_value());
    if (!loaded.machine) return;
    const auto& m = *loaded.machine;
    // Positive control: group 7's Fd_Web_Tie rule resolves to a real state.
    int splat_rules = 0, tie_rules = 0;
    for (const auto& g : m.trans_groups)
        for (const auto& r : g.explicit_rules) {
            if (r.signal == web::kFdWebTie && find_state(m, r.action.dest)) ++tie_rules;
            if (r.signal == web::kFdWebSplat) {
                ++splat_rules;
                CHECK_EQ(r.action.dest, web::kFdWebSplatHeroState);
            }
        }
    std::printf("SPLAT_HERO states=%zu tie_rules=%d splat_rules=%d\n", m.states.size(), tie_rules, splat_rules);
    CHECK_TRUE(tie_rules >= 1);
    CHECK_EQ(splat_rules, 1);
    // The splat rule is dangling: no state FdWebSplat, no category Fd_Web_Splat.
    CHECK_TRUE(find_state(m, web::kFdWebSplatHeroState) == nullptr);
    for (const auto& c : m.categories) CHECK_TRUE(c.id != web::kFdWebSplat);
    // And the combo table has no row that plays or sends it.
    const auto table = spidey_table(root);
    CHECK_TRUE(table.has_value());
    if (!table) return;
    int ties = 0;
    for (const auto& mv : table->moves) {
        ties += mv.results_field_8 == web::kFdWebTieBySpider;
        CHECK_TRUE(mv.category_hash != web::kFdWebSplat);
        CHECK_TRUE(mv.results_field_8 != web::kFdWebSplatBySpider);
    }
    CHECK_TRUE(ties >= 3);
}

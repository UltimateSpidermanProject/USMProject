// Tests for engine/world/combo_system (retail combo selection).
// Synthetic tests exercise the ported functions; corpus tests (OPENUSM_CORPUS)
// decode the retail Spider-Man / Venom BASE_AI combos and replay real chains.

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>
#include <vector>

#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/ai_state_graph.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "test_harness.h"
#include "world/combo_system.h"
#include "world/combat_rules.h"

using namespace openusm::world::combo;
using openusm::retail_hash;

namespace {

ComboMove make_move(const char* category, std::uint32_t buttons, std::int32_t target_type) {
    ComboMove m;
    m.category_hash = retail_hash(category);
    m.direction_mask = kDirectionAny;
    m.button_mask = buttons;
    m.target_type = target_type;
    m.target_size = 1;
    m.range_horizontal_min = 0.0f;
    m.range_horizontal_max = 7.0f;
    m.range_vertical_min = 0.0f;
    m.range_vertical_max = 3.0f;
    return m;
}

ComboLink link_any(const char* category) { return {retail_hash(category), 0, 0.0f, 0.0f}; }
ComboLink link_window(const char* category, float lo, float hi) { return {retail_hash(category), 3, lo, hi}; }

TargetInfo thug_at(float z) {
    TargetInfo t;
    t.present = true;
    t.position = {0.0f, 0.0f, z};
    return t;
}

}  // namespace

OPENUSM_TEST(ComboInput, data_button_remap_matches_retail_table) {
    // 0x446E50, one bit at a time.
    const std::uint32_t expected[18] = {0x4, 0x8, 0x10, 0x20, 0x2, 0x1, 0x40000, 0x80000, 0x100000,
                                        0x200000, 0x20000, 0x10000, 0x100000, 0x80000, 0x40004,
                                        0x40008, 0x20000, 0x10000};
    for (int bit = 0; bit < 18; ++bit) CHECK_EQ(data_buttons_to_input(1u << bit), expected[bit]);
    CHECK_EQ(data_buttons_to_input(0x40000u), 0u);
    CHECK_EQ(data_buttons_to_input(0x3u), 0xCu);
}

OPENUSM_TEST(ComboInput, buttons_hold_threshold_and_suppression) {
    std::array<ButtonSample, 6> b{};
    b[2] = {true, true, false, 0.0f};    // punch: triggered, not yet held long enough
    b[3] = {true, false, false, 0.2f};   // kick held exactly 0.2 s -> held
    b[4] = {true, true, true, 5.0f};     // web suppressed -> nothing
    b[0] = {true, false, false, 0.19f};  // jump held 0.19 s -> not held
    const auto w = sample_buttons(b);
    CHECK_EQ(w.triggered, 0x4u);
    CHECK_EQ(w.held, 0x8u);
}

OPENUSM_TEST(ComboInput, direction_bits_relative_to_smoothed_facing) {
    InputFrame f;
    f.smoothed_forward = {0.0f, 0.0f, 1.0f};
    f.stick = {0.0f, 0.0f, 0.0f};
    CHECK_EQ(build_input_word(f), kDirectionNeutral);
    f.stick = {0.0f, 0.0f, 1.0f};
    CHECK_EQ(build_input_word(f), 0x60000000u);  // strong along
    f.stick = {0.8f, 0.0f, 1.0f};                // 38.7 deg: mild along, no lateral
    CHECK_EQ(build_input_word(f), 0x20000000u);
    f.stick = {0.0f, 0.0f, -1.0f};
    CHECK_EQ(build_input_word(f), 0x18000000u);  // strong away
    f.stick = {1.0f, 0.0f, 0.0f};                // side = Sz*Dx = 1
    CHECK_EQ(build_input_word(f), 0x06000000u);
    f.stick = {-1.0f, 0.0f, 0.0f};
    CHECK_EQ(build_input_word(f), 0x01800000u);
    f.stick = {1.0f, 0.0f, 1.0f};  // 45 deg: mild along + mild lateral (0.7071068 > 0.7071)
    CHECK_EQ(build_input_word(f), 0x22000000u);
    f.stick = {0.0f, 5.0f, 0.0f};  // vertical only: y is zeroed -> neutral
    CHECK_EQ(build_input_word(f), kDirectionNeutral);
}

OPENUSM_TEST(ComboInput, loco_permissions_gate_bits_like_retail) {
    InputFrame f;
    f.buttons.triggered = 0x1F;  // jump grab punch kick web
    f.buttons.held = 0x10;       // web held
    f.permissions.allow_punch = false;
    CHECK_EQ(build_input_word(f) & 0xFFFFu, 0x13u);  // punch AND kick cleared (retail)
    f.permissions = {};
    f.permissions.allow_dodge = false;
    f.permissions.allow_web_tie = false;
    const auto w = build_input_word(f);
    CHECK_EQ(w & 0xFFFFu, 0x1Eu);
    CHECK_EQ(w & 0x100000u, 0u);
    // 0x10000: web held AND jump triggered (computed before gating).
    CHECK_EQ(w & 0x10000u, 0x10000u);
}

OPENUSM_TEST(ComboInput, air_bit_needs_one_air_attack_and_punch_or_kick) {
    InputFrame f;
    f.buttons.triggered = 0x4;
    f.air_attack_count = 0;
    CHECK_EQ(build_input_word(f) & 0x40000u, 0u);
    f.air_attack_count = 1;
    CHECK_EQ(build_input_word(f) & 0x40000u, 0x40000u);
    f.air_attack_count = 2;
    CHECK_EQ(build_input_word(f) & 0x40000u, 0u);
    f.air_attack_count = 1;
    f.buttons.triggered = 0x10;
    CHECK_EQ(build_input_word(f) & 0x40000u, 0u);
}

OPENUSM_TEST(ComboInput, has_combat_input_ignores_gates_and_reads_axes) {
    InputFrame f;
    CHECK_FALSE(has_combat_input(f, 0.0f, 0.0f));
    CHECK_TRUE(has_combat_input(f, -0.5f, 0.0f));
    CHECK_TRUE(has_combat_input(f, 0.0f, -0.5f));
    f.buttons.triggered = 0x4;
    f.permissions.allow_punch = false;
    CHECK_TRUE(has_combat_input(f, 0.0f, 0.0f));
}

OPENUSM_TEST(ComboInput, facing_history_weights_and_fallback) {
    FacingHistory h;
    for (int i = 0; i < 10; ++i) h.push({0.0f, 0.0f, 1.0f});
    auto s = h.smoothed();
    CHECK(std::abs(s[2] - 1.0f) < 1e-6f);
    // Entries 5 and 6 (pushed 5 and 6 frames ago) carry 0.35 each.
    FacingHistory h2;
    for (int i = 0; i < 4; ++i) h2.push({1.0f, 0.0f, 0.0f});  // will be entries 6..9 after 6 more
    for (int i = 0; i < 6; ++i) h2.push({0.0f, 0.0f, 1.0f});
    s = h2.smoothed();
    // x weight = .35 + .05*3 = .5, z weight = .05*5 + .35 = .6
    CHECK(std::abs(s[0] - 0.5f / std::sqrt(0.61f)) < 1e-5f);
    // |sum|^2 <= 0.01: retail falls back to entry 3 instead of the sum.
    FacingHistory h3;
    h3.push({1.0f, 0.0f, 0.0f});  // becomes entry 3
    for (int i = 0; i < 2; ++i) h3.push({0.0f, 0.0f, 0.0f});
    h3.push({0.0f, 0.0f, 0.5f});  // entry 0; sum = (.05, 0, .025), |sum|^2 = .003125
    s = h3.smoothed();
    CHECK(std::abs(s[0] - 1.0f) < 1e-6f);
    CHECK(std::abs(s[2]) < 1e-6f);
}

OPENUSM_TEST(ComboScore, trigger_quality_and_extra_buttons) {
    auto m = make_move("Punch1", 0x1, 0);
    CHECK_EQ(trigger_score(m, 0x4 | kDirectionNeutral), 3);   // any dir 1, exact +2
    CHECK_EQ(trigger_score(m, 0x4 | 0x8), 2);                 // extra kick: +1
    CHECK_EQ(trigger_score(m, 0x8), kRejected);               // missing punch
    m.direction_mask = kDirectionNeutral;
    CHECK_EQ(trigger_score(m, 0x4 | kDirectionNeutral), 5);   // neutral hit: 3 + 2
    CHECK_EQ(trigger_score(m, 0x4 | 0x60000000u), kRejected);
    m.direction_mask = 0x08000000u;                           // mild-away only
    CHECK_EQ(trigger_score(m, 0x4 | 0x18000000u), 4);         // mask has a mild bit: 2 + 2
    m.direction_mask = 0x77A00000u;                           // includes strong bits
    CHECK_EQ(trigger_score(m, 0x4 | 0x20000000u), 5);         // 3 + 2
    m.direction_mask = 0x80000004u;                           // sign bit: exact compare, weight 5
    CHECK_EQ(trigger_score(m, 0x80000004u), 5);
    CHECK_EQ(trigger_score(m, 0x4), kRejected);
}

OPENUSM_TEST(ComboScore, target_rules) {
    auto m = make_move("Punch1", 0x1, 0);
    TargetInfo none;
    TargetInfo thug = thug_at(2.0f);
    CHECK_EQ(target_score(m, thug, false), 10);          // power 0 vs 0, size 1 vs 1
    thug.power_level = 3;                                // a = 4: floor(10 - 2.5*3/7 + .5) = 9
    CHECK_EQ(target_score(m, thug, false), 9);
    thug.power_level = 0;
    thug.character_size = 3;                             // b = 2: floor(5 + .5) = 5
    CHECK_EQ(target_score(m, thug, false), 5);
    thug.has_ai = false;
    CHECK_EQ(target_score(m, thug, false), 0);
    CHECK_EQ(target_score(m, none, false), kRejected);
    m.target_type = 4;
    CHECK_EQ(target_score(m, none, false), 10);
    CHECK_EQ(target_score(m, none, true), 0);
    CHECK_EQ(target_score(m, thug_at(1.0f), false), 0);
    m.target_type = 5;
    CHECK_EQ(target_score(m, none, true), 1);
    CHECK_EQ(target_score(m, thug_at(1.0f), false), kRejected);
}

OPENUSM_TEST(ComboScore, link_windows_and_range) {
    auto m = make_move("Punch2", 0x1, 0);
    CHECK_TRUE(links_allow(m, retail_hash("anything"), -100.0f));  // no links
    m.links = {link_window("Punch1", -0.033f, 2.0f), link_any("Idle_Walk_Run")};
    const auto p1 = retail_hash("Punch1");
    CHECK_TRUE(links_allow(m, p1, 0.033f));     // elapsed -0.033: inclusive
    CHECK_FALSE(links_allow(m, p1, 0.04f));     // before the window
    CHECK_TRUE(links_allow(m, p1, -2.0f));      // inclusive end
    CHECK_FALSE(links_allow(m, p1, -2.01f));
    CHECK_FALSE(links_allow(m, p1, -100.0f));   // no known signal
    CHECK_TRUE(links_allow(m, retail_hash("Idle_Walk_Run"), -100.0f));
    CHECK_FALSE(links_allow(m, retail_hash("Kick1"), 0.0f));
    m.links = {{p1, 2, -10.0f, 10.0f}};  // modes other than 0/3 never match
    CHECK_FALSE(links_allow(m, p1, 0.0f));

    CHECK_TRUE(range_allows(m, {3.0f, -2.9f, 4.0f}));   // horizontal 5, |dy| 2.9
    CHECK_FALSE(range_allows(m, {6.0f, 0.0f, 4.0f}));   // horizontal 7.2
    CHECK_FALSE(range_allows(m, {0.0f, 3.5f, 0.0f}));
    m.range_horizontal_min = 1.0f;
    CHECK_FALSE(range_allows(m, {0.0f, 0.0f, 0.5f}));
    CHECK_EQ(time_to_signal(p1, p1, 10.5f, 10.0f), 0.5f);
    CHECK_EQ(time_to_signal(p1, retail_hash("Kick1"), 10.5f, 10.0f), -100.0f);
}

OPENUSM_TEST(ComboScore, melee_can_buffer_a_press_near_contact_only_for_the_current_link) {
    auto move = make_move("Punch2", 0x1, 0);
    move.links = {link_window("Punch1", -0.033f, 0.5f)};
    MoveContext c;
    c.target = thug_at(2.0f);
    c.delta = {0,0,2};
    c.input_word = 0x4 | kDirectionNeutral;
    c.current_category = retail_hash("Punch1");
    c.time_to_signal = 0.067f;
    CHECK_EQ(score_move(move,c), kRejected);
    c.buffer_melee = true;
    CHECK_TRUE(score_move(move,c) > 0);
    c.time_to_signal = 0.101f;
    CHECK_EQ(score_move(move,c), kRejected);
    c.time_to_signal = -0.51f;
    CHECK_EQ(score_move(move,c), kRejected);
    c.time_to_signal = 0.05f;
    c.current_category = retail_hash("Kick1");
    CHECK_EQ(score_move(move,c), kRejected);
}

OPENUSM_TEST(ComboScore, combat_level_gate) {
    auto m = make_move("Punch4", 0x1, 0);
    m.min_combat_level = 2;
    MoveContext c;
    c.target = thug_at(2.0f);
    c.delta = {0.0f, 0.0f, 2.0f};
    c.input_word = 0x4 | kDirectionNeutral;
    c.combat_level = 1;
    CHECK_EQ(score_move(m, c), kRejected);
    c.combat_level = 2;
    CHECK_EQ(score_move(m, c), 13);
}

OPENUSM_TEST(ComboChoose, msvcr71_rand_sequence) {
    RetailRand r;
    CHECK_EQ(r.next(), 41);
    CHECK_EQ(r.next(), 18467);
    CHECK_EQ(r.next(), 6334);
    CHECK_EQ(r.next(), 26500);
}

OPENUSM_TEST(ComboChoose, best_score_ties_pending_and_class13) {
    ComboTable t;
    t.moves.push_back(make_move("A", 0x1, 0));
    t.moves.push_back(make_move("B", 0x1, 0));
    t.moves.push_back(make_move("C", 0x2, 0));
    ChooseContext c;
    c.move.target = thug_at(2.0f);
    c.move.delta = {0.0f, 0.0f, 2.0f};
    c.move.input_word = 0x4 | kDirectionNeutral;
    c.target_id = 7;
    RetailRand rand;  // first rand() = 41 -> 41*2/32768 -> index 0
    ComboState s;
    auto r = s.choose(t, c, rand);
    CHECK_TRUE(r.selected);
    CHECK_EQ(r.best_score, 13);
    CHECK_EQ(r.candidates.size(), std::size_t{2});
    CHECK_EQ(r.move_index, std::size_t{0});
    CHECK_EQ(s.next_target_id(), 7u);
    // A pending move blocks new choices.
    r = s.choose(t, c, rand);
    CHECK_FALSE(r.selected);
    CHECK_EQ(*s.next_move(), std::size_t{0});
    s.start_next_move();
    CHECK_EQ(*s.current_move(), std::size_t{0});
    CHECK_FALSE(s.next_move().has_value());
    // Class 13 loses 1000 unless the probe passes.
    t.moves[0].move_class = 13;
    t.moves[1].move_class = 13;
    r = s.choose(t, c, rand);
    CHECK_FALSE(r.selected);
    CHECK_TRUE(r.class13_probe_used);
    c.class13_probe_passes = true;
    r = s.choose(t, c, rand);
    CHECK_TRUE(r.selected);
    // Target type 5 stores the alt target.
    ComboTable t5;
    t5.moves.push_back(make_move("Counter", 0x1, 5));
    ComboState s5;
    ChooseContext c5;
    c5.move.has_alt_target = true;
    c5.move.input_word = 0x4;
    c5.target_id = 1;
    c5.alt_target_id = 9;
    r = s5.choose(t5, c5, rand);
    CHECK_TRUE(r.selected);
    CHECK_EQ(r.best_score, 4);  // target 1 + trigger 3
    CHECK_EQ(s5.next_target_id(), 9u);
    // Scores of 0 are selectable (best starts at 0), negatives are not.
    ComboTable t0;
    t0.moves.push_back(make_move("Z", 0x1, 4));
    t0.moves[0].direction_mask = 0x08000000u;
    ComboState s0;
    ChooseContext c0;
    c0.move.input_word = 0x4;  // no away bit -> trigger -100
    CHECK_FALSE(s0.choose(t0, c0, rand).selected);
}

OPENUSM_TEST(ComboFrame, air_count_gate_keep_target_and_variety) {
    ComboTable t;
    t.moves.push_back(make_move("Punch1", 0x1, 0));
    t.moves[0].links = {link_any("Idle_Walk_Run")};
    t.moves[0].keep_target = true;
    t.moves.push_back(make_move("Kick2", 0x2, 0));
    t.moves[1].links = {link_window("Punch1", -0.033f, 2.0f)};
    ComboState s;
    RetailRand rand;
    ComboState::FrameContext f;
    f.input.buttons.triggered = 0x4;
    f.current_category = retail_hash("Idle_Walk_Run");
    f.targeting_target_id = 5;
    f.targeting_target = thug_at(2.0f);
    auto r = s.frame(t, f, rand);
    CHECK_TRUE(r.has_value());
    CHECK_EQ(r->move_index, std::size_t{0});
    s.start_next_move();
    // Now Punch1 plays; the targeting system switched target, but keep_target
    // reuses the current move's target.
    f.input.buttons.triggered = 0x8;
    f.current_category = retail_hash("Punch1");
    f.known_signal_category = f.current_category;
    f.known_signal_time = 1.0f;
    f.level_time = 1.25f;
    f.targeting_target_id = 6;
    f.current_move_target = thug_at(2.0f);
    r = s.frame(t, f, rand);
    CHECK_TRUE(r.has_value());
    CHECK_EQ(r->move_index, std::size_t{1});
    CHECK_EQ(s.next_target_id(), 5u);
    CHECK_EQ(s.variety(), 2.0f);  // same target, different button mask
    // Two air attacks stop all selection.
    ComboState air;
    air.count_air_attack();
    air.count_air_attack();
    f.current_category = retail_hash("Idle_Walk_Run");
    f.input.buttons.triggered = 0x4;
    CHECK_FALSE(air.frame(t, f, rand).has_value());
    air.left_air();
    CHECK_TRUE(air.frame(t, f, rand).has_value());
}

// ---------------------------------------------------------------------------
// Corpus.
// ---------------------------------------------------------------------------

namespace {

struct HeroCombo {
    std::optional<ComboTable> table;
    std::size_t rows = 0;
};

HeroCombo load_hero(const char* root, const char* pack, const char* actor) {
    HeroCombo out;
    std::string path = std::string(root) + "/" + pack;
    const auto bytes = openusm::fs::read_file(path);
    if (!bytes) return out;
    const auto dir = openusm::format::parse_pcpack_directory(bytes->data(), bytes->size());
    if (!dir) return out;
    for (const auto& row : dir->generic_entries) {
        if (row.name_hash != retail_hash(actor) || row.key_type != 56 || row.payload_size == 0) continue;
        ++out.rows;
        const auto view = openusm::format::pcpack_payload_view(bytes->data(), bytes->size(), row);
        if (!view) continue;
        const auto ai = openusm::format::parse_base_ai(view->data, view->size);
        if (!ai || !ai->combo) continue;
        auto table = decode_combo_table(view->data, view->size, *ai->combo);
        if (table) out.table = std::move(*table);
    }
    return out;
}

std::size_t find_move(const ComboTable& t, const char* category, std::uint32_t buttons, std::int32_t type) {
    for (std::size_t i = 0; i < t.moves.size(); ++i) {
        const auto& m = t.moves[i];
        if (m.category_hash == retail_hash(category) && m.button_mask == buttons && m.target_type == type) {
            return i;
        }
    }
    return t.moves.size();
}

// Drives ComboState through one press while the hero shows `category`, with
// the signal of that category `elapsed` seconds in the past.
std::optional<std::size_t> press(ComboState& s, const ComboTable& t, std::uint32_t button_bit,
                                 const char* category, float elapsed, bool target, std::int32_t level,
                                 const Vec3& stick = {0.0f, 0.0f, 0.0f}) {
    RetailRand rand;
    ComboState::FrameContext f;
    f.input.buttons.triggered = button_bit;
    f.input.stick = stick;
    f.input.smoothed_forward = {0.0f, 0.0f, 1.0f};
    f.current_category = retail_hash(category);
    f.known_signal_category = f.current_category;
    f.known_signal_time = 100.0f;
    f.level_time = 100.0f + elapsed;
    if (target) {
        f.targeting_target_id = 42;
        f.targeting_target = thug_at(2.0f);
        f.current_move_target = f.targeting_target;
    }
    f.combat_level = level;
    const auto r = s.frame(t, f, rand);
    if (!r) return std::nullopt;
    s.start_next_move();
    return r->move_index;
}

const char* name_of(const ComboTable& t, std::optional<std::size_t> i) {
    static const char* const names[] = {"Punch1", "Punch2", "Punch3", "Punch4", "Punch5", "Kick1",
                                        "Kick2", "Kick3", "Kick4", "Kick5", "Air_Punch", "Air_Punch2",
                                        "Air_Punch_No_Target", "Claw_1", "Claw_Step_1", "Claw_2",
                                        "Claw_3", "Tentacle_1", "Tentacle_2", "Tentacle_Step_1"};
    if (!i) return "<none>";
    for (const char* n : names) if (t.moves[*i].category_hash == retail_hash(n)) return n;
    return "<other>";
}

}  // namespace

OPENUSM_TEST(ComboCorpus, spidey_decodes_and_replays_chains) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for combo evidence");
    const auto hero = load_hero(root, "ULTIMATE_SPIDERMAN.PCPACK", "Spidey");
    std::size_t links = 0;
    if (hero.table) for (const auto& m : hero.table->moves) links += m.links.size();
    std::printf("Spidey combo: rows=%zu moves=%zu links=%zu chains=%zu\n", hero.rows,
                hero.table ? hero.table->moves.size() : 0, links, hero.table ? hero.table->chain_count : 0);
    CHECK_EQ(hero.rows, std::size_t{1});
    CHECK_TRUE(hero.table.has_value());
    if (!hero.table) return;
    const auto& t = *hero.table;
    CHECK_EQ(t.moves.size(), std::size_t{52});
    CHECK_EQ(links, std::size_t{198});
    CHECK_EQ(t.chain_count, std::size_t{0});
    // Field spot-checks (VERIFIED offsets against the dump).
    CHECK_EQ(t.moves[0].category_hash, retail_hash("Punch1"));
    CHECK_EQ(t.moves[0].results_field_8, retail_hash("Wounded_Right"));
    CHECK_EQ(t.moves[0].direction_mask, kDirectionAny);
    CHECK_EQ(t.moves[0].button_mask, 0x1u);
    CHECK_EQ(t.moves[1].links.size(), std::size_t{2});
    CHECK_EQ(t.moves[1].links[0].category_hash, retail_hash("Punch1"));
    CHECK_EQ(t.moves[1].links[0].mode, 3);
    CHECK_EQ(t.moves[1].links[0].window_max, 2.0f);
    CHECK_EQ(t.moves[3].min_combat_level, 2);
    CHECK_EQ(t.moves[4].min_combat_level, 4);
    CHECK_EQ(t.moves[12].move_class, 13);  // Bounce_Punch1
    CHECK_EQ(t.moves[26].results_string, std::string("web_tie"));

    // Punch-punch-punch with a combat level of 0: the fourth press is refused.
    ComboState s;
    auto m = press(s, t, 0x4, "Idle_Walk_Run", 0.0f, true, 0);
    CHECK_EQ(std::string(name_of(t, m)), std::string("Punch1"));
    m = press(s, t, 0x4, "Punch1", 0.1f, true, 0);
    CHECK_EQ(std::string(name_of(t, m)), std::string("Punch2"));
    m = press(s, t, 0x4, "Punch2", 0.1f, true, 0);
    CHECK_EQ(std::string(name_of(t, m)), std::string("Punch3"));
    m = press(s, t, 0x4, "Punch3", 0.1f, true, 0);
    CHECK_FALSE(m.has_value());
    // With combat level 4 the chain reaches Punch5.
    m = press(s, t, 0x4, "Punch3", 0.1f, true, 4);
    CHECK_EQ(std::string(name_of(t, m)), std::string("Punch4"));
    m = press(s, t, 0x4, "Punch4", 0.1f, true, 4);
    CHECK_EQ(std::string(name_of(t, m)), std::string("Punch5"));
    // Too late (2.1 s after the signal): no follow-up.
    ComboState late;
    CHECK_FALSE(press(late, t, 0x4, "Punch1", 2.1f, true, 0).has_value());
    // Too early (0.04 s before the signal).
    CHECK_FALSE(press(late, t, 0x4, "Punch1", -0.04f, true, 0).has_value());

    // Kick chain and a mixed punch-kick-punch chain.
    ComboState k;
    CHECK_EQ(std::string(name_of(t, press(k, t, 0x8, "Idle_Walk_Run", 0.0f, true, 0))), std::string("Kick1"));
    CHECK_EQ(std::string(name_of(t, press(k, t, 0x8, "Kick1", 0.5f, true, 0))), std::string("Kick2"));
    CHECK_EQ(std::string(name_of(t, press(k, t, 0x8, "Kick2", 0.5f, true, 0))), std::string("Kick3"));
    ComboState mix;
    CHECK_EQ(std::string(name_of(t, press(mix, t, 0x4, "Idle_Walk_Run", 0.0f, true, 0))), std::string("Punch1"));
    CHECK_EQ(std::string(name_of(t, press(mix, t, 0x8, "Punch1", 0.2f, true, 0))), std::string("Kick2"));
    CHECK_EQ(std::string(name_of(t, press(mix, t, 0x4, "Kick2", 0.2f, true, 0))), std::string("Punch3"));

    // Without a target the no-target duplicates (type 4) are chosen.
    ComboState nt;
    m = press(nt, t, 0x4, "Idle_Walk_Run", 0.0f, false, 0);
    CHECK_TRUE(m.has_value());
    if (m) {
        CHECK_EQ(*m, find_move(t, "Punch1", 0x1, 4));
    }

    // Air: Air_Punch on a target, then Air_Punch2 after one counted air attack.
    ComboState air;
    m = press(air, t, 0x4, "Jump_In_Air", 0.0f, true, 0);
    CHECK_EQ(std::string(name_of(t, m)), std::string("Air_Punch"));
    air.count_air_attack();
    m = press(air, t, 0x4, "Air_Punch", 0.5f, true, 0);
    CHECK_EQ(std::string(name_of(t, m)), std::string("Air_Punch2"));
    ComboState air2;
    m = press(air2, t, 0x4, "Jump_In_Air", 0.0f, false, 0);
    CHECK_EQ(std::string(name_of(t, m)), std::string("Air_Punch_No_Target"));
}

OPENUSM_TEST(ComboCorpus, spidey_missed_air_strikes_use_kind4_and_cannot_repeat_in_combat_fall) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for combo evidence");
    const auto hero = load_hero(root,"ULTIMATE_SPIDERMAN.PCPACK","Spidey");
    CHECK(hero.table.has_value());
    if (!hero.table) return;
    const auto& t = *hero.table;
    CHECK(t.moves.size() > 25);
    for (std::size_t i=0; i<t.moves.size(); ++i)
        CHECK_EQ(openusm::world::combat::untargeted_air_strike(t.moves[i]), i == 22 || i == 25);
    for (const auto* category : {"Jump_In_Air","Jump_Double","Jump_From_Swing","Jump_Launch"}) {
        for (const auto button : {0x4u,0x8u}) {
            ComboState state;
            const auto move = press(state,t,button,category,0.0f,false,0,{0,0,1});
            CHECK_EQ(move.value_or(99),button == 0x4u ? 22u : 25u);
            state.count_air_attack();
            CHECK_FALSE(press(state,t,button,"Combat_Fall",0.0f,false,0).has_value());
        }
    }
}

OPENUSM_TEST(ComboCorpus, venom_direction_picks_claw_variants) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for combo evidence");
    const auto hero = load_hero(root, "VENOM.PCPACK", "VENOM");
    std::printf("Venom combo: rows=%zu moves=%zu\n", hero.rows, hero.table ? hero.table->moves.size() : 0);
    CHECK_EQ(hero.rows, std::size_t{1});
    CHECK_TRUE(hero.table.has_value());
    if (!hero.table) return;
    const auto& t = *hero.table;
    CHECK_EQ(t.moves.size(), std::size_t{27});
    CHECK_EQ(t.moves[1].direction_mask, kDirectionNeutral);  // Claw_1
    // Neutral stick: Claw_1 (neutral bonus 15) beats Claw_Step_1 (13).
    ComboState s;
    auto m = press(s, t, 0x4, "Idle_Walk_Run", 0.0f, false, 0);
    CHECK_EQ(std::string(name_of(t, m)), std::string("Claw_1"));
    CHECK_EQ(std::string(name_of(t, press(s, t, 0x4, "Claw_1", 0.3f, false, 0))), std::string("Claw_2"));
    CHECK_EQ(std::string(name_of(t, press(s, t, 0x4, "Claw_2", 0.3f, false, 0))), std::string("Claw_3"));
    // A pushed stick removes the neutral bit: Claw_Step_1.
    ComboState d;
    m = press(d, t, 0x4, "Idle_Walk_Run", 0.0f, false, 0, {0.0f, 0.0f, 1.0f});
    CHECK_EQ(std::string(name_of(t, m)), std::string("Claw_Step_1"));
    // Kick button: Tentacle_1 (neutral) then Tentacle_2.
    ComboState k;
    CHECK_EQ(std::string(name_of(t, press(k, t, 0x8, "Idle_Walk_Run", 0.0f, false, 0))), std::string("Tentacle_1"));
    CHECK_EQ(std::string(name_of(t, press(k, t, 0x8, "Tentacle_1", 0.3f, false, 0))), std::string("Tentacle_2"));
}

// Tests for engine/world/enemy_combat (retail AI melee decisions).
// Synthetic tests exercise the ported rules; corpus tests (OPENUSM_CORPUS)
// read the real thug / cop / Venom BASE_AI params, chains and hit points.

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
#include "world/enemy_combat.h"

using namespace openusm::world::combat;
using openusm::retail_hash;
namespace cb = openusm::world::combo;

namespace {

cb::ComboMove simple_move(const char* category, std::uint32_t buttons) {
    cb::ComboMove m;
    m.category_hash = retail_hash(category);
    m.direction_mask = cb::kDirectionAny;
    m.button_mask = buttons;
    m.range_horizontal_min = 0.0f;
    m.range_horizontal_max = 20.0f;
    m.range_vertical_min = -2.0f;
    m.range_vertical_max = 2.0f;
    return m;
}

ComboChain simple_chain(const char* name, std::vector<std::uint16_t> moves, float weight) {
    ComboChain c;
    c.name_hash = retail_hash(name);
    c.moves = std::move(moves);
    c.min_attack_distance = 0.0f;
    c.max_attack_distance = 1.75f;
    c.select_min_distance = 0.0f;
    c.select_max_distance = 3.4e38f;
    c.weight = weight;
    c.recovery_time = 2.0f;
    return c;
}

bool near(float a, float b, float eps = 1e-5f) { return std::fabs(a - b) <= eps; }

}  // namespace

OPENUSM_TEST(EnemyCombat, weighted_pick_follows_retail_rand) {
    // rand() first draw with seed 1 is 41: r = 41/32767 * 1.0 -> first chain.
    RetailRand rand;
    const auto i = weighted_pick({0.75f, 0.25f}, rand);
    CHECK_TRUE(i.has_value());
    CHECK_EQ(*i, std::size_t{0});
    RetailRand r2;
    CHECK_FALSE(weighted_pick({0.0f, -1.0f}, r2).has_value());
    // A non-positive weight is never picked even if first.
    RetailRand r3;
    CHECK_EQ(*weighted_pick({0.0f, 1.0f}, r3), std::size_t{1});
}

OPENUSM_TEST(EnemyCombat, chain_weight_filters_distance_range_and_links) {
    cb::ComboTable t;
    t.moves.push_back(simple_move("Punch_Jab", 0x1));
    auto c = simple_chain("jab", {0}, 0.5f);
    ChainChoiceInput in;
    in.distance = 1.0f;
    in.horizontal = 1.0f;
    in.dy = 0.0f;
    CHECK_TRUE(near(chain_weight(c, t, in), 0.5f));
    in.dy = -2.5f;  // signed vertical window [-2, 2]
    CHECK_TRUE(near(chain_weight(c, t, in), 0.0f));
    in.dy = 0.0f;
    c.select_min_distance = 2.0f;
    CHECK_TRUE(near(chain_weight(c, t, in), 0.0f));
    c.select_min_distance = 0.0f;
    t.moves[0].links.push_back({retail_hash("Combat_Idle"), 0, 0.0f, 0.0f});
    in.current_category = retail_hash("Idle_Walk_Run");
    CHECK_TRUE(near(chain_weight(c, t, in), 0.0f));
    in.current_category = retail_hash("Combat_Idle");
    CHECK_TRUE(near(chain_weight(c, t, in), 0.5f));
    c.min_attack_distance = 0.5f;
    c.max_attack_distance = 3.0f;
    in.predicted_distance = 3.5f;
    CHECK_TRUE(near(chain_weight(c, t, in), 0.0f));
    in.predicted_distance = 3.0f;
    CHECK_TRUE(near(chain_weight(c, t, in), 0.5f));
    RetailRand rand;
    in.has_als = false;
    CHECK_FALSE(choose_chain({c}, t, in, rand).has_value());
}

OPENUSM_TEST(EnemyCombat, punch_block_counter_opens_a_block_window) {
    EnemyCombatParams p;
    p.punch_to_block_timer = 26.0f;  // GANG_FTB_BASE values
    p.punch_to_block_limit = 39.0f;
    p.punch_blocking_timer = 70.0f;
    EnemyCombat c;
    c.init(p);
    c.on_incoming_move(0);
    CHECK_TRUE(c.blocking_time <= 0.0f);
    c.on_incoming_move(0);  // 52/30 >= 39/30
    CHECK_TRUE(near(c.blocking_time, 70.0f / 30.0f, 1e-4f));
    CHECK_TRUE(near(c.punch_counter, 0.0f));
    CHECK_TRUE(c.on_reaction(0) == EnemyCombat::Reaction::kBlock);
    CHECK_TRUE(c.on_reaction(2) == EnemyCombat::Reaction::kDefault);
    CHECK_TRUE(c.blocking_time <= 0.0f);
    // A non-class-0 move never counts.
    EnemyCombat d;
    d.init(p);
    d.on_incoming_move(1);
    d.on_incoming_move(1);
    CHECK_TRUE(d.blocking_time <= 0.0f);
}

OPENUSM_TEST(EnemyCombat, recovery_only_counts_down_without_a_move) {
    EnemyCombat c;
    EnemyCombatParams p;
    p.default_attack_recovery_time = 0.2f;
    c.set_recovery(nullptr, p);
    CHECK_TRUE(near(c.recovery, 0.2f));
    ComboChain ch;
    ch.recovery_time = 4.0f;
    c.set_recovery(&ch, p);
    CHECK_TRUE(near(c.recovery, 4.0f));
    c.tick(1.0f, true);
    CHECK_TRUE(near(c.recovery, 4.0f));
    c.tick(5.0f, false);
    CHECK_TRUE(near(c.recovery, 0.0f));
}

OPENUSM_TEST(EnemyCombat, tokens_cap_displace_redeem_and_expire) {
    TokenManager m;
    CHECK_TRUE(m.acquire(1, 99, 4.0f, 2, 2));
    CHECK_TRUE(m.acquire(2, 99, 100.0f, 2, 2));
    CHECK_TRUE(m.acquire(1, 99, 4.0f, 2, 2));  // already holding
    // Far newcomer cannot displace: (sqrt(400)+3)^2 = 529 > key[1] = 100.
    CHECK_FALSE(m.acquire(3, 99, 400.0f, 2, 2));
    // Close newcomer displaces the farther holder: (1+3)^2 = 16 < 100.
    CHECK_TRUE(m.acquire(3, 99, 1.0f, 2, 2));
    CHECK_TRUE(m.holds(3));
    CHECK_FALSE(m.holds(2));
    m.redeem(1, 5.0f);  // destroys every un-redeemed token on target 99
    CHECK_TRUE(m.holds(1));
    CHECK_FALSE(m.holds(3));
    m.tick(4.0f);
    CHECK_TRUE(m.holds(1));
    m.tick(1.5f);
    CHECK_FALSE(m.holds(1));
    // max_redeemed reached -> refused.
    TokenManager n;
    CHECK_TRUE(n.acquire(1, 7, 1.0f, 3, 1));
    n.redeem(1, 5.0f);
    CHECK_FALSE(n.acquire(2, 7, 1.0f, 3, 1));
}

OPENUSM_TEST(EnemyCombat, combat_idle_orders) {
    EnemyCombatParams p;
    p.min_engage_distance = 0.0f;
    p.max_engage_distance = 1.75f;
    CombatIdle idle;
    idle.activate(p);
    RetailRand rand;
    IdleInput in;
    in.actor = {0.0f, 0.0f, 0.0f};
    in.target = {10.0f, 0.0f, 0.0f};
    auto o = idle.tick(0.016f, in, 5.0f, rand);
    CHECK_TRUE(o.kind == MoveOrder::Kind::kGoto);
    CHECK_TRUE(near(o.arrival, 0.875f));
    CHECK_TRUE(near(o.speed, 4.0f));
    // Timer re-armed to (rand*0.4+0.8)*(1/3): no order next frame.
    CHECK_TRUE(idle.movement_timer > 0.26f && idle.movement_timer <= 0.4f);
    CHECK_TRUE(idle.tick(0.016f, in, 5.0f, rand).kind == MoveOrder::Kind::kNone);
    idle.movement_timer = 0.0f;
    in.target = {1.0f, 0.0f, 0.0f};
    o = idle.tick(0.016f, in, 5.0f, rand);
    CHECK_TRUE(o.kind == MoveOrder::Kind::kStrafe);
    CHECK_TRUE(o.voice_watk);
    CHECK_TRUE(near(o.angle, 1.5707964f));
    idle.movement_timer = 0.0f;
    in.spacing_slot = 2;
    o = idle.tick(0.016f, in, 5.0f, rand);
    CHECK_TRUE(near(o.range_min, 4.0f));
    CHECK_TRUE(near(o.range_max, 7.0f));
    CHECK_TRUE(near(o.dest[0], 6.0f));
    const auto s = combat_spacing_pos(1, {0.0f, 0.0f, 0.0f}, 2.0f);
    CHECK_TRUE(near(s[0], 1.4142135f, 1e-4f) && near(s[2], 1.4142135f, 1e-4f));
}

OPENUSM_TEST(EnemyCombat, spacing_places_have_one_owner_each) {
    SpacingSlots slots;
    const Vec3 target{0.0f, 0.0f, 0.0f};
    int a = -1, b = -1;
    slots.update(2, a, {0.0f, 0.0f, 9.0f}, target, 5.0f);  // place 0 is +z
    CHECK_EQ(a, 0);
    CHECK_TRUE(!slots.taken_by_other(0, 2));
    // Farther than the owner: same place, not his.
    slots.update(3, b, {0.0f, 0.0f, 12.0f}, target, 5.0f);
    CHECK_EQ(b, 0);
    CHECK_TRUE(slots.taken_by_other(0, 3));
    CHECK_TRUE(!slots.taken_by_other(0, 2));
    // Nearer than the owner was: he takes it over.
    slots.update(3, b, {0.0f, 0.0f, 6.0f}, target, 5.0f);
    CHECK_TRUE(!slots.taken_by_other(0, 3));
    CHECK_TRUE(slots.taken_by_other(0, 2));
    slots.leave(3, b);
    CHECK_EQ(b, -1);
    CHECK_TRUE(!slots.taken_by_other(0, 2));
    slots.update(3, b, {0.0f, 0.0f, 6.0f}, target, 5.0f);
    slots.forget(3);
    CHECK_TRUE(!slots.taken_by_other(0, 2));
    // Two places on, on the actor's own side: 2 is +x, 6 is -x.
    CHECK_EQ(neighbour_slot(0, {3.0f, 0.0f, 6.0f}, target, 5.0f), 2);
    CHECK_EQ(neighbour_slot(0, {-3.0f, 0.0f, 6.0f}, target, 5.0f), 6);
}

OPENUSM_TEST(EnemyCombat, idle_steps_beside_a_taken_place) {
    CombatIdle idle;
    idle.activate(EnemyCombatParams{});
    RetailRand rand;
    IdleInput in;
    in.actor = {3.0f, 0.0f, 20.0f};
    in.spacing_slot = 0;
    in.slot_taken = true;
    const auto o = idle.tick(0.016f, in, 5.0f, rand);
    CHECK_TRUE(o.kind == MoveOrder::Kind::kGoto);
    CHECK_TRUE(near(o.dest[0], 5.0f) && near(o.dest[2], 0.0f));
    CHECK_EQ(idle.slot, 2);
}

OPENUSM_TEST(EnemyCombat, idle_transition_needs_token_and_chain) {
    cb::ComboTable t;
    t.moves.push_back(simple_move("Punch_Jab", 0x1));
    std::vector<ComboChain> chains{simple_chain("jab", {0}, 1.0f)};
    EnemyCombatParams p;
    EnemyCombat c;
    TokenManager tokens;
    RetailRand rand;
    ChainChoiceInput in;
    in.distance = 1.0f;
    in.horizontal = 1.0f;
    auto r = idle_check_transition(1, 9, false, false, true, 1.0f, c, p, tokens, chains, t, in, rand);
    CHECK_TRUE(r.result == Transition::kFailure);
    c.recovery = 0.5f;  // still recovering
    r = idle_check_transition(1, 9, true, false, true, 1.0f, c, p, tokens, chains, t, in, rand);
    CHECK_TRUE(r.result == Transition::kNone);
    c.recovery = 0.0f;
    r = idle_check_transition(1, 9, true, false, true, 1.0f, c, p, tokens, chains, t, in, rand);
    CHECK_TRUE(r.result == Transition::kSuccess);
    CHECK_TRUE(r.voice_atkn);
    CHECK_TRUE(c.chain.has_value());
    // A second thug is refused the single token and re-arms recovery.
    EnemyCombat c2;
    r = idle_check_transition(2, 9, true, false, true, 9.0f, c2, p, tokens, chains, t, in, rand);
    CHECK_TRUE(r.result == Transition::kNone);
    CHECK_TRUE(c2.recovery >= 0.0f && c2.recovery <= 2.0f);
}

OPENUSM_TEST(EnemyCombat, move_to_attack_window_backoff_approach) {
    ComboChain ch = simple_chain("c", {0}, 1.0f);
    ch.min_attack_distance = 1.0f;
    ch.max_attack_distance = 2.0f;
    EnemyCombatParams p;
    const Vec3 fwd{0.0f, 0.0f, 1.0f};
    auto s = move_to_attack_check(&ch, true, true, {1.5f, 0, 0}, fwd, {0, 0, 0}, 5.0f, 0, true, p);
    CHECK_TRUE(s.result == Transition::kSuccess);
    s = move_to_attack_check(&ch, true, false, {1.5f, 0, 0}, fwd, {0, 0, 0}, 5.0f, 0, true, p);
    CHECK_TRUE(s.result == Transition::kFailure);
    s = move_to_attack_check(&ch, true, true, {0.5f, 0, 0}, fwd, {0, 0, 0}, 5.0f, 0, true, p);
    CHECK_TRUE(s.result == Transition::kNone);
    CHECK_TRUE(near(s.order.dest[0], 0.5f + 2.5f));  // step = min^2 + 1.5
    s = move_to_attack_check(&ch, true, true, {9.0f, 0, 0}, fwd, {0, 0, 0}, 5.0f, 0, true, p);
    CHECK_TRUE(s.order.kind == MoveOrder::Kind::kGoto);
    CHECK_TRUE(near(s.order.arrival, 1.0f));
    s = move_to_attack_check(&ch, true, true, {9.0f, 0, 0}, fwd, {0, 0, 0}, 0.0f, 2, true, p);
    CHECK_TRUE(s.result == Transition::kFailure);
}

OPENUSM_TEST(EnemyCombat, chain_stepper_presses_and_finishes) {
    cb::ComboTable t;
    t.moves.push_back(simple_move("Punch_Jab", 0x1));
    t.moves.push_back(simple_move("Punch_Gut", 0x2));
    t.moves[1].links.push_back({retail_hash("Punch_Jab"), 3, 0.1f, 0.5f});
    ComboChain ch = simple_chain("jg", {0, 1}, 1.0f);
    ch.telegraphs.push_back({0x5D, 0.01f, 1.0f});
    std::vector<ComboChain> chains{ch};
    ChainStepper s;
    s.set_chain(0, chains, t, 10.0f);
    CHECK_EQ(s.take_input(), move_input_word(t.moves[0]));
    CHECK_EQ(s.take_input(), 0u);
    ChainFrame f;
    f.now = 10.5f;
    f.dt = 0.016f;
    f.hero_targeted = true;
    f.combat_has_current = true;
    auto tel = s.frame(chains, t, f);
    CHECK_EQ(tel.size(), std::size_t{1});
    CHECK_EQ(s.step, std::size_t{0});  // timed link, no signal yet
    f.als_attack_or_action_signal = true;
    s.frame(chains, t, f);
    CHECK_EQ(s.step, std::size_t{1});
    CHECK_EQ(s.take_input(), move_input_word(t.moves[1]));
    s.finish(chains);
    CHECK_FALSE(s.active(chains));
    CHECK_FALSE(chain_link_immediate(t.moves[0], t.moves[1]));
    CHECK_TRUE(chain_link_immediate(t.moves[1], t.moves[0]));
}

// ---------------------------------------------------------------------------
// Corpus.
// ---------------------------------------------------------------------------

namespace {

struct Enemy {
    std::optional<EnemyCombatParams> params;
    std::optional<cb::ComboTable> table;
    std::vector<ComboChain> chains;
    std::optional<EntityHitPoints> hp;
};

Enemy load_enemy(const char* root, const char* pack, const char* actor) {
    Enemy e;
    const auto bytes = openusm::fs::read_file(std::string(root) + "/" + pack);
    if (!bytes) return e;
    const auto dir = openusm::format::parse_pcpack_directory(bytes->data(), bytes->size());
    if (!dir) return e;
    for (const auto& row : dir->generic_entries) {
        if (row.name_hash != retail_hash(actor) || row.payload_size == 0) continue;
        const auto view = openusm::format::pcpack_payload_view(bytes->data(), bytes->size(), row);
        if (!view) continue;
        if (row.key_type == 56) {
            const auto ai = openusm::format::parse_base_ai(view->data, view->size);
            if (!ai) continue;
            e.params = read_enemy_params(*ai);
            if (ai->combo) {
                auto t = cb::decode_combo_table(view->data, view->size, *ai->combo);
                if (t) e.table = std::move(*t);
                e.chains = decode_chains(view->data, view->size, *ai->combo);
            }
        } else if (row.key_type == 4) {
            e.hp = find_entity_hit_points(view->data, view->size);
        }
    }
    return e;
}

}  // namespace

// Every entity whose mash header says it has a script_data_interface (+0x0E
// bit 0x20) is read, and none without it.
OPENUSM_TEST(EnemyCombatCorpus, script_numbers_match_the_header_flag) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the script numbers");
    int flagged = 0, seen = 0;
    const auto five = [&](const char* pack, const char* actor) {
        float number = 0;
        const auto bytes = openusm::fs::read_file(std::string(root) + "/" + pack);
        if (!bytes) return number;
        const auto dir = openusm::format::parse_pcpack_directory(bytes->data(), bytes->size());
        if (!dir) return number;
        for (const auto& row : dir->generic_entries) {
            if (row.key_type != 4 || row.payload_size < 0x10) continue;
            const auto view = openusm::format::pcpack_payload_view(bytes->data(), bytes->size(), row);
            if (!view) continue;
            const auto numbers = find_entity_script_numbers(view->data, view->size);
            const bool has = (view->data[0x0E] & 0x20) != 0;
            CHECK_TRUE(has == numbers.has_value());
            ++seen;
            flagged += has;
            if (numbers && row.name_hash == retail_hash(actor)) number = (*numbers)[4];
        }
        return number;
    };
    CHECK_TRUE(five("CITY_GMU_MAN.PCPACK", "gmu_man_ct") == 16.0f);
    CHECK_TRUE(five("CITY_GMU_WOMAN.PCPACK", "gmu_woman_ct") == 17.0f);
    CHECK_TRUE(five("PK_LM_STORM_RACES.PCPACK", "johnny_storm") == 48.0f);
    CHECK_TRUE(five("CITY_MERC_GANG.PCPACK", "gang_mercs_base") == 13.0f);
    CHECK_TRUE(flagged >= 4 && seen > flagged);
}

OPENUSM_TEST(EnemyCombatCorpus, skinhead_thug) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for enemy combat evidence");
    const auto e = load_enemy(root, "CITY_SKINHEAD_THUG.PCPACK", "GANG_SKIN_BASE");
    CHECK_TRUE(e.params.has_value() && e.table.has_value() && e.hp.has_value());
    const auto& p = *e.params;
    CHECK_TRUE(near(p.default_attack_recovery_time, 2.0f));
    CHECK_TRUE(near(p.min_engage_distance, 0.0f));
    CHECK_TRUE(near(p.max_engage_distance, 1.75f));
    CHECK_TRUE(near(p.attack_token_release_time, 5.0f));
    CHECK_EQ(p.max_acquired_attack_tokens, 2);
    CHECK_EQ(p.max_redeemed_attack_tokens, 2);
    CHECK_TRUE(near(p.desired_combat_radius, 5.0f));  // not in data: retail default
    CHECK_EQ(e.chains.size(), std::size_t{2});
    CHECK_EQ(e.chains[0].name_hash, retail_hash("knife_attack"));
    CHECK_EQ(e.chains[1].name_hash, retail_hash("secondary_punch"));
    CHECK_TRUE(near(e.chains[0].weight, 0.75f) && near(e.chains[1].weight, 0.25f));
    CHECK_TRUE(near(e.chains[0].max_attack_distance, 1.75f));
    CHECK_TRUE(near(e.chains[0].recovery_time, 2.0f));
    CHECK_EQ(e.chains[1].moves.size(), std::size_t{1});
    CHECK_EQ(e.chains[1].moves[0], std::uint16_t{1});
    CHECK_EQ(e.table->moves[0].category_hash, retail_hash("Punch_Jab"));
    CHECK_EQ(e.table->moves[0].results_field_c, retail_hash("Dodge"));
    CHECK_TRUE(near(e.hp->hit_points, 15.0f) && near(e.hp->max_armor, 1000.0f) && near(e.hp->armor, 0.0f));
    std::printf("GANG_SKIN_BASE hp=%g chains=%zu\n", static_cast<double>(e.hp->hit_points), e.chains.size());
}

OPENUSM_TEST(EnemyCombatCorpus, ftb_thug_blocks) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for enemy combat evidence");
    const auto e = load_enemy(root, "CITY_FTB_THUG.PCPACK", "GANG_FTB_BASE");
    CHECK_TRUE(e.params.has_value() && e.hp.has_value());
    const auto& p = *e.params;
    CHECK_TRUE(near(p.punch_to_block_timer, 26.0f) && near(p.punch_to_block_limit, 39.0f) &&
               near(p.punch_blocking_timer, 70.0f));
    CHECK_EQ(p.max_acquired_attack_tokens, 3);
    CHECK_TRUE(near(p.default_attack_recovery_time, 0.2f));
    CHECK_TRUE(near(e.hp->hit_points, 19.0f));
    EnemyCombat c;
    c.init(p);
    c.on_incoming_move(0);
    c.on_incoming_move(0);
    CHECK_TRUE(c.blocking_time > 2.3f);  // second consecutive punch -> 70 frames of blocking
}

OPENUSM_TEST(EnemyCombatCorpus, thin_cop) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for enemy combat evidence");
    const auto e = load_enemy(root, "CITY_THIN_COP.PCPACK", "GMU_COP_THIN");
    CHECK_TRUE(e.params.has_value() && e.hp.has_value());
    CHECK_TRUE(near(e.params->min_engage_distance, 8.0f) && near(e.params->max_engage_distance, 16.0f));
    CHECK_EQ(e.chains.size(), std::size_t{11});
    CHECK_TRUE(near(e.hp->hit_points, 30.0f));
}

OPENUSM_TEST(EnemyCombatCorpus, venom_s01) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for enemy combat evidence");
    const auto e = load_enemy(root, "S01_GAMEPLAY_PACK.PCPACK", "venom_s01");
    CHECK_TRUE(e.params.has_value() && e.table.has_value() && e.hp.has_value());
    CHECK_TRUE(near(e.params->time_to_attack, 5.0f) && near(e.params->engage_timer, 2.0f));
    CHECK_EQ(e.table->moves.size(), std::size_t{10});
    CHECK_EQ(e.chains.size(), std::size_t{8});
    CHECK_TRUE(near(e.hp->hit_points, 150.0f));
    std::size_t claw = e.chains.size();
    for (std::size_t i = 0; i < e.chains.size(); ++i) {
        if (e.chains[i].name_hash == retail_hash("Right_Claw")) claw = i;
    }
    CHECK_TRUE(claw < e.chains.size());
    if (claw >= e.chains.size()) return;
    const auto& c = e.chains[claw];
    CHECK_EQ(c.moves.size(), std::size_t{3});
    CHECK_TRUE(near(c.max_attack_distance, 5.0f) && near(c.recovery_time, 4.0f));
    CHECK_FALSE(c.telegraphs.empty());
}

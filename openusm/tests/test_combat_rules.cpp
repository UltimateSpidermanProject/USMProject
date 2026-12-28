// Combat level (gv_combat_level) and combo-hit damage.
// Synthetic tests exercise the ported rules; corpus tests (OPENUSM_CORPUS)
// re-derive the evidence from the retail scripts and BASE_AI combo moves.

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <optional>
#include <string>
#include <vector>

#include "core/chuck_vm.h"
#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/ai_state_graph.h"
#include "format/pc_script.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "test_harness.h"
#include "world/combat_rules.h"
#include "world/combo_system.h"

using namespace openusm::world::combat;
using openusm::retail_hash;
using openusm::world::combo::ComboMove;
using openusm::world::combo::ComboTable;

// ---------------------------------------------------------------------------
// Combat level.
// ---------------------------------------------------------------------------

OPENUSM_TEST(CombatLevel, progression_step_table_and_default) {
    CHECK_EQ(convert_to_progression_step(1.0f), 0.0f);
    CHECK_EQ(convert_to_progression_step(2.0f), 1.0f);
    CHECK_EQ(convert_to_progression_step(30.0f), 9.0f);
    CHECK_EQ(convert_to_progression_step(32.0f), 20.0f);
    CHECK_EQ(convert_to_progression_step(24.0f), 32.0f);  // the one step above the default
    CHECK_EQ(convert_to_progression_step(41.0f), 31.0f);
    CHECK_EQ(convert_to_progression_step(0.0f), 31.0f);   // default
    CHECK_EQ(convert_to_progression_step(42.0f), 31.0f);
    CHECK_EQ(convert_to_progression_step(7.5f), 31.0f);   // EQ on floats: no rounding
    CHECK_EQ(convert_to_progression_step(-3.0f), 31.0f);
}

OPENUSM_TEST(CombatLevel, new_game_and_truncation) {
    CHECK_EQ(CombatProgress{}.gv_combat_level(), kGvCombatLevelBlockValue);
    CHECK_EQ(CombatProgress{}.combat_level(), 0);
    CHECK_EQ(CombatProgress::new_game().combat_level(), 1);
    CHECK_EQ(combat_level_from_gv(3.99f), 3);
    CHECK_EQ(combat_level_from_gv(-1.5f), -1);  // _ftol truncates toward zero
    CHECK_EQ(combat_level_from_gv(std::numeric_limits<float>::quiet_NaN()),
             static_cast<std::int32_t>(0x80000000u));
}

OPENUSM_TEST(CombatLevel, combo_unlocking_rule) {
    auto p = CombatProgress::new_game();
    CHECK_FALSE(p.handle_combo_unlocking(1.0f));   // step 0
    CHECK_FALSE(p.handle_combo_unlocking(30.0f));  // step 9 is not > 9
    CHECK_EQ(p.combat_level(), 1);
    CHECK_TRUE(p.handle_combo_unlocking(7.0f));    // step 10 > 9
    CHECK_EQ(p.gv_combat_level(), 2.0f);
    CHECK_FALSE(p.handle_combo_unlocking(32.0f));  // step 20 is not > 20; already 2
    CHECK_TRUE(p.handle_combo_unlocking(17.0f));   // step 21 > 20
    CHECK_EQ(p.combat_level(), 4);
    CHECK_FALSE(p.handle_combo_unlocking(2.0f));   // never lowered
    CHECK_EQ(p.combat_level(), 4);

    // Level 4 straight from 1, and from the default step (story 0 / unknown).
    auto q = CombatProgress::new_game();
    CHECK_TRUE(q.handle_combo_unlocking(24.0f));
    CHECK_EQ(q.combat_level(), 4);
    auto r = CombatProgress::new_game();
    CHECK_TRUE(r.handle_combo_unlocking(0.0f));
    CHECK_EQ(r.combat_level(), 4);

    // A value set elsewhere (e.g. a save) above the target is kept; between
    // targets the "else" branch still applies.
    CombatProgress s(3.0f);
    CHECK_TRUE(s.handle_combo_unlocking(17.0f));
    CHECK_EQ(s.gv_combat_level(), 4.0f);
    CombatProgress t(1.5f);
    CHECK_TRUE(t.handle_combo_unlocking(7.0f));
    CHECK_EQ(t.gv_combat_level(), 2.0f);
    CombatProgress u(5.0f);
    CHECK_FALSE(u.handle_combo_unlocking(17.0f));
    CHECK_EQ(u.gv_combat_level(), 5.0f);
}

// ---------------------------------------------------------------------------
// Damage.
// ---------------------------------------------------------------------------

namespace {

ComboMove make_move(const char* category, float damage, const char* reaction, const char* c, int move_class) {
    ComboMove m;
    m.category_hash = retail_hash(category);
    m.results_field_20 = damage;
    m.results_field_8 = retail_hash(reaction);
    m.results_field_c = retail_hash(c);
    m.move_class = move_class;
    return m;
}

}  // namespace

OPENUSM_TEST(CombatDamage, hit_data_maps_results_fields) {
    const auto m = make_move("Punch1", 5.0f, "Wounded_Right", "Dodge", 13);
    const auto h = combo_hit_data(m);
    CHECK_EQ(h.damage, 5.0f);
    CHECK_EQ(h.reaction_category, retail_hash("Wounded_Right"));
    CHECK_EQ(h.attacker_category, retail_hash("Punch1"));
    CHECK_EQ(h.category_c, retail_hash("Dodge"));
    CHECK_EQ(h.move_class, 13);
}

OPENUSM_TEST(CombatDamage, scaled_damage_rounding_and_floor) {
    CHECK_EQ(scaled_damage(5.0f, 1.0f), 5.5f);
    CHECK_EQ(scaled_damage(10.0f, 1.0f), 10.5f);
    CHECK_EQ(scaled_damage(5.0f, 2.0f), 10.5f);
    CHECK_EQ(scaled_damage(0.25f, 1.0f), 1.0f);   // 0.75 <= 1 -> 1
    CHECK_EQ(scaled_damage(0.5f, 1.0f), 1.0f);    // exactly 1 -> 1
    CHECK_EQ(scaled_damage(0.6f, 1.0f), 1.1f);    // > 1 kept
    CHECK_EQ(scaled_damage(5.0f, 0.0f), 0.5f);    // mod 0: no floor
    CHECK_EQ(scaled_damage(-4.0f, 1.0f), 0.0f);   // clamped at 0
    CHECK_EQ(scaled_damage(0.0f, 1.0f), 0.5f);
}

OPENUSM_TEST(CombatDamage, armor_absorbs_then_overflows) {
    DamageInterface v;
    v.hit_points = {100.0f, 0.0f, 100.0f};
    v.armor = {3.0f, 0.0f, 1000.0f};
    DamageRequest r;
    r.amount = 5.0f;
    const auto o = apply_damage(v, r);
    CHECK_FALSE(o.refused);
    CHECK_TRUE(o.processed);
    CHECK_EQ(o.damage, 5.5f);
    CHECK_EQ(o.returned, 5);
    CHECK_EQ(v.armor.value, 0.0f);
    CHECK_EQ(v.hit_points.value, 97.5f);
    CHECK_TRUE(v.hit_flag);

    DamageInterface w = DamageInterface{};
    w.hit_points = {100.0f, 0.0f, 100.0f};
    w.armor = {3.0f, 0.0f, 1000.0f};
    w.armor_overflow_lost = true;
    apply_damage(w, r);
    CHECK_EQ(w.hit_points.value, 100.0f);
    CHECK_EQ(w.armor.value, 0.0f);

    DamageInterface x;
    x.hit_points = {100.0f, 0.0f, 100.0f};
    x.armor = {50.0f, 0.0f, 1000.0f};
    x.armor_disabled = true;
    apply_damage(x, r);
    CHECK_EQ(x.hit_points.value, 94.5f);
    CHECK_EQ(x.armor.value, 50.0f);
}

OPENUSM_TEST(CombatDamage, death_and_bounds) {
    DamageInterface v;
    v.hit_points = {4.0f, 0.0f, 1000.0f};
    DamageRequest r;
    r.amount = 5.0f;
    const auto o = apply_damage(v, r);
    CHECK_TRUE(o.killed);
    CHECK_EQ(v.hit_points.value, 0.0f);
    const auto again = apply_damage(v, r);  // already dead: no second kill
    CHECK_FALSE(again.killed);
    CHECK_EQ(v.hit_points.value, 0.0f);

    DamageInterface m;  // min bound above zero wins after the zero clamp
    m.hit_points = {4.0f, 2.0f, 1000.0f};
    apply_damage(m, r);
    CHECK_EQ(m.hit_points.value, 2.0f);

    BoundedFloat b{0.0f, 1.0f, 3.0f};
    b.set(5.0f);
    CHECK_EQ(b.value, 3.0f);
    b.set(-1.0f);
    CHECK_EQ(b.value, 1.0f);
}

OPENUSM_TEST(CombatDamage, refusals_and_absorb) {
    DamageInterface base;
    base.hit_points = {100.0f, 0.0f, 100.0f};
    DamageRequest r;
    r.amount = 5.0f;

    auto a = base;
    auto rr = r;
    rr.owner_invulnerable = true;
    CHECK_TRUE(apply_damage(a, rr).refused);
    CHECK_EQ(a.hit_points.value, 100.0f);

    a = base;
    rr = r;
    rr.owner_is_player = true;
    rr.player_invulnerable_cheat = true;
    CHECK_TRUE(apply_damage(a, rr).refused);
    rr.owner_is_player = false;  // the cheat only covers the player
    CHECK_FALSE(apply_damage(a, rr).refused);

    a = base;
    a.ignores_type6 = true;
    rr = r;
    rr.type = 6;
    CHECK_TRUE(apply_damage(a, rr).refused);

    a = base;
    rr = r;
    rr.amount = 0.0f;
    CHECK_TRUE(apply_damage(a, rr).refused);
    rr.type = 7;  // zero damage of type 7 is processed
    const auto z = apply_damage(a, rr);
    CHECK_FALSE(z.refused);
    CHECK_TRUE(z.processed);
    CHECK_EQ(a.hit_points.value, 99.5f);  // 0 * 1 + 0.5

    a = base;
    rr = r;
    rr.victim_absorbs = true;
    const auto ab = apply_damage(a, rr);
    CHECK_TRUE(ab.absorbed);
    CHECK_EQ(ab.damage, 0.5f);  // the +0.5 still applies to the absorbed 0
    CHECK_EQ(a.hit_points.value, 99.5f);

    a = base;
    a.subdual = {0.0f, 0.0f, 1.0e9f};
    rr = r;
    rr.one_hit_kill_cheat = true;
    const auto k = apply_damage(a, rr);
    CHECK_TRUE(k.killed);
    CHECK_EQ(a.subdual.value, 100000.0f);
}

OPENUSM_TEST(CombatDamage, combo_hit_adds_subdual_even_when_refused) {
    DamageInterface v;
    v.hit_points = {100.0f, 0.0f, 100.0f};
    v.subdual = {0.0f, 0.0f, 0.15f};
    const auto m = make_move("Kick1", 5.0f, "Wounded_Big_Right", "Dodge", 0);
    const auto o = apply_combo_hit(v, m);
    CHECK_EQ(o.damage.returned, 5);
    CHECK_EQ(v.hit_points.value, 94.5f);
    CHECK_EQ(v.subdual.value, kComboHitSubdual);
    DamageRequest inv;
    inv.owner_invulnerable = true;
    const auto p = apply_combo_hit(v, m, inv);
    CHECK_TRUE(p.damage.refused);
    CHECK_EQ(v.hit_points.value, 94.5f);
    CHECK_EQ(v.subdual.value, 0.15f);  // 0.2 clamped to the bound
}

// ---------------------------------------------------------------------------
// Corpus.
// ---------------------------------------------------------------------------

namespace {

std::optional<std::vector<std::uint8_t>> generic_payload(const std::string& path, std::uint32_t name,
                                                          std::uint32_t type) {
    const auto pack = openusm::fs::read_file(path);
    if (!pack) return std::nullopt;
    const auto dir = openusm::format::parse_pcpack_directory(pack->data(), pack->size());
    if (!dir) return std::nullopt;
    for (const auto& e : dir->generic_entries) {
        if (e.name_hash != name || e.key_type != type || e.payload_size == 0) continue;
        const auto view = openusm::format::pcpack_payload_view(pack->data(), pack->size(), e);
        if (!view) return std::nullopt;
        return std::vector<std::uint8_t>(view->data, view->data + view->size);
    }
    return std::nullopt;
}

std::optional<ComboTable> load_hero(const char* root, const char* pack, const char* actor) {
    const auto payload = generic_payload(std::string(root) + "/" + pack, retail_hash(actor), 56u);
    if (!payload) return std::nullopt;
    const auto ai = openusm::format::parse_base_ai(payload->data(), payload->size());
    if (!ai || !ai->combo) return std::nullopt;
    auto table = openusm::world::combo::decode_combo_table(payload->data(), payload->size(), *ai->combo);
    if (!table) return std::nullopt;
    return std::move(*table);
}

const char* category_name(std::uint32_t hash) {
    static const char* const names[] = {
        "Punch1", "Punch2", "Punch3", "Punch4", "Punch5", "Kick1", "Kick2", "Kick3", "Kick4", "Kick5",
        "Claw_1", "Claw_2", "Claw_3", "Tentacle_Step_1", "Tentacle_1", "Tentacle_2", "Tentacle_3",
        "Tentacle_4", "Tentacle_5", "Wounded_Right", "Wounded_Left", "Wounded_Rising", "Wounded_Big_Right",
        "Wounded_Big_Mid", "Wounded_Big_Left", "Wounded_Big_Right", "Slap_Down", "Slap_Left", "Slap_Right"};
    for (const auto* n : names)
        if (retail_hash(n) == hash) return n;
    return nullptr;
}

const openusm::format::PcScriptFunction* find_function(const openusm::format::PcScriptExecutable& s,
                                                       const char* signature) {
    for (const auto& f : s.functions)
        if (f.full_name == retail_hash(signature)) return &f;
    return nullptr;
}

}  // namespace

OPENUSM_TEST(CombatRulesCorpus, combat_level_script_evidence) {
    const char* root_env = std::getenv("OPENUSM_CORPUS");
    if (!root_env || !*root_env) SKIP_AT("set OPENUSM_CORPUS for the retail gv_combat_level writers");
    const std::string root = root_env;

    // script_gv master: the variable and its stored block value.
    const auto gv = generic_payload(root + "/GAME.PCPACK", retail_hash("master"), 42u);
    CHECK_TRUE(gv.has_value());
    const auto block = openusm::chuck::parse_global_variable_block(gv->data(), gv->size());
    CHECK_OK(block, "script_gv master");
    std::optional<std::uint32_t> offset;
    for (const auto& [name, off] : block->names)
        if (name == "gv_combat_level") offset = off;
    CHECK_TRUE(offset.has_value());
    CHECK_EQ(*offset, kGvCombatLevelOffset);
    float stored = -1.0f;
    std::memcpy(&stored, block->initial.data() + *offset, 4);
    CHECK_EQ(stored, kGvCombatLevelBlockValue);

    // INIT_GV: PSH num 1.0 ; POP game-var 0x48.
    const auto init = generic_payload(root + "/GAME.PCPACK", retail_hash("INIT_GV"), 15u);
    CHECK_TRUE(init.has_value());
    const auto init_script = openusm::format::parse_pc_script(init->data(), init->size());
    CHECK_OK(init_script, "INIT_GV");
    std::size_t gv_writes = 0;
    float written = -1.0f;
    for (const auto& f : init_script->functions) {
        const auto ins = openusm::format::decode_pc_script_function(*init_script, f);
        if (!ins) continue;
        for (std::size_t i = 1; i < ins->size(); ++i) {
            const auto& w = (*ins)[i];
            if (w.argument_type != 17 || w.arguments[1] != 1 || w.arguments[0] != kGvCombatLevelOffset) continue;
            if (std::string(openusm::chuck::opcode_name(w.opcode)) != "POP") continue;
            const auto& p = (*ins)[i - 1];
            CHECK_EQ(static_cast<int>(p.argument_type), 1);
            const std::uint32_t bits = (std::uint32_t{p.arguments[0]} << 16) | p.arguments[1];
            std::memcpy(&written, &bits, 4);
            ++gv_writes;
        }
    }
    CHECK_EQ(gv_writes, std::size_t{1});
    CHECK_EQ(written, kNewGameCombatLevel);

    // convert_to_progression_step: the port equals the retail function for
    // every integer story and a few non-integers.
    const auto city = generic_payload(root + "/CITY_ARENA.PCPACK", retail_hash("CITY_ARENA"), 15u);
    CHECK_TRUE(city.has_value());
    const auto city_script = openusm::format::parse_pc_script(city->data(), city->size());
    CHECK_OK(city_script, "CITY_ARENA");
    const auto* step = find_function(*city_script, "convert_to_progression_step(num)");
    CHECK_TRUE(step != nullptr);
    std::size_t compared = 0;
    for (int x = -2; x <= 50; ++x) {
        for (const float v : {static_cast<float>(x), static_cast<float>(x) + 0.5f}) {
            const auto retail = openusm::format::run_pc_script_numeric(*city_script, *step, v);
            CHECK_OK(retail, "convert_to_progression_step");
            CHECK_MSG(*retail == convert_to_progression_step(v), "story " + std::to_string(v));
            ++compared;
        }
    }
    CHECK_EQ(compared, std::size_t{106});

    // handle_combo_unlocking: the constants the port uses (30 -> 2, 32 -> 4).
    const auto* unlock = find_function(*city_script, "handle_combo_unlocking(num,num)");
    CHECK_TRUE(unlock != nullptr);
    const auto body = openusm::format::decode_pc_script_function(*city_script, *unlock);
    CHECK_OK(body, "handle_combo_unlocking");
    std::vector<float> nums;
    std::size_t pops = 0;
    for (const auto& w : *body) {
        if (w.argument_type == 1) {
            const std::uint32_t bits = (std::uint32_t{w.arguments[0]} << 16) | w.arguments[1];
            float f = 0.0f;
            std::memcpy(&f, &bits, 4);
            nums.push_back(f);
        }
        if (w.argument_type == 17 && w.arguments[1] == 1 && w.arguments[0] == kGvCombatLevelOffset &&
            std::string(openusm::chuck::opcode_name(w.opcode)) == "POP")
            ++pops;
    }
    const std::vector<float> expected{kComboUnlockStoryForLevel4, 4.0f, 4.0f, kComboUnlockStoryForLevel2, 2.0f, 2.0f};
    CHECK_TRUE(nums == expected);
    CHECK_EQ(pops, std::size_t{2});
    std::printf("    [combat] gv_combat_level @0x%X block=%g INIT_GV=%g; unlock: story step > %g -> 4, > %g -> 2\n",
                *offset, static_cast<double>(stored), static_cast<double>(written), static_cast<double>(convert_to_progression_step(kComboUnlockStoryForLevel4)),
                static_cast<double>(convert_to_progression_step(kComboUnlockStoryForLevel2)));
}

OPENUSM_TEST(CombatDamage, targeted_signal_is_delivered_on_the_next_update) {
    TargetedStrike strike;
    // usmwebpch-shaped fixture: ATTACK before FX_SMALL must not fire.
    CHECK_FALSE(strike.advance(true,false,true,true,false));
    CHECK_FALSE(strike.pending);
    CHECK_FALSE(strike.advance(true,false,true,false,true));
    CHECK_TRUE(strike.pending);
    CHECK_TRUE(strike.advance(true,false,true,false,false));
    CHECK_FALSE(strike.advance(true,false,true,false,false));
    // No FX_SMALL: an action alone arms delivery. A simultaneous FX marker
    // cannot double the hit, and a later freeze cannot undo an accepted hit.
    CHECK_FALSE(strike.advance(true,false,false,true,true));
    CHECK_TRUE(strike.advance(true,true,false,false,false));
    CHECK_FALSE(strike.advance(true,false,false,true,false));
    CHECK_FALSE(strike.pending);
    strike = {};
    CHECK_FALSE(strike.advance(true,false,false,true,false));
    CHECK_TRUE(strike.pending);
    CHECK_FALSE(strike.advance(false,false,false,false,false));
    CHECK_FALSE(strike.advance(true,false,false,false,false));
    CHECK_FALSE(strike.pending);
}

OPENUSM_TEST(CombatDamage, incoming_move_dispatch_and_integer_conversion) {
    DamageInterface victim;
    victim.subdual = {4,0,10};
    ComboMove move;
    move.results_field_20 = 7.75f;
    auto hit = apply_incoming_hit(victim,move,2.0f);
    CHECK_TRUE(hit.effect == IncomingEffect::Damage);
    CHECK_EQ(hit.damage.damage,9.5f);  // ftol(7.75 + 2) + 0.5
    CHECK_EQ(victim.subdual.value,4.0f);  // no sweep's automatic +0.1
    move.results_field_28 = 1;
    hit = apply_incoming_hit(victim,move,1.0f);
    CHECK_TRUE(hit.effect == IncomingEffect::Subdue);
    CHECK_EQ(hit.subdual_request,8.75f);
    CHECK_EQ(victim.subdual.value,10.0f);
    CHECK_EQ(victim.hit_points.value,990.5f);
    victim.subdual.value = 2;
    DamageRequest inv;
    inv.owner_invulnerable = true;
    CHECK_EQ(apply_incoming_hit(victim,move,0,inv).subdual_request,0.0f);
    CHECK_EQ(victim.subdual.value,2.0f);
    move.results_field_28 = 14;
    CHECK_TRUE(apply_incoming_hit(victim,move,0).effect == IncomingEffect::Unsupported);
    move.results_field_28 = 0;
    move.target_type = 4;
    CHECK_TRUE(apply_incoming_hit(victim,move,0).effect == IncomingEffect::Unsupported);
    CHECK_EQ(victim.hit_points.value,990.5f);
}

OPENUSM_TEST(CombatRulesCorpus, web_tie_and_feed_use_distinct_incoming_effects) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for targeted hits");
    const auto spider = load_hero(root,"ULTIMATE_SPIDERMAN.PCPACK","Spidey");
    const auto venom = load_hero(root,"VENOM.PCPACK","VENOM");
    CHECK_TRUE(spider && spider->moves.size() == 52);
    CHECK_TRUE(venom && venom->moves.size() == 27);
    DamageInterface v;
    v.subdual = {0,0,100};  // fixture bounds, not a property of the pack
    for (const auto i : {26u,27u,28u}) {
        const auto& move = spider->moves[i];
        CHECK_EQ(move.category_hash,retail_hash(i == 28u ? "Air_Web" : "Fd_Web_Tie"));
        const auto out = apply_incoming_hit(v,move,0);
        CHECK_TRUE(out.effect == IncomingEffect::Subdue);
        CHECK_EQ(out.subdual_request,i == 28u ? 1.0f : 10.0f);
        CHECK_FALSE(out.damage.processed);
    }
    CHECK_EQ(v.subdual.value,21.0f);
    CHECK_EQ(v.hit_points.value,1000.0f);
    CHECK_FALSE(v.hit_flag);
    for (const auto i : {29u,30u,31u,33u,34u,35u}) {
        const auto out = apply_incoming_hit(v,spider->moves[i],2.0f);
        CHECK_TRUE(out.effect == IncomingEffect::Damage);
        CHECK_EQ(out.damage.damage,i < 33u ? 9.5f : 7.5f);
    }
    for (const auto i : {18u,19u}) {
        const auto out = apply_incoming_hit(v,venom->moves[i],0);
        CHECK_TRUE(out.effect == IncomingEffect::Feed);
        CHECK_EQ(out.damage.damage,7.5f);
    }
    CHECK_EQ(v.subdual.value,21.0f);
}

// What each row does, told by its own fields.
OPENUSM_TEST(CombatRulesCorpus, moves_tell_what_they_do) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the hero moves");
    const auto spider = load_hero(root,"ULTIMATE_SPIDERMAN.PCPACK","Spidey");
    const auto venom = load_hero(root,"VENOM.PCPACK","VENOM");
    CHECK_TRUE(spider && spider->moves.size() == 52);
    CHECK_TRUE(venom && venom->moves.size() == 27);
    std::size_t air = 0, leaps = 0;
    for (std::size_t i = 0; i < spider->moves.size(); ++i) {
        const auto& move = spider->moves[i];
        // Rows without a target (22, 25, 41..51) and Combat_Jump deliver nothing.
        CHECK_EQ(directed(move),!(i == 22 || i == 25 || i == 36 || i >= 41));
        CHECK_FALSE(feeds(move) || catches_food(move));
        air += air_blow(move);
        leaps += leaping_grab(move);
        if (i == 10 || i == 11) CHECK_TRUE(leaping_grab(move));
        if (i == 28) CHECK_FALSE(air_blow(move));  // Air_Web
    }
    CHECK_EQ(air,std::size_t{16});
    CHECK_EQ(leaps,std::size_t{2});
    for (std::size_t i = 0; i < venom->moves.size(); ++i) {
        const auto& move = venom->moves[i];
        CHECK_EQ(directed(move),i >= 12 && i <= 19);
        CHECK_EQ(catches_food(move),i == 17);
        CHECK_EQ(feeds(move),i == 18 || i == 19);
        CHECK_EQ(air_blow(move),(i >= 20 && i <= 22) || i >= 25);
    }
}

OPENUSM_TEST(CombatRulesCorpus, hero_combo_move_damage) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the hero combo moves");

    struct Hero {
        const char* pack;
        const char* actor;
    };
    std::size_t printed = 0;
    for (const auto hero : {Hero{"ULTIMATE_SPIDERMAN.PCPACK", "Spidey"}, Hero{"VENOM.PCPACK", "VENOM"}}) {
        const auto table = load_hero(root, hero.pack, hero.actor);
        CHECK_MSG(table.has_value(), hero.actor);
        if (!table) continue;
        for (std::size_t i = 0; i < table->moves.size(); ++i) {
            const auto& m = table->moves[i];
            const char* name = category_name(m.category_hash);
            if (!name) continue;
            const auto hit = combo_hit_data(m);
            DamageInterface victim;  // ctor defaults: 1000 hp, 0 armor, DAMAGE_MOD 1
            const auto out = apply_combo_hit(victim, m);
            const char* reaction = category_name(hit.reaction_category);
            std::printf("    [combat] %-6s #%02zu %-16s target_type=%d lvl>=%d field_20=%-4g hp_loss=%-5g returned=%d reaction=%s\n",
                        hero.actor, i, name, m.target_type, m.min_combat_level, static_cast<double>(hit.damage), static_cast<double>(out.damage.damage),
                        out.damage.returned, reaction ? reaction : "?");
            CHECK_EQ(out.damage.damage, scaled_damage(m.results_field_20, 1.0f));
            CHECK_EQ(victim.hit_points.value, 1000.0f - out.damage.damage);
            ++printed;
        }
    }
    CHECK_TRUE(printed > 0);

    // Values recovered from the retail data (dump of every move's results).
    const auto spidey = load_hero(root, "ULTIMATE_SPIDERMAN.PCPACK", "Spidey");
    const auto venom = load_hero(root, "VENOM.PCPACK", "VENOM");
    CHECK_TRUE(spidey && venom);
    auto damage_of = [](const ComboTable& t, const char* category, std::int32_t target_type) -> std::optional<float> {
        for (const auto& m : t.moves)
            if (m.category_hash == retail_hash(category) && m.target_type == target_type) return m.results_field_20;
        return std::nullopt;
    };
    for (const char* c : {"Punch1", "Punch2", "Punch3", "Punch4", "Punch5", "Kick1", "Kick2", "Kick3", "Kick4", "Kick5"}) {
        CHECK_MSG(damage_of(*spidey, c, 0) == std::optional<float>(5.0f), c);  // targeted
        CHECK_MSG(damage_of(*spidey, c, 4) == std::optional<float>(3.0f), c);  // target_type 4
    }
    for (const char* c : {"Claw_1", "Claw_2", "Claw_3"}) CHECK_MSG(damage_of(*venom, c, 4) == std::optional<float>(10.0f), c);
    for (const char* c : {"Tentacle_Step_1", "Tentacle_1", "Tentacle_2", "Tentacle_3", "Tentacle_4", "Tentacle_5"})
        CHECK_MSG(damage_of(*venom, c, 4) == std::optional<float>(6.0f), c);
    CHECK_EQ(scaled_damage(5.0f, 1.0f), 5.5f);
    CHECK_EQ(scaled_damage(10.0f, 1.0f), 10.5f);
}

// V12: Carnage's tentacle_blast (damage 0, Yank_By_Carnage) still pulls Venom.
OPENUSM_TEST(CombatRules, a_directed_blow_without_damage_still_asks_for_its_reaction) {
    ComboMove m{};
    m.results_field_8 = retail_hash("Yank_By_Carnage");
    CHECK_TRUE(reacts_unhurt(m));
    m.results_field_20 = 4.0f;
    CHECK_FALSE(reacts_unhurt(m));
    m.results_field_20 = 0.0f;
    m.target_type = 4;  // told by the sweep of its bones
    CHECK_FALSE(reacts_unhurt(m));
    m.target_type = 0;
    m.results_field_28 = 15;  // a charge
    CHECK_FALSE(reacts_unhurt(m));
    m.results_field_28 = 0;
    m.results_field_8 = 0;
    CHECK_FALSE(reacts_unhurt(m));
}

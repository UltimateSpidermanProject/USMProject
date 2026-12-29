#pragma once

// Retail combat progression (gv_combat_level) and combo-hit damage, ported
// from the PC executable (USM.exe, image base 0x400000) and the retail CHUCK
// scripts. Evidence labels: VERIFIED = read from the
// disassembly / bytecode; INFERENCE = argued from names or usage; UNKNOWN =
// not recovered and never defaulted here.
//
// ---------------------------------------------------------------------------
// 1. Combat level (gv_combat_level)
// ---------------------------------------------------------------------------
// VERIFIED, PC_EXE: spidey_combat_inode init (0x467B90, vtable 0x87BD00 slot
// +0x20) resolves the script game variable "gv_combat_level" (string 0x87EEAC)
// through 0x5A09B0 and keeps the pointer at +0x32C. The getter 0x43FE60 (that
// vtable's slot +0x11C) is `(int)*ptr` through _ftol (0x822160, truncation).
// This value is MoveContext::combat_level, compared with min_combat_level.
// The executable holds no other reference to the string; every writer is a
// CHUCK script:
//   - script_gv "master" (GAME.PCPACK, key type 42) stores the variable at
//     byte offset 0x48 with the block value 0.0.
//   - INIT_GV (GAME.PCPACK) writes 1.0 (word 523..526). New game -> 1.
//   - handle_combo_unlocking(num,num) writes 2.0 / 4.0. The same 66-word body
//     is in CITY_ARENA and in 39 mission/tour executables (40 copies scanned,
//     identical constants). It is called only from handle_unlocking(story, f),
//     which CITY_ARENA calls from setup_progression_mission, mission_handler,
//     handle_load_game and mission_success, and every tour/mission script calls
//     from tour_succeeded with gv_num_current_story.
//   - convert_to_progression_step(num): the same 41-case table in all copies
//     (evaluated with format::run_pc_script_numeric on all 41 executables).
// Nothing ever lowers the level and no script writes 3.

#include <cstdint>

#include "core/retail_string_hash.h"
#include "world/combo_system.h"

namespace openusm::world::combat {

inline constexpr std::uint32_t kGvCombatLevelOffset = 0x48;   // script_gv master
inline constexpr float kGvCombatLevelBlockValue = 0.0f;       // stored block value
inline constexpr float kNewGameCombatLevel = 1.0f;            // INIT_GV
inline constexpr float kProgressionDefaultStep = 31.0f;       // switch default

// convert_to_progression_step(num): story number -> play-order step. Exact
// float equality with 1..41 (CHUCK EQ); anything else returns 31.
[[nodiscard]] float convert_to_progression_step(float story) noexcept;

// The constants handle_combo_unlocking passes to convert_to_progression_step.
inline constexpr float kComboUnlockStoryForLevel2 = 30.0f;  // step 9
inline constexpr float kComboUnlockStoryForLevel4 = 32.0f;  // step 20

// (int)gv_combat_level, retail _ftol (truncation toward zero).
[[nodiscard]] std::int32_t combat_level_from_gv(float gv_combat_level) noexcept;

class CombatProgress {
public:
    CombatProgress() = default;  // the stored block value, before INIT_GV runs
    explicit CombatProgress(float gv_combat_level) noexcept : gv_(gv_combat_level) {}
    [[nodiscard]] static CombatProgress new_game() noexcept { return CombatProgress(kNewGameCombatLevel); }

    // handle_combo_unlocking(story, story). `story` is the first argument of
    // handle_unlocking, i.e. gv_num_current_story at every retail call site.
    //   step(story) > step(32) && gv < 4  -> gv = 4
    //   else step(story) > step(30) && gv < 2 -> gv = 2
    // Returns true when the variable changed.
    bool handle_combo_unlocking(float story) noexcept;

    [[nodiscard]] float gv_combat_level() const noexcept { return gv_; }
    void set_gv_combat_level(float value) noexcept { gv_ = value; }  // e.g. a loaded save
    [[nodiscard]] std::int32_t combat_level() const noexcept { return combat_level_from_gv(gv_); }

private:
    float gv_ = kGvCombatLevelBlockValue;
};

// ---------------------------------------------------------------------------
// 2. Combo-hit damage from the node sweep (targeted hits below)
// ---------------------------------------------------------------------------
// VERIFIED chain, PC_EXE:
//   0x456AD0 (combat state frame) -> vtable+0x44 = 0x477290 check_for_hits:
//     loops over every damage_interface (vector 0x95A660), skipping itself,
//     calls vtable+0x48 = 0x468740 per candidate, then 0x72E100 for props.
//   0x468740: rejects a victim already in the per-state hit set (+0xD4), so a
//     move damages each victim at most once until that set is reset (reset
//     site UNKNOWN); geometric test uses results.field_3c (UNKNOWN geometry,
//     not ported); on a hit calls 0x4567B0.
//   0x4567B0 apply combo hit: victim_damage_interface->apply_damage
//     (0x4FDBD0) with amount = results.field_20 (move+0x24), type 1, the hit
//     point, reaction = results.field_8, the attacker's move category
//     results.field_4, results.field_c and results.field_24 (move_class); then
//     0x4C8AF0(attacker, 0.1): victim subdual (+0x21C) += 0.1, clamped.
//   0x72E100 (props in list 0x96D274): prop hit points (+0xB4) -= field_20,
//     destroyed (+0xD1) when <= 0.
// No combat level, difficulty, power_level, character_size, health, armor or
// any global is read between the move results and the subtraction except the
// VICTIM's DAMAGE_MOD. Combat level only gates which moves can be chosen.

// The move-results fields the hit uses (names are what each one is used as).
struct ComboHitData {
    float damage = 0.0f;                  // results.field_20 (ComboMove::results_field_20) VERIFIED
    std::uint32_t reaction_category = 0;  // results.field_8  (results_field_8): stored as damage_interface +0x104 and sent to the victim
    std::uint32_t attacker_category = 0;  // results.field_4  (ComboMove::category_hash)
    std::uint32_t category_c = 0;         // results.field_c  (results_field_c): sent to the victim; use UNKNOWN (INFERENCE: avoid category)
    std::int32_t move_class = 0;          // results.field_24, sent to the victim
};
[[nodiscard]] ComboHitData combo_hit_data(const combo::ComboMove& move) noexcept;

// damage_interface bounded_variable<float>: {value, min, max}. Setting the
// value clamps to max first, then min (0x4FE0EF..0x4FE135).
struct BoundedFloat {
    float value = 0.0f;
    float min = 0.0f;
    float max = 0.0f;
    void set(float v) noexcept;
};

// The damage_interface state apply_damage reads/writes (damage_interface ctor
// 0x4DE8A0 defaults; un_mash 0x4D9F06.. loads hit/armor points from data as
// ints and resets DAMAGE_MOD to 1).
struct DamageInterface {
    BoundedFloat hit_points{1000.0f, 0.0f, 1000.0f};  // +0x1FC (HIT_POINTS, MAX_HIT_POINTS +0x204)
    BoundedFloat armor{0.0f, 0.0f, 1000.0f};          // +0x20C (ARMOR_POINTS, MAX_ARMOR_POINTS +0x214)
    // +0x21C subdual. Its defaults are not set in the ctor body read here:
    // UNKNOWN, so the caller must supply them (zero-initialised).
    BoundedFloat subdual{};
    float damage_mod = 1.0f;          // +0x1D4 "DAMAGE_MOD" (no corpus script names it)
    bool armor_disabled = false;      // +0x1F8 bit 14: damage goes straight to hit points
    bool armor_overflow_lost = false; // +0x1F8 bit 15: damage beyond the armor is discarded
    bool ignores_type6 = false;       // +0xF4: type-6 damage is refused
    bool hit_flag = false;            // +0x1F8 bit 13, set by every processed hit
};

// Inputs of 0x4FDBD0 that come from the world, not from this object.
struct DamageRequest {
    float amount = 0.0f;
    std::int32_t type = 1;            // 1 = combo hit (0x4567B0); 6, 7 special-cased
    bool owner_invulnerable = false;  // owner +0x8 bit 14: refused
    bool owner_is_player = false;     // owner vtable+0x4C
    bool player_invulnerable_cheat = false;  // byte 0x95A6A8 (with owner_is_player, amount > 0): refused
    bool one_hit_kill_cheat = false;  // bytes 0x95A6A9/0x95A6AA and the attacker is the player
    // victim combat_inode vtable+0xE4 (0x467630) answered true: the amount is
    // replaced by 0 and the hit is marked absorbed (+0x142). Meaning of the
    // predicate UNKNOWN (INFERENCE: avoiding/blocking the incoming move).
    bool victim_absorbs = false;
};

struct DamageOutcome {
    bool refused = false;     // early return 0, nothing changed
    bool processed = false;   // hit/armor points were updated
    bool absorbed = false;    // +0x142
    float damage = 0.0f;      // +0x134 after DAMAGE_MOD and the floor/rounding rule
    std::int32_t returned = 0;  // (int)damage (_ftol)
    bool killed = false;      // hit points reached 0 from > 0 (0x4FD5B0 is called)
};

// 0x4FDBD0 damage_interface::apply_damage, the hit-point part. Not ported:
// the reaction message to the victim's combat inode, rumble, fear (std_fear
// inode) and the attacker bookkeeping.
DamageOutcome apply_damage(DamageInterface& victim, const DamageRequest& request) noexcept;

// The amount 0x4FDBD0 subtracts for a positive input: m*d + 0.5, raised to
// 1.0 when that is <= 1 and m > 0, never negative.
[[nodiscard]] float scaled_damage(float amount, float damage_mod) noexcept;

inline constexpr float kComboHitSubdual = 0.1f;  // 0x4567B0 push 0x3DCCCCCD

struct ComboHitOutcome {
    ComboHitData hit;
    DamageOutcome damage;
};

// 0x4567B0 for one victim: apply_damage(field_20, type 1) then subdual += 0.1.
// `request.amount` and `request.type` are overwritten from the move.
ComboHitOutcome apply_combo_hit(DamageInterface& victim, const combo::ComboMove& move,
                                DamageRequest request = {}) noexcept;

// Independently of the ATTACK_BEGIN/END sweep, 0x4689E0 sends a 0x94-byte
// preview to the victim (vt+0xD8), then delivers the hit via vt+0xDC.
struct TargetedStrike {
    bool frozen = false;   // +0xFA, latched until the next activation
    bool pending = false;  // +0xFD, cleared by 0x456D31

    bool advance(bool target_present, bool tracking_frozen, bool has_small_fx,
                 bool attack_or_action, bool small_or_big_fx) noexcept;
};

enum class IncomingEffect { Unsupported, Damage, Subdue, Feed };

struct IncomingHit {
    IncomingEffect effect = IncomingEffect::Unsupported;
    DamageOutcome damage;
    float subdual_request = 0;  // before the victim's +0x220/+0x224 limits
};

// Common victim dispatch (0x471310). The caller owns target selection,
// victim-specific overrides and reactions.
[[nodiscard]] IncomingHit apply_incoming_hit(DamageInterface& victim, const combo::ComboMove& move,
                                             float variety, DamageRequest request = {}) noexcept;

// What a move does, told by its own row and not by its clip.
// 0x468A1B and 0x471472: a blow delivered to the target on the move's signal.
[[nodiscard]] constexpr bool directed(const combo::ComboMove& move) noexcept {
    return move.target_type != 4 && move.results_field_28 >= 0 && move.results_field_28 <= 2;
}
// 0x471480 / 0x471593: its damage call refuses an amount of 0 (0x4FDBFF), but
// the request for the reaction (vtable+0xD8) follows in every case.
[[nodiscard]] constexpr bool reacts_unhurt(const combo::ComboMove& move) noexcept {
    return directed(move) && move.results_field_28 == 0 && move.results_field_20 == 0.0f && move.results_field_8 != 0;
}
// Mode 2, a pulse of Venom's Feed_Loop on the one he holds (0x4714D9).
[[nodiscard]] constexpr bool feeds(const combo::ComboMove& move) noexcept { return move.results_field_28 == 2; }
// Fd_Feed: the reaction it names is the one that pairs victim and Venom.
[[nodiscard]] constexpr bool catches_food(const combo::ComboMove& move) noexcept {
    return move.results_field_8 == retail_hash("Fd_Feed_Close_By_Ven");
}
// The blows given off the ground, by ALS category: air attacks, wall bounces
// and strikes out of a crawl. Air_Web is a web move and not one of them.
[[nodiscard]] bool air_blow(const combo::ComboMove& move) noexcept;
// Spidey BASE_AI rows 22 / 25 only. A directed move that loses its target
// mid-clip is still a directed move, as are the wall-bounce follow-ups.
[[nodiscard]] constexpr bool untargeted_air_strike(const combo::ComboMove& move) noexcept {
    return move.target_type == 4 && move.results_field_2c == 4 &&
           (move.category_hash == retail_hash("Air_Punch_No_Target") ||
            move.category_hash == retail_hash("Air_Kick_No_Target"));
}
// Spider-Man's Grab1 / Grab2, whose clips leap (usmgrbclfd, usmgrbmedfd).
[[nodiscard]] constexpr bool leaping_grab(const combo::ComboMove& move) noexcept {
    return move.results_field_8 == retail_hash("Grab1_By_Spider") ||
           (move.results_field_8 == retail_hash("Grab2_By_Spider") && move.target_type != 4);
}

}  // namespace openusm::world::combat

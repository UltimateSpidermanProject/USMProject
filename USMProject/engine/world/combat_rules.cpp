// Retail combat progression and combo-hit damage. See combat_rules.h for the
// evidence chain. Addresses are PC USM.exe (image base 0x400000); script
// word offsets are CHUCK code words of the named executable.
//
// Floating point: 0x4FDBD0 keeps m*d + 0.5 on the x87 stack and then stores
// it to a float (+0x134); it is computed in double and stored to float here.
// The FPU precision mode of the retail process is UNKNOWN (see combo_system.cpp).

#include "world/combat_rules.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>

namespace openusm::world::combat {

namespace {

// convert_to_progression_step(num), cases 1..41 (VERIFIED by executing the
// retail function, see combat_rules.h). Index = story - 1.
constexpr std::array<float, 41> kProgressionStep{
    0, 1, 4, 5, 7, 8, 10, 18, 19, 24, 11, 31, 31, 31, 14, 15, 21, 26, 27, 28, 31,
    30, 29, 32, 16, 31, 23, 25, 31, 9, 13, 20, 22, 17, 2, 3, 31, 12, 31, 6, 31};

// _ftol (0x822160) truncates toward zero. Out-of-range values and NaN give
// the x87 integer indefinite 0x80000000.
std::int32_t retail_ftol(float v) noexcept {
    if (!(v > -2147483648.0f && v < 2147483648.0f)) return static_cast<std::int32_t>(0x80000000u);
    return static_cast<std::int32_t>(v);
}

}  // namespace

float convert_to_progression_step(float story) noexcept {
    // The retail switch is a chain of EQ tests on the float argument.
    for (std::size_t i = 0; i < kProgressionStep.size(); ++i) {
        if (story == static_cast<float>(i + 1)) return kProgressionStep[i];
    }
    return kProgressionDefaultStep;
}

std::int32_t combat_level_from_gv(float gv_combat_level) noexcept {
    return retail_ftol(gv_combat_level);  // 0x43FE60: fld [ptr]; jmp _ftol
}

bool CombatProgress::handle_combo_unlocking(float story) noexcept {
    // handle_combo_unlocking (CITY_ARENA word 8368..8432, DOWNTOWN_COMBAT_TOUR
    // word 6490..6554): PSH arg; BSR step; PSH 32; BSR step; GT; BF_KEEP;
    // PSH gv; PSH 4; LT; BF -> else; gv = 4; BRA end; else: same with 30 / 2.
    const float step = convert_to_progression_step(story);
    if (step > convert_to_progression_step(kComboUnlockStoryForLevel4) && gv_ < 4.0f) {
        gv_ = 4.0f;
        return true;
    }
    if (step > convert_to_progression_step(kComboUnlockStoryForLevel2) && gv_ < 2.0f) {
        gv_ = 2.0f;
        return true;
    }
    return false;
}

ComboHitData combo_hit_data(const combo::ComboMove& move) noexcept {
    // 0x4567B0: eax = move+4 (results); pushes [eax+0x20] (amount), eax+0x8,
    // eax+0x4, eax+0xC and [eax+0x24] (move class).
    ComboHitData hit;
    hit.damage = move.results_field_20;
    hit.reaction_category = move.results_field_8;
    hit.attacker_category = move.category_hash;
    hit.category_c = move.results_field_c;
    hit.move_class = move.move_class;
    return hit;
}

void BoundedFloat::set(float v) noexcept {
    // fcomp max; test ah,0x41; jne -> keep when v <= max (or unordered).
    // Then fcomp min; test ah,0x05; jp -> keep unless v < min.
    value = v;
    if (value > max) value = max;
    if (value < min) value = min;
}

float scaled_damage(float amount, float damage_mod) noexcept {
    // 0x4FDF05..0x4FDF7B.
    float d = static_cast<float>(static_cast<double>(damage_mod) * static_cast<double>(amount) + 0.5);
    // fcom 1.0; test ah,0x41; jp -> keeps d when d > 1 or unordered.
    if (amount > 0.0f && d <= 1.0f && damage_mod > 0.0f) d = 1.0f;
    if (d < 0.0f) d = 0.0f;
    return d;
}

DamageOutcome apply_damage(DamageInterface& victim, const DamageRequest& request) noexcept {
    DamageOutcome out;
    std::int32_t type = request.type;
    float amount = request.amount;

    // 0x4FDBD8..0x4FDC41: the early refusals, in retail order.
    if (type == 6 && victim.ignores_type6) {
        out.refused = true;
        return out;
    }
    if (amount == 0.0f && type != 7) {  // fucompp: NaN is "not equal" and continues
        out.refused = true;
        return out;
    }
    if (request.owner_is_player && amount > 0.0f && request.player_invulnerable_cheat) {
        out.refused = true;
        return out;
    }
    if (request.owner_invulnerable) {
        out.refused = true;
        return out;
    }

    // 0x4FDDBF: one-hit-kill cheat for the player's attacks.
    if (request.one_hit_kill_cheat) {
        amount = 100000.0f;
        type = 6;
        victim.subdual.set(victim.subdual.value + 100000.0f);  // 0x4C8AF0(attacker, 100000)
    }

    // 0x4FDE1F: the victim's combat inode may absorb the hit.
    float damage = amount;
    if (request.victim_absorbs) {
        damage = 0.0f;
        out.absorbed = true;
    }
    damage = scaled_damage(damage, victim.damage_mod);
    out.damage = damage;

    // 0x4FE011: only a positive amount, or a zero one of type 7 / absorbed,
    // reaches the hit-point update.
    const bool process = damage > 0.0f || (damage == 0.0f && (type == 7 || out.absorbed));
    if (process) {
        float hp = victim.hit_points.value;
        float armor = victim.armor.value;
        if (!victim.armor_disabled) {
            armor -= damage;
            if (armor < 0.0f) {
                if (!victim.armor_overflow_lost) hp += armor;
                armor = 0.0f;
            }
        } else {
            hp -= damage;
        }
        if (hp <= 0.0f) {  // test ah,0x41; jp: unordered keeps the value
            hp = 0.0f;
            if (victim.hit_points.value > 0.0f) out.killed = true;  // 0x4FD5B0
        }
        victim.hit_points.set(hp);
        victim.armor.set(armor);
        victim.hit_flag = true;  // +0x1F8 |= 0x2000; +0x1DC = level time
        out.processed = true;
    }

    out.returned = retail_ftol(damage);  // 0x4FE316: fld [+0x134]; call _ftol
    return out;
}

ComboHitOutcome apply_combo_hit(DamageInterface& victim, const combo::ComboMove& move,
                                DamageRequest request) noexcept {
    ComboHitOutcome out;
    out.hit = combo_hit_data(move);
    request.amount = out.hit.damage;
    request.type = 1;
    out.damage = apply_damage(victim, request);
    victim.subdual.set(victim.subdual.value + kComboHitSubdual);  // 0x4C8AF0, unconditional
    return out;
}

bool TargetedStrike::advance(bool target_present, bool tracking_frozen, bool has_small_fx,
                             bool attack_or_action, bool small_or_big_fx) noexcept {
    // 0x468BB8..BEA consumes the previous FD before the FA check. Drop
    // stale viewer targets rather than transferring a hit to another actor.
    const bool deliver = pending && target_present;
    // 0x44774F..795 sets F9 for a pending FX_SMALL. It suppresses the
    // ATTACK/ANIM_ACTION write (0x4563FD), never FX_SMALL/BIG (0x447430,
    // 0x447470). All four signals share FC until 0x456C90 clears it.
    const bool signal = small_or_big_fx || (attack_or_action && !has_small_fx);
    frozen = frozen || tracking_frozen || !target_present;
    pending = signal && !frozen;  // 0x468BF1..C2C
    return deliver;
}

IncomingHit apply_incoming_hit(DamageInterface& victim, const combo::ComboMove& move,
                               float variety, DamageRequest request) noexcept {
    IncomingHit out;
    if (move.target_type == 4) return out;  // 0x468A1B skips victim dispatch
    // 0x468AB7..AD8: results +0x20 plus combat_inode vt+0x68 (0x43FC70).
    const float amount = move.results_field_20 + variety;
    switch (move.results_field_28) {  // 0x471472, byte map 0x4715FC
    case 1:
        // 0x4714AD..CF -> 0x444E50 -> 0x4C8AF0. [esp+0x78] after
        // sub esp,12 is message +0x34, i.e. results +0x20. No HP write.
        out.effect = IncomingEffect::Subdue;
        if (!request.owner_invulnerable) {
            out.subdual_request = amount;
            victim.subdual.set(victim.subdual.value + amount);
        }
        break;
    case 0:
    case 2:
        // 0x471480 / 0x4714D9 -> vt+0x48 = 0x445030 -> 0x444CB0.
        // Conversion at 0x4450B7 precedes scaling. Mode 2 additionally
        // sends FED_UPON (0x471501..51A).
        out.effect = move.results_field_28 == 2 ? IncomingEffect::Feed : IncomingEffect::Damage;
        request.type = 1;
        request.amount = static_cast<float>(retail_ftol(amount));
        out.damage = apply_damage(victim,request);
        break;
    default: break;
    }
    return out;
}

bool air_blow(const combo::ComboMove& move) noexcept {
    static constexpr std::uint32_t kCategories[]{
        retail_hash("Air_Punch"), retail_hash("Air_Punch2"), retail_hash("Air_Punch_No_Target"),
        retail_hash("Air_Kick"), retail_hash("Air_Kick2"), retail_hash("Air_Kick_No_Target"),
        retail_hash("Bounce_Punch1"), retail_hash("Bounce_Punch1_Punch"), retail_hash("Bounce_Punch1_Kick"),
        retail_hash("Bounce_Punch1_Grab"), retail_hash("Bounce_Kick1"), retail_hash("Bounce_Kick1_Punch"),
        retail_hash("Bounce_Kick1_Kick"), retail_hash("Bounce_Kick1_Grab"),
        retail_hash("Crawl_2_Flying_Punch"), retail_hash("Crawl_2_Flying_Kick"),
        retail_hash("Crawl_2_Flying_Claw"), retail_hash("Crawl_2_Flying_Tent"),
        retail_hash("Jump_Punch"), retail_hash("Jump_Tentacle")};
    return std::find(std::begin(kCategories), std::end(kCategories), move.category_hash) != std::end(kCategories);
}

}  // namespace openusm::world::combat

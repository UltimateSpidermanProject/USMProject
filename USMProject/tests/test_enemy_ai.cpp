// N07: an enemy's brain (world/enemy_ai) on the real BASE_AI, chains and ALS.
// Clip lengths come from the pack's PCANIM bank; the strike signal is put at
// 40 % of each clip (its sweep window from 35 % to 60 %), because this test is about decisions, not about frames.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/pcanim.h"
#include "format/pcanim_preview.h"
#include "format/pcmesh.h"
#include "format/pcmesh_decode.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "test_harness.h"
#include "world/enemy_ai.h"
#include "world/move_script.h"

using namespace openusm;
using namespace openusm::world;
using openusm::retail_hash;

namespace {

std::shared_ptr<ai::EnemyProfile> load(const std::string& root, const char* pack, const char* actor, const char* entity = nullptr) {
    const auto bytes = fs::read_file(root + "/" + pack + ".PCPACK");
    if (!bytes) return nullptr;
    const auto directory = format::parse_pcpack_directory(bytes->data(), bytes->size());
    if (!directory) return nullptr;
    auto profile = ai::load_enemy_profile(bytes->data(), bytes->size(), *directory, retail_hash(actor),
                                          entity ? retail_hash(entity) : 0);
    if (!profile) return nullptr;
    std::map<std::uint32_t, float> durations;
    for (const auto& row : directory->tl_entries) {
        if (row.tl_type != 8 || !row.payload_size) continue;
        const auto view = format::pcpack_payload_view(bytes->data(), bytes->size(), row);
        const auto bank = view ? format::parse_pcanim(view->data, view->size) : Result<format::PcanimBank>(Error::OffsetOutOfRange);
        if (!bank) continue;
        for (const auto& clip : bank->clips) durations[clip.name.hash] = clip.duration;
    }
    const auto length = [&](std::uint32_t anim) -> std::optional<float> {
        if (const auto aimed = ai::aimed_clip(*profile->als, anim)) anim = aimed->up[0];
        const auto at = durations.find(anim);
        return at == durations.end() ? std::nullopt : std::optional<float>(at->second);
    };
    for (const auto anim : ai::collect_chain_anims(*profile, length)) {
        ai::MoveClip clip;
        clip.duration = *length(anim);
        clip.signals = {{retail_hash("ATTACK_BEGIN"), clip.duration * 0.35f},
                        {retail_hash("ATTACK"), clip.duration * 0.4f},
                        {retail_hash("ATTACK_END"), clip.duration * 0.6f}};
        // PCANIM_REAL_CORPUS: when the jump clips leave and touch the ground.
        static constexpr std::pair<const char*, float> kJumps[]{
            {"CNG_JmpLch2Fly", 0.0f}, {"CNG_JmpLndSmash", 0.1f}, {"W_StabFlipJmp", 0.2f}, {"W_StabFlipLnd", 0.1f},
            {"W_LeapLaunchFwd", 0.333f}, {"W_LeapLndFwd", 0.033f}, {"GG_JmpLch2", 0.267f}, {"GG_JmpLndNm2", 0.033f},
            {"GG_JmpLndPch", 0.067f}, {"VenJmpLch", 0.1f}, {"VenJmpLnd", 0.1f},
            {"SS_Kck_1Lch5m", 0.167f}, {"SS_Kck_2Lch5m", 0.267f}, {"SS_JmpLchFd", 0.233f}, {"SS_JmpLndFd", 0.267f},
            {"rhinorhinocombatbksmashflr", 2.533f}};
        for (const auto& [name, at] : kJumps)
            if (anim == retail_hash(name)) clip.signals.push_back({retail_hash("ANIM_ACTION"), at});
        profile->clips.emplace(anim, clip);
    }
    ai::drop_harmless_boss_chains(*profile);
    return std::make_shared<ai::EnemyProfile>(std::move(*profile));
}

struct Fight {
    std::vector<ai::BrainState> states;
    std::vector<float> strike_times, strike_ranges;
    int shots = 0, blows = 0, moves = 0;
    float closest = 1e9f, final_range = 0;
};

// The brain against a target that stands still `range` metres ahead.
Fight fight(const std::shared_ptr<ai::EnemyProfile>& profile, float range, float seconds, bool alerted = true) {
    ai::EnemyBrain brain(profile);
    combat::TokenManager tokens;
    combo::RetailRand rand{3};
    Fight out;
    ai::BrainInput in;
    in.dt = 1.0f / 60.0f;
    in.target = {0, 0, range};
    in.target_alive = true;
    in.alerted = alerted;
    for (float t = 0; t < seconds; t += in.dt) {
        tokens.tick(in.dt);
        const auto step = brain.step(in, tokens, rand);
        if (step.entered) out.states.push_back(*step.entered);
        const float gap = std::hypot(in.target[0] - in.position[0], in.target[2] - in.position[2]);
        out.moves += step.started.has_value();
        for (const auto& strike : step.strikes) {
            out.strike_times.push_back(t);
            out.strike_ranges.push_back(gap);
            ++(strike.weapon ? out.shots : out.blows);
        }
        for (std::size_t k = 0; k < 3; ++k)
            in.position[k] += step.displacement ? (*step.displacement)[k] : step.velocity[k] * in.dt;
        out.closest = std::min(out.closest, gap);
        out.final_range = gap;
    }
    return out;
}

}  // namespace

OPENUSM_TEST(EnemyAi, perception_uses_the_retail_ranges) {
    const ai::Perception p;
    const ai::Vec3 eye{0, 0, 0}, ahead{0, 0, 1};
    CHECK_TRUE(ai::perceives(p, eye, ahead, {0, 0, -5}, true));     // viable radius, all round
    CHECK_TRUE(!ai::perceives(p, eye, ahead, {0, 0, -5}, false));   // nothing through a wall
    CHECK_TRUE(ai::perceives(p, eye, ahead, {0, 0, 19}, true));     // vision cone
    CHECK_TRUE(!ai::perceives(p, eye, ahead, {0, 0, -19}, true));
    CHECK_TRUE(!ai::perceives(p, eye, ahead, {0, 0, 21}, true));
}

OPENUSM_TEST(EnemyAi, a_strafe_goes_round_its_centre_or_stays) {
    combat::MoveOrder order;
    order.kind = combat::MoveOrder::Kind::kStrafe;
    order.dest = {10, 0, 0};
    order.range_min = 4;
    order.range_max = 8;
    order.angle = 1.0f;
    combo::RetailRand rand{5};
    int moved = 0, stayed = 0;
    for (int i = 0; i < 300; ++i) {
        const auto dest = ai::strafe_destination(order, {4, 0, 0}, rand);
        if (!dest) { ++stayed; continue; }
        ++moved;
        const float r = std::hypot((*dest)[0] - 10.0f, (*dest)[2]);
        CHECK_TRUE(r >= 4.4f - 1e-3f);
        CHECK_TRUE(r <= 7.6f + 1e-3f);
        CHECK_TRUE(std::hypot((*dest)[0] - 4.0f, (*dest)[2]) > 4.0f);
    }
    CHECK_TRUE(moved > 0);
    CHECK_TRUE(stayed > 0);
}

OPENUSM_TEST(EnemyAiCorpus, a_skinhead_walks_in_hits_and_waits_his_recovery) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the enemy brains");
    const auto profile = load(root, "CITY_SKINHEAD_GANG", "GANG_SKIN_BASE");
    CHECK_TRUE(profile != nullptr);
    CHECK_TRUE(!profile->boss);
    CHECK_EQ(profile->chains.size(), std::size_t{2});
    CHECK_TRUE(profile->hit_points == 15.0f);
    const auto f = fight(profile, 12.0f, 30.0f);
    CHECK_TRUE(f.blows >= 3);
    CHECK_EQ(f.shots, 0);
    for (const float r : f.strike_ranges) CHECK_TRUE(r <= 1.75f + 0.1f);
    // recovery_time 2 s from the end of one chain to the next.
    for (std::size_t i = 1; i < f.strike_times.size(); ++i) CHECK_TRUE(f.strike_times[i] - f.strike_times[i - 1] >= 2.0f);
    const auto has = [&](ai::BrainState s) { return std::find(f.states.begin(), f.states.end(), s) != f.states.end(); };
    CHECK_TRUE(has(ai::BrainState::kCombatIdle));
    CHECK_TRUE(has(ai::BrainState::kMoveToAttack));
    CHECK_TRUE(has(ai::BrainState::kAttackTarget));
}

// Five of a pack on one target: never more attackers than the pack's cap, and
// they do not stand on each other's place.
// Up close the Fou Tou Bang boss uses his two swords, Punch_Gut and then
// Punch_Jab. No ALS rule leads from one to the other: the second starts from
// rest (0x456920), and the chain was lost for it.
OPENUSM_TEST(EnemyAiCorpus, the_fou_tou_bang_boss_strikes_with_his_swords) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the enemy brains");
    const auto profile = load(root, "CITY_FTB_GANG", "GANG_FTB_BOSS");
    CHECK_TRUE(profile != nullptr);
    CHECK_EQ(profile->chains.size(), std::size_t{2});
    const auto f = fight(profile, 1.8f, 20.0f);
    CHECK_TRUE(f.blows >= 4);
    CHECK_EQ(f.blows % 2, 0);  // always both
    CHECK_EQ(f.shots, 0);
    // The grenades weigh 0.001: only from where the swords do not reach (6 m).
    CHECK_TRUE(fight(profile, 14.0f, 30.0f).shots >= 1);
}

OPENUSM_TEST(EnemyAiCorpus, a_gang_attacks_two_at_a_time) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the enemy brains");
    const auto profile = load(root, "CITY_SKINHEAD_GANG", "GANG_SKIN_BASE");
    CHECK_TRUE(profile != nullptr);
    CHECK_EQ(profile->params.max_redeemed_attack_tokens, 2);
    std::vector<ai::EnemyBrain> gang;
    std::vector<combat::Vec3> at;
    for (int i = 0; i < 5; ++i) {
        gang.emplace_back(profile);
        at.push_back({static_cast<float>(i) * 2.0f - 4.0f, 0.0f, 12.0f});
    }
    combat::TokenManager tokens;
    combat::SpacingSlots slots;
    combo::RetailRand rand{3};
    std::size_t most = 0, blows = 0;
    std::set<std::size_t> hitters;
    for (int frame = 0; frame < 60 * 60; ++frame) {
        tokens.tick(1.0f / 60.0f);
        std::size_t attacking = 0;
        for (std::size_t i = 0; i < gang.size(); ++i) {
            ai::BrainInput in;
            in.dt = 1.0f / 60.0f;
            in.position = at[i];
            in.target_alive = in.alerted = true;
            in.self = static_cast<combat::EnemyId>(i + 2);
            in.slots = &slots;
            const auto step = gang[i].step(in, tokens, rand);
            for (std::size_t k = 0; k < 3; ++k)
                at[i][k] += step.displacement ? (*step.displacement)[k] : step.velocity[k] * in.dt;
            blows += step.strikes.size();
            if (!step.strikes.empty()) hitters.insert(i);
            attacking += gang[i].state() == ai::BrainState::kAttackTarget;
        }
        most = std::max(most, attacking);
    }
    std::set<int> places;
    for (const auto& brain : gang) places.insert(brain.spacing_slot());
    std::printf("ENEMY_GANG most=%zu blows=%zu hitters=%zu places=%zu\n", most, blows, hitters.size(), places.size());
    CHECK_EQ(most, std::size_t{2});
    CHECK_TRUE(blows > 10);
    CHECK_TRUE(hitters.size() >= 3);
    CHECK_TRUE(places.count(-1) == 0 && places.size() >= 2);
}

OPENUSM_TEST(EnemyAiCorpus, a_blocked_attacker_walks_round_the_obstacle) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the enemy brains");
    const auto profile = load(root, "CITY_SKINHEAD_GANG", "GANG_SKIN_BASE");
    CHECK_TRUE(profile != nullptr);
    ai::EnemyBrain brain(profile);
    combat::TokenManager tokens;
    combo::RetailRand rand{3};
    ai::BrainInput in;
    in.dt = 1.0f / 60.0f;
    in.position = {0, 0, 0};
    in.target = {0, 0, 1.0f};
    in.target_alive = in.alerted = true;
    // A post on the line x = 0 between them.
    bool attacked = false;
    for (float t = 0; t < 20 && !attacked; t += in.dt) {
        tokens.tick(in.dt);
        in.line_of_sight = std::abs(in.position[0]) > 0.5f;
        const auto step = brain.step(in, tokens, rand);
        attacked = !step.strikes.empty();
        for (std::size_t k = 0; k < 3; ++k)
            in.position[k] += step.displacement ? (*step.displacement)[k] : step.velocity[k] * in.dt;
    }
    CHECK_TRUE(attacked);
    CHECK_TRUE(std::abs(in.position[0]) > 0.5f);
}

OPENUSM_TEST(EnemyAiCorpus, gunners_fire_from_afar) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the enemy brains");
    struct Row { const char *pack, *actor, *entity; float range; };
    for (const Row& r : std::initializer_list<Row>{
             {"CITY_MERC_GANG", "Gang_Mercs_base_gunner", nullptr, 20.0f},
             {"S02_SHOCKER_PACK", "GMU_COP_THIN", nullptr, 14.0f},
             {"PK_V03_THROW_DOWN", "GMU_SABLE_MERC", "GMU_SABLE_MERC_SHOTGUN", 20.0f},
             {"PK_V03_THROW_DOWN", "GMU_SABLE_MERC", "GMU_SABLE_MERC_GRENADE", 30.0f},
             {"CH_VWR_SHIELD_AGENT", "SHIELD_AGENT", nullptr, 20.0f}}) {
        const auto profile = load(root, r.pack, r.actor, r.entity);
        CHECK_TRUE(profile != nullptr);
        const auto f = fight(profile, r.range, 25.0f);
        std::printf("    %s shots=%d blows=%d closest=%.1f\n", r.entity ? r.entity : r.actor, f.shots, f.blows,
                    static_cast<double>(f.closest));
        CHECK_TRUE(f.shots >= 3);
        CHECK_TRUE(!f.strike_ranges.empty() && f.strike_ranges.front() > 4.0f);
    }
}

OPENUSM_TEST(EnemyAiCorpus, nobody_attacks_a_target_he_has_not_noticed) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the enemy brains");
    const auto profile = load(root, "CITY_SKINHEAD_GANG", "GANG_SKIN_BASE");
    CHECK_TRUE(profile != nullptr);
    CHECK_TRUE(fight(profile, 40.0f, 10.0f, false).states.empty());
    CHECK_TRUE(!fight(profile, 40.0f, 20.0f, true).states.empty());  // positive control: told about him
}

OPENUSM_TEST(EnemyAiCorpus, every_boss_attacks_with_his_own_chains) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the enemy brains");
    struct Row { const char *pack, *actor; float hp; };
    for (const Row& r : std::initializer_list<Row>{
             {"S02_SHOCKER_PACK", "SHOCKER", 200}, {"CH_VWR_WOLVERINE", "WOLVERINE", 400}, {"S04_RHINO_PHASE1", "RHINO", 150},
             {"ELECTRO_SUIT_PACK", "ELECTRO_SUIT", 200}, {"S06_BEETLE", "beetle", 200}, {"PK_S07_GG_VS_SPIDEY", "GREEN_GOBLIN", 600},
             {"PK_V10_BEETLE", "beetle", 400}, {"CH_VWR_SABLE", "sable", 150}, {"PK_V12_VENVSCAR", "CARNAGE", 300},
             {"S08_GAMEPLAY_PACK", "VENOM", 400}, {"PK_S13_FINAL_BATTLE", "VENOM", 600}}) {
        const auto profile = load(root, r.pack, r.actor);
        CHECK_TRUE(profile != nullptr);
        const auto f = fight(profile, 8.0f, 60.0f);
        std::printf("    %s/%s boss=%d chains=%zu hp=%.0f moves=%d shots=%d blows=%d\n", r.pack, r.actor, profile->boss,
                    profile->boss ? profile->boss_chains.size() : profile->chains.size(), static_cast<double>(profile->hit_points),
                    f.moves, f.shots, f.blows);
        CHECK_TRUE(profile->hit_points == r.hp);
        CHECK_TRUE(f.moves >= 8);
        // Carnage closes the last metre with the clip's own travel, which this
        // fixture does not have: most of his sweeps fall short here.
        CHECK_TRUE(f.shots + f.blows >= 1);
    }
}

OPENUSM_TEST(EnemyAiCorpus, a_reaction_drops_the_attack_and_the_token) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the enemy brains");
    const auto profile = load(root, "CITY_SKINHEAD_GANG", "GANG_SKIN_BASE");
    CHECK_TRUE(profile != nullptr);
    ai::EnemyBrain brain(profile);
    combat::TokenManager tokens;
    combo::RetailRand rand{3};
    ai::BrainInput in;
    in.dt = 1.0f / 60.0f;
    in.target = {0, 0, 1.2f};
    in.target_alive = in.alerted = true;
    int frames = 0;
    while (brain.state() != ai::BrainState::kAttackTarget && frames++ < 1200) {
        tokens.tick(in.dt);
        static_cast<void>(brain.step(in, tokens, rand));
    }
    CHECK_TRUE(brain.state() == ai::BrainState::kAttackTarget);
    CHECK_TRUE(brain.attack_anim() != 0);
    in.can_act = false;
    const auto held = brain.step(in, tokens, rand);
    CHECK_TRUE(held.strikes.empty());
    CHECK_TRUE(brain.state() == ai::BrainState::kCombatIdle);
    CHECK_TRUE(!tokens.holds(in.self));
    CHECK_EQ(brain.attack_anim(), std::uint32_t{0});
}

// 0x477290: a clip with only the ATTACK_BEGIN..ATTACK_END window hurts where
// its bone goes, whatever the distance the chain was started from.
OPENUSM_TEST(EnemyAiCorpus, a_sweep_goes_by_the_bones) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root) SKIP_AT("OPENUSM_CORPUS not set");
    const auto profile = load(root, "CH_VWR_WOLVERINE", "WOLVERINE");
    CHECK_TRUE(profile != nullptr);
    if (!profile) return;
    for (auto& [anim, clip] : profile->clips)
        clip.signals.erase(std::remove_if(clip.signals.begin(), clip.signals.end(),
                                          [](const auto& s) { return s.hash == retail_hash("ATTACK"); }), clip.signals.end());
    const auto blows = [&](float reach) {
        ai::EnemyBrain brain(profile);
        combat::TokenManager tokens;
        combo::RetailRand rand{3};
        ai::BrainInput in;
        in.dt = 1.0f / 60.0f;
        in.target = {0, 0, 1.2f};
        in.target_alive = in.alerted = true;
        in.bone = [&](std::uint32_t, float, std::uint32_t) { return std::optional<ai::Vec3>({0, 1.0f, reach}); };
        in.target_body = combat::HitVictim{1, {0, 1.0f, 1.2f}, {{{0, 1.0f, 1.2f}, 1.15f}}};
        int count = 0, moves = 0;
        for (float t = 0; t < 30; t += in.dt) {
            tokens.tick(in.dt);
            const auto step = brain.step(in, tokens, rand);
            moves += step.started.has_value();
            count += static_cast<int>(step.strikes.size());
        }
        CHECK_TRUE(moves > 5);
        CHECK_TRUE(count <= moves);
        return count;
    };
    CHECK_TRUE(blows(0.8f) > 5);
    CHECK_EQ(blows(-3.0f), 0);
}

// Rhino has a generic skeleton: his signals sit in the clip constants, not in
// a fakeroot component. Without them no blow of his ever lands.
OPENUSM_TEST(EnemyAiCorpus, a_generic_skeleton_clip_keeps_its_signals) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root) SKIP_AT("OPENUSM_CORPUS not set");
    const auto bytes = fs::read_file(std::string(root) + "/S04_RHINO_PHASE1.PCPACK");
    CHECK_TRUE(bytes.has_value());
    if (!bytes) return;
    const auto directory = format::parse_pcpack_directory(bytes->data(), bytes->size());
    CHECK_TRUE(directory.has_value());
    if (!directory) return;
    std::map<int, format::PcmeshBytes> found;
    for (const auto& row : directory->tl_entries) {
        const bool named = row.tl_type == 8 || row.name_hash == retail_hash("RHINO");
        if (!row.payload_size || !named || (row.tl_type != 2 && row.tl_type != 8 && row.tl_type != 11)) continue;
        if (const auto view = format::pcpack_payload_view(bytes->data(), bytes->size(), row))
            found[static_cast<int>(row.tl_type)] = {view->data, view->size};
    }
    CHECK_EQ(found.size(), std::size_t{3});
    if (found.size() != 3) return;
    const auto bank = format::parse_pcanim(found[8].data, found[8].size);
    const auto mesh = format::parse_pcmesh(found[2].data, found[2].size);
    CHECK_TRUE(bank && mesh);
    if (!bank || !mesh) return;
    const auto geometry = format::decode_pcmesh_mesh(found[2].data, found[2].size, *mesh, 0);
    CHECK_TRUE(geometry.has_value());
    if (!geometry) return;
    std::size_t begins = 0, ends = 0, decoded = 0;
    for (std::size_t i = 0; i < bank->clips.size(); ++i) {
        if (bank->skeletons[bank->clips[i].skeleton_index].hash != retail_hash("RHINO")) continue;
        const auto clip = format::build_pcanim_preview(found[8], i, found[11], found[2], mesh->meshes[0], *geometry);
        CHECK_TRUE(clip.has_value());
        if (!clip) continue;
        ++decoded;
        // The pelvis, head and spine2 of each frame: rigid, and as far apart as in the rest pose.
        CHECK_EQ(clip->bone_rows.size(), clip->frames * format::PcanimPreview::kBoneRows);
        for (std::size_t f = 0; f < clip->frames && clip->bone_rows.size() == clip->frames * format::PcanimPreview::kBoneRows; f += 7) {
            const auto* rows = clip->bone_rows.data() + f * format::PcanimPreview::kBoneRows;
            const auto gap = [](const auto& a, const auto& b) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); };
            CHECK_TRUE(gap(rows[11], rows[3]) > 0.4f && gap(rows[11], rows[3]) < 1.1f);
            for (const int r : {0, 1, 2, 8, 9, 10}) CHECK_TRUE(std::abs(std::hypot(rows[r][0], rows[r][1], rows[r][2]) - 1.0f) < 0.01f);
        }
        if (clip->clip_name == "rhinoidl" || clip->clip_name == "rhinorhinocombatbksmashflr") {
            const auto* r = clip->bone_rows.data() + clip->frames / 2 * format::PcanimPreview::kBoneRows;
            std::printf("RHINO_SPINE %s", clip->clip_name.c_str());
            for (int k = 8; k < 12; ++k) std::printf(" (%.2f %.2f %.2f)", static_cast<double>(r[k][0]), static_cast<double>(r[k][1]), static_cast<double>(r[k][2]));
            std::printf(" pelvis %.2f %.2f %.2f\n", static_cast<double>(r[3][0]), static_cast<double>(r[3][1]), static_cast<double>(r[3][2]));
        }
        for (const auto& event : clip->events) {
            begins += event.name_hash == retail_hash("ATTACK_BEGIN");
            ends += event.name_hash == retail_hash("ATTACK_END");
            if (event.name_hash != retail_hash("ATTACK_BEGIN") || event.target_hash == retail_hash("BIP01 PELVIS") ||
                event.target_hash == retail_hash("BIP01 SPINE2")) continue;  // those two are in bone_rows
            const auto joint = std::find_if(clip->joints.begin(), clip->joints.end(), [&](const auto& j) { return j.name == event.target_hash; });
            CHECK_TRUE(joint != clip->joints.end() && joint->at.size() == clip->frames);
        }
    }
    CHECK_TRUE(decoded > 30);
    CHECK_EQ(begins, std::size_t{13});  // every ATTACK_BEGIN in the bank's bytes
    CHECK_TRUE(ends > 0);
}

// Carnage strikes with his tentacles: every joint a signal of his names is
// told, each tentacle a chain from his back.
OPENUSM_TEST(EnemyAiCorpus, carnage_tells_his_tentacles) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root) SKIP_AT("OPENUSM_CORPUS not set");
    const auto bytes = fs::read_file(std::string(root) + "/CH_VWR_CARNAGE.PCPACK");
    CHECK_TRUE(bytes.has_value());
    if (!bytes) return;
    const auto directory = format::parse_pcpack_directory(bytes->data(), bytes->size());
    CHECK_TRUE(directory.has_value());
    if (!directory) return;
    std::map<int, format::PcmeshBytes> found;
    for (const auto& row : directory->tl_entries) {
        const bool named = row.tl_type == 8 || row.name_hash == retail_hash("CARNAGE");
        if (!row.payload_size || !named || (row.tl_type != 2 && row.tl_type != 8 && row.tl_type != 11)) continue;
        if (const auto view = format::pcpack_payload_view(bytes->data(), bytes->size(), row))
            found[static_cast<int>(row.tl_type)] = {view->data, view->size};
    }
    CHECK_EQ(found.size(), std::size_t{3});
    if (found.size() != 3) return;
    const auto bank = format::parse_pcanim(found[8].data, found[8].size);
    const auto mesh = format::parse_pcmesh(found[2].data, found[2].size);
    CHECK_TRUE(bank && mesh);
    if (!bank || !mesh) return;
    const auto geometry = format::decode_pcmesh_mesh(found[2].data, found[2].size, *mesh, 0);
    CHECK_TRUE(geometry.has_value());
    if (!geometry) return;
    std::size_t named = 0;
    for (std::size_t i = 0; i < bank->clips.size(); ++i) {
        const auto name = std::string(bank->clips[i].name.text());
        const auto id = bank->clips[i].name.hash;
        if (id != retail_hash("CNG_TentWhipLt") && id != retail_hash("CNG_TentWhipRt") && id != retail_hash("CNG_TentWhipHigh")) continue;
        const auto clip = format::build_pcanim_preview(found[8], i, found[11], found[2], mesh->meshes[0], *geometry);
        CHECK_TRUE(clip.has_value());
        if (!clip) continue;
        const auto at = [&](std::uint32_t joint) -> const std::vector<std::array<float, 3>>* {
            for (const auto& j : clip->joints) if (j.name == joint) return &j.at;
            return nullptr;
        };
        for (const auto& event : clip->events)
            for (const auto* tube : {"UPLEFTTENT_1", "UPRIGHTTENT_1", "LOWLEFTTENT_1", "LOWRIGHTTENT_1"})
                if (event.name_hash == retail_hash("ATTACK_BEGIN") && event.target_hash - retail_hash(tube) < 6) {
                    ++named;
                    CHECK_TRUE(at(event.target_hash) && at(event.target_hash)->size() == clip->frames);
                }
        const auto* base = at(retail_hash("UPLEFTTENT_1"));
        const auto* tip = at(retail_hash("UPLEFTTENT_6"));
        CHECK_TRUE(base && tip);
        if (!base || !tip) continue;
        const auto gap = [](const auto& a, const auto& b) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); };
        float reach = 0.0f, away = 0.0f;
        for (std::size_t f = 0; f < clip->frames; ++f) {
            away = std::max(away, gap((*base)[f], clip->bone_rows[f * format::PcanimPreview::kBoneRows + 11]));
            reach = std::max(reach, gap((*tip)[f], (*base)[f]));
        }
        std::printf("CARNAGE_WHIP %s frames=%zu from_back=%.2f reach=%.2f\n", name.c_str(), clip->frames, static_cast<double>(away), static_cast<double>(reach));
    }
    CHECK_TRUE(named > 5);
}

// ---- boss graphs (world/boss_graph) ----

OPENUSM_TEST(BossGraph, a_code_takes_the_parameter_of_its_name) {
    CHECK_EQ(std::string(ai::transition_name(ai::code::kSuccess)), std::string("success"));
    CHECK_EQ(std::string(ai::transition_name(ai::code::kMelee)), std::string("melee"));
    CHECK_EQ(std::string(ai::transition_name(ai::code::kRanged6)), std::string("ranged_6"));
    CHECK_EQ(std::string(ai::transition_name(ai::code::kChase)), std::string("chase"));
    CHECK_EQ(std::string(ai::transition_name(ai::code::kAttach)), std::string("attach"));
    CHECK_TRUE(ai::transition_name(0x4B) == nullptr);
    ai::GraphState s;
    s.params = {{retail_hash("to_state_on_failure"), retail_hash("previous_state"), {}},
                {retail_hash("to_state_on_melee"), retail_hash("sweep"), {}},
                {retail_hash("exit_layer_on_success"), 1, {}}};
    CHECK_TRUE(ai::next_state(s, ai::code::kFailure).kind == ai::Next::Kind::kPrevious);
    CHECK_EQ(ai::next_state(s, ai::code::kMelee).state, retail_hash("sweep"));
    CHECK_TRUE(ai::next_state(s, ai::code::kSuccess).kind == ai::Next::Kind::kExitLayer);
    CHECK_TRUE(ai::next_state(s, ai::code::kRanged).kind == ai::Next::Kind::kNone);
    s.params.push_back({retail_hash("to_state_always"), retail_hash("idle"), {}});
    CHECK_EQ(ai::next_state(s, ai::code::kMelee).state, retail_hash("idle"));  // it wins over the others
}

namespace {

struct BossRun {
    std::vector<std::uint32_t> states;
    std::vector<float> strike_times;
    std::map<std::uint32_t, int> visits;
    int shots = 0, blows = 0, windows = 0;
    bool grappled = false;
    float healed = 0.0f;
    float farthest = 0;
    int places = 0;  // out of a lamp post
    int launches = 0, jump_hits = 0;
    float highest = 0.0f;
};

// `steer` moves the target and sets the senses of the frame.
template <class Steer>
BossRun boss_fight(ai::EnemyBrain& brain, float seconds, Steer steer) {
    combat::TokenManager tokens;
    combo::RetailRand rand{3};
    BossRun run;
    ai::BrainInput in;
    in.dt = 1.0f / 60.0f;
    in.target_alive = in.alerted = true;
    ai::JumpArc glide;
    float floor = 0.0f;  // where he stands when the fight begins
    for (float t = 0; t < seconds; t += in.dt) {
        steer(in, t);
        if (t == 0.0f) floor = in.position[1];
        tokens.tick(in.dt);
        const auto step = brain.step(in, tokens, rand);
        for (const auto s : step.graph_states) {
            run.states.push_back(s);
            ++run.visits[s];
        }
        for (const auto& strike : step.strikes) {
            run.strike_times.push_back(t);
            ++(strike.weapon ? run.shots : run.blows);
        }
        run.windows += step.window.value_or(false);
        run.grappled |= step.interaction_started;
        run.healed += step.heal;
        // A leap flies as the viewer flies it: ballistic until the floor.
        run.jump_hits += step.jump_hit.has_value();
        if (step.launch) {
            ++run.launches;
            in.airborne = true;
            in.vertical_speed = step.launch->velocity[1];
            glide = *step.launch;
        }
        if (in.airborne) {
            in.position[0] += glide.velocity[0] * in.dt;
            in.position[2] += glide.velocity[2] * in.dt;
            in.vertical_speed -= 9.8f * glide.gravity * in.dt;
            in.position[1] += in.vertical_speed * in.dt;
            run.highest = std::max(run.highest, in.position[1]);
            if (in.position[1] <= floor && in.vertical_speed < 0.0f) {
                in.position[1] = floor;
                in.vertical_speed = 0.0f;
                in.airborne = false;
            }
            in.altitude = in.position[1] - floor;
        } else {
            if (step.place) {
                in.position = *step.place;
                ++run.places;
            }
            for (std::size_t k = 0; k < 3; ++k)
                in.position[k] += step.displacement ? (*step.displacement)[k] : step.velocity[k] * in.dt;
        }
        // The clips' own root motion, which the viewer plays, is not in this
        // test: a lunge of 4 m/s up to 1.5 m stands for it.
        const float gap = std::hypot(in.target[0] - in.position[0], in.target[2] - in.position[2]);
        if (brain.state() == ai::BrainState::kAttackTarget && !step.displacement && gap > 1.5f && in.target[1] < 1.0f && gap < 5.0f)
            for (const std::size_t k : {std::size_t{0}, std::size_t{2}})
                in.position[k] += (in.target[k] - in.position[k]) / gap * 4.0f * in.dt;
        const auto toward = step.heading ? *step.heading
            : ai::Vec3{in.target[0] - in.position[0], 0.0f, in.target[2] - in.position[2]};
        const float length = std::hypot(toward[0], toward[2]);
        if ((step.heading || step.face_target) && length > 1e-3f) in.forward = {toward[0] / length, 0.0f, toward[2] / length};
        run.farthest = std::max(run.farthest, std::hypot(in.position[0], in.position[2]));
    }
    return run;
}

}  // namespace

OPENUSM_TEST(BossGraphCorpus, shocker_fires_every_three_seconds_and_pushes_a_close_hero) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the boss graphs");
    const auto profile = load(root, "S02_SHOCKER_PACK", "SHOCKER");
    CHECK_TRUE(profile != nullptr);
    CHECK_TRUE(profile->number("ranged_delay", 0) == 3.0f && profile->number("knockback_distance", 0) == 3.0f);
    ai::EnemyBrain brain(profile);
    CHECK_TRUE(!brain.set_graph(retail_hash("no_such_graph")));
    CHECK_TRUE(brain.set_graph(retail_hash("shocker")));  // as the S02 script spells it
    CHECK_EQ(brain.graph(), retail_hash("SHOCKER"));
    const auto far = boss_fight(brain, 30.0f, [](auto& in, float) { in.target = {in.position[0], 0, in.position[2] + 15.0f}; });
    CHECK_TRUE(far.visits.count(retail_hash("Shockwave_Attack")) == 1);
    CHECK_TRUE(far.visits.count(retail_hash("knockback_attack")) == 0);
    CHECK_TRUE(far.shots >= 6);
    CHECK_EQ(far.blows, 0);
    ai::EnemyBrain near_brain(profile);
    CHECK_TRUE(near_brain.set_graph(retail_hash("SHOCKER")));
    const auto near = boss_fight(near_brain, 10.0f, [](auto& in, float) { in.target = {in.position[0], 0, in.position[2] + 2.0f}; });
    CHECK_TRUE(near.visits.count(retail_hash("knockback_attack")) == 1);
    std::printf("BOSS_GRAPH shocker far_shots=%d far_shockwaves=%d near_pushes=%d\n", far.shots,
                far.visits.at(retail_hash("Shockwave_Attack")), near.visits.at(retail_hash("knockback_attack")));
}

OPENUSM_TEST(BossGraphCorpus, street_boss_cooldowns_run_through_hits_without_attacking_until_release) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the boss graphs");
    const auto shocker = load(root, "S02_SHOCKER_PACK", "SHOCKER_S02");
    const auto venom = load(root, "S01_GAMEPLAY_PACK", "venom_s01");
    CHECK_TRUE(shocker && venom);
    if (!shocker || !venom) return;
    ai::EnemyBrain herman(shocker), rival(venom);
    CHECK_TRUE(herman.set_graph(retail_hash("shocker")));
    CHECK_TRUE(rival.set_graph(retail_hash("venom_s01_p2")));
    const auto close = [](auto& in, float) { in.target = {0, 0, 3.0f}; };
    const auto held = [&](auto& in, float t) {
        close(in, t);
        in.can_act = false;
        in.recovering = true;
    };
    const float ranged = herman.shocker().ranged_time;
    CHECK_EQ(boss_fight(herman, 0.5f, held).shots, 0);
    CHECK_TRUE(herman.shocker().ranged_time >= ranged + 0.49f);
    const float recovered = herman.shocker().ranged_time;
    boss_fight(herman, 0.5f, [&](auto& in, float t) { held(in, t); in.recovering = false; });
    CHECK_EQ(herman.shocker().ranged_time, recovered);
    // The hero interrupts Venom while he is about to attack. He may
    // retaliate on recovery without waiting for a second full idle.
    boss_fight(rival, 0.1f, close);
    CHECK_TRUE(rival.venom().attack_time > 0);
    const float remaining = rival.venom().attack_time;
    CHECK_EQ(boss_fight(rival, remaining + 0.1f, held).blows, 0);
    CHECK_TRUE(rival.venom().attack_time <= 0);
    CHECK_TRUE(boss_fight(rival, 0.2f, close).visits.count(retail_hash("attack_target")) != 0);
}

OPENUSM_TEST(BossGraphCorpus, rhino_opens_his_window_and_charges_a_climber) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the boss graphs");
    const auto profile = load(root, "S04_RHINO_PHASE1", "RHINO");
    CHECK_TRUE(profile != nullptr);
    ai::EnemyBrain brain(profile);
    CHECK_TRUE(brain.set_graph(retail_hash("rhino_phase2")));
    // Nothing in the first five seconds (0x7038DD).
    const auto quiet = boss_fight(brain, 4.5f, [](auto& in, float) { in.target = {0, 0, 6.0f}; });
    CHECK_EQ(quiet.blows + quiet.shots, 0);
    const auto run = boss_fight(brain, 60.0f, [](auto& in, float) { in.target = {in.position[0], 0, in.position[2] + 2.5f}; });
    CHECK_TRUE(run.visits.count(retail_hash("attack_opening")) == 1);
    CHECK_TRUE(run.windows >= 1);
    CHECK_TRUE(run.visits.count(retail_hash("attack_ground_pound")) == 1);  // the row of the open window
    CHECK_TRUE(run.visits.count(retail_hash("launch_charge")) == 0);
    CHECK_TRUE(run.blows > 5);
    // A hero on a wall: he charges, slams, and the third slam opens the window.
    ai::EnemyBrain charger(profile);
    CHECK_TRUE(charger.set_graph(retail_hash("RHINO_PHASE2")));
    const auto slam = boss_fight(charger, 60.0f, [&](auto& in, float) {
        in.target = {in.position[0], 12.0f, 40.0f};
        in.target_climbing = true;
        in.wall_ahead = in.position[2] > 30.0f;
        if (charger.graph_state() == retail_hash("charge_face") && in.wall_ahead) in.position = {0, 0, 0};
    });
    CHECK_TRUE(slam.visits.count(retail_hash("charge")) == 1);
    CHECK_TRUE(slam.visits.count(retail_hash("hit_wall")) == 1);
    CHECK_TRUE(slam.farthest > 25.0f);
    std::printf("BOSS_GRAPH rhino blows=%d shots=%d windows=%d charges=%d slams=%d slam_windows=%d\n", run.blows, run.shots,
                run.windows, slam.visits.at(retail_hash("charge")), slam.visits.at(retail_hash("hit_wall")), slam.windows);
}

// piggy_back (0xD1): he falls on his back with a hero who waits, which throws
// him off; whoever pounds him stays on.
OPENUSM_TEST(BossGraphCorpus, rhino_carries_the_hero_on_his_back) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the boss graphs");
    const auto profile = load(root, "S04_RHINO_PHASE1", "RHINO");
    CHECK_TRUE(profile != nullptr);
    for (const bool strikes : {false, true}) {
        ai::EnemyBrain brain(profile);
        CHECK_TRUE(brain.set_graph(retail_hash("RHINO_PHASE2")));
        combat::TokenManager tokens;
        combo::RetailRand rand{3};
        ai::BrainInput in;
        in.dt = 1.0f / 60.0f;
        in.target_alive = in.alerted = true;
        in.target = {0, 0, 3.0f};
        float slammed = 0.0f, mounted = -1.0f, off = -1.0f;
        int slams = 0, shaken = 0;
        std::uint32_t after = 0;
        std::vector<std::uint32_t> answers;  // rhino_retaliate
        for (float t = 0; t < 60.0f; t += in.dt) {
            tokens.tick(in.dt);
            if (mounted < 0.0f && brain.rhino().window) mounted = t;
            in.ridden = mounted >= 0.0f && t < mounted + 12.0f && !shaken;
            if (strikes && in.ridden && std::fmod(t - mounted, 0.6f) < in.dt) in.health_ratio -= 0.01f;
            const auto step = brain.step(in, tokens, rand);
            const bool on = brain.graph_state() == retail_hash("piggy_back");
            if (step.back_slam) {
                slammed += *step.back_slam;
                ++slams;
            }
            shaken += step.shakes_off;
            if (on && in.ridden) CHECK_TRUE(brain.rhino().window);  // open while he rides
            if (!in.ridden && mounted >= 0.0f && step.window && !*step.window && off < 0.0f) off = t - mounted;
            if (off >= 0.0f && !after && !step.graph_states.empty()) after = step.graph_states.front();
            if (after && (answers.empty() || answers.back() != retail_hash("combat_idle")))
                for (const auto state : step.graph_states)
                    if (state != retail_hash("attack_target")) answers.push_back(state);
        }
        CHECK_TRUE(mounted > 0.0f);
        CHECK_TRUE(strikes ? slams == 0 && !shaken : slams == 1 && slammed == 10.0f && shaken == 1);
        CHECK_TRUE(strikes ? off >= 12.0f && off < 12.1f : off > 2.0f && off < 12.0f);  // RHINO_WINDOW_CLOSE as he leaves
        CHECK_EQ(after, retail_hash("combat_retaliate"));
        // A stomp, two dashes at him and back to the fight (0x6E2C80).
        const auto h = [](const char* name) { return retail_hash(name); };
        const std::vector<std::uint32_t> wanted{h("combat_retaliate"), h("attack_roar"), h("combat_retaliate"), h("attack_dash_punch"),
                                                h("combat_retaliate"), h("attack_dash_punch"), h("combat_retaliate"), h("combat_idle")};
        for (const auto a : answers) std::printf("RETALIATE %08X\n", a);
        CHECK_TRUE(answers.size() >= wanted.size() && std::equal(wanted.begin(), wanted.end(), answers.begin()));
        std::printf("BOSS_GRAPH rhino ride strikes=%d mounted=%.1f slams=%d damage=%.0f off=%.2f shaken=%d\n", strikes ? 1 : 0,
                    static_cast<double>(mounted), slams, static_cast<double>(slammed), static_cast<double>(off), shaken);
    }
    for (const auto& s : profile->als->base->states)
        for (const auto* name : {"BigHit", "BigHitOut", "Back_Body_Slam"})
            if (s.category == retail_hash(name)) {
                const auto clip = profile->clips.find(s.anim);
                std::printf("RIDE_CLIP %s anim=%08X length=%.2f", name, s.anim, clip == profile->clips.end() ? -1.0 : static_cast<double>(clip->second.duration));
                if (clip != profile->clips.end())
                    for (const auto& e : clip->second.signals) std::printf(" %08X@%.2f", e.hash, static_cast<double>(e.seconds));
                std::printf("\n");
            }
}

// prop_throw_layer: his fight opens with a car (0x7038BF).
OPENUSM_TEST(BossGraphCorpus, rhino_throws_the_car_beside_him) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the boss graphs");
    const auto profile = load(root, "S04_RHINO_PHASE1", "RHINO");
    CHECK_TRUE(profile != nullptr);
    ai::EnemyBrain brain(profile);
    CHECK_TRUE(brain.set_graph(retail_hash("RHINO_PHASE2")));
    using Phase = object_throw::Lift::Phase;
    std::vector<object_throw::Candidate> cars{{7, {6.0f, 0, 6.0f}}};
    std::set<Phase> seen;
    float lifted = 0.0f, thrown = 0.0f;
    const auto run = boss_fight(brain, 14.0f, [&](auto& in, float t) {
        in.target = {0, 0, 15.0f};
        const auto now = brain.throwing();
        seen.insert(now.phase);
        if (now.phase == Phase::kHeld && !lifted) lifted = t;
        if (now.phase == Phase::kFree && !thrown) {
            thrown = t;
            cars.clear();
        }
        in.props = &cars;
        in.car_distance = cars.empty() ? 1e9f : 6.0f;
    });
    CHECK_TRUE(run.visits.count(retail_hash("move_to_prop")) == 1);
    CHECK_TRUE(run.visits.count(retail_hash("do_throw")) == 1);
    CHECK_TRUE(seen.count(Phase::kHeld) == 1);
    CHECK_TRUE(seen.count(Phase::kFree) == 1);
    CHECK_TRUE(thrown > lifted);
    std::printf("BOSS_GRAPH rhino car lifted=%.2f thrown=%.2f\n", static_cast<double>(lifted), static_cast<double>(thrown));
}

// S04, phase one: he makes for the gas tank, uses it, and turns on a hero who
// stands in his way.
OPENUSM_TEST(BossGraphCorpus, rhino_starts_at_the_gas_tank) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the boss graphs");
    const auto profile = load(root, "S04_RHINO_PHASE1", "RHINO");
    CHECK_TRUE(profile != nullptr);
    CHECK_EQ(profile->first_graph, retail_hash("rhino_phase1"));
    ai::EnemyBrain brain(profile);
    CHECK_TRUE(brain.set_graph(profile->first_graph));
    const auto run = boss_fight(brain, 20.0f, [](auto& in, float) {
        in.target = {60.0f, 0, 60.0f};
        in.tank = ai::Vec3{0, 0, 20.0f};
        in.tank_in_reach = in.position[2] > 14.0f;
    });
    CHECK_TRUE(run.visits.count(retail_hash("goto_tank")) == 1);
    CHECK_TRUE(run.visits.count(retail_hash("interaction")) == 1);
    CHECK_TRUE(run.farthest > 13.0f);
    ai::EnemyBrain puncher(profile);
    CHECK_TRUE(puncher.set_graph(profile->first_graph));
    const auto close = boss_fight(puncher, 20.0f, [](auto& in, float) {
        in.tank = ai::Vec3{0, 0, 1.0f};
        in.tank_in_reach = true;
        in.interaction_over = false;  // the hero stopped him
        in.target = {in.position[0], 0, in.position[2] + 2.0f};
    });
    CHECK_TRUE(close.visits.count(retail_hash("punch_spidey")) == 1);
    CHECK_TRUE(close.blows > 0);
}

OPENUSM_TEST(BossGraphCorpus, wolverine_slides_in_and_grapples_when_he_is_worn_down) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the boss graphs");
    const auto profile = load(root, "CH_VWR_WOLVERINE", "WOLVERINE");
    CHECK_TRUE(profile != nullptr);
    ai::EnemyBrain brain(profile);
    CHECK_TRUE(brain.set_graph(retail_hash("wolverine_hit_and_run")));
    brain.wolverine().room_switch_ratio = 0.3f;  // what the V02 script sets
    const auto place = [](auto& in, float) { in.target = {0, 0, 6.0f}; in.target_running = true; };
    const auto healthy = boss_fight(brain, 20.0f, place);
    CHECK_TRUE(healthy.visits.count(retail_hash("slide_attack")) == 1);
    CHECK_TRUE(healthy.visits.count(retail_hash("pick_slash")) == 1);
    CHECK_TRUE(healthy.blows > 0);
    CHECK_TRUE(!healthy.grappled);
    const auto worn = boss_fight(brain, 20.0f, [&](auto& in, float t) { place(in, t); in.health_ratio = 0.29f; });
    CHECK_TRUE(worn.grappled);
    CHECK_EQ(worn.visits.at(retail_hash("grapple")), 1);  // once: the script takes over
    // Then the V02 script changes his machine to wolverine_rage.
    CHECK_TRUE(brain.set_graph(retail_hash("wolverine_rage")));
    const auto near_him = boss_fight(brain, 20.0f, [](auto& in, float) { in.target = {0, 0, 4.0f}; });
    CHECK_TRUE(near_him.visits.count(retail_hash("slide_attack")) == 1);
    CHECK_TRUE(near_him.blows > 0);
    CHECK_TRUE(near_him.healed == 0.0f);
    const auto away = boss_fight(brain, 20.0f, [](auto& in, float) {
        in.target = {0, 6.0f, 12.0f};
        in.health_ratio = 0.5f;
    });
    CHECK_TRUE(away.visits.count(retail_hash("healing")) == 1);
    CHECK_TRUE(away.healed > 100.0f && away.healed < 20.0f * 20.0f);  // at most rate_start
    // V02's two pool tables between him and the hero: up on one, and off it again.
    ai::EnemyBrain hopper(profile);
    CHECK_TRUE(hopper.set_graph(retail_hash("wolverine_hit_and_run")));
    const std::vector<ai::PoolTable> tables{{{0, 0.3f, 7}, 0.8f, 1.5f, 0.9f}, {{8, 0.3f, 7}, 0.8f, 1.5f, 0.9f}};
    const auto hops = boss_fight(hopper, 25.0f, [&](auto& in, float) {
        in.tables = &tables;
        in.root = in.target_root = 1.0f;
        if (hopper.wolverine().on_table < 0) in.target = {in.position[0], 0, in.position[2] < 7.0f ? 14.0f : 0.0f};
    });
    CHECK_TRUE(hops.visits.count(retail_hash("jump_on_table")) == 1 && hops.launches >= 1);
    CHECK_TRUE(hopper.wolverine().table_min == 5.0f && hopper.wolverine().table_max == 9.0f);
    // Up there: he has it under him, and goes for the other table, over a hero
    // who is near or towards one who is far.
    ai::WolverineInode up;
    up.tables = tables;
    const auto look = [&](ai::Vec3 self, ai::Vec3 target) {
        for (int i = 0; i < 2; ++i) up.look_for_table(self, target, {0, 0, 1}, true);
        return up.leaves_table(self, target, true, true);
    };
    CHECK_TRUE(look({0, 1.9f, 7}, {14, 1, 7}) == 7 && up.on_table == 0 && up.table == 1);
    CHECK_TRUE(look({0, 1.9f, 7}, {0, 1, 11}) == 8 && up.table == -1);
    CHECK_TRUE(look({0, 1.9f, 7}, {0, 1, 17}) == 9);
    CHECK_TRUE(std::abs(up.off_table({0, 1.9f, 7}, {0, 1.9f, 17})[2] - 12.0f) < 0.01f);
    CHECK_TRUE(look({0, 1, 14}, {0, 1, 0}) == 7 && up.on_table == -1 && up.table == 0);
    std::printf("BOSS_GRAPH wolverine blows=%d slides=%d\n", healthy.blows, healthy.visits.at(retail_hash("slide_attack")));
}

OPENUSM_TEST(BossGraphCorpus, carnage_picks_rows_of_his_table_and_retaliates) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the boss graphs");
    const auto profile = load(root, "PK_V12_VENVSCAR", "CARNAGE");
    CHECK_TRUE(profile != nullptr);
    ai::EnemyBrain brain(profile);
    CHECK_TRUE(brain.set_graph(retail_hash("carnage_v12_phase_1")));
    const auto close = boss_fight(brain, 20.0f, [](auto& in, float) { in.target = {0, 0, 3.0f}; });
    CHECK_TRUE(close.visits.count(retail_hash("Attack_Kick")) == 1);
    CHECK_TRUE(close.visits.count(retail_hash("Attack_Slash")) == 1);
    CHECK_TRUE(close.visits.count(retail_hash("Attack_Slam")) == 0);  // phase 1 sets no slam_timer_min
    CHECK_TRUE(close.visits.count(retail_hash("Retaliation_Tentacle_Burst")) == 0);
    CHECK_TRUE(close.blows > 0);
    // Each tenth of his health lost is answered once (retaliate_1_trigger 0.1).
    const auto hurt = boss_fight(brain, 20.0f, [](auto& in, float) {
        in.target = {0, 0, 3.0f};
        in.health_ratio = 0.85f;
    });
    CHECK_EQ(hurt.visits.at(retail_hash("Retaliation_Tentacle_Burst")), 1);
    std::printf("BOSS_GRAPH carnage kicks=%d slashes=%d blows=%d\n", close.visits.at(retail_hash("Attack_Kick")),
                close.visits.at(retail_hash("Attack_Slash")), close.blows);
}

OPENUSM_TEST(BossGraphCorpus, carnage_zips_to_a_far_hero_and_kicks) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the boss graphs");
    const auto profile = load(root, "PK_V12_VENVSCAR", "CARNAGE");
    CHECK_TRUE(profile != nullptr);
    ai::EnemyBrain brain(profile);
    CHECK_TRUE(brain.set_graph(retail_hash("carnage_v12_phase_1")));
    float away = 14.0f, kicked = 0.0f, closest = 100.0f;
    float kick_from = 0.0f;
    bool kicking = false;
    const auto run = boss_fight(brain, 40.0f, [&](auto& in, float t) {
        // The hero goes 14 m off every five seconds.
        if (std::fmod(t, 5.0f) < in.dt) away = in.position[2] > 0.0f ? in.position[2] - 14.0f : in.position[2] + 14.0f;
        in.target = {0, 0, away};
        const auto move = brain.move();
        if (move && profile->table.moves[*move].category_hash == retail_hash("webzip_kick")) {
            if (!std::exchange(kicking, true)) kick_from = in.position[2];
            kicked = std::max(kicked, std::abs(in.position[2] - kick_from));
            closest = std::min(closest, std::abs(in.position[2] - away));
        } else {
            kicking = false;
        }
    });
    std::printf("BOSS_GRAPH carnage_zip kick travel=%.2f closest=%.2f\n", static_cast<double>(kicked), static_cast<double>(closest));
    // 0x6BFFA0: the kick starts some 8 m short of him and flies the rest.
    CHECK_TRUE(kicked > 4.0f && closest < 2.0f);
    for (const auto& [state, times] : run.visits) std::printf("BOSS_GRAPH carnage_zip state=%08X times=%d\n", state, times);
    CHECK_TRUE(run.visits.count(retail_hash("Attack_Webzip")) == 1);
    CHECK_TRUE(run.visits.count(retail_hash("pulling")) == 1);
    CHECK_TRUE(run.visits.count(retail_hash("Fly")) == 1);
    CHECK_TRUE(run.visits.count(retail_hash("webzip_kick")) == 1);
    CHECK_TRUE(run.visits.at(retail_hash("combat_idle")) > run.visits.at(retail_hash("Attack_Webzip")));  // and he goes on
}

OPENUSM_TEST(BossGraphCorpus, carnage_circles_in_his_later_phases) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the boss graphs");
    const auto profile = load(root, "PK_V12_VENVSCAR", "CARNAGE");
    CHECK_TRUE(profile != nullptr);
    for (const char* phase : {"carnage_v12_phase_2", "carnage_v12_phase_3"}) {
        ai::EnemyBrain brain(profile);
        CHECK_TRUE(brain.set_graph(retail_hash(phase)));
        const auto run = boss_fight(brain, 30.0f, [](auto& in, float t) {
            in.target = {0, 0, 3.0f};  // the leaps of the real clips are not in this harness
            in.health_ratio = t < 15.0f ? 0.9f : 0.3f;  // past the 0.55 trigger of phase 3
        });
        CHECK_TRUE(run.visits.count(retail_hash("combat_idle")) == 1);
        CHECK_TRUE(run.blows > 0);
        std::printf("BOSS_GRAPH %s idles=%d blows=%d healed=%.0f\n", phase, run.visits.at(retail_hash("combat_idle")),
                    run.blows, static_cast<double>(run.healed));
    }
}

OPENUSM_TEST(BossGraphCorpus, carnage_goes_round_the_hero_in_the_laboratory) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the boss graphs");
    const auto profile = load(root, "PK_V12_VENVSCAR", "CARNAGE");
    CHECK_TRUE(profile != nullptr);
    ai::EnemyBrain brain(profile);
    CHECK_TRUE(brain.set_graph(retail_hash("carnage_v12_phase_3")));
    // The hero in the middle of the first ring; then, badly hurt, Carnage
    // bursts, goes off to heal and starts again.
    const auto run = boss_fight(brain, 140.0f, [](auto& in, float t) {
        if (t == 0.0f) in.position = {0, -100.0f, 3180.0f};
        in.target = {14.0f, -100.0f, 3192.0f};  // the farthest place from here is on the floor
        in.health_ratio = t < 62.0f ? 1.0f : 0.4f;
    });
    for (const char* state : {"First_Circle_Attack", "Attack_double_whip", "webzip_to_dest", "Attack_Land", "Retaliation_1", "safe_heal",
                              "goto_safe_point", "heal"})
        std::printf("BOSS_GRAPH circle %s=%d\n", state, run.visits.count(retail_hash(state)) ? run.visits.at(retail_hash(state)) : 0);
    CHECK_EQ(run.visits.at(retail_hash("First_Circle_Attack")), 2);
    CHECK_TRUE(run.visits.at(retail_hash("webzip_to_dest")) >= 5);
    CHECK_TRUE(run.visits.at(retail_hash("Attack_Land")) >= 5);
    CHECK_TRUE(run.visits.at(retail_hash("Attack_double_whip")) >= 5);
    CHECK_TRUE(run.visits.count(retail_hash("Retaliation_1")) == 1);
    CHECK_TRUE(run.visits.count(retail_hash("goto_safe_point")) == 1);
    CHECK_TRUE(run.healed > 10.0f);
}

OPENUSM_TEST(BossGraphCorpus, venom_of_s11_closes_in_and_strikes) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the boss graphs");
    const auto profile = load(root, "PK_S11_DEFEND_SABLE", "VENOM");
    CHECK_TRUE(profile != nullptr);
    ai::EnemyBrain brain(profile);
    CHECK_TRUE(brain.set_graph(retail_hash("venom_s11_battle")));
    const auto run = boss_fight(brain, 20.0f, [](auto& in, float) { in.target = {0, 0, 25.0f}; });
    CHECK_TRUE(run.visits.count(retail_hash("attack_target")) == 1);
    CHECK_TRUE(run.blows > 0);
    CHECK_TRUE(run.farthest > 13.0f);  // nothing lands before he is within 12 m
    ai::EnemyBrain far(profile);
    CHECK_TRUE(far.set_graph(retail_hash("venom_s11_battle")));
    const auto away = boss_fight(far, 9.5f, [](auto& in, float) { in.target = {0, 0, in.position[2] + 20.0f}; });
    CHECK_EQ(away.blows, 0);
    CHECK_EQ(away.visits.count(retail_hash("Throw_Prop")), 0u);
    ai::EnemyBrain thrower(profile);  // 0x6FB386: prop_throw_timeout, 10 s, and not within 10 m
    CHECK_TRUE(thrower.set_graph(retail_hash("venom_s11_battle")));
    const auto late = boss_fight(thrower, 12.0f, [](auto& in, float) { in.target = {0, 0, in.position[2] + 20.0f}; });
    CHECK_EQ(late.visits.count(retail_hash("Throw_Prop")), 1u);
    std::printf("BOSS_GRAPH venom_s11 attacks=%d blows=%d\n", run.visits.at(retail_hash("attack_target")), run.blows);
    // Led 40 m away from Sable for 3 s he goes back for her; a hero 10 m from him calls him off.
    ai::EnemyBrain torn(profile);
    CHECK_TRUE(torn.set_graph(retail_hash("venom_s11_battle")));
    const auto led = boss_fight(torn, 12.0f, [&](auto& in, float) {
        in.sable = ai::Vec3{0, 0, -40.0f};
        in.hero = {0, 0, in.position[2] + 20.0f};
        in.target = torn.venom().at_sable ? *in.sable : in.hero;
    });
    for (const auto& chain : profile->chains)
        if (chain.name_hash == retail_hash("PedFeed"))
            for (const auto i : chain.moves) {
                const auto& m = profile->table.moves[i];
                std::printf("PEDFEED move=%zu category=%08X reaction=%08X amount=%.1f kind=%d effect=%d script=%s\n", static_cast<std::size_t>(i), m.category_hash,
                            m.results_field_8, static_cast<double>(m.results_field_20), m.results_field_2c, m.results_field_28,
                            m.results_string.c_str());
            }
    CHECK_TRUE(led.visits.count(retail_hash("target_sable")) == 1 && led.visits.count(retail_hash("Attack_Sable")) == 1);
    static_cast<void>(boss_fight(torn, 4.0f, [&](auto& in, float) {
        in.sable = ai::Vec3{0, 0, -40.0f};
        in.hero = in.target = {0, 0, in.position[2] + 5.0f};
    }));
    CHECK_TRUE(!torn.venom().at_sable);
    // Hurt, with somebody in the street: he feeds on him first.
    ai::EnemyBrain hungry(profile);
    CHECK_TRUE(hungry.set_graph(retail_hash("venom_s11_battle")));
    const ai::Vec3 person{8.0f, 0, -10.0f};
    const auto fed = boss_fight(hungry, 25.0f, [&](auto& in, float) {
        in.sable = ai::Vec3{0, 0, -40.0f};
        in.hero = {0, 0, in.position[2] + 20.0f};
        in.health_ratio = 0.5f;
        in.food = person;
        in.target = hungry.venom().at_food ? person : hungry.venom().at_sable ? *in.sable : in.hero;
    });
    std::printf("VENOM_FEEDS times=%d healed=%.1f\n", fed.visits.count(retail_hash("use_feed")) ? fed.visits.at(retail_hash("use_feed")) : 0,
                static_cast<double>(fed.healed));
    for (const auto& [state, count] : fed.visits) std::printf("  %08X x%d\n", state, count);
    CHECK_TRUE(fed.visits.count(retail_hash("use_feed")) == 1 && fed.healed >= 80.0f);
}

OPENUSM_TEST(BossGraphCorpus, sable_of_v09_strikes_and_leaps_away) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the boss graphs");
    const auto profile = load(root, "V09_EXTRA_PACK", "SILVER_SABLE");
    CHECK_TRUE(profile != nullptr);
    ai::EnemyBrain brain(profile);
    CHECK_TRUE(brain.set_graph(retail_hash("silver_sable_v09")));
    const auto run = boss_fight(brain, 60.0f, [](auto& in, float) { in.target = {in.position[0], 0, in.position[2] + 1.5f}; });
    for (const auto& [state, times] : run.visits) std::printf("BOSS_GRAPH sable_v09 state=%08X times=%d\n", state, times);
    CHECK_TRUE(run.visits.count(retail_hash("combat_idle")) == 1);
    CHECK_TRUE(run.visits.count(retail_hash("section_flee")) == 1);
    CHECK_TRUE(run.blows > 0);
}

OPENUSM_TEST(BossGraphCorpus, venom_of_s13_reaches_from_afar_and_grabs_when_hurt) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the boss graphs");
    const auto profile = load(root, "PK_S13_FINAL_BATTLE", "VENOM");
    CHECK_TRUE(profile != nullptr);
    const auto fight = [&](float health, float gap) {
        ai::EnemyBrain brain(profile);
        CHECK_TRUE(brain.set_graph(retail_hash("venom_s13")));
        return boss_fight(brain, 20.0f, [=](auto& in, float) {
            in.target = {0, 0, gap};
            in.health_ratio = health;
        });
    };
    const auto fresh = fight(1.0f, 5.0f), hurt = fight(0.5f, 5.0f), far = fight(1.0f, 9.0f);
    CHECK_TRUE(fresh.visits.count(retail_hash("attack_target")) == 1);
    CHECK_TRUE(fresh.visits.count(retail_hash("grab_spidey")) == 0);
    CHECK_TRUE(hurt.visits.count(retail_hash("grab_spidey")) == 1);
    CHECK_TRUE(far.visits.count(retail_hash("attack_target")) == 1);  // the tentacles reach
    std::printf("BOSS_GRAPH venom_s13 fresh=%d hurt_grabs=%d\n", fresh.blows, hurt.visits.at(retail_hash("grab_spidey")));
}

OPENUSM_TEST(BossGraphCorpus, beetle_of_v10_attacks_by_distance) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the boss graphs");
    const auto profile = load(root, "PK_V10_BEETLE", "beetle");
    CHECK_TRUE(profile != nullptr);
    const auto fight = [&](float gap) {
        ai::EnemyBrain brain(profile);
        CHECK_TRUE(brain.set_graph(retail_hash("beetle_v10_phase_1")));
        return boss_fight(brain, 15.0f, [=](auto& in, float) {
            in.position = {0, 0, 0};
            in.target = {0, 0, gap};
        });
    };
    const auto close = fight(2.0f), middle = fight(10.0f), far = fight(20.0f);
    CHECK_TRUE(close.visits.count(retail_hash("Attack_BumRush")) == 1);
    CHECK_TRUE(close.visits.count(retail_hash("Attack_Grenade_Far")) == 0);
    CHECK_TRUE(middle.visits.count(retail_hash("Attack_Grenade_Close")) == 1);
    CHECK_TRUE(middle.visits.count(retail_hash("Attack_BumRush")) == 0);
    CHECK_TRUE(far.visits.count(retail_hash("Attack_Grenade_Far")) == 1);
    CHECK_TRUE(far.shots > 0);
    // Whoever has a car in his hands is fired at; the car that comes, dodged.
    ai::EnemyBrain wary(profile);
    CHECK_TRUE(wary.set_graph(retail_hash("beetle_v10_phase_3")));
    const auto cars = boss_fight(wary, 90.0f, [&](auto& in, float now) {
        in.line_of_sight = true;
        in.target = {in.position[0], 0, in.position[2] + 20.0f};
        if (now < 30.0f) in.thrown = ai::ThrownThing{{in.target[0], 2.5f, in.target[2]}, {}, false};
        else in.thrown = ai::ThrownThing{{in.position[0], in.position[1], in.position[2] + 10.0f}, {0, 0, -18.0f}, true};
    });
    CHECK_TRUE(cars.visits.count(retail_hash("Shoot_thrown_entity")) == 1 && cars.shots > 0);
    CHECK_TRUE(cars.visits.count(retail_hash("Dodge_thrown_entity")) == 1);
}

OPENUSM_TEST(BossGraphCorpus, the_bosses_leap) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the boss graphs");
    const auto report = [](const char* name, const BossRun& run) {
        std::printf("BOSS_LEAP %s launches=%d hits=%d highest=%.2f farthest=%.2f\n", name, run.launches, run.jump_hits,
                    static_cast<double>(run.highest), static_cast<double>(run.farthest));
        for (const auto& [state, count] : run.visits) std::printf("  %08X x%d\n", state, count);
    };
    const auto carnage_profile = load(root, "PK_V12_VENVSCAR", "CARNAGE");
    CHECK_TRUE(carnage_profile != nullptr);
    ai::EnemyBrain carnage(carnage_profile);
    CHECK_TRUE(carnage.set_graph(retail_hash("carnage_v12_phase_2")));
    const auto leap = boss_fight(carnage, 6.0f, [](auto& in, float) { in.target = {0, 0, in.position[2] > 5.0f ? 30.0f : 28.0f}; });
    report("carnage", leap);
    CHECK_TRUE(leap.visits.count(retail_hash("Attack_Jump")) == 1);
    CHECK_TRUE(leap.launches >= 1 && leap.highest > 4.0f);
    CHECK_TRUE(leap.visits.count(retail_hash("exex_jump_attack")) == 1);  // 0x6A95E0: the leap ends in its slash
    CHECK_TRUE(leap.blows > 0);

    const auto wolverine_profile = load(root, "CH_VWR_WOLVERINE", "WOLVERINE");
    CHECK_TRUE(wolverine_profile != nullptr);
    ai::EnemyBrain rage(wolverine_profile);
    CHECK_TRUE(rage.set_graph(retail_hash("wolverine_rage")));
    const auto big = boss_fight(rage, 10.0f, [](auto& in, float) { in.target = {0, 0, in.position[2] + 14.0f}; });
    report("wolverine_rage", big);
    CHECK_TRUE(big.visits.count(retail_hash("Big_Jump")) == 1 && big.launches >= 1);
    CHECK_TRUE(big.highest > 2.5f && big.highest < 3.5f);  // height_min / height_max 3
    ai::EnemyBrain dodger(wolverine_profile);
    CHECK_TRUE(dodger.set_graph(retail_hash("wolverine_hit_and_run")));
    const auto hop = boss_fight(dodger, 4.0f, [](auto& in, float t) {
        in.target = {0, 0, 9.0f};
        in.target_attacks = t > 0.1f && t < 0.15f;
        in.target_attack_class = 1;  // 0x728200: from more than 5 m only a tentacle worries him
    });
    report("wolverine", hop);
    CHECK_TRUE(hop.visits.count(retail_hash("dodge_jump")) == 1 && hop.launches >= 1);

    const auto venom_profile = load(root, "S08_GAMEPLAY_PACK", "VENOM");
    CHECK_TRUE(venom_profile != nullptr);
    ai::EnemyBrain venom(venom_profile);
    CHECK_TRUE(venom.set_graph(retail_hash("venom_s01_p2")));
    const auto far = boss_fight(venom, 8.0f, [](auto& in, float) { in.target = {0, 0, in.position[2] + 20.0f}; });
    report("venom_s08", far);
    CHECK_TRUE(far.visits.count(retail_hash("jump_attack")) == 1);
    ai::EnemyBrain close(venom_profile);
    CHECK_TRUE(close.set_graph(retail_hash("venom_s01_p2")));
    const auto near = boss_fight(close, 15.0f, [](auto& in, float) { in.target = {0, 0, 6.0f}; });
    report("venom_s08_near", near);
    CHECK_TRUE(near.blows > 0 && near.launches == 0);
    // S08's never falls to a third blow (0x6FB160).
    openusm::world::combo::RetailRand draw{};
    openusm::world::combo::ComboMove third;
    third.category_hash = retail_hash("Punch3");
    CHECK_TRUE(!close.falls_to_blow(third, draw));
}

// 0x71E980: no blow hurts the Shocker of S02 but his own gauntlets, which he
// fires to get out of a web, whole or caught in the middle of an attack.
OPENUSM_TEST(BossGraphCorpus, shocker_is_only_hurt_by_his_own_shock) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the boss graphs");
    const auto profile = load(root, "S02_SHOCKER_PACK", "SHOCKER_S02");
    CHECK_TRUE(profile != nullptr);
    ai::EnemyBrain brain(profile);
    CHECK_TRUE(brain.set_graph(retail_hash("shocker")));
    openusm::world::combo::RetailRand rand{};
    openusm::world::combo::ComboMove punch, web;
    web.move_class = 4;
    const auto rolls = [](const auto& a) {
        return a && a->damage == 0.0f && (a->category == retail_hash("Dodge_Lt") || a->category == retail_hash("Dodge_Rt"));
    };
    const auto shocks = [](const auto& a) { return a && a->damage == 50.0f && a->category == retail_hash("Shock_Himself"); };
    CHECK_TRUE(rolls(brain.answers_blow(punch, true, true, rand)));
    CHECK_TRUE(shocks(brain.answers_blow(web, true, true, rand)));
    CHECK_TRUE(rolls(brain.answers_blow(web, false, true, rand)));
    // His first attack opens him to the web once.
    static_cast<void>(boss_fight(brain, 0.5f, [](auto& in, float) { in.target = {0, 0, 10.0f}; }));
    CHECK_TRUE(brain.shocker().exposed);
    CHECK_TRUE(shocks(brain.answers_blow(web, false, true, rand)));
    CHECK_TRUE(rolls(brain.answers_blow(web, false, true, rand)));
}

OPENUSM_TEST(BossGraphCorpus, venom_answers_the_third_blow_with_his_claw) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the boss graphs");
    const auto profile = load(root, "S01_GAMEPLAY_PACK", "venom_s01");
    CHECK_TRUE(profile != nullptr);
    // The first chain he picks and when: 0.5 s of time_to_attack by himself.
    const auto fight = [&](const char* blow) {
        ai::EnemyBrain brain(profile);
        CHECK_TRUE(brain.set_graph(retail_hash("venom_s01_p2")));
        openusm::world::combo::ComboMove move;
        move.category_hash = retail_hash(blow);
        openusm::world::combo::RetailRand draw{};
        std::vector<std::string> falls;
        const auto run = boss_fight(brain, 0.4f, [&](auto& in, float t) {
            in.target = {0, 0, 3.0f};
            if (t > 0.1f && t < 0.12f)
                if (const auto fall = brain.falls_to_blow(move, draw)) falls.push_back(*fall == retail_hash("KnockDownSmall") ? "down" : "?");
        });
        return std::pair{falls, run.visits.count(retail_hash("attack_target"))};
    };
    const auto second = fight("Punch2"), third = fight("Kick3");
    CHECK_TRUE(second.first.empty() && second.second == 0);
    CHECK_TRUE(third.first == std::vector<std::string>{"down"} && third.second == 1);
}

OPENUSM_TEST(BossGraphCorpus, carnage_dodges_a_blow_he_may_dodge) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the boss graphs");
    const auto profile = load(root, "PK_V12_VENVSCAR", "CARNAGE");
    CHECK_TRUE(profile != nullptr);
    const auto fight = [&](std::int32_t blow, const char* phase) {
        ai::EnemyBrain brain(profile);
        CHECK_TRUE(brain.set_graph(retail_hash(phase)));
        return boss_fight(brain, 30.0f, [=](auto& in, float t) {
            in.target = {0, 0, 4.0f};
            in.target_attacks = t > 1.0f;
            in.target_attack_class = blow;
        });
    };
    const auto dodge = retail_hash("Dodge");
    // Phase 2: dodge_odd_tentacle 1, claw and grab 0.
    CHECK_TRUE(fight(1, "carnage_v12_phase_2").visits.count(dodge) == 1);
    CHECK_TRUE(fight(0, "carnage_v12_phase_2").visits.count(dodge) == 0);
    CHECK_TRUE(fight(0xC, "carnage_v12_phase_2").visits.count(dodge) == 0);
    // Phase 1 sets every odd to 0.
    CHECK_TRUE(fight(1, "carnage_v12_phase_1").visits.count(dodge) == 0);
}

OPENUSM_TEST(BossGraphCorpus, goblin_runs_the_phases_of_s07) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the boss graphs");
    const auto profile = load(root, "PK_S07_GG_VS_SPIDEY", "GREEN_GOBLIN");
    CHECK_TRUE(profile != nullptr);
    const auto fight = [&](const char* phase, float seconds, auto steer) {
        ai::EnemyBrain brain(profile);
        CHECK_TRUE(brain.set_graph(retail_hash(phase)));
        auto run = boss_fight(brain, seconds, steer);
        std::printf("BOSS_GRAPH %s blows=%d shots=%d launches=%d hits=%d highest=%.2f\n", phase, run.blows, run.shots, run.launches,
                    run.jump_hits, static_cast<double>(run.highest));
        for (const auto& [state, count] : run.visits)
            for (const auto& g : profile->graphs)
                if (g.name == retail_hash(phase))
                    if (const auto* s = g.find(state)) std::printf("  type %X %08X x%d\n", s->type, state, count);
        return run;
    };
    const auto at = [](float metres) {
        return [metres](auto& in, float) { in.target = {in.position[0], 0, in.position[2] + metres}; };
    };
    // Phase 1 beside the rescue: fireballs in pairs from afar, a punch within 4 m.
    const auto tam = fight("gg_phase_1_tam", 40.0f, at(20.0f));
    CHECK_TRUE(tam.shots >= 4 && tam.blows == 0);
    CHECK_TRUE(tam.visits.count(retail_hash("taunt_1")) == 1);
    CHECK_TRUE(fight("gg_phase_1_tam", 20.0f, at(1.5f)).blows > 0);
    // Phase 2: a leap every five seconds at most, fireballs between them and
    // the double one after three single ones.
    const auto second = fight("gg_phase_2", 60.0f, at(20.0f));
    CHECK_TRUE(second.visits.count(retail_hash("jump_attack")) == 1 && second.launches >= 2);
    CHECK_TRUE(second.visits.count(retail_hash("fireball_attack_2")) == 1);
    CHECK_TRUE(second.visits.count(retail_hash("vulnerable")) == 0);
    CHECK_TRUE(second.highest > 5.0f && second.highest < 8.0f);
    CHECK_TRUE(fight("gg_phase_2", 20.0f, at(1.5f)).blows > 0);
    // Phase 3: fireballs, then fire jumps and the big one.
    const auto third = fight("gg_phase_3", 60.0f, at(12.0f));
    CHECK_TRUE(third.visits.count(retail_hash("fire_jump_attack")) == 1);
    CHECK_TRUE(third.visits.count(retail_hash("super_fire_jump_attack")) == 1);
    CHECK_TRUE(third.visits.count(retail_hash("fire_jump_pound")) == 1);
    CHECK_TRUE(third.shots > 0);
}

OPENUSM_TEST(BossGraph, sable_counts_the_blows_and_keeps_to_the_bridge) {
    combo::RetailRand rand{1};
    ai::SableInode sable;
    ai::BossSenses in;
    in.dt = 1.0f / 60.0f;
    in.target_alive = true;
    in.self = {-300, 10, -167};
    in.target = {-300, 10, -164};
    sable.tick(in);
    CHECK_TRUE(!sable.blow(1, 0, rand) && !sable.blow(2, 0, rand));
    CHECK_FALSE(sable.filled);
    CHECK_TRUE(sable.blow(3, 0, rand) == std::optional(retail_hash("Block")));  // the third is stopped
    CHECK_TRUE(sable.filled && sable.countered);  // SABLE_BLOCKS and SABLE_RETALIATES, both with this one
    CHECK_TRUE(sable.retaliates > 0.0f);
    CHECK_TRUE(sable.telegraphs(0.1f) && !sable.telegraphs(1.0f) && sable.telegraphs(0.6f));  // N31: every 1.5 s
    for (int i = 0; i < 60; ++i) sable.tick(in);
    CHECK_TRUE(sable.idle_check(in, rand) == std::optional<int>(ai::code::kMelee7));
    CHECK_EQ(sable.blows, 0);
    CHECK_TRUE(sable.answering && !sable.blow(4, 0, rand) && !sable.blow(retail_hash("Grab1"), 0, rand));
    sable.answering = false;
    CHECK_TRUE(sable.blow(retail_hash("Grab1"), 0, rand) == std::optional(retail_hash("DodgeRight_Category")));
    // Struck from a jump, or in V09, she rolls instead of stopping the blow.
    for (const bool in_v09 : {false, true}) {
        std::map<std::uint32_t, int> ways;
        for (int i = 0; i < 2000; ++i) {
            ai::SableInode her;
            in.target_airborne = !in_v09;
            her.tick(in);
            her.rolls = in_v09;
            static_cast<void>(her.blow(1, 0, rand));
            static_cast<void>(her.blow(2, 0, rand));
            const auto way = her.blow(i < 1000 ? 3 : retail_hash("Tentacle_2"), 0, rand);
            CHECK_TRUE(way && her.countered && her.retaliates > 0);
            ++ways[way.value_or(0)];
        }
        CHECK_EQ(ways.size(), std::size_t{3});
        const int left = ways[retail_hash("DodgeRollLeft_Category")], right = ways[retail_hash("DodgeRollRight_Category")];
        const int back = ways[retail_hash("DodgeFlipBack_Category")];
        CHECK_TRUE(left > 820 && left < 980 && right > 820 && right < 980 && back > 150 && back < 250);
    }
    // V09's numbers: out of the first two of the fight, takes one, out of the
    // next (half of the times flipping back) and answers the third.
    int flips = 0;
    for (int i = 0; i < 1000; ++i) {
        ai::SableInode her;
        her.count_block = 2;
        her.count_max = 40;
        her.first_blows = 2;
        her.rolls = true;
        CHECK_TRUE(her.blow(1, 0, rand) && !her.countered && her.blow(2, 0, rand) && !her.countered);
        CHECK_TRUE(her.blows == 0 && her.retaliates <= 0);
        CHECK_TRUE(!her.blow(3, 0, rand) && !her.filled);
        const auto way = her.blow(4, 0, rand);
        CHECK_TRUE(way && her.filled && !her.countered && her.retaliates <= 0);
        flips += way == std::optional(retail_hash("DodgeFlipBack_Category"));
        CHECK_TRUE(her.blow(5, 0, rand) && her.countered && her.retaliates > 0);
    }
    CHECK_TRUE(flips > 430 && flips < 570);
    in.target_airborne = in.target_swinging = true;  // on his web he is in another mode
    ai::SableInode below;
    below.tick(in);
    CHECK_TRUE(!below.blow(1, 0, rand) && !below.blow(2, 0, rand) && below.blow(3, 0, rand) == std::optional(retail_hash("Block")));
    in.target_airborne = in.target_swinging = false;
    // The lanes: the outer one is left through the nearest gap, then across.
    CHECK_TRUE((ai::SableInode::lane_change({-290, 10, -158.5f}, 0, 2) == ai::Vec3{-302, 10, -158.5f}));
    CHECK_TRUE((ai::SableInode::lane_change({-301, 10, -158.5f}, 0, 2) == ai::Vec3{-302, 10, -167}));
    CHECK_TRUE((ai::SableInode::lane_change({-301, 10, -167}, 1, 2) == ai::Vec3{-301, 10, -180.5f}));
}

OPENUSM_TEST(BossGraphCorpus, sable_fights_on_the_bridge) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the boss graphs");
    const auto profile = load(root, "CH_VWR_SABLE", "SILVER_SABLE");
    CHECK_TRUE(profile != nullptr);
    CHECK_TRUE(profile->als->base.has_value());
    for (const char* way : {"Block", "DodgeRight_Category", "DodgeRollLeft_Category", "DodgeRollRight_Category", "DodgeFlipBack_Category"}) {
        const auto& all = profile->als->base->categories;
        const bool has = std::any_of(all.begin(), all.end(), [way](const auto& c) { return c.id == retail_hash(way); });
        std::printf("BOSS_SABLE category %s=%d\n", way, has);
        CHECK_TRUE(has);
    }
    const auto fight = [&](const char* name, float metres) {
        ai::EnemyBrain brain(profile);
        CHECK_TRUE(brain.set_graph(retail_hash("silver_sable_s10")));
        auto run = boss_fight(brain, 40.0f, [metres](auto& in, float t) {
            if (t == 0.0f) in.position = {-350, 0, -167};
            in.target = {in.position[0] + metres, 0, in.position[2]};
        });
        std::printf("BOSS_SABLE %s blows=%d shots=%d launches=%d hits=%d highest=%.2f\n", name, run.blows, run.shots, run.launches,
                    run.jump_hits, static_cast<double>(run.highest));
        for (const auto& [state, count] : run.visits) std::printf("  %08X x%d\n", state, count);
        return run;
    };
    const auto close = fight("close", 1.2f);
    CHECK_TRUE(close.blows > 5);
    const auto kick = fight("kick", 5.0f);
    CHECK_TRUE(kick.launches > 0 && kick.visits.count(retail_hash("melee_attack_5")) == 1);
    const auto far_away = fight("far", 12.0f);
    CHECK_TRUE(far_away.shots > 0 && far_away.launches > 0);
}

OPENUSM_TEST(BossGraph, electro_keeps_his_places_in_the_air) {
    CHECK_TRUE(std::abs(ai::root_ramp(0.0f, 20.0f, 20.0f, 0.0f, 3.0f) - (3.0f)) < 1e-4f);
    CHECK_TRUE(std::abs(ai::root_ramp(50.0f, 20.0f, 20.0f, 0.0f, 3.0f) - (20.0f)) < 1e-4f);
    CHECK_TRUE(std::abs(ai::root_ramp(9.75f, 3.0f, 3.0f, 30.0f, 30.0f) - (16.5f)) < 1e-3f);
    ai::ElectroInode suited;
    suited.suited = true;
    ai::BossSenses s;
    s.dt = 0.1f;
    s.target_alive = true;
    s.target = {0, 0, 50};
    suited.tick(s);  // he guards the place he starts from
    auto o = suited.order(s);
    CHECK_TRUE(o.fly && o.go.has_value());
    CHECK_TRUE(std::abs((*o.go)[2] - (40.0f)) < 1e-3f);  // 10 m before the hero with all his health
    CHECK_TRUE(std::abs((*o.go)[1] - (1.0f)) < 1e-3f);
    s.health_ratio = 0.0f;
    CHECK_TRUE(std::abs((*suited.order(s).go)[2] - (50.0f - 32.5f)) < 1e-3f);
    // 0x70B280: only without the suit, once a second.
    suited.shock = 10.0f;
    CHECK_EQ(suited.shocks_attacker(), 0.0f);
    ai::ElectroInode bare;
    bare.shock = 10.0f;
    CHECK_EQ(bare.shocks_attacker(), 10.0f);
    CHECK_EQ(bare.shocks_attacker(), 0.0f);
    s = {};
    s.dt = 0.05f;
    s.target_alive = true;
    s.target = {0, 0, 20};
    bare.tick(s);
    o = bare.order(s);
    CHECK_TRUE(std::abs((*o.go)[2] - 10.0f) < 1e-3f);  // dist_target_desire 10, 3 m to a side
    CHECK_TRUE(std::abs(std::abs((*o.go)[0]) - 3.0f) < 1e-3f);
    CHECK_TRUE(std::abs((*o.go)[1] - 4.0f) < 1e-3f);   // min_fly_above
}

OPENUSM_TEST(BossGraphCorpus, electro_fights_from_the_air) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the boss graphs");
    const auto fight = [&](const char* pack, const char* actor, const char* graph, float metres, bool hurts) {
        const auto profile = load(root, pack, actor);
        CHECK_TRUE(profile != nullptr);
        ai::EnemyBrain brain(profile);
        CHECK_TRUE(brain.set_graph(retail_hash(graph)));
        float top = 0.0f, least = 1e9f;
        auto run = boss_fight(brain, 30.0f, [&](auto& in, float t) {
            in.target = {0, 0, metres};
            in.altitude = in.position[1];
            in.health_ratio = hurts ? 1.0f - 0.02f * std::floor(t / 0.6f) : 1.0f;
            top = std::max(top, in.position[1]);
            if (t > 10.0f) least = std::min(least, std::hypot(in.position[0], in.position[2] - metres));
        });
        CHECK_TRUE(brain.flying());
        std::printf("BOSS_ELECTRO %s hurts=%d shots=%d blows=%d top=%.2f nearest=%.2f\n", graph, hurts, run.shots, run.blows,
                    static_cast<double>(top), static_cast<double>(least));
        for (const auto& [state, count] : run.visits) std::printf("  %08X x%d\n", state, count);
        CHECK_TRUE(run.shots > 5 && top < 10.0f && least > 6.0f);
        return run;
    };
    const auto suited = fight("ELECTRO_SUIT_PACK", "ELECTRO_SUIT", "electro_protect_spidey", 30.0f, false);
    CHECK_TRUE(suited.visits.count(retail_hash("use_weapon")) == 1);
    const auto bare = fight("ELECTRO_NOSUIT_PACK", "ELECTRO_NOSUIT", "electro_unsuited", 30.0f, false);
    CHECK_TRUE(bare.visits.count(retail_hash("fly_continuous_bolt_attack")) == 0);
    // Struck five times since his last answer, he answers with the continuous bolt.
    const auto angry = fight("ELECTRO_NOSUIT_PACK", "ELECTRO_NOSUIT", "electro_unsuited", 30.0f, true);
    CHECK_TRUE(angry.visits.count(retail_hash("fly_continuous_bolt_attack")) == 1);
    CHECK_TRUE(angry.visits.count(retail_hash("do_chargeup")) == 1 && angry.visits.count(retail_hash("attack_target")) == 1);
}

// V08: the hero leaves them alone, so he goes for Spider-Man, and comes back
// when the hero does. Without the suit he travels by the lamp posts.
OPENUSM_TEST(BossGraphCorpus, electro_goes_for_spider_man) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the boss graphs");
    const std::vector<ai::ElectroPost> posts{{{0, 6, 6}, true}, {{0, 6, 58}, true}, {{30, 6, 58}, true}};
    const auto fight = [&](const char* pack, const char* actor, const char* graph) {
        const auto profile = load(root, pack, actor);
        CHECK_TRUE(profile != nullptr);
        std::printf("ELECTRO_AWAY %s spidey=%.1f electro=%.1f calm=%.1f unhurt=%.1f teleport=%.1f..%.1f post=%.1f\n", graph,
                    static_cast<double>(profile->number("dist_electro_to_spidey_to_chg_tgt_spidey", -1)),
                    static_cast<double>(profile->number("dist_electro_to_spidey_to_chg_tgt_electro", -1)),
                    static_cast<double>(profile->number("timer_non_aggression_to_chg_tgt_spidey", -1)),
                    static_cast<double>(profile->number("timer_non_damage_to_chg_tgt_spidey", -1)),
                    static_cast<double>(profile->number("dist_teleport_attack_min", -1)),
                    static_cast<double>(profile->number("dist_teleport_attack_max", -1)),
                    static_cast<double>(profile->number("desire_dist_tgt_to_post", -1)));
        ai::EnemyBrain brain(profile);
        CHECK_TRUE(brain.set_graph(retail_hash(graph)));
        float with_ally = 0.0f, closest = 1e9f, after = 0.0f;
        const ai::Vec3 ally{0, 0, 0};
        auto run = boss_fight(brain, 50.0f, [&](auto& in, float t) {
            in.posts = &posts;
            in.charge = ally;
            in.hero = t < 30.0f ? ai::Vec3{0, 0, 60} : ai::Vec3{0, 0, 3};
            const bool away = brain.electro().at_ally;
            in.target = away ? ally : in.hero;
            in.altitude = in.position[1];
            if (away) (t < 30.0f ? with_ally : after) += in.dt;
            if (away) closest = std::min(closest, std::hypot(in.position[0], in.position[1], in.position[2]));
        });
        std::printf("  away=%.1f after=%.1f closest=%.2f places=%d\n", static_cast<double>(with_ally), static_cast<double>(after),
                    static_cast<double>(closest), run.places);
        for (const auto& [state, count] : run.visits) std::printf("  %08X x%d\n", state, count);
        CHECK_TRUE(with_ally > 5.0f && after < 3.0f && closest < 3.0f);
        CHECK_TRUE(run.visits.count(retail_hash("exec_attack")) == 1);
        return run;
    };
    static_cast<void>(fight("ELECTRO_SUIT_PACK", "ELECTRO_SUIT", "electro_protect_spidey"));
    static_cast<void>(fight("ELECTRO_NOSUIT_PACK", "ELECTRO_NOSUIT", "electro_unsuited"));
    // 0x7099E0: a target over dist_teleport_attack_min away, by the posts.
    const auto profile = load(root, "ELECTRO_NOSUIT_PACK", "ELECTRO_NOSUIT");
    ai::EnemyBrain brain(profile);
    CHECK_TRUE(brain.set_graph(retail_hash("electro_unsuited")));
    const std::vector<ai::ElectroPost> street{{{0, 6, 6}, true}, {{0, 6, 190}, true}};
    auto run = boss_fight(brain, 12.0f, [&](auto& in, float t) {
        if (t == 0.0f) in.position = {0, 5, 0};
        in.posts = &street;
        in.target = {0, 0, 200};
        in.altitude = in.position[1];
    });
    for (const auto& [state, count] : run.visits) std::printf("  %08X x%d\n", state, count);
    CHECK_TRUE(run.visits.count(retail_hash("fly_teleport_to_tgt")) == 1 && run.visits.count(retail_hash("teleport_light_pole")) == 1);
    CHECK_TRUE(run.places >= 2);
    // Low, he drinks from the nearest lit sign and comes at the hero out of the lamp posts.
    ai::EnemyBrain low(profile);
    CHECK_TRUE(low.set_graph(retail_hash("electro_unsuited")));
    std::vector<ai::ElectroSign> signs{{{40, 15, 20}, {1, 0, 0}, false}, {{-15, 12, 10}, {1, 0, 0}, true}};
    CHECK_TRUE(profile->number("drain_trigger", 0) > 1.0f);
    float health = profile->number("drain_trigger", 0) - 1.0f;
    const auto drunk = boss_fight(low, 40.0f, [&](auto& in, float) {
        in.posts = &posts;
        in.signs = &signs;
        in.target = {0, 0, 40};
        in.altitude = in.position[1];
        low.electro().health = health;
        if (low.electro().drained) signs[1].lit = false;
        if (low.electro().sign == 1 && !low.electro().drained && std::hypot(in.position[0] + 15.0f, in.position[2] - 10.0f) < 0.5f) health += 75.0f * in.dt;
    });
    std::printf("ELECTRO_SIGN trigger=%.0f healed=%.1f teleports=%d places=%d\n", static_cast<double>(profile->number("drain_trigger", 0)),
                static_cast<double>(drunk.healed), low.electro().teleports, drunk.places);
    for (const auto& [state, count] : drunk.visits) std::printf("  %08X x%d\n", state, count);
    CHECK_TRUE(drunk.healed > 10.0f && !signs[1].lit);
    CHECK_TRUE(drunk.visits.count(retail_hash("prepare_combo")) == 1 && drunk.visits.at(retail_hash("teleport_light_pole")) >= 3);
}

// V10, phases 4 and 5: the ring of the bomber and the four corners.
OPENUSM_TEST(BossGraph, the_beetle_rounds_the_pit_and_picks_the_far_corner) {
    ai::BeetleInode beetle;
    combo::RetailRand rand{5};
    ai::BossSenses in;
    in.dt = 1.0f / 60.0f;
    in.target_alive = true;
    const auto c = ai::BeetleInode::kCenter;
    in.self = {c[0], c[1], c[2] + 30.0f};
    in.forward = {1, 0, 0};
    in.target = {c[0] + 30.0f, c[1] - 19.0f, c[2]};
    beetle.path_start(in);
    CHECK_EQ(beetle.node, 0);
    CHECK_EQ(beetle.way, 1);  // the hero stands on the +X side
    int nodes = 0;
    bool middle = false, done = false;
    for (int frame = 0; frame < 60 * 60 && !done; ++frame) {
        const auto before = beetle.node;
        const auto order = beetle.path(in, rand);
        CHECK_TRUE(order.fly && order.go && order.speed >= 10.0f && order.speed <= 30.0f);
        CHECK_TRUE(std::abs((*order.go)[0] - c[0]) <= 38.8f && std::abs((*order.go)[2] - c[2]) <= 38.8f);
        const float x = (*order.go)[0] - in.self[0], y = (*order.go)[1] - in.self[1], z = (*order.go)[2] - in.self[2];
        const float d = std::max(1e-3f, std::hypot(std::hypot(x, y), z)), step = std::min(d, order.speed * in.dt);
        in.velocity = {x / d * order.speed, y / d * order.speed, z / d * order.speed};
        in.self = {in.self[0] + x / d * step, in.self[1] + y / d * step, in.self[2] + z / d * step};
        if (const float flat = std::hypot(x, z); flat > 1e-3f) in.forward = {x / flat, 0, z / flat};
        done = beetle.path_done(in);
        nodes += beetle.node != before;
        middle |= beetle.node == -1;
    }
    CHECK_TRUE(done && middle && nodes >= 3 && nodes <= 9);  // at most seven nodes, then over the middle

    // The hero hangs by corner 0: the best one is the one across.
    in.self = {c[0], c[1], c[2]};
    in.forward = {-0.7071f, 0, -0.7071f};
    in.target = ai::BeetleInode::corner_point(0);
    in.target_velocity = {};
    beetle.corner_tick(in, rand);
    CHECK_EQ(beetle.best_corner, 2);
    beetle.corner_start();
    CHECK_EQ(beetle.corner, 2);
    in.self = ai::BeetleInode::corner_point(2);
    CHECK_EQ(beetle.corner_check(in), ai::code::kRanged1);
    in.target = {in.self[0] + 10.0f, in.self[1] - 9.0f, in.self[2]};
    for (int frame = 0; frame < 6 * 60; ++frame) beetle.corner_tick(in, rand);
    CHECK_TRUE(beetle.best_corner != 2);
    CHECK_EQ(beetle.corner_check(in), ai::code::kSuccess);  // the hero has come near: off he goes
    in.target_alive = false;
    CHECK_EQ(beetle.corner_check(in), ai::code::kFailure);
}

// V10: a hero high over the pit does not draw him out of the hall.
OPENUSM_TEST(BossGraph, the_beetle_never_leaves_the_hall) {
    using Beetle = ai::BeetleInode;
    const auto c = Beetle::kCenter;
    const auto within = [&](const ai::BossOrder& o, float x, float y) {
        return o.go && std::abs((*o.go)[0] - c[0]) <= x + 0.01f && std::abs((*o.go)[1] - c[1]) <= y + 0.01f &&
               std::abs((*o.go)[2] - c[2]) <= x + 0.01f;
    };
    Beetle beetle;
    combo::RetailRand rand{3};
    ai::BossSenses in;
    in.dt = 1.0f / 60.0f;
    in.target_alive = true;
    in.self = {c[0] - 40.0f, c[1] + 40.0f, c[2]};
    in.forward = {-1, 0, 0};
    in.target = {c[0] - 48.0f, c[1] + 65.0f, c[2] - 46.0f};
    in.target_ground = in.target[1];
    beetle.behind_start(in);
    beetle.turn_start(rand);
    CHECK_TRUE(within(beetle.behind(in), 38.7f, 15.75f));
    CHECK_TRUE(within(beetle.overhead(in), 27.95f, 15.75f));
    CHECK_TRUE(within(beetle.escape(in), 38.7f, 28.0f));
    CHECK_TRUE(within(beetle.turn_back(in), 38.7f, 35.0f));
    CHECK_TRUE(within(beetle.charge(in), 43.0f, 35.0f));
    beetle.caged = true;  // his last phase: the cage
    CHECK_TRUE(within(beetle.escape(in), 18.9f, 13.6f));
    CHECK_TRUE(within(beetle.turn_back(in), 18.9f, 17.0f));
    CHECK_TRUE(within(beetle.charge(in), 21.0f, 17.0f));
    const auto free = Beetle::in_cage({c[0] + 3.0f, c[1] - 4.0f, c[2] + 5.0f}, {1, 1, 1});
    CHECK_TRUE(std::abs(free[0] - c[0] - 3.0f) < 0.001f && std::abs(free[1] - c[1] + 4.0f) < 0.001f);
}

OPENUSM_TEST(BossGraphCorpus, beetle_flies_over_the_pit) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the boss graphs");
    const auto profile = load(root, "PK_V10_BEETLE", "beetle");
    CHECK_TRUE(profile != nullptr);
    const auto fight = [&](const char* graph, float loss) {
        ai::EnemyBrain brain(profile);
        combat::TokenManager tokens;
        float struck = 0.0f;
        CHECK_TRUE(brain.set_graph(retail_hash(graph)));
        float top = -1e9f, low = 1e9f;
        bool placed = false;
        auto run = boss_fight(brain, 60.0f, [&](auto& in, float t) {
            if (!std::exchange(placed, true)) in.position = {477.5f, -98.0f, -1368.0f};
            in.target = {477.5f + 8.0f * std::sin(t * 0.5f), -101.0f, -1388.0f + 8.0f * std::cos(t * 0.5f)};
            in.target_velocity = {4.0f * std::cos(t * 0.5f), 0, -4.0f * std::sin(t * 0.5f)};
            in.target_forward = {std::cos(t * 0.5f), 0, -std::sin(t * 0.5f)};
            in.target_ground = -101.0f;
            in.line_of_sight = true;
            in.health_ratio = std::max(0.05f, 1.0f - loss * t);
            if (loss > 0.0f && t - struck > 5.0f) {
                struck = t;
                brain.interrupt(in.self, tokens);  // a blow every five seconds
            }
            top = std::max(top, in.position[1]);
            low = std::min(low, in.position[1]);
        });
        std::printf("BOSS_BEETLE %s shots=%d blows=%d passes=%d height=%.1f..%.1f flying=%d\n", graph, run.shots, run.blows,
                    run.jump_hits, static_cast<double>(low + 101.0f), static_cast<double>(top + 101.0f), brain.flying());
        for (const auto& [state, count] : run.visits) std::printf("  %08X x%d\n", state, count);
        CHECK_TRUE(brain.flying() && low > -103.0f && top < -80.0f);
        return run;
    };
    const auto calm = fight("beetle_v10_phase_3", 0.0f);
    for (const char* state : {"go_behind", "go_behind_exit", "Stop", "exec_GMLG"}) CHECK_TRUE(calm.visits.count(retail_hash(state)) == 1);
    CHECK_TRUE(calm.shots > 0 && calm.visits.count(retail_hash("Retaliation_hit_and_run")) == 0);
    const auto hurt = fight("beetle_v10_phase_3", 0.01f);
    for (const char* state : {"Retaliation_Shockwave", "Retaliation_hit_and_run", "charge", "clear_retaliation_1"})
        CHECK_TRUE(hurt.visits.count(retail_hash(state)) == 1);
    CHECK_TRUE(hurt.jump_hits > 0);
    // Round the pit twelve seconds at a time, with a bomb now and then.
    const auto bomber = fight("beetle_v10_phase_4", 0.0f);
    for (const char* state : {"bomber_mode", "launch_bomber_attack", "follow_path", "goto_center", "Program_Wall"})
        CHECK_TRUE(bomber.visits.count(retail_hash(state)) == 1);
    CHECK_TRUE(bomber.shots >= 5);
    // From the corners: there, and fire until the hero comes near.
    const auto corners = fight("beetle_v10_phase_5", 0.0f);
    for (const char* state : {"goto_corner", "stay_in_corner", "laser_sweep"}) CHECK_TRUE(corners.visits.count(retail_hash(state)) == 1);
    // The sweep is a beam, not a shot: its own layer, 0x717940.
    for (const char* state : {"think", "prep_program_sweep", "prep_sweep"}) CHECK_TRUE(corners.visits.count(retail_hash(state)) == 1);
    const auto last = fight("beetle_v10_phase_6", 0.01f);
    CHECK_TRUE(last.visits.count(retail_hash("goto_center")) == 1 && last.visits.count(retail_hash("charge")) == 1);
}

OPENUSM_TEST(BossGraph, carnage_flies_on_with_his_kick_until_past_the_point) {
    const auto way = ai::CarnageInode::kick_way({0, 0, 0}, {0, 0, 10}, {0, 0, 4});
    CHECK_TRUE(way.has_value());
    CHECK_TRUE(way && std::abs((*way)[2] - 1.0f) < 1e-4f);
    CHECK_TRUE(!ai::CarnageInode::kick_way({0, 0, 0}, {0, 0, 10}, {0, 0, 12}));  // past it: speed 0
    CHECK_TRUE(!ai::CarnageInode::kick_way({0, 0, 0}, {0, 0, 10}, {0, 0, 10}));
}

OPENUSM_TEST(BossGraph, carnage_rises_as_he_zips) {
    const ai::CarnageInode::ZipArc at_him;
    float height = 0.0f;
    for (int i = 0; i < 30; ++i) height += at_him.gain(static_cast<float>(i) / 60.0f, static_cast<float>(i + 1) / 60.0f);
    CHECK_TRUE(std::abs(height - 1.5f) < 1e-3f);
    CHECK_TRUE(std::abs(at_him.gain(0.0f, 0.0625f) - 0.75f) < 1e-3f);  // half of it in a quarter of the time
    CHECK_TRUE(at_him.gain(0.25f, 1.0f) == 0.0f);
    const auto near_by = ai::CarnageInode::zip_arc(6.0f), across = ai::CarnageInode::zip_arc(30.0f);
    CHECK_TRUE(std::abs(near_by.rise - 0.6f) < 1e-4f && std::abs(near_by.time - 0.1f) < 1e-4f);
    CHECK_TRUE(across.rise == 1.5f && std::abs(across.time - 0.5f) < 1e-4f);
}

OPENUSM_TEST(MoveScript, the_signals_of_the_moves_the_missions_listen_to) {
    using openusm::world::move_signal;
    const auto* pound = move_signal("gg_super_fire_jump_pound");
    CHECK_TRUE(pound && pound->from_actor);
    CHECK_TRUE(std::string_view(pound ? pound->signal : "") == "_green_goblin::GOBLIN_TIRED");
    const auto* tie = move_signal("web_tie");
    CHECK_TRUE(tie != nullptr && !tie->from_actor);
    CHECK_TRUE(!move_signal("laser_fired") && !move_signal(""));
    CHECK_TRUE(!move_signal(openusm::world::kProgramWallScript));
}

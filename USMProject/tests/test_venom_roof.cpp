// S13's Venom, world/venom_roof: whom he goes for, the helicopter, the platform.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <memory>
#include <string>

#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/pcanim.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "test_harness.h"
#include "world/enemy_ai.h"
#include "world/venom_roof.h"

namespace {
using namespace openusm;
using namespace openusm::world;
using Platform = ai::VenomRoof::Platform;

ai::VenomRoof roof_of_s13() {
    ai::VenomRoof roof;
    roof.dealt = 5;
    roof.received = 15;
    roof.engage_delay = 2;
    roof.copter_delay = 20;
    roof.prop_delay = 15;
    roof.reset();
    return roof;
}
ai::RoofSenses senses() {
    ai::RoofSenses in;
    in.health = 600;
    in.hero_health = 100;
    in.hero = {0, 0, 5};
    return in;
}
}  // namespace

OPENUSM_TEST(VenomRoof, leaves_for_the_helicopter_by_phase) {
    auto roof = roof_of_s13();
    auto in = senses();
    CHECK_TRUE(!roof.wants_copter(in, {0, 0, 0}, 1));
    in.hero = {0, 0, 26};
    for (int i = 0; i < 25; ++i) roof.tick(in, {0, 0, 0}, 0.1f);
    CHECK_TRUE(roof.wants_copter(in, {0, 0, 0}, 1));  // two seconds beyond 25 m
    in = senses();
    in.hero_on_platform = true;
    CHECK_TRUE(roof_of_s13().wants_copter(in, {0, 0, 0}, 1));
    in = senses();
    CHECK_TRUE(!roof_of_s13().wants_copter(in, {0, 0, 0}, 2) && roof_of_s13().wants_copter(in, {0, 0, 0}, 3));
    in.hero = {0, 0, 31};
    CHECK_TRUE(roof_of_s13().wants_copter(in, {0, 0, 0}, 2));
    // After a trip he counts what the hero loses from then on.
    roof = roof_of_s13();
    in = senses();
    roof.safety_exit(in);
    in.hero_health = 96;
    CHECK_TRUE(!roof.wants_copter(in, {0, 0, 0}, 1));
    in.hero_health = 95;
    CHECK_TRUE(roof.wants_copter(in, {0, 0, 0}, 1));
    // A grab that hurt sends him there in the second phase.
    roof = roof_of_s13();
    in = senses();
    roof.grab(in);
    in.hero_health = 80;
    roof.idle_enter(in);
    CHECK_TRUE(roof.wants_copter(in, {0, 0, 0}, 2));
}

OPENUSM_TEST(VenomRoof, claws_until_he_is_hurt) {
    auto roof = roof_of_s13();
    auto in = senses();
    in.copter = {10, 5, 20};
    const auto at = ai::VenomRoof::copter_place(in, {0, 3, 0});
    CHECK_TRUE(at[0] == 12.5f && at[1] == 3.0f && at[2] == 13.5f);
    roof.leave_for_copter(in);
    in.health = 586;
    CHECK_TRUE(!roof.driven_off(in, 1) && roof.driven_off(in, 2));
    in.health = 585;
    CHECK_TRUE(roof.driven_off(in, 1));
}

OPENUSM_TEST(VenomRoof, fights_on_the_platform) {
    auto roof = roof_of_s13();
    auto in = senses();
    in.self_on_platform = true;
    roof.platform_enter();
    CHECK_TRUE(roof.platform_check(in, {0, 0, 0}, 1, true) == Platform::kBack);
    CHECK_TRUE(roof.platform_check(in, {0, 0, 0}, 3, true) == Platform::kCopter);
    in.hero_on_platform = true;
    in.hero = {4, 0, 0};
    CHECK_TRUE(roof.platform_walks(in, {0, 0, 0}, 0.1f));
    CHECK_TRUE(roof.platform_check(in, {0, 0, 0}, 1, false) == Platform::kStay);
    CHECK_TRUE(roof.platform_check(in, {0, 0, 0}, 1, true) == Platform::kAttack);
    CHECK_EQ(std::string(roof.platform_chain(1)), std::string("PP_Combo"));
    CHECK_EQ(std::string(roof.platform_chain(1)), std::string("P2T_Combo"));
    CHECK_EQ(std::string(roof.platform_chain(3)), std::string("R_Combo"));
    CHECK_TRUE(roof.platform_check(in, {0, 0, 0}, 3, true) == Platform::kStay);  // the claws want him within 2 m
    in.hero = {-4, 0, 0};  // behind the helicopter: two seconds of patience
    for (int i = 0; i < 21; ++i) CHECK_TRUE(!roof.platform_walks(in, {0, 0, 0}, 0.1f));
    CHECK_TRUE(roof.platform_check(in, {0, 0, 0}, 1, true) == Platform::kCopter);
}

OPENUSM_TEST(VenomRoof, leaps_short_of_the_hero_and_only_inside) {
    const auto roof = roof_of_s13();
    auto in = senses();
    in.hero = {0, 0, 20};
    const auto at = roof.leap_point(in, {0, 0, 0}, 0);
    CHECK_TRUE(at && std::abs((*at)[2] - 18.25f) < 1e-3f);
    in.open = [](const std::array<float, 3>&) { return false; };
    CHECK_TRUE(!roof.leap_point(in, {0, 0, 0}, 0));
}

OPENUSM_TEST(VenomRoofCorpus, goes_for_the_helicopter_and_comes_back) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the boss graphs");
    const auto bytes = fs::read_file(std::string(root) + "/PK_S13_FINAL_BATTLE.PCPACK");
    CHECK_TRUE(static_cast<bool>(bytes));
    if (!bytes) return;
    const auto directory = format::parse_pcpack_directory(bytes->data(), bytes->size());
    auto loaded = ai::load_enemy_profile(bytes->data(), bytes->size(), *directory, retail_hash("VENOM"), 0);
    CHECK_TRUE(loaded.has_value());
    if (!loaded) return;
    std::map<std::uint32_t, float> durations;
    for (const auto& row : directory->tl_entries) {
        if (row.tl_type != 8 || !row.payload_size) continue;
        const auto view = format::pcpack_payload_view(bytes->data(), bytes->size(), row);
        if (!view) continue;
        const auto bank = format::parse_pcanim(view->data, view->size);
        if (!bank) continue;
        for (const auto& clip : bank->clips) durations[clip.name.hash] = clip.duration;
    }
    const auto length = [&](std::uint32_t anim) -> std::optional<float> {
        const auto found = durations.find(anim);
        return found == durations.end() ? std::nullopt : std::optional<float>(found->second);
    };
    for (const auto anim : ai::collect_chain_anims(*loaded, length)) {
        ai::MoveClip clip;
        clip.duration = *length(anim);
        clip.signals = {{retail_hash("ATTACK_BEGIN"), clip.duration * 0.3f},
                        {retail_hash("ATTACK"), clip.duration * 0.4f},
                        {retail_hash("ATTACK_END"), clip.duration * 0.5f}};
        loaded->clips.emplace(anim, clip);
    }
    ai::EnemyBrain brain(std::make_shared<ai::EnemyProfile>(std::move(*loaded)));
    CHECK_TRUE(brain.set_graph(retail_hash("venom_s13")));
    combat::TokenManager tokens;
    combo::RetailRand rand{5};
    ai::RoofSenses roof = senses();
    roof.root = 0.9f;
    const auto place = ai::VenomRoof::return_place(roof);
    roof.copter = {place[0], place[1], place[2] + 12};
    ai::BrainInput in;
    in.roof = &roof;
    in.dt = 1.0f / 60.0f;
    in.target_alive = in.alerted = true;
    in.position = {place[0] + 20, place[1], place[2]};
    std::map<std::uint32_t, int> visits;
    int claws = 0, hero_blows = 0;
    const auto run = [&](float seconds) {
        for (float t = 0; t < seconds; t += in.dt) {
            in.target = roof.hero;
            in.target_ground = roof.hero[1];
            in.health_ratio = roof.health / 600.0f;
            tokens.tick(in.dt);
            const auto out = brain.step(in, tokens, rand);
            for (const auto state : out.graph_states) ++visits[state];
            (out.at_copter ? claws : hero_blows) += static_cast<int>(out.strikes.size());
            // A stand-in body: the walk, and a leap that lands at once.
            if (out.launch) in.position = place;
            for (std::size_t i = 0; i < 3; i += 2) in.position[i] += out.displacement ? (*out.displacement)[i] : out.velocity[i] * in.dt;
        }
    };
    roof.hero = {place[0] + 60, place[1], place[2]};
    run(12);
    std::printf("ROOF claws=%d blows=%d jumps=%d copter=%d\n", claws, hero_blows, visits[retail_hash("jump_to_copter")],
                visits[retail_hash("combat_helicopter")]);
    CHECK_TRUE(visits[retail_hash("jump_to_copter")] == 1 && claws > 0 && visits[retail_hash("attack_helicopter")] > 0);
    // The hero comes and hurts him: he turns on him, on the platform.
    const int before = claws;
    roof.health -= 20;
    roof.hero = {in.position[0] + 3, place[1], in.position[2] + 2};
    roof.hero_on_platform = roof.self_on_platform = true;
    run(8);  // PP_Combo begins with a roar of two seconds
    std::printf("ROOF claws=%d blows=%d platform=%d\n", claws - before, hero_blows, visits[retail_hash("platform_combat")]);
    CHECK_TRUE(visits[retail_hash("platform_combat")] > 0 && hero_blows > 0);
    roof.hero_on_platform = roof.self_on_platform = false;
    run(6);
    CHECK_TRUE(visits[retail_hash("move_to_safety")] > 0);
}

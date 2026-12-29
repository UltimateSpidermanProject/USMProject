#include <cmath>
#include <vector>

#include "core/retail_string_hash.h"
#include "test_harness.h"
#include "world/object_throw.h"

namespace ot = openusm::world::object_throw;

OPENUSM_TEST(ObjectThrow, the_box_turns_with_the_car) {
    const auto* car = ot::find_kind("vehicles\\entities\\VCL_MODCAR");
    CHECK_TRUE(car != nullptr);
    if (!car) return;
    const ot::Vec3 at{100, 1, 50};
    // 7 m along its length, 5 m to its sides, from 1 m under to 2 m over.
    CHECK_TRUE(ot::in_reach(*car, at, 0.0f, {100, 1, 56.9f}));
    CHECK_TRUE(!ot::in_reach(*car, at, 0.0f, {106.9f, 1, 50}));
    CHECK_TRUE(ot::in_reach(*car, at, 1.5707963f, {106.9f, 1, 50}));
    CHECK_TRUE(!ot::in_reach(*car, at, 1.5707963f, {100, 1, 56.9f}));
    CHECK_TRUE(!ot::in_reach(*car, at, 0.0f, {100, 3.1f, 50}));
    CHECK_TRUE(!ot::in_reach(*car, at, 0.0f, {100, -0.1f, 50}));
    CHECK_TRUE(ot::is_ahead({0, 0, 0}, {0, 0, 1}, {3, 0, 0.1f}));
    CHECK_TRUE(!ot::is_ahead({0, 0, 0}, {0, 0, 1}, {3, 0, -0.1f}));
}

OPENUSM_TEST(ObjectThrow, kinds_have_the_mass_and_life_of_the_packs) {
    CHECK_EQ(static_cast<int>(ot::find_kind("vcl_checkercab")->hit_points), 50);
    CHECK_EQ(static_cast<int>(ot::find_kind("vcl_hummer")->hit_points), 200);
    CHECK_EQ(static_cast<int>(ot::find_kind("vcl_wolvcycle")->hit_points), 0);
    CHECK_EQ(static_cast<int>(ot::find_kind("levels\\city\\qh\\entities\\qh_barrel")->mass), 500);
    CHECK_TRUE(ot::find_kind("levels\\city\\qh\\entities\\qh_radio_antenna") == nullptr);
    CHECK_TRUE(ot::find_kind("ZG_INT_A_ZGA_TANK03") != nullptr);
    CHECK_TRUE(ot::find_kind("characters\\rhino\\rhino") == nullptr);
}

OPENUSM_TEST(ObjectThrow, furniture_is_known_by_its_broken_entity_or_its_mesh) {
    const auto hash = [](const char* name) { return openusm::retail_hash(name); };
    CHECK_TRUE(ot::find_furniture(hash("ZGA_HOSPBED_PROP"), 0) == ot::find_kind("ZG_INT_A_ZGA_HOSPBED"));
    CHECK_TRUE(ot::find_furniture(0, hash("ZGC_TRASHCAN000")) == ot::find_kind("zgc_trashcan"));
    CHECK_TRUE(ot::find_furniture(hash("ZGD_GENERATOR_PROP"), hash("ZGD_RHINO_GENERATOR000")) == ot::find_kind("zgd_generator"));
    CHECK_TRUE(ot::find_furniture(0, 0) == nullptr);
    CHECK_TRUE(ot::find_furniture(hash("DG_INT_A_BAR_PROP"), 1) == nullptr);
}

OPENUSM_TEST(ObjectThrow, the_throw_lands_on_its_target) {
    for (const float gap : {4.0f, 10.0f, 15.0f, 20.0f, 60.0f}) {
        const ot::Vec3 from{2, 3, 1}, to{2 + gap, 0, 1};
        const auto v = ot::velocity(from, to);
        const float d = std::hypot(gap, 3.0f);
        const float speed = d <= 10 ? 15.0f : d >= 20 ? 30.0f : 15.0f + 1.5f * (d - 10);
        const float t = d / speed;
        CHECK_TRUE(std::abs(from[0] + v[0] * t - to[0]) < 0.01f);
        CHECK_TRUE(std::abs(from[1] + v[1] * t - 9.8f * t * t - to[1]) < 0.01f);  // gravity factor 2
    }
    CHECK_TRUE(ot::velocity({0, 0, 0}, {0, 2000, 0})[1] <= 50.0f);
    const auto aim = ot::open_aim({1, 2, 3}, {0, 0, 1});
    CHECK_TRUE(aim[0] == 1.0f && aim[1] == 12.0f && aim[2] == 33.0f);
}

OPENUSM_TEST(ObjectThrow, a_throw_picks_the_scripted_target_then_the_middle_of_the_picture) {
    const std::vector<ot::Offered> offered{{7, {10, 0, 10}}, {8, {-1, 5, 20}}, {9, {0, 0, -5}}};
    CHECK_TRUE(ot::choose_offered({0, 0, 0}, {0, 0, 1}, offered, 0) == std::optional<std::uint32_t>(8));
    CHECK_TRUE(ot::choose_offered({0, 0, 0}, {1, 0, 0}, offered, 0) == std::optional<std::uint32_t>(7));
    CHECK_TRUE(ot::choose_offered({0, 0, 0}, {0, 0, 1}, offered, 9) == std::optional<std::uint32_t>(9));
    CHECK_TRUE(ot::choose_offered({0, 0, 0}, {0, 0, 1}, offered, 4) == std::optional<std::uint32_t>(8));
    CHECK_TRUE(!ot::choose_offered({0, 0, 0}, {0, 0, 1}, {}, 9));
}

OPENUSM_TEST(ObjectThrow, a_fast_impact_breaks_a_car) {
    CHECK_EQ(static_cast<int>(ot::impact_damage(1000, 5)), 0);
    CHECK_EQ(static_cast<int>(ot::impact_damage(1000, 30)), 50);
    CHECK_EQ(static_cast<int>(ot::impact_damage(1, 30)), 0);
}

OPENUSM_TEST(ObjectThrow, who_is_struck_answers_as_his_script) {
    CHECK_EQ(static_cast<int>(ot::response("characters\\gang_srk_base\\gang_srk_base")->damage), 20);
    CHECK_EQ(static_cast<int>(ot::response("electro_nosuit_lite")->damage), 25);
    CHECK_EQ(static_cast<int>(ot::response("electro")->damage), 20);
    CHECK_TRUE(!ot::response("carnage")->cars_only);
    CHECK_TRUE(ot::response("venom") == nullptr);
    CHECK_TRUE(ot::response("rhino") == nullptr);
}

OPENUSM_TEST(ObjectThrow, a_thrown_car_takes_electros_shield_three_metres_off) {
    using openusm::world::object_throw::takes_shield;
    // Between two frames it passed beside him: the path counts, not its ends.
    CHECK_TRUE(takes_shield({-10, 0, 2.9f}, {10, 0, 2.9f}, {30, 0, 0}, {0, 0, 0}));
    CHECK_FALSE(takes_shield({-10, 0, 3.1f}, {10, 0, 3.1f}, {30, 0, 0}, {0, 0, 0}));
    CHECK_FALSE(takes_shield({-10, 0, 0}, {-4, 0, 0}, {30, 0, 0}, {0, 0, 0}));
    CHECK_FALSE(takes_shield({1, 0, 0}, {1, 0, 0}, {0.4f, 0, 0}, {0, 0, 0}));  // it lies still
    CHECK_TRUE(takes_shield({1, 0, 0}, {1, 0, 0}, {0.6f, 0, 0}, {0, 0, 0}));
}

OPENUSM_TEST(ObjectThrow, lift_goes_through_its_phases) {
    ot::Lift lift;
    CHECK_TRUE(!lift.step(true, true));
    lift.start();
    CHECK_TRUE(!lift.step(false, false));
    CHECK_TRUE(lift.step(true, false));
    CHECK_TRUE(lift.phase == ot::Lift::Phase::kHeld && !lift.threw);
    CHECK_TRUE(lift.step(true, false));
    CHECK_TRUE(lift.phase == ot::Lift::Phase::kFree && lift.threw);
    CHECK_TRUE(!lift.step(true, false));
    CHECK_TRUE(lift.step(false, true));
    CHECK_TRUE(!lift.running());
}

OPENUSM_TEST(ObjectThrow, the_layer_picks_the_cheapest_free_prop) {
    std::vector<ot::Candidate> cars{{1, {10, 0, 0}}, {2, {0, 0, 8}}, {3, {4, 0, 0}, 1.0f, true}, {4, {3, 0, 0}, 0.5f}, {5, {40, 0, 0}}};
    ot::SelectInput in;
    in.target = {20, 0, 0};
    auto found = ot::select(cars, in);
    // 1: 0.25*100+0.75*100 = 100; 2: 0.25*464+0.75*64 = 164; 3 is broken, 4
    // lies on its side, 5 is further than 30 m.
    CHECK_TRUE(found && found->id == 1);
    if (found) CHECK_TRUE(std::abs(found->stand[0] - 8.0f) < 0.01f);  // its side that looks at him, a metre out
    // A car that lies across, and he abreast of its tail.
    std::vector<ot::Candidate> across{{6, {0, 0, 6}, 1.0f, false, 1.5707963f, 1.0f, 2.5f}};
    in.self = {5, 0, 0};
    found = ot::select(across, in);
    CHECK_TRUE(found && std::abs(found->stand[0] - 2.0f) < 0.01f && std::abs(found->stand[2] - 4.0f) < 0.01f);
    in.self = {};
    in.clear = [](const ot::Vec3& a, const ot::Vec3& b) { return a[0] + b[0] != 10.0f; };
    found = ot::select(cars, in);
    CHECK_TRUE(found && found->id == 2);
    in.max_distance = 5.0f;
    CHECK_TRUE(!ot::select(cars, in));
}

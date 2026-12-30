// The distance_chase widget (engine/world/chase_meter), USM.exe 0x6437B0,
// 0x63B260, 0x61A6B0, 0x60CE50 and 0x60CE30.

#include "test_harness.h"
#include "world/chase_meter.h"

#include <string_view>

using openusm::world::ChaseMeter;

OPENUSM_TEST(ChaseMeter, needs_a_panel) {
    ChaseMeter meter;
    CHECK_FALSE(meter.turn_on(0, 0));
    CHECK_FALSE(meter.visible());
    meter.load(0);
    CHECK_FALSE(meter.visible());
    CHECK_TRUE(meter.turn_on(0, 0));
    CHECK_TRUE(meter.visible());
}

OPENUSM_TEST(ChaseMeter, missing_quarry_keeps_the_loaded_one) {
    ChaseMeter meter;
    meter.load(0);
    CHECK_TRUE(meter.turn_on(0, 6));  // S04: only the Rhino's panel is there
    CHECK_FALSE(meter.unknown_quarry());
    CHECK_EQ(meter.panel(), std::size_t(0));
    CHECK_TRUE(meter.turn_off());
    meter.load(6);
    CHECK_TRUE(meter.turn_on(0, 0));  // S03 holds both
    CHECK_EQ(meter.panel(), std::size_t(0));
    CHECK_TRUE(meter.turn_on(0, 6));  // on already: the types stay
    CHECK_EQ(meter.panel(), std::size_t(0));
}

OPENUSM_TEST(ChaseMeter, question_follows_the_selected_panel_until_the_reveal) {
    ChaseMeter meter;
    meter.load(0);
    meter.load(ChaseMeter::kQuestionPanel);
    CHECK_TRUE(meter.turn_on(0, 6));
    CHECK_TRUE(meter.unknown_quarry());
    CHECK_TRUE(std::string_view(ChaseMeter::kPanels[meter.panel()]) == "CHASE_METER_QUESTION");
    meter.step(1);
    CHECK_TRUE(meter.turn_off());
    CHECK_TRUE(meter.unknown_quarry());  // still sliding off screen
    meter.step(1);
    CHECK_TRUE(meter.turn_on(0, 0));
    CHECK_FALSE(meter.unknown_quarry());
}

OPENUSM_TEST(ChaseMeter, slides_and_moves) {
    ChaseMeter meter;
    meter.load(3);
    CHECK_TRUE(meter.turn_on(1, 3));  // V07
    CHECK_TRUE(std::string_view(meter.hero_icon()) == "dm_venom_icon_chase");
    meter.set_pos(2);
    CHECK_EQ(meter.pos(), 1.0f);
    meter.step(1);
    CHECK_EQ(meter.panel_time(), ChaseMeter::kSlideSeconds);
    CHECK_TRUE(meter.turn_off());
    CHECK_TRUE(meter.visible());
    meter.step(1);
    CHECK_FALSE(meter.visible());
    meter.turn_on(1, 3);
    meter.unload(3);
    CHECK_FALSE(meter.visible());
}

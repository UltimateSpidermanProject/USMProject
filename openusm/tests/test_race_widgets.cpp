// The city race HUD (engine/world/race_widgets), USM.exe 0x643860, 0x645AD0
// and 0x6458D0.

#include "test_harness.h"
#include "world/race_widgets.h"

#include <string_view>

using namespace openusm::world;

OPENUSM_TEST(RaceWidgets, meter_slides_and_clamps) {
    RaceMeter meter;
    CHECK_FALSE(meter.visible());
    meter.turn(true);
    CHECK_EQ(meter.panel_time(), 0.0f);
    meter.step(1);
    CHECK_EQ(meter.panel_time(), RaceMeter::kSlideSeconds);
    meter.set_hero_pos(1.5f);
    meter.set_rival_pos(-1);
    CHECK_EQ(meter.hero_pos(), 1.0f);
    CHECK_EQ(meter.rival_pos(), 0.0f);
    meter.turn(false);
    CHECK_TRUE(meter.visible());
    CHECK_EQ(meter.panel_time(), RaceMeter::kSlideSeconds);
    meter.step(1);
    CHECK_FALSE(meter.visible());
}

OPENUSM_TEST(RaceWidgets, meter_types) {
    RaceMeter meter;
    meter.set_types(0, 1);  // the storm race script
    CHECK_TRUE(std::string_view(meter.hero_icon()) == "rm_spidey_player_icon");
    CHECK_TRUE(std::string_view(meter.rival_icon()) == "rm_torch_comp_icon");
    CHECK_TRUE(std::string_view(meter.rival_back()) == "rm_torch_comp_back");
    meter.set_types(1, 2);
    CHECK_TRUE(std::string_view(meter.hero_back()) == "rm_venom_player_back");
    CHECK_TRUE(std::string_view(meter.rival_icon()) == "rm_venom_comp_icon");
    meter.set_types(2, 3);  // out of range: the first of each
    CHECK_TRUE(std::string_view(meter.hero_icon()) == "rm_spidey_player_icon");
    CHECK_TRUE(std::string_view(meter.rival_icon()) == "rm_spidey_comp_icon");
}

OPENUSM_TEST(RaceWidgets, announcer_runs_two_seconds) {
    RaceAnnouncer announcer;
    CHECK_FALSE(announcer.running());
    announcer.start();
    announcer.step(1.9f);
    CHECK_TRUE(announcer.running());
    announcer.step(0.2f);
    CHECK_FALSE(announcer.running());
    announcer.start();
    CHECK_EQ(announcer.panel_time(), 0.0f);
}

OPENUSM_TEST(RaceWidgets, pursuit_meter) {
    PursuitMeter meter;
    meter.raise();  // 0x615C90: nothing while it is hidden
    CHECK_EQ(meter.level(), 0);
    meter.show(true);
    CHECK_TRUE(meter.visible());
    CHECK_EQ(meter.fill(), 0.0f);
    for (int i = 0; i < 5; ++i) meter.raise();
    CHECK_EQ(meter.fill(), 1.0f);
    for (int i = 0; i < 5; ++i) meter.raise();
    CHECK_EQ(meter.level(), PursuitMeter::kMaxLevel);
    CHECK_EQ(meter.fill(), 1.0f);
    for (int i = 0; i < 9; ++i) meter.lower();
    CHECK_EQ(meter.level(), 0);
    meter.step(1);
    CHECK_EQ(meter.panel_time(), PursuitMeter::kSlideSeconds);
    meter.show(false);
    CHECK_TRUE(meter.visible());
    CHECK_EQ(meter.panel_time(), PursuitMeter::kSlideSeconds);
    meter.step(1);
    CHECK_EQ(meter.panel_time(), 0.0f);
    meter.step(1);
    CHECK_FALSE(meter.visible());
}

OPENUSM_TEST(RaceWidgets, score_widget) {
    ScoreWidget widget;
    widget.set(100);
    CHECK_EQ(widget.score(), 0);
    widget.show(true);
    widget.set(100);
    widget.step(0.125f);
    CHECK_EQ(widget.shown(), 50);
    widget.step(0.0001f);  // one point at least
    CHECK_EQ(widget.shown(), 51);
    widget.step(1);
    CHECK_EQ(widget.shown(), 100);
    widget.set(-1);
    widget.set(ScoreWidget::kLimit + 1);
    CHECK_EQ(widget.score(), 100);
    widget.set(20);
    widget.step(0.125f);
    CHECK_EQ(widget.shown(), 60);
    widget.step(1);
    CHECK_EQ(widget.shown(), 20);
    widget.show(false);
    widget.step(1);
    widget.step(1);
    CHECK_FALSE(widget.visible());
}

OPENUSM_TEST(RaceWidgets, medal_box) {
    MedalBox box;
    CHECK_FALSE(box.open(4));
    CHECK_FALSE(box.open(-1));
    CHECK_FALSE(box.visible());
    CHECK_TRUE(box.open(2));
    CHECK_TRUE(std::string_view(box.image()) == "medal_image_gold");
    CHECK_FALSE(box.press_visible());
    CHECK_FALSE(box.step(0.5f, false));
    CHECK_FALSE(box.press_visible());
    CHECK_FALSE(box.step(0.6f, false));
    CHECK_TRUE(box.press_visible());
    CHECK_TRUE(box.step(0.01f, true));
    // The native ends here; the game stays paused while the box leaves.
    CHECK_FALSE(box.running());
    CHECK_TRUE(box.pauses_game());
    CHECK_FALSE(box.step(0.2f, true));
    CHECK_FALSE(box.visible());
}

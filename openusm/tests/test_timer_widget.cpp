// The mission timer (engine/world/timer_widget), USM.exe 0x633750 / 0x6280F0.

#include "test_harness.h"
#include "world/timer_widget.h"

using openusm::world::TimerWidget;

OPENUSM_TEST(TimerWidget, digits) {
    TimerWidget timer;
    const auto line = [&] {
        std::string out;
        for (const auto& text : timer.texts()) out += text;
        return out;
    };
    CHECK_TRUE(line() == "0:00;0");
    timer.set_time(125.75f);
    CHECK_TRUE(line() == "2:05;7");
    timer.set_time(1000);
    CHECK_TRUE(line() == "9:00;0");  // the 540 s limit
    timer.set_time(-3);
    CHECK_TRUE(line() == "0:00;0");
}

OPENUSM_TEST(TimerWidget, counts_only_while_started) {
    TimerWidget timer;
    timer.set_time(10);
    timer.step(1);
    CHECK_EQ(timer.time(), 10.0f);
    timer.start();
    timer.step(4);
    CHECK_EQ(timer.time(), 6.0f);
    timer.step(7);
    CHECK_EQ(timer.time(), 0.0f);
    timer.set_count_up(true);
    timer.step(2);
    CHECK_EQ(timer.time(), 2.0f);
    timer.stop();
    timer.step(2);
    CHECK_EQ(timer.time(), 2.0f);
}

OPENUSM_TEST(TimerWidget, leaves_with_its_panel_group_played_backwards) {
    TimerWidget timer;
    CHECK_FALSE(timer.visible());
    CHECK_FALSE(timer.turn(false));
    CHECK_TRUE(timer.turn(true));
    CHECK_TRUE(timer.visible());
    CHECK_EQ(timer.panel_time(), 0.0f);
    timer.step(1);
    CHECK_EQ(timer.panel_time(), TimerWidget::kSlideSeconds);
    CHECK_TRUE(timer.turn(false));
    CHECK_TRUE(timer.visible());
    CHECK_EQ(timer.panel_time(), TimerWidget::kSlideSeconds);
    timer.step(1);
    CHECK_FALSE(timer.visible());
}

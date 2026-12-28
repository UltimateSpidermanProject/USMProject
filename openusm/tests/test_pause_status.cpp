// U24 (world/pause_status): rows, texts and cursor of the pause menu's status
// page. Synthetic values test the ported rules (reference 13).

#include <cmath>
#include <map>
#include <string>

#include "test_harness.h"
#include "world/pause_menu.h"
#include "world/pause_status.h"

using namespace openusm::world::pause;

namespace {
StatusPage page_with(StatusMode mode, std::map<std::string, double> values) {
    StatusPage page;
    page.mode = mode;
    page.value = [values = std::move(values)](const StatusField& f) {
        const auto at = values.find(std::string(f.name));
        return at == values.end() ? 0.0 : at->second;
    };
    page.text = [](unsigned id) { return id >= 280 && id <= 283 ? "faltan %d cosas" : "#" + std::to_string(id); };
    return page;
}
}  // namespace

OPENUSM_TEST(PauseStatus, rows_and_texts) {
    const auto awards = page_with(StatusMode::Awards, {{"YOURE_AMAZING", 1}});
    CHECK_EQ(StatusPage::rows(StatusMode::Awards), 17);
    CHECK_TRUE(awards.header() == "#151" && awards.left(0) == "#154" && awards.left(16) == "#170");
    CHECK_TRUE(awards.right(0) == "#153" && awards.right(1) == "#152");
    CHECK_TRUE(awards.description(16) == "#187" && awards.left(17).empty());

    const auto stats = page_with(StatusMode::Stats, {{"MILES_RUN_SPIDEY", 12.9}, {"STORY_MISSIONS_COMPLETED", 3}});
    CHECK_TRUE(stats.header() == "#223" && stats.left(3) == "#227" && stats.left(4) == "#189" && stats.left(20) == "#205");
    CHECK_TRUE(stats.right(5) == "12" && stats.right(3) == "3" && stats.right(20) == "0");
    CHECK_TRUE(stats.description(0) == "#230" && stats.description(4) == "#206" && stats.description(20) == "#222");
}

OPENUSM_TEST(PauseStatus, goals_read_totals_or_the_episode) {
    auto goals = page_with(StatusMode::Goals, {{"TOKENS_COLLECTED_TOT_COUNT", 4}, {"TOKENS_COLLECTED_TOT_MAX", 9},
        {"RACE_POINTS_EARNED_TOT_COUNT", 8}, {"RACE_POINTS_EARNED_TOT_MAX", 9}, {"COMBAT_TOURS_COMPLETED_TOT_COUNT", 5},
        {"COMBAT_TOURS_COMPLETED_TOT_MAX", 5}, {"TOKENS_COLLECTED_COUNT", 2}, {"TOKENS_COLLECTED_MAX", 3}});
    CHECK_TRUE(goals.header() == "#275" && goals.left(3) == "#279" && goals.right(0) == "4 / 9");
    CHECK_TRUE(goals.description(0) == "faltan 5 cosas" && goals.description(1) == "#285" && goals.description(2) == "#290");
    goals.episode_goals = true;
    CHECK_TRUE(goals.right(0) == "2 / 3" && goals.description(0) == "faltan 5 cosas");
    CHECK_TRUE(!goals.goal_complete(0) && goals.goal_complete(1));
    CHECK_TRUE(!goals.scrolls());
}

OPENUSM_TEST(PauseStatus, cursor_scrolls_and_visits_the_bar) {
    StatusCursor c;
    CHECK_TRUE(!c.up(17));  // to the bar, no sound
    CHECK_TRUE(c.nav && c.row == 0);
    CHECK_TRUE(c.up(17));
    CHECK_TRUE(!c.nav && c.row == 16 && c.first == 11);
    for (int i = 0; i < 16; ++i) CHECK_TRUE(c.up(17));
    CHECK_TRUE(c.row == 0 && c.first == 0);
    for (int i = 0; i < 6; ++i) CHECK_TRUE(c.down(17));
    CHECK_TRUE(c.row == 6 && c.first == 1);
    for (int i = 0; i < 10; ++i) CHECK_TRUE(c.down(17));
    CHECK_TRUE(c.row == 16 && c.first == 11);
    CHECK_TRUE(!c.down(17) && c.nav);
    CHECK_TRUE(c.down(17) && c.row == 0 && c.first == 0 && !c.nav);
    c.reset();
    for (int i = 0; i < 3; ++i) CHECK_TRUE(c.down(4));
    CHECK_TRUE(c.first == 0 && !c.down(4) && c.nav);
}

OPENUSM_TEST(PauseStatus, message_log_keeps_each_body_once_newest_first) {
    MessageLog log;
    CHECK_TRUE(log.row(0) == nullptr);
    CHECK_TRUE(log.record(41, 42) && log.record(39, 40) && !log.record(7, 42));
    CHECK_EQ(log.count(), 2);
    CHECK_TRUE(log.row(0)->body == 40 && log.row(1)->title == 41);
    std::map<std::string, float> gv;
    log.store([&](std::string_view name, std::size_t i, float v) { gv[std::string(name) + std::to_string(i)] = v; });
    CHECK_TRUE(gv["gv_message_log_next0"] == 2.0f && gv["gv_message_log_body1"] == 40.0f);
    MessageLog again;
    again.load([&](std::string_view name, std::size_t i) { return gv[std::string(name) + std::to_string(i)]; });
    CHECK_TRUE(again.count() == 2 && again.row(1)->body == 42);
    for (int i = 0; i < 200; ++i) again.record(1, 1000 + i);
    CHECK_EQ(again.count(), 128);
}

OPENUSM_TEST(PauseStatus, the_log_page_opens_an_entry) {
    Context context;
    context.log_messages = 9;
    PauseMenu menu;
    menu.open(context);
    for (int i = 0; i < 90; ++i) menu.update(1.0f / 30.0f, context);
    menu.start_transition(7);
    for (int i = 0; i < 90; ++i) menu.update(1.0f / 30.0f, context);
    CHECK_TRUE(menu.active() == Menu::MessageLog);
    for (int i = 0; i < 8; ++i) menu.input(Button::Down, context);
    CHECK_TRUE(menu.log_cursor().row == 8 && menu.log_cursor().first == 1);
    menu.input(Button::Cross, context);
    CHECK_TRUE(menu.log_entry_open());
    menu.input(Button::Start, context);
    CHECK_TRUE(menu.log_entry_open() && menu.active() == Menu::MessageLog);
    menu.input(Button::Cross, context);
    CHECK_FALSE(menu.log_entry_open());
    menu.input(Button::Triangle, context);
    CHECK_TRUE(menu.active() == Menu::Transition);
}

OPENUSM_TEST(PauseStatus, only_super_jumps_add_their_flat_distance) {
    openusm::world::pause::SuperJumpDistance jump;
    const std::array<float,3> up{0, 1, 0};
    CHECK_TRUE(jump.step(false, 1, {0, 0, 0}, up) == 0);
    CHECK_TRUE(jump.step(true, 15, {0, 0, 0}, up) == 0);
    CHECK_TRUE(jump.step(true, 15, {3, 9, 4}, up) == 0);
    CHECK_TRUE(std::fabs(jump.step(false, 15, {6, 2, 8}, up) - 10.0f) < 1e-4f);
    CHECK_TRUE(jump.step(false, 15, {9, 2, 8}, up) == 0);
    // A run jump, and a super jump that turned into a double jump: nothing.
    (void)jump.step(true, 1, {0, 0, 0}, up);
    CHECK_TRUE(jump.step(false, 1, {5, 0, 0}, up) == 0);
    (void)jump.step(true, 15, {0, 0, 0}, up);
    (void)jump.step(true, 2, {1, 0, 0}, up);
    CHECK_TRUE(jump.step(false, 2, {5, 0, 0}, up) == 0);
}

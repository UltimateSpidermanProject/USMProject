// N18: the pause SAVE / LOAD page (pause_menu_save_load_hookup 0x634820 /
// 0x634D70, display 0x631520 / 0x631610 / 0x62BA10).

#include "test_harness.h"
#include "world/save_load_menu.h"

using namespace openusm::world::save_menu;

namespace {

bool has(const std::vector<Event>& events, Command command, int slot = -1) {
    for (const auto& e : events)
        if (e.command == command && (slot < 0 || e.slot == slot)) return true;
    return false;
}

}  // namespace

OPENUSM_TEST(SaveLoadMenu, save_into_empty_slot_shows_progress_then_success) {
    SaveLoadMenu m;
    m.open(false, {true, true, true});
    CHECK_TRUE(m.state() == State::SaveList);
    CHECK_FALSE(m.dialog_visible());
    m.down();
    CHECK_EQ(m.cursor(), 1);
    m.cross();
    CHECK_TRUE(m.state() == State::Saving);
    CHECK_EQ(m.message_text(), kTextSaving);  // 449
    CHECK_TRUE(m.buttons() == (Buttons{0, 0, 0}));
    const auto events = m.take_events();
    CHECK_TRUE(has(events, Command::WriteSlot, 1));
    CHECK_FALSE(events.front().overwrite);
    m.cross();  // no button: ignored (0x634839)
    CHECK_TRUE(m.state() == State::Saving);
    m.io_finished(true);
    CHECK_TRUE(m.state() == State::SaveDone);
    CHECK_EQ(m.message_text(), kTextSaveSuccess);  // 20
    CHECK_TRUE(m.buttons() == (Buttons{0, kTextFinished, 0}));
    CHECK_EQ(m.focused_button(), 1);
    CHECK_FALSE(m.empty()[1]);
    m.cross();
    CHECK_TRUE(m.state() == State::Exit);
    CHECK_TRUE(has(m.take_events(), Command::Exit));
}

OPENUSM_TEST(SaveLoadMenu, occupied_slot_asks_before_overwriting) {
    SaveLoadMenu m;
    m.open(false, {false, true, true});
    m.cross();
    CHECK_TRUE(m.state() == State::ConfirmOverwrite);
    CHECK_EQ(m.message_text(), kTextConfirmOverwrite);  // 468
    CHECK_TRUE(m.buttons() == (Buttons{kTextYes, 0, kTextNo}));
    CHECK_TRUE(m.take_events().empty());
    // NO returns to the list without writing.
    m.down();
    CHECK_EQ(m.focused_button(), 2);
    m.cross();
    CHECK_TRUE(m.state() == State::SaveList);
    CHECK_TRUE(m.take_events().empty());
    // Triangle backs out too (0x634F1D).
    m.cross();
    m.triangle();
    CHECK_TRUE(m.state() == State::SaveList);
    // SI overwrites.
    m.cross();
    CHECK_EQ(m.focused_button(), 0);
    m.cross();
    CHECK_TRUE(m.state() == State::Saving);
    CHECK_TRUE(m.overwrite());
    CHECK_EQ(m.message_text(), kTextOverwriting);  // 450
    const auto events = m.take_events();
    CHECK_TRUE(has(events, Command::WriteSlot, 0));
    CHECK_TRUE(events.front().overwrite);
    m.io_finished(true);
    CHECK_EQ(m.message_text(), kTextOverwriteSuccess);  // 23
}

OPENUSM_TEST(SaveLoadMenu, load_skips_empty_slots_and_warns_first) {
    SaveLoadMenu m;
    m.open(true, {true, false, true});
    CHECK_TRUE(m.state() == State::LoadList);
    CHECK_EQ(m.cursor(), 1);
    m.down();
    CHECK_EQ(m.cursor(), 1);  // 0x63167B: the empty slots are skipped
    m.cross();
    CHECK_TRUE(m.state() == State::ConfirmLoad);
    CHECK_EQ(m.message_text(), kTextLoadWarning);  // 47
    m.triangle();
    CHECK_TRUE(m.state() == State::LoadList);
    m.cross();
    m.cross();  // SI
    CHECK_TRUE(m.state() == State::Loading);
    CHECK_EQ(m.message_text(), kTextLoading);  // 451
    CHECK_TRUE(has(m.take_events(), Command::ReadSlot, 1));
    m.io_finished(true);
    CHECK_TRUE(m.state() == State::LoadDone);
    CHECK_TRUE(m.buttons() == (Buttons{0, kTextOkay, 0}));
    m.cross();
    CHECK_TRUE(m.state() == State::LoadClosing);
    CHECK_TRUE(has(m.take_events(), Command::StartLoaded, 1));
}

OPENUSM_TEST(SaveLoadMenu, load_without_saves_and_list_exit) {
    SaveLoadMenu m;
    m.open(true, {true, true, true});
    CHECK_TRUE(m.state() == State::NoSaves);
    CHECK_EQ(m.message_text(), kTextNoSaves);  // 466
    m.triangle();  // one button: behaves as Cross (0x634E5E)
    CHECK_TRUE(m.state() == State::Exit);
    SaveLoadMenu s;
    s.open(false, {true, true, true});
    s.up();
    CHECK_EQ(s.cursor(), 2);  // wraps
    s.triangle();
    CHECK_TRUE(s.state() == State::Exit);
    CHECK_TRUE(has(s.take_events(), Command::Exit));
    const auto sounds = s.take_sounds();
    CHECK_EQ(sounds.size(), std::size_t{2});
    CHECK_TRUE(sounds[1] == Sound::WbBack);
}

OPENUSM_TEST(SaveLoadMenu, failed_write_returns_to_the_list) {
    SaveLoadMenu m;
    m.open(false, {true, true, true});
    m.cross();
    m.io_finished(false);
    CHECK_TRUE(m.state() == State::SaveList);
    CHECK_TRUE(m.empty()[0]);
}

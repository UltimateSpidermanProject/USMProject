#pragma once

// N18: the pause menu's SAVE / LOAD page logic, pause_menu_save_load_hookup
// (ctor 0x61F060, texts 0x61F2B0) driven by save_load_display (vtable
// 0x8942B0: OnUp 0x631520, OnDown 0x631610, OnCross 0x6360B0 -> 0x634820,
// OnTriangle 0x6360E0 -> 0x634D70). The display draws through 0x62BA10.
//
// Ported: the slot cursor, the overwrite confirmation, the save / load
// progress and success dialogs, the load warning and their buttons. The
// memory-card check states the PS2 build needs (formatting, missing card,
// damaged save: hookup states 8..10, 15..26) are not entered on PC by
// anything this port runs; their texts are listed for reference only.
//
// Hookup fields: +0x8 state, +0xC yes-state, +0x10 no-state, +0x14 mode
// (0 save, 1 load), +0x26 "overwrite", +0x4C + i*0x24 slot i is empty.
// Display fields: +0xE4 - +0xD8 slot cursor, +0xEC focused dialog button.

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace openusm::world::save_menu {

enum class State : int {
    SaveList = 0,          // cursor over the three slots, saving
    LoadList = 1,          // cursor over the non-empty slots (0x63156D skip)
    LoadClosing = 2,       // 0x634CAB: the loaded game starts, the page closes
    Exit = 3,              // Triangle from a list (0x634EAC), after a save (0x6349BA)
    ConfirmOverwrite = 4,  // text 468, buttons SI / NO (0x6348A0)
    ConfirmOverwrite5 = 5, // same handlers as 4; text 474 ("X", no PC entry)
    Saving = 6,            // text 449 (new) / 450 (overwrite), no buttons
    SaveDone = 7,          // text 20 / 23, button "TERMINADO" (54)
    ConfirmLoad = 11,      // text 47, buttons SI / NO (0x63491E)
    Loading = 12,          // text 451, no buttons
    LoadDone = 13,         // text 21, button "VALE" (255)
    NoSaves = 14,          // text 466, button "TERMINADO" (54)
};

// GLOBALTEXT ids (hookup texts loaded at 0x61F2B0 from the game text table,
// table offset / 4; message ids from 0x6111B0's [table + off]).
inline constexpr unsigned kTextYes = 37;             // +0x268 (table 0x94)
inline constexpr unsigned kTextNo = 38;              // +0x278 (table 0x98)
inline constexpr unsigned kTextFinished = 54;        // +0x1F8 (table 0xD8)
inline constexpr unsigned kTextOkay = 255;           // +0x1D8 (table 0x3FC)
inline constexpr unsigned kTextSaveSuccess = 20;     // 0x611283 (+0x50)
inline constexpr unsigned kTextLoadSuccess = 21;     // 0x611329 (+0x54)
inline constexpr unsigned kTextOverwriteSuccess = 23;  // 0x61126D (+0x5C)
inline constexpr unsigned kTextLoadWarning = 47;     // 0x6112E2 (+0xBC)
inline constexpr unsigned kTextSaving = 449;         // 0x611242 (+0x704)
inline constexpr unsigned kTextOverwriting = 450;    // 0x611229 (+0x708)
inline constexpr unsigned kTextLoading = 451;        // 0x611306 (+0x70C)
inline constexpr unsigned kTextNoSaves = 466;        // 0x611361 (+0x748)
inline constexpr unsigned kTextConfirmOverwrite = 468;  // 0x6111D0 (+0x750)
inline constexpr unsigned kTextState5 = 474;         // 0x6111F3 (+0x768)

// The three dialog link texts in display order of +0xEC: 0 is
// pm_save_dialog_box_text_link_right_BLANK (+0xBC, label 0x61F6F0), 1 is
// ..._link_left_BLANK (+0xC0, label 0x61F750), 2 is ..._link_center_BLANK
// (+0xC4, 0x62BB66). 0 means the text is empty.
using Buttons = std::array<unsigned, 3>;

// Sounds by string_hash global name.
enum class Sound { UdScroll, SaAccept, WbAccept, WbBack };  // 0x8958D8 / 0x895A10 / 0x89521C / 0x895A20

enum class Command {
    WriteSlot,    // 0x62C970(slot): game_settings::save into the slot (+0x26 overwrite)
    ReadSlot,     // 0x62C9B0(slot): load the slot's file
    StartLoaded,  // 0x634CA8: close the page, unpause, load_game (0x5BACA0)
    Exit,         // state 3: the page returns to the root (INFERENCE)
};
struct Event {
    Command command;
    int slot = -1;
    bool overwrite = false;
};

class SaveLoadMenu {
public:
    // `load` is hookup +0x14. `empty[i]` is hookup +0x4C + i*0x24.
    // INFERENCE: a save starts at state 0 and a load at state 1 (or 14 when
    // no slot holds a save); the cursor starts on the first allowed slot.
    void open(bool load, const std::array<bool, 3>& empty);

    void up();        // 0x631520
    void down();      // 0x631610
    void cross();     // 0x634820(cursor, +0xEC)
    void triangle();  // 0x634D70
    // The viewer finished the I/O started by WriteSlot / ReadSlot.
    // VERIFIED texts; INFERENCE: success moves 6 -> 7 and 12 -> 13 (the
    // hookup update that does it, 0x6360F0, is not ported). A failure
    // returns to the list (NATIVE: the PC error states are not traced).
    void io_finished(bool ok);

    [[nodiscard]] State state() const noexcept { return state_; }
    [[nodiscard]] int cursor() const noexcept { return cursor_; }
    [[nodiscard]] int focused_button() const noexcept { return button_; }
    [[nodiscard]] bool load_mode() const noexcept { return load_; }
    [[nodiscard]] bool overwrite() const noexcept { return overwrite_; }
    [[nodiscard]] bool dialog_visible() const noexcept { return static_cast<int>(state_) >= 4; }  // 0x62BF90
    [[nodiscard]] unsigned message_text() const noexcept;  // 0x6111B0, 0 when none
    [[nodiscard]] Buttons buttons() const noexcept;
    [[nodiscard]] std::array<bool, 3> empty() const noexcept { return empty_; }

    std::vector<Event> take_events();
    std::vector<Sound> take_sounds();

private:
    void set_state(State next) noexcept;  // 0x62BF90
    [[nodiscard]] int button_count() const noexcept;  // 0x61F7E0
    void move_cursor(int step);
    void move_button(bool up);  // 0x62BC00

    State state_ = State::SaveList;
    State yes_ = State::SaveList, no_ = State::SaveList;  // +0xC / +0x10
    bool load_ = false, overwrite_ = false;
    std::array<bool, 3> empty_{true, true, true};
    int cursor_ = 0, button_ = 0;
    std::vector<Event> events_;
    std::vector<Sound> sounds_;
};

}  // namespace openusm::world::save_menu

#include "world/save_load_menu.h"

#include <utility>

namespace openusm::world::save_menu {

void SaveLoadMenu::open(bool load, const std::array<bool, 3>& empty) {
    *this = SaveLoadMenu{};
    load_ = load;
    empty_ = empty;
    cursor_ = 0;
    if (load) {
        int first = -1;
        for (int i = 0; i < 3; ++i)
            if (!empty_[static_cast<std::size_t>(i)]) { first = i; break; }
        if (first < 0) {
            set_state(State::NoSaves);
            return;
        }
        cursor_ = first;
        state_ = State::LoadList;
    } else {
        state_ = State::SaveList;
    }
}

void SaveLoadMenu::set_state(State next) noexcept {
    // 0x62BF90: entering a dialog state (>= 4) opens the dialog box
    // (display +0xF1 = 1); leaving it closes it (0x61EF70). INFERENCE: the
    // focused button restarts at 0, the display ctor value (0x610BDE); the
    // paths read never reset +0xEC.
    if (static_cast<int>(next) >= 4 && static_cast<int>(state_) < 4) button_ = 0;
    state_ = next;
    // A single button is always focused at index 1 (0x62BC2E writes the
    // count, 1, into +0xEC).
    if (button_count() == 1) button_ = 1;
}

unsigned SaveLoadMenu::message_text() const noexcept {
    switch (state_) {
    case State::ConfirmOverwrite: return kTextConfirmOverwrite;
    case State::ConfirmOverwrite5: return kTextState5;
    case State::Saving: return overwrite_ ? kTextOverwriting : kTextSaving;
    case State::SaveDone: return overwrite_ ? kTextOverwriteSuccess : kTextSaveSuccess;
    case State::ConfirmLoad: return kTextLoadWarning;
    case State::Loading: return kTextLoading;
    case State::LoadDone: return kTextLoadSuccess;
    case State::NoSaves: return kTextNoSaves;
    default: return 0;
    }
}

Buttons SaveLoadMenu::buttons() const noexcept {
    Buttons b{};
    switch (state_) {
    case State::ConfirmOverwrite:
    case State::ConfirmOverwrite5:
    case State::ConfirmLoad:
        b[0] = kTextYes;  // 0x61F709 (+0x268) for states 4, 5, 8, 11
        b[2] = kTextNo;   // 0x62BB82 (+0x278) for states 4, 5, 8, 11
        break;
    case State::SaveDone:
    case State::NoSaves:
        b[1] = kTextFinished;  // 0x61F769 (+0x1F8) for states 7, 14
        break;
    case State::LoadDone:
        b[1] = kTextOkay;  // 0x61F770 (+0x1D8) for states 10, 13, 16
        break;
    default: break;
    }
    return b;
}

int SaveLoadMenu::button_count() const noexcept {
    int n = 0;
    for (const auto label : buttons()) n += label != 0;
    return n;
}

void SaveLoadMenu::move_cursor(int step) {
    // 0x631549 / 0x63163F: wrap in [+0xD8, +0xDC] (INFERENCE: the three
    // rows 0..2); in state 1 the loop skips empty slots (0x63157E).
    for (int i = 0; i < 3; ++i) {
        cursor_ = (cursor_ + step + 3) % 3;
        if (state_ != State::LoadList || !empty_[static_cast<std::size_t>(cursor_)]) return;
    }
}

void SaveLoadMenu::move_button(bool up) {
    // 0x62BC00: +0xEC walks the non-empty link texts and wraps.
    const auto b = buttons();
    if (button_count() <= 1) return;
    int next = button_;
    for (int i = 0; i < 3; ++i) {
        next = (next + (up ? 2 : 1)) % 3;
        if (b[static_cast<std::size_t>(next)] != 0) break;
    }
    button_ = next;
}

void SaveLoadMenu::up() {
    if (static_cast<int>(state_) >= 4) move_button(true);
    else move_cursor(-1);
    sounds_.push_back(Sound::UdScroll);  // 0x63158A: FE_SA_UDScroll
}

void SaveLoadMenu::down() {
    if (static_cast<int>(state_) >= 4) move_button(false);
    else move_cursor(1);
    sounds_.push_back(Sound::UdScroll);  // 0x631682
}

void SaveLoadMenu::cross() {
    // 0x634839: in a dialog with no button nothing happens.
    if (static_cast<int>(state_) >= 4 && button_count() == 0) return;
    const bool yes = button_ == 0;  // 0x634853: sete al (arg2 == 0)
    const int slot = cursor_;
    const bool slot_empty = empty_[static_cast<std::size_t>(slot)];
    switch (state_) {
    case State::SaveList:  // 0x63487A
        if (slot_empty) {
            overwrite_ = false;
            set_state(State::Saving);
            events_.push_back({Command::WriteSlot, slot, false});
        } else {
            set_state(State::ConfirmOverwrite);
            yes_ = State::Saving;
            no_ = State::SaveList;
        }
        sounds_.push_back(Sound::SaAccept);
        break;
    case State::LoadList:  // 0x63491E
        set_state(State::ConfirmLoad);
        yes_ = State::Loading;
        no_ = State::LoadList;
        sounds_.push_back(Sound::SaAccept);
        break;
    case State::ConfirmOverwrite:
    case State::ConfirmOverwrite5:  // 0x634B5A
        if (yes) {
            overwrite_ = !slot_empty;
            set_state(yes_);
            events_.push_back({Command::WriteSlot, slot, overwrite_});
        } else {
            set_state(no_);
        }
        sounds_.push_back(Sound::WbAccept);
        break;
    case State::ConfirmLoad:  // 0x634C01
        if (yes) {
            set_state(yes_);
            yes_ = no_ = State::Exit;
            events_.push_back({Command::ReadSlot, slot, false});
        } else {
            set_state(no_);
        }
        sounds_.push_back(Sound::WbAccept);
        break;
    case State::SaveDone:
    case State::NoSaves:  // 0x63499D
        set_state(State::Exit);
        events_.push_back({Command::Exit});
        sounds_.push_back(Sound::WbAccept);
        break;
    case State::LoadDone:  // 0x634CA8
        set_state(State::LoadClosing);
        events_.push_back({Command::StartLoaded, slot, false});
        break;
    default: break;
    }
}

void SaveLoadMenu::triangle() {
    switch (state_) {
    case State::ConfirmOverwrite:
    case State::ConfirmOverwrite5:  // 0x634F1D
        set_state(State::SaveList);
        sounds_.push_back(Sound::WbBack);
        break;
    case State::ConfirmLoad:  // 0x634DA3
        set_state(State::LoadList);
        sounds_.push_back(Sound::WbBack);
        break;
    case State::SaveList:
    case State::LoadList:  // 0x634E8F
        set_state(State::Exit);
        events_.push_back({Command::Exit});
        sounds_.push_back(Sound::WbBack);
        break;
    case State::NoSaves:  // 0x634E50: one button -> 0x634820(0, 1)
        cross();
        break;
    default: break;  // 7, 10, 13, 16 and the button-less states ignore it
    }
}

void SaveLoadMenu::io_finished(bool ok) {
    if (state_ == State::Saving) {
        if (ok) {
            empty_[static_cast<std::size_t>(cursor_)] = false;
            set_state(State::SaveDone);
        } else {
            set_state(State::SaveList);
        }
    } else if (state_ == State::Loading) {
        set_state(ok ? State::LoadDone : State::LoadList);
    }
}

std::vector<Event> SaveLoadMenu::take_events() { return std::exchange(events_, {}); }
std::vector<Sound> SaveLoadMenu::take_sounds() { return std::exchange(sounds_, {}); }

}  // namespace openusm::world::save_menu

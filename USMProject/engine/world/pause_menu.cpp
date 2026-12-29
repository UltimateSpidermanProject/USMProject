#include "world/pause_menu.h"

#include <algorithm>

namespace openusm::world::pause {

namespace {

// 0x895724 = 0.0833333 (one 12 Hz step); 0x628A40 replaces a larger dt by
// 0x3DAAAA7E.
constexpr float kStepLimit = 0.0833332986f;   // 0x3DAAAAA6
constexpr float kMaxStep = 0.0833330005f;     // 0x3DAAAA7E
// Transition target 0 snaps the groups with PanelFile update 0x62E4D0(0.001)
// (0x3A83126F).
constexpr float kSnap = 0.001f;

constexpr std::array<float,kGroupCount> kDurations{
    0.833333373f, 0.366666675f, 0.466666669f, 3.13333344f, 0.233333334f, 0.166666672f};

AnimGroup& at(std::array<AnimGroup,kGroupCount>& groups, Group g) {
    return groups[static_cast<std::size_t>(g)];
}

// ---- retail draw lists (Load order, which is also the Draw order) ----

constexpr std::string_view kRootQuads[] = {
    // field_3C[9] (0x63B2F2..0x63B369), drawn as one loop by Draw 0x61BF80.
    "pm_splash_back_01a", "pm_splash_back_01b", "pm_splash_back_02a", "pm_splash_back_02b",
    "pm_splash_back_03a", "pm_splash_back_03b", "pm_splash_back_stub_01", "pm_splash_back_stub_02",
    "pm_splash_icon",
};
constexpr std::string_view kRootTexts[] = {
    "pm_splash_text_01", "pm_splash_text_02", "pm_splash_text_03", "pm_splash_text_04",
    "pm_splash_text_05", "pm_splash_text_06", "pm_splash_text_07", "pm_splash_text_08",
    "pm_splash_text_09", "pm_splash_text_GAMEPAUSED",
};
constexpr std::string_view kDialogQuads[] = {"pm_splash_dialog_box_01", "pm_splash_dialog_box_02"};
constexpr std::string_view kDialogTexts[] = {
    "pm_splash_dialog_box_text_BODY", "pm_splash_dialog_box_text_NOWAY", "pm_splash_dialog_box_text_OKAY"};
constexpr std::string_view kNavQuads[] = {"pm_nav_bar_01", "pm_nav_bar_02"};
constexpr std::string_view kNavTexts[] = {"pm_nav_bar_text_01"};

// The pm_all frame, bound in this order by every sub-page Load.
#define PM_ALL_BACKS "pm_all_back_01", "pm_all_back_02", "pm_all_back_02a", "pm_all_back_02b", \
    "pm_all_back_03", "pm_all_back_04", "pm_all_back_05"
#define PM_ALL_DETAILS "pm_all_detail_02", "pm_all_detail_03", "pm_all_detail_04", "pm_all_detail_05", \
    "pm_all_detail_06", "pm_all_detail_07", "pm_all_detail_08", "pm_all_detail_09", "pm_all_detail_10", \
    "pm_all_detail_11"

// Status Load 0x63B890 (Draw 0x61D510: 25 quads always, the scroll set only
// when the row count exceeds the visible rows).
constexpr std::string_view kStatusQuads[] = {
    PM_ALL_BACKS, PM_ALL_DETAILS, "pm_all_box_01", "pm_all_box_02", "pm_all_box_03", "pm_all_icon",
    "pm_status_explanation_box_01", "pm_status_explanation_box_02", "pm_status_hilite_text",
    "pm_status_hilite_text_01",
};
constexpr std::string_view kStatusTexts[] = {
    "pm_header_text_AWARDS", "pm_status_explanation_box_text_BLANK",
    "pm_status_text_left_01_BLANK", "pm_status_text_left_02_BLANK", "pm_status_text_left_03_BLANK",
    "pm_status_text_left_04_BLANK", "pm_status_text_left_05_BLANK", "pm_status_text_left_06_BLANK",
    "pm_status_text_right_01_BLANK", "pm_status_text_right_02_BLANK", "pm_status_text_right_03_BLANK",
    "pm_status_text_right_04_BLANK", "pm_status_text_right_05_BLANK", "pm_status_text_right_06_BLANK",
};
// Options Load 0x63BE80; Draw 0x61DD70 loops 0x31 quads from +0x2C and 15
// texts from +0xF0 (skipping the 7th and 13th).
constexpr std::string_view kOptionsQuads[] = {
    PM_ALL_BACKS, PM_ALL_DETAILS, "pm_all_box_01", "pm_all_box_02", "pm_all_box_03", "pm_all_icon",
    "pm_opt_text_box_01", "pm_opt_text_box_02", "pm_opt_hilite_text", "pm_opt_hilite_text_01",
    "pm_opt_gamesound_box_01", "pm_opt_gamesound_box_02",
    "pm_opt_gamesound_meter_01", "pm_opt_gamesound_meter_02", "pm_opt_gamesound_meter_03",
    "pm_opt_gamesound_meter_04", "pm_opt_gamesound_meter_05", "pm_opt_gamesound_meter_06",
    "pm_opt_gamesound_meter_07", "pm_opt_gamesound_meter_08", "pm_opt_gamesound_meter_09",
    "pm_opt_gamesound_meter_10", "pm_opt_music_box_01", "pm_opt_music_box_02",
    "pm_opt_music_meter_01", "pm_opt_music_meter_02", "pm_opt_music_meter_03", "pm_opt_music_meter_04",
    "pm_opt_music_meter_05", "pm_opt_music_meter_06", "pm_opt_music_meter_07", "pm_opt_music_meter_08",
    "pm_opt_music_meter_09", "pm_opt_music_meter_10",
};
constexpr std::string_view kOptionsTexts[] = {
    "pm_opt_text_left_02_GAMESOUND", "pm_opt_text_left_03_MUSIC", "pm_opt_text_left_04_SCOREDISPLAY",
    "pm_opt_text_left_05_CONTROLLERVIBRATION", "pm_opt_text_left_06_CONTROLLERSETUP",
    "pm_opt_text_left_07_INVERTCAMERAUPDOWN", "pm_opt_text_right_04_BLANK", "pm_opt_text_right_05_BLANK",
    "pm_opt_text_right_06_BLANK", "pm_opt_text_right_07_BLANK", "pm_opt_text_right_08_BLANK",
    "pm_header_text_OPTIONS", "pm_opt_text_left_01_AUDIOLEVELS",
};
// Controller Load 0x641D20, then 0x63C710 (Spider-Man rows) and 0x63CC50
// (Venom rows); the PS2 row set is the one the PC binds.
#define PS2_LINES "pm_opt_cont_PS2_spidey_01a_line", "pm_opt_cont_PS2_spidey_01b_line", \
    "pm_opt_cont_PS2_spidey_02a_line", "pm_opt_cont_PS2_spidey_02b_line", \
    "pm_opt_cont_PS2_spidey_05a_line", "pm_opt_cont_PS2_spidey_05b_line", \
    "pm_opt_cont_PS2_spidey_06a_line", "pm_opt_cont_PS2_spidey_06b_line", \
    "pm_opt_cont_PS2_spidey_07a_line", "pm_opt_cont_PS2_spidey_07b_line", \
    "pm_opt_cont_PS2_spidey_08a_line", "pm_opt_cont_PS2_spidey_08b_line", \
    "pm_opt_cont_PS2_spidey_09a_line", "pm_opt_cont_PS2_spidey_09b_line", \
    "pm_opt_cont_PS2_spidey_10a_line", "pm_opt_cont_PS2_spidey_10b_line", \
    "pm_opt_cont_PS2_spidey_11a_line", "pm_opt_cont_PS2_spidey_11b_line", \
    "pm_opt_cont_PS2_spidey_12a_line", "pm_opt_cont_PS2_spidey_12b_line", \
    "pm_opt_cont_PS2_spidey_13a_line", "pm_opt_cont_PS2_spidey_13b_line"
constexpr std::string_view kControllerQuads[] = {
    PM_ALL_BACKS, PM_ALL_DETAILS, "pm_all_box_04", "pm_all_box_05", "pm_all_box_06", "pm_opt_cont_image",
    PS2_LINES,
};
constexpr std::string_view kControllerSpideyTexts[] = {
    "pm_header_text_CONTROLLER",
    "pm_opt_cont_PS2_spidey_01_text_BLANK", "pm_opt_cont_PS2_spidey_02_text_BLANK",
    "pm_opt_cont_PS2_spidey_05_text_BLANK", "pm_opt_cont_PS2_spidey_06_text_BLANK",
    "pm_opt_cont_PS2_spidey_07_text_BLANK", "pm_opt_cont_PS2_spidey_08_text_BLANK",
    "pm_opt_cont_PS2_spidey_09_text_BLANK", "pm_opt_cont_PS2_spidey_10_text_BLANK",
    "pm_opt_cont_PS2_spidey_11_text_BLANK", "pm_opt_cont_PS2_spidey_12_text_BLANK",
    "pm_opt_cont_PS2_spidey_13_text_BLANK", "pm_opt_cont_PS2_spidey_14_text_BLANK",
    "pm_opt_cont_PS2_spidey_15_text_BLANK", "pm_opt_cont_PS2_spidey_16_text_BLANK",
    "pm_opt_cont_PS2_spidey_17_text_BLANK", "pm_opt_cont_PS2_spidey_18_text_BLANK",
    "pm_opt_cont_PS2_spidey_19_text_BLANK", "pm_opt_cont_PS2_spidey_20_text_BLANK",
    "pm_opt_cont_PS2_spidey_21_text_BLANK", "pm_opt_cont_text_help",
};
constexpr std::string_view kControllerVenomTexts[] = {
    "pm_header_text_CONTROLLER",
    "pm_opt_cont_PS2_venom_01_text_BLANK", "pm_opt_cont_PS2_venom_02_text_BLANK",
    "pm_opt_cont_PS2_venom_03_text_BLANK", "pm_opt_cont_PS2_venom_04_text_BLANK",
    "pm_opt_cont_PS2_venom_05_text_BLANK", "pm_opt_cont_PS2_venom_06_text_BLANK",
    "pm_opt_cont_PS2_venom_07_text_BLANK", "pm_opt_cont_PS2_venom_08_text_BLANK",
    "pm_opt_cont_PS2_venom_09_text_BLANK", "pm_opt_cont_PS2_venom_10_text_BLANK",
    "pm_opt_cont_PS2_venom_11_text_BLANK", "pm_opt_cont_PS2_venom_12_text_BLANK",
    "pm_opt_cont_PS2_venom_13_text_BLANK", "pm_opt_cont_PS2_venom_14_text_BLANK",
};
// Save/load Load 0x63D080. The dialog box and the loading bar belong to the
// save/load progress dialog, which is not drawn while browsing (UNKNOWN when).
constexpr std::string_view kSaveQuads[] = {
    PM_ALL_BACKS, PM_ALL_DETAILS, "pm_all_box_01", "pm_all_box_02", "pm_all_box_03", "pm_all_icon",
    "pm_save_hilite_text", "pm_save_hilite_text_01",
};
constexpr std::string_view kSaveTexts[] = {
    "pm_header_text_SAVEGAME", "pm_save_text_left_01_BLANK", "pm_save_text_left_02_BLANK",
    "pm_save_text_left_03_BLANK", "pm_save_text_right_01_BLANK", "pm_save_text_right_02_BLANK",
    "pm_save_text_right_03_BLANK",
};
// Message log Load 0x63D560.
constexpr std::string_view kMessageQuads[] = {
    PM_ALL_BACKS, PM_ALL_DETAILS, "pm_all_box_01", "pm_all_box_02", "pm_all_box_03", "pm_all_icon",
    "pm_status_hilite_text", "pm_status_hilite_text_01",
};
constexpr std::string_view kMessageTexts[] = {
    "pm_header_text_MESSAGELOG", "pm_status_text_left_01_BLANK", "pm_status_text_left_02_BLANK",
    "pm_status_text_left_03_BLANK", "pm_status_text_left_04_BLANK", "pm_status_text_left_05_BLANK",
    "pm_status_text_left_06_BLANK", "pm_status_text_left_07_BLANK", "pm_status_text_left_08_BLANK",
};

// Quads the PC binds that are not in a "browse" draw list above (scroll set,
// save dialog) and their owner.
struct Extra { std::string_view name; QuadUse use; };
constexpr Extra kExtraQuads[] = {
    {"pm_scroll_arrow_down", QuadUse::Status}, {"pm_scroll_arrow_up", QuadUse::Status},
    {"pm_scroll_bar_01", QuadUse::Status}, {"pm_scroll_bar_02", QuadUse::Status},
    {"pm_scroll_spider_icon", QuadUse::Status}, {"pm_scroll_spider_icon_end_marker", QuadUse::Status},
    {"pm_save_dialog_box_01", QuadUse::SaveLoad}, {"pm_save_dialog_box_02", QuadUse::SaveLoad},
    {"pm_save_dialog_box_loading_bar_01", QuadUse::SaveLoad},
    {"pm_save_dialog_box_loading_bar_02", QuadUse::SaveLoad},
    {"pm_save_dialog_box_loading_bar_gauge", QuadUse::SaveLoad},
    {"pm_scroll_arrow_down_01", QuadUse::MessageLog}, {"pm_scroll_arrow_up_01", QuadUse::MessageLog},
    {"pm_scroll_bar_03", QuadUse::MessageLog}, {"pm_scroll_bar_04", QuadUse::MessageLog},
    {"pm_scroll_spider_icon_01", QuadUse::MessageLog},
    {"pm_scroll_spider_icon_end_marker_01", QuadUse::MessageLog},
    {"pm_splash_hilite_text", QuadUse::Root}, {"pm_splash_hilite_text_01", QuadUse::Root},
    {"pm_splash_back_04", QuadUse::Root}, {"pm_splash_back_venom", QuadUse::Root},
};
// In the panel, never referenced by a PC Load (no push of the string).
constexpr std::string_view kNotOnPc[] = {
    "pm_opt_cont_PS2_spidey_03a_line", "pm_opt_cont_PS2_spidey_03b_line",
    "pm_opt_cont_PS2_spidey_04a_line", "pm_opt_cont_PS2_spidey_04b_line",
    "pm_status_upgrades_text_subhead_box_01", "pm_status_upgrades_text_subhead_box_02",
};

template <std::size_t N>
Names span_of(const std::string_view (&array)[N]) { return {array, N}; }

bool prefixed(std::string_view name, std::string_view prefix) {
    return name.substr(0, prefix.size()) == prefix;
}

template <std::size_t N>
bool contains(const std::string_view (&array)[N], std::string_view name) {
    return std::find(array, array+N, name) != array+N;
}

}  // namespace

std::string_view sound_name(Sound sound) {
    switch (sound) {
    case Sound::PsUdScroll: return "FE_PS_UDScroll";
    case Sound::WbLrScroll: return "FE_WB_LRScroll";
    case Sound::PsAccept: return "FE_PS_Accept";
    case Sound::WbAccept: return "FE_WB_Accept";
    case Sound::PsIn: return "FE_PS_IN";
    case Sound::PsOut: return "FE_PS_OUT";
    }
    return {};
}

void AnimGroup::start(bool reverse_play, bool looping) {
    time = 0;
    reverse = reverse_play;
    loop = looping;
    playing = true;
}

void AnimGroup::tick(float dt, std::uint64_t& clock) {
    if (!playing) return;
    if (dt > kStepLimit) dt = kMaxStep;
    const float previous = time;
    time += dt;
    // +0x28 loop: wrap by the duration (0x628AD7).
    if (time > duration && loop) time -= duration;
    float t = time;
    // 0x628AFC: the frame that crosses the end samples the end exactly.
    if (time > duration && (previous < duration || duration == 0 || previous == 0)) t = duration;
    if (t > duration) {  // 0x628B4A -> 0x617260
        stop();
        return;
    }
    sample = reverse ? duration-t : t;
    sampled = true;
    stamp = ++clock;
}

PauseMenu::PauseMenu() {
    for (std::size_t i = 0; i < kGroupCount; ++i) groups_[i].duration = kDurations[i];
}

void Context::set_mission(std::string_view script, int mission_type) {
    save_blocked = script == "s01_fathers_pride" || script == "s02_workout";
    in_mission = !save_blocked && (mission_type != 1 || script == "lm_storm_races");
    goals_blocked = mission_type == 4;
}

void PauseMenu::make_active(Menu menu) {
    active_ = menu;
    if (menu == Menu::Transition) transition_activate();
}

void PauseMenu::panel_update(float dt) {
    for (auto& group : groups_) group.tick(dt, clock_);
}

void PauseMenu::open(const Context&) {
    // INFERENCE: the game activates the system on the transition with
    // target 0 (whose update hands over to the root).
    start_transition(0);
}

void PauseMenu::start_transition(int target) {
    target_ = std::clamp(target, 0, 21);
    make_active(Menu::Transition);
}

// Transition OnActivate 0x6392B0 (table 0x639B90).
void PauseMenu::transition_activate() {
    closing_started_ = false;
    auto& splash = at(groups_, Group::Splash);
    auto& frame = at(groups_, Group::Frame);
    auto& page = at(groups_, Group::Page);
    switch (target_) {
    case 0:
        splash.start(false);
        panel_update(kSnap);
        page.start(false);
        panel_update(kSnap);
        sounds_.push_back(Sound::PsIn);
        break;
    case 1: case 2: case 3:  // menus[3] 0x62AA50(mode) + OnActivate
        status_mode_ = target_-1;
        status_cursor_.reset();
        [[fallthrough]];
    case 4: case 5: case 6: case 7: case 8:
        if (target_ == 7) {
            log_cursor_.reset();
            log_entry_open_ = false;
        }
        if (target_ == 4 || target_ == 5) save_mode_ = target_ == 4;  // 0x638380 / 0x636050
        splash.start(true);
        frame.start(false);
        break;
    case 9: at(groups_, Group::OptionsToControls).start(false); break;
    case 10: at(groups_, Group::OptionsToControls).start(true); break;
    case 11: case 17: case 18: case 19: case 20:
        page.start(true);
        sounds_.push_back(Sound::PsOut);
        break;
    case 12: case 13: case 14: case 15: case 16:
        splash.start(false);
        page.start(true);
        break;
    case 21:
        splash.start(true);
        sounds_.push_back(Sound::PsOut);
        break;
    default: break;
    }
}

// Transition Update 0x61C680 (byte map 0x61CC14, table 0x61CBE8).
void PauseMenu::transition_update() {
    auto& splash = at(groups_, Group::Splash);
    auto& frame = at(groups_, Group::Frame);
    auto& page = at(groups_, Group::Page);
    auto& band = at(groups_, Group::CityBand);
    const bool settled = !frame.playing && !page.playing;
    switch (target_) {
    case 0:
        if (page.playing) page.stop();
        if (!splash.playing) make_active(Menu::Root);
        break;
    case 1: case 2: case 3: case 4: case 5: case 6: case 7: case 8:
        // INFERENCE: the guard keeps G2 from restarting after it finishes.
        if (settled && !closing_started_) {
            page.start(false);
            band.start(false, true);
            closing_started_ = true;
        }
        if (!splash.playing) {
            static constexpr Menu kNext[] = {Menu::Status, Menu::Status, Menu::Status, Menu::SaveLoad,
                                             Menu::SaveLoad, Menu::Options, Menu::MessageLog, Menu::Credits};
            make_active(kNext[target_-1]);
        }
        break;
    case 9:
        if (!at(groups_, Group::OptionsToControls).playing) make_active(Menu::Controller);
        break;
    case 10:
        if (!at(groups_, Group::OptionsToControls).playing) make_active(Menu::Options);
        break;
    case 11: case 17: case 18: case 19: case 20:
        if (settled) {
            if (!closing_started_) {
                frame.start(true);
                band.stop();
                closing_started_ = true;
            } else {
                active_ = Menu::None;
                commands_.push_back(Command::Resume);
            }
        }
        break;
    case 12: case 13: case 14: case 15: case 16:
        if (settled && !closing_started_) {
            frame.start(true);
            band.stop();
            closing_started_ = true;
        }
        if (!splash.playing) make_active(Menu::Root);
        break;
    case 21:
        if (!splash.playing) {
            active_ = Menu::None;
            commands_.push_back(Command::Resume);
        }
        break;
    default: break;
    }
}

void PauseMenu::update(float dt, const Context&) {
    if (active_ == Menu::None) return;
    panel_update(dt);
    if (active_ == Menu::Transition) transition_update();
}

void PauseMenu::open_dialog(unsigned body, bool okay_focused) {
    dialog_ = true;
    dialog_okay_ = okay_focused;
    dialog_body_ = body;
    dialog_slot_ = selected_;
    at(groups_, Group::Dialog).start(false);
}

void PauseMenu::close_dialog() {
    at(groups_, Group::Dialog).start(true);
    dialog_ = false;
    sounds_.push_back(Sound::WbAccept);
}

bool PauseMenu::dialog_visible() const {
    return dialog_ || groups_[static_cast<std::size_t>(Group::Dialog)].playing;
}

// Root OnCross 0x630460 (jump table 0x6310F8).
void PauseMenu::pc_options_closed() {
    if (!external_block_) return;
    external_block_ = false;           // 0x5A9ACA: 0x965C21 = 0
    sounds_.push_back(Sound::PsAccept);  // 0x630BA5: FE_PS_Accept after the call returns
}

void PauseMenu::root_cross(const Context& context) {
    if (dialog_) {
        if (dialog_okay_) {
            switch (dialog_slot_) {
            case 7: commands_.push_back(Command::ExitMission); break;
            case 8: commands_.push_back(Command::ToggleHero); break;
            case 5: commands_.push_back(Command::Unlockables); break;
            default: break;
            }
        }
        close_dialog();
        return;
    }
    const auto enter = [&](int target) {
        sounds_.push_back(Sound::PsAccept);
        start_transition(target);
    };
    switch (selected_) {
    case 0: if (!context.goals_blocked) enter(3); break;
    case 1: if (!context.save_blocked) enter(4); break;
    case 2: enter(5); break;
    case 3:
        commands_.push_back(Command::PcOptions);
        external_block_ = true;  // 0x5A6D70 writes 0x965C21 = 1
        break;
    case 4: enter(7); break;
    case 5:
        if (context.save_blocked) break;
        if (context.in_mission) open_dialog(kBodyUnlockables, false);
        else {
            commands_.push_back(Command::Unlockables);
            active_ = Menu::Unlockables;
        }
        break;
    case 6: enter(8); break;
    case 7:
        if (context.in_mission) open_dialog(kBodyExitMission, false);
        else commands_.push_back(Command::ExitGame);
        break;
    case 8:
        if (context.story_ready && !context.in_mission && !context.hero_switch_blocked) {
            sounds_.push_back(Sound::PsAccept);
            commands_.push_back(Command::ContinueStory);
        } else if (!context.hero_switch_blocked)
            open_dialog(context.hero == 1 ? kBodySpideyToVenom : kBodyVenomToSpidey, true);
        break;
    case 9:  // the blank slot resumes (OnTriangle) unless the viewer offered recovery
        if (context.can_recover()) {
            sounds_.push_back(Sound::PsAccept);
            commands_.push_back(Command::ReturnToBugle);
        } else start_transition(21);
        break;
    case kPhotoSlot:
        if (context.photo_available) {
            sounds_.push_back(Sound::PsAccept);
            commands_.push_back(Command::PhotoMode);
        }
        break;
    default: break;
    }
}

void PauseMenu::subpage_input(Button button, const Context& context) {
    // Each sub-page writes the transition target (+0x48) and MakeActive(1).
    int back = -1, resume = -1;
    switch (active_) {
    case Menu::Status: {
        back = 12;
        resume = 17;                                       // 0x61D3F0 / 0x61D4C0
        const int rows = StatusPage::rows(static_cast<StatusMode>(status_mode_));
        // FE_PS_UDScroll (0x8951AC) only when the element changed.
        if (button == Button::Up && status_cursor_.up(rows)) sounds_.push_back(Sound::PsUdScroll);
        if (button == Button::Down && status_cursor_.down(rows)) sounds_.push_back(Sound::PsUdScroll);
        // The bar under the page reads RESUME; a click there runs 0x61D4C0
        // (0x62AD8C). INFERENCE: the accept key does the same.
        if (button == Button::Cross && status_cursor_.nav) button = Button::Start;
        break;
    }
    case Menu::SaveLoad: back = 13; resume = 18; break;    // INFERENCE (0x6360E0 delegates)
    case Menu::Options: back = 14; resume = 19; break;     // 0x62AF30 stores 0xE; Start INFERENCE
    case Menu::MessageLog: {
        back = 15;
        resume = 20;                                       // 0x631E50 / 0x6200B0
        if (log_entry_open_) {
            // The big box is up (+0xF4): the accept key closes it (0x631BFA);
            // Start is ignored (0x6200B9). INFERENCE: back closes it too.
            if (button != Button::Cross && button != Button::Triangle) return;
            log_entry_open_ = false;
            sounds_.push_back(Sound::PsAccept);
            return;
        }
        if (button == Button::Up && log_cursor_.up(context.log_messages,kLogVisibleRows)) sounds_.push_back(Sound::PsUdScroll);
        if (button == Button::Down && log_cursor_.down(context.log_messages,kLogVisibleRows)) sounds_.push_back(Sound::PsUdScroll);
        if (button == Button::Cross) {                      // 0x631B70
            if (log_cursor_.nav) button = Button::Start;    // 0x631B97
            else log_entry_open_ = context.log_messages > 0;
        }
        break;
    }
    case Menu::Credits: back = 16; break;                  // INFERENCE
    case Menu::Controller: back = 10; resume = 11; break;  // 0x61EAD0 / 0x61EB10
    case Menu::Unlockables:
        if (button == Button::Triangle) active_ = Menu::Root;  // INFERENCE
        return;
    default: return;
    }
    if (button == Button::Triangle && back >= 0) start_transition(back);
    else if (button == Button::Start && resume >= 0) start_transition(resume);
}

void PauseMenu::input(Button button, const Context& context) {
    if (active_ != Menu::Root) {
        if (active_ != Menu::Transition && active_ != Menu::None) subpage_input(button, context);
        return;
    }
    if (external_block_) return;  // 0x965C21
    switch (button) {
    case Button::Up:
    case Button::Down: {
        if (dialog_) return;
        // OnUp 0x61BD00 / OnDown 0x61BE10: wrap 0..9, skip 8 when 0x5BAF50.
        const int step = button == Button::Up ? -1 : 1;
        const int slots = context.photo_available ? kRootSlots+1 : kRootSlots;
        // Insert Photo Mode ahead of the optional recovery/blank slot.
        const auto slot_at = [&](int index) {
            if (!context.photo_available || index < kRootSlots-1) return index;
            return index == kRootSlots-1 ? kPhotoSlot : kRootSlots-1;
        };
        int next = slot_at(selected_);
        do {
            next = (next+step+slots)%slots;
        } while (slot_at(next) == 8 && context.hero_switch_blocked);
        selected_ = slot_at(next);
        sounds_.push_back(Sound::PsUdScroll);
        break;
    }
    case Button::Left:
    case Button::Right:
        // OnLeft 0x61BA50 / OnRight 0x61BBA0 act on the dialog only.
        if (!dialog_) return;
        dialog_okay_ = !dialog_okay_;
        sounds_.push_back(Sound::WbLrScroll);
        break;
    case Button::Cross: root_cross(context); break;
    case Button::Triangle:  // OnTriangle 0x630390
        if (dialog_) close_dialog();
        else start_transition(21);
        break;
    case Button::Start:  // OnStart 0x61BF40: target 0x15 regardless of the dialog
        start_transition(21);
        break;
    }
}

PauseMenu::Pages PauseMenu::pages() const {
    Pages p;
    if (active_ == Menu::Root) { p.root = true; return p; }
    if (active_ != Menu::Transition) { p.page = active_; return p; }
    switch (target_) {
    case 0: case 21: p.root = true; break;
    case 1: case 2: case 3: case 12: p.root = true; p.page = Menu::Status; break;
    case 4: case 5: case 13: p.root = true; p.page = Menu::SaveLoad; break;
    case 6: case 14: p.root = true; p.page = Menu::Options; break;
    case 7: case 15: p.root = true; p.page = Menu::MessageLog; break;
    case 8: case 16: p.root = true; p.page = Menu::Credits; break;
    case 9: case 10: p.page = Menu::Options; p.overlay = Menu::Controller; break;
    case 11: p.page = Menu::Controller; break;
    case 17: p.page = Menu::Status; break;
    case 18: p.page = Menu::SaveLoad; break;
    case 19: p.page = Menu::Options; break;
    case 20: p.page = Menu::MessageLog; break;
    default: break;
    }
    return p;
}

// Root Draw 0x61BF80.
std::array<RootText,9> PauseMenu::root_texts(const Context& context) const {
    std::array<RootText,9> texts{};
    for (int i = 0; i < 9; ++i) {
        auto& t = texts[static_cast<std::size_t>(i)];
        t.name = kRootTexts[i];
        t.label = kRootLabels[static_cast<std::size_t>(i)];
        const bool selected = selected_ == i;
        t.color = selected ? kSelected : kUnselected;
        t.scale = selected ? kSelectedScale : 1.0f;
        t.visible = true;
    }
    if (!context.in_mission) texts[7].label = kExitGameLabel;
    if (context.goals_blocked) {
        texts[0].color = kDisabled;
        texts[0].scale = 1.0f;  // 0x61C221
    }
    if (context.story_distance_remaining) {
        texts[8].color = kDisabled;
        texts[8].scale = 1.0f;
    }
    texts[8].visible = !context.hero_switch_blocked || context.story_distance_remaining != 0;
    return texts;
}

DrawList root_draw_list() { return {span_of(kRootQuads), span_of(kRootTexts)}; }
DrawList dialog_draw_list() { return {span_of(kDialogQuads), span_of(kDialogTexts)}; }
DrawList nav_draw_list() { return {span_of(kNavQuads), span_of(kNavTexts)}; }

DrawList page_draw_list(Menu page, int hero) {
    switch (page) {
    case Menu::Status: return {span_of(kStatusQuads), span_of(kStatusTexts)};
    case Menu::Options: return {span_of(kOptionsQuads), span_of(kOptionsTexts)};
    case Menu::Controller:
        return {span_of(kControllerQuads), hero == 2 ? span_of(kControllerVenomTexts) : span_of(kControllerSpideyTexts)};
    case Menu::SaveLoad: return {span_of(kSaveQuads), span_of(kSaveTexts)};
    case Menu::MessageLog: return {span_of(kMessageQuads), span_of(kMessageTexts)};
    default: return {};
    }
}

QuadUse quad_use(std::string_view name) {
    if (contains(kRootQuads, name)) return QuadUse::Root;
    if (contains(kDialogQuads, name)) return QuadUse::Dialog;
    if (contains(kNavQuads, name)) return QuadUse::NavBar;
    for (const auto& extra : kExtraQuads)
        if (extra.name == name) return extra.use;
    if (prefixed(name, "pm_all_")) return QuadUse::Frame;
    if (contains(kStatusQuads, name)) return QuadUse::Status;
    if (contains(kOptionsQuads, name)) return QuadUse::Options;
    if (contains(kControllerQuads, name)) return QuadUse::Controller;
    if (contains(kSaveQuads, name)) return QuadUse::SaveLoad;
    if (contains(kMessageQuads, name)) return QuadUse::MessageLog;
    if (contains(kNotOnPc, name)) return QuadUse::NotOnPc;
    // The Xbox / GameCube controller layouts: no PC Load references them.
    if (prefixed(name, "pm_opt_cont_XB_") || prefixed(name, "pm_opt_cont_GC_")) return QuadUse::NotOnPc;
    return QuadUse::Unaccounted;
}

}  // namespace openusm::world::pause

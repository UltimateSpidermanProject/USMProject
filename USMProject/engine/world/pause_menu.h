#pragma once

// U22: the retail in-game pause menu (PauseMenuSystem, ctor 0x647E50,
// vtable 0x893E00) over the panel "pause_menu_interface" (GAME.PCPACK,
// type 18: 175 quads, 170 texts, 6 PanelAnimFile groups).
//
// This module ports the STATE MACHINE only: which menu is active, the
// transition menu (vtable 0x893FE8) that plays the six animation groups
// between pages, the root menu's selection / dialog logic and the retail
// draw lists of every page. The viewer owns the panel, the fonts and the
// strings; it asks this module what to draw and with which colour/scale.
//
// Evidence: every value carries its retail address. A value without one is
// tagged INFERENCE or UNKNOWN.

#include <array>
#include <cstdint>
#include <string_view>
#include <utility>
#include <vector>

#include "world/message_log.h"
#include "world/pause_status.h"

namespace openusm::world::pause {

// PanelAnimFile groups of pause_menu_interface, cached by the transition
// menu's Load 0x61C640 at +0x30..+0x44. Durations are the panel's own
// (corpus: 0x3F555556, 0x3EBBBBBC, 0x3EEEEEEF, 0x40488889, 0x3E6EEEEF,
// 0x3E2AAAAB).
enum class Group : std::size_t {
    Splash = 0,         // root splash slides in / out (0.833 s)
    Frame = 1,          // pm_all frame bars to the 110 band (0.367 s)
    Page = 2,           // sub-page elements slide from x+620 (0.467 s)
    CityBand = 3,       // pm_all_back_02/02a/02b scroll, looped (3.133 s)
    OptionsToControls = 4,  // options -> controller slide (0.233 s)
    Dialog = 5,         // splash dialog pop 0.25->1.25->0.8->1 (0.167 s)
};
constexpr std::size_t kGroupCount = 6;

// PanelAnimFile runtime (fields +0x14..+0x2D) and its update 0x628A40.
struct AnimGroup {
    float duration = 0;   // +0x14 / +0x20
    float time = 0;       // +0x18
    bool reverse = false; // +0x24
    bool loop = false;    // +0x28
    bool playing = false; // +0x2D
    // Last sampled clip time (after the reverse mapping) and the order of
    // that sample. INFERENCE: the track vfunc +0x20 semantics are UNKNOWN, so
    // an element keeps the pose of the group that animated it last.
    float sample = 0;
    bool sampled = false;
    std::uint64_t stamp = 0;

    // Start (transition OnActivate 0x6392B0 writes +0x18/+0x1C = 0,
    // +0x24 = reverse, +0x28 = loop, +0x2D = 1).
    void start(bool reverse_play, bool looping = false);
    // 0x617260: clears +0x2D.
    void stop() { playing = false; }
    // 0x628A40. dt above 0.0833333 (0x895724) is clamped to 0x3DAAAA7E.
    void tick(float dt, std::uint64_t& clock);
};

// FEMenuSystem menu indices of PauseMenuSystem (ctor 0x647E50).
enum class Menu : int {
    None = -1,
    DialogText = 0,   // fe_dialog_text 0x60D570 (text_box_big panel, not pm_*)
    Transition = 1,   // pause_menu_transition, vtable 0x893FE8
    Root = 2,         // pause_menu_root 0x60E590, vtable 0x893F38
    Status = 3,       // goals / awards / stats 0x60FF30, vtable 0x8940A0
    Options = 4,      // options_display 0x61D970, vtable 0x894150
    Controller = 5,   // 0x610AD0, vtable 0x894200
    SaveLoad = 6,     // save_load_display 0x62B820, vtable 0x8942B0
    MessageLog = 7,   // message_log 0x611BD0, vtable 0x8943D8
    Unlockables = 8,  // 0x614020 (its own panel; UNKNOWN here)
    Credits = 9,      // base FEMenu 0x60AA90 (content UNKNOWN)
};

enum class Button { Up, Down, Left, Right, Cross, Triangle, Start };

// Sounds by retail string_hash global (hash_globals: 0x96B728 FE_PS_UDScroll,
// 0x96B718 FE_WB_LRScroll, FE_PS_Accept, FE_WB_Accept, 0x96BAB8 FE_PS_IN,
// 0x96BAB4 FE_PS_OUT).
enum class Sound { PsUdScroll, WbLrScroll, PsAccept, WbAccept, PsIn, PsOut };
std::string_view sound_name(Sound sound);

// What the game outside the menu must do.
enum class Command {
    Resume,       // FEMenuSystem Deactivate 0x60BEE0 (MakeActive(-1), unpause)
    ExitMission,  // root OnCross, slot 7 + OKAY: progression_mission_aborted()
    ExitGame,     // root OnCross, slot 7 outside a mission: 0x922908 = 2
    ToggleHero,   // root OnCross, slot 8 + OKAY: toggle_hero()
    PcOptions,    // root OnCross, slot 3: 0x5A6D70 (PC options; sets 0x965C21)
    Unlockables,  // root OnCross, slot 5: MakeActive(8) / 0x61C520
    ContinueStory,
    ReturnToBugle,  // optional viewer recovery action in free roam only
    PhotoMode,
};

// Game state the root menu reads. Retail sources:
struct Context {
    // 0x5BAF30 && !0x5C5940 && 0x5C58D0: label EXIT MISSION (265) instead of
    // EXIT GAME (266); exiting then asks for confirmation (body 267), and so
    // does slot 5 (0x630C8A, body 270).
    bool in_mission = false;
    // 0x5BAF50: slot 8 (SWITCH HERO) is skipped by Up/Down and not drawn.
    bool hero_switch_blocked = false;
    // 0x5C5920: CITY GOALS greyed (0xFF808080) and not enterable.
    bool goals_blocked = false;
    // 0x5BAF30 && !0x5C58D0 (S01 and S02): SAVE GAME (0x630A2F) and
    // UNLOCKABLES (0x630C9D) do nothing. No colour tells: the root's Draw
    // greys slot 1 never and slot 5 only with 0x5C5920 too (0x61C233), which
    // S01 and S02 are not.
    bool save_blocked = false;
    // Hero id at 0x95C770->+0x230->+0x8C->+0x420: 1 Spider-Man, 2 Venom.
    int hero = 1;
    int log_messages = 0;  // MessageLog::count()
    bool offer_recovery = false;
    bool story_ready = false;  // viewer extension, never set for a running script
    bool photo_available = false;
    unsigned story_distance_remaining = 0;
    bool can_recover() const { return offer_recovery && !in_mission; }

    // The mission manager's running script (+0x40, its name +8) and the shared
    // variable g_mission_type (0x5BAFF0). VERIFIED:
    //  * 0x5C58D0: neither "s01_fathers_pride" nor "s02_workout", which can
    //    only be left with EXIT GAME;
    //  * 0x5C5940: type 1 (the city's events) other than "lm_storm_races";
    //  * 0x5C5920: type 4, the combat tours.
    void set_mission(std::string_view script, int mission_type);
};

// Root text colours (bytes B,G,R,A pushed to FEText vt+0xA4).
constexpr std::uint32_t kSelected = 0xFFE6D03Fu;   // 0x63B4xx / Draw 0x61BF80
constexpr std::uint32_t kUnselected = 0xFFC87238u;
constexpr std::uint32_t kDisabled = 0xFF808080u;
constexpr std::uint32_t kGrey = 0xFFC8C8C8u;       // GAMEPAUSED / dialog body
constexpr float kSelectedScale = 1.2f;              // 0x3F99999A

// Global text ids (GLOBALTEXT, type 48) used by the root Load 0x63B2E0.
constexpr std::array<unsigned,9> kRootLabels{275, 260, 258, 259, 273, 263, 297, 265, 261};
constexpr unsigned kExitGameLabel = 266, kGamePaused = 253, kNoWay = 254, kOkay = 255;
constexpr unsigned kBodyExitMission = 267;
constexpr unsigned kBodySpideyToVenom = 271, kBodyVenomToSpidey = 272;
constexpr unsigned kMessageLogHeader = 274;          // 0x63D7DF push 0x112
constexpr unsigned kControllerVenom = 117, kControllerSpidey = 118;  // 0x61EB8D / 0x61EBD7

constexpr int kRootSlots = 10;  // b0 wraps 0..9; 9 is the blank "resume" slot
constexpr int kPhotoSlot = kRootSlots;
inline constexpr int kPhotoPosition = 6;

// One root text, as the root Draw 0x61BF80 sets it.
struct RootText {
    std::string_view name;   // pm_splash_text_01..09
    unsigned label;          // global text id
    std::uint32_t color;
    float scale;
    bool visible;
};

class PauseMenu {
public:
    PauseMenu();

    // FEMenuSystem Activate 0x60BE90 with the transition target 0.
    void open(const Context& context);
    // 0x62E4D0 then the active menu's Update.
    void update(float dt, const Context& context);
    void input(Button button, const Context& context);
    // Enter a transition target directly (0..21, see transition()).
    void start_transition(int target);
    // The PC options dialog (0x5A6D70) sets 0x965C21 which blocks root input;
    // the viewer clears it when its options screen closes.
    void set_external_block(bool blocked) { external_block_ = blocked; }
    // The PC options screen returned. Retail 0x5A6D70 is modal: it clears
    // 0x965C21 itself (0x5A9ACA) and returns into the root OnCross at
    // 0x630B66, which restores render state and then plays FE_PS_Accept
    // (string_hash 0x96B9E4, 0x630BA5..0x630BF9 -> 0x60B960). The root stays
    // active and +0xB0 (slot 3) is untouched; no transition is started.
    void pc_options_closed();

    Menu active() const { return active_; }
    bool is_open() const { return active_ != Menu::None; }
    int target() const { return target_; }
    int selected() const { return selected_; }
    bool dialog() const { return dialog_; }
    bool dialog_okay() const { return dialog_okay_; }
    unsigned dialog_body() const { return dialog_body_; }
    int status_mode() const { return status_mode_; }  // 0x62AA50 argument
    const StatusCursor& status_cursor() const { return status_cursor_; }
    const StatusCursor& log_cursor() const { return log_cursor_; }
    bool log_entry_open() const { return log_entry_open_; }  // message log +0xF4
    bool save_mode() const { return save_mode_; }      // true save, false load
    const AnimGroup& group(Group g) const { return groups_[static_cast<std::size_t>(g)]; }
    const std::array<AnimGroup,kGroupCount>& groups() const { return groups_; }

    std::vector<Sound> take_sounds() { return std::exchange(sounds_, {}); }
    std::vector<Command> take_commands() { return std::exchange(commands_, {}); }

    // Which menus the transition (or the active menu) draws this frame,
    // transition Draw 0x62A8E0 (table 0x62AA08).
    struct Pages { bool root = false; Menu page = Menu::None; Menu overlay = Menu::None; };
    Pages pages() const;

    // Root page content for this frame.
    std::array<RootText,9> root_texts(const Context& context) const;
    bool hilite_visible() const { return selected_ != 9; }
    // Dialog boxes are drawn while +0xF8 is set or the Dialog group plays.
    bool dialog_visible() const;
    bool dialog_buttons_visible() const { return dialog_visible() && !dialog_no_buttons_; }

private:
    void make_active(Menu menu);
    void panel_update(float dt);
    void transition_activate();
    void transition_update();
    void root_cross(const Context& context);
    void open_dialog(unsigned body, bool okay_focused);
    void close_dialog();
    void subpage_input(Button button, const Context& context);

    std::array<AnimGroup,kGroupCount> groups_{};
    std::uint64_t clock_ = 0;
    Menu active_ = Menu::None;
    int target_ = 0;              // transition +0x48
    bool closing_started_ = false;  // transition +0x4C
    int selected_ = 0;            // root +0xB0
    bool dialog_ = false;         // root +0xF8
    bool dialog_okay_ = false;    // root +0xF9
    bool dialog_no_buttons_ = false;  // root +0x2D (UNKNOWN when set)
    unsigned dialog_body_ = 0;
    int dialog_slot_ = -1;
    int status_mode_ = 0;
    StatusCursor status_cursor_{};
    StatusCursor log_cursor_{};
    bool log_entry_open_ = false;
    bool save_mode_ = true;
    bool external_block_ = false;
    std::vector<Sound> sounds_;
    std::vector<Command> commands_;
};

// Retail draw lists, in Draw call order. Quads first, then texts.
struct Names {
    const std::string_view* first = nullptr;
    std::size_t count = 0;
    const std::string_view* begin() const { return first; }
    const std::string_view* end() const { return first+count; }
    std::size_t size() const { return count; }
};
struct DrawList {
    Names quads, texts;
};
DrawList root_draw_list();          // root Load 0x63B2E0 / Draw 0x61BF80
DrawList dialog_draw_list();        // pm_splash_dialog_box_* (G5)
DrawList nav_draw_list();           // LoadAll 0x6430F0
DrawList page_draw_list(Menu page, int hero);  // Loads 0x63B890 .. 0x641D20

// Where a panel quad is used. NotOnPc: the XB/GC controller layouts, the
// PS2 controller rows 03/04 and the upgrade sub-head boxes are in the panel
// but no PC Load references them (VERIFIED: no push of their string).
enum class QuadUse { Root, Dialog, Frame, Status, Options, Controller, SaveLoad, MessageLog, NavBar, NotOnPc, Unaccounted };
QuadUse quad_use(std::string_view name);

}  // namespace openusm::world::pause

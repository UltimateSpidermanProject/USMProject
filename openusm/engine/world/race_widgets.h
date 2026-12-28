#pragma once

// N20: the HUD widgets of the city races, ported from USM.exe. State only: the
// natives call the methods and the viewer draws the panels. VERIFIED, PC_EXE:
//  * RaceMeter (IGOFrontEnd +0x1C, panel "race_meter", script natives
//    distance_race_widget_*): setup 0x643860, turn 0x61A850, types 0x60CFC0,
//    hero 0x60CFF0, rival 0x60D070, update 0x62FE40, draw 0x60CF40;
//  * RaceAnnouncer (+0x38, panel "race_announcer", bring_up_race_announcer
//    0x6726B0): setup 0x645AD0, start 0x622A50, update 0x632AB0;
//  * MedalBox (+0x34, panel "medals_interface", bring_up_medal_award_box
//    0x6726E0): setup 0x6458D0, open 0x622730, close 0x6228B0, update
//    0x632980, draw 0x6229A0;
//  * PursuitMeter (+0x4C, panel "mg_hotpursuit_indicator", script natives
//    show_ 0x6725B0, raise_ 0x6725F0 and lower_hotpursuit_indicator_level
//    0x672610): setup 0x647CB0, show 0x6282A0, raise 0x615C90, lower 0x615CB0,
//    update 0x641795, draw 0x628350;
//  * ScoreWidget (+0x50, panel "highscoretracking", show_score_widget
//    0x672520, set_score_widget_score 0x672570): setup 0x647D30, show
//    0x6283D0, set 0x615CF0, update 0x633900.
// Both bring_up natives are latent: the first call starts the widget, the next
// ones only finish once running() is false.

namespace openusm::world {

class RaceMeter {
public:
    static constexpr const char* kPanel = "race_meter";
    static constexpr const char* kOpenSound = "FE_RACE_METER_OPEN";    // 0x8950F8
    static constexpr const char* kCloseSound = "FE_RACE_METER_CLOSE";  // 0x8950E4
    static constexpr float kSlideSeconds = 1.0f / 3.0f;                // panel group 0
    enum class Hero { SpiderMan, Venom };
    enum class Rival { SpiderMan, Torch, Venom };

    // Every call restarts group 0, forwards or backwards; the caller plays the
    // matching sound.
    void turn(bool on) noexcept { on_ = on; slide_ = 0; }
    // 0 for a value out of range.
    void set_types(int hero, int rival) noexcept;
    void set_hero_pos(float share) noexcept;   // clamped to 0..1
    void set_rival_pos(float share) noexcept;
    void step(float seconds) noexcept;

    [[nodiscard]] bool on() const noexcept { return on_; }
    [[nodiscard]] bool visible() const noexcept { return on_ || slide_ < kSlideSeconds; }
    [[nodiscard]] float panel_time() const noexcept { return on_ ? slide_ : kSlideSeconds - slide_; }
    [[nodiscard]] Hero hero() const noexcept { return hero_; }
    [[nodiscard]] Rival rival() const noexcept { return rival_; }
    [[nodiscard]] float hero_pos() const noexcept { return hero_pos_; }
    [[nodiscard]] float rival_pos() const noexcept { return rival_pos_; }
    // The panel's quads for the types: an icon that runs along the bar from its
    // rest place to that of rm_detail_05, over a fixed plate.
    [[nodiscard]] const char* hero_icon() const noexcept;
    [[nodiscard]] const char* hero_back() const noexcept;
    [[nodiscard]] const char* rival_icon() const noexcept;
    [[nodiscard]] const char* rival_back() const noexcept;

private:
    bool on_ = false;
    float slide_ = kSlideSeconds, hero_pos_ = 0, rival_pos_ = 0;
    Hero hero_ = Hero::SpiderMan;
    Rival rival_ = Rival::SpiderMan;
};

class RaceAnnouncer {
public:
    static constexpr const char* kPanel = "race_announcer";
    static constexpr float kSeconds = 2.0f;  // panel group 0
    // ra_text_READY, _SET and _GO, in color (200,200,200).
    static constexpr unsigned kTextReady = 0x1A5, kTextSet = 0x1A6, kTextGo = 0x1A7;

    void start() noexcept { running_ = true; time_ = 0; }
    void step(float seconds) noexcept;
    // It also pauses the game (0x54FBE0 / 0x53A880) and keeps the zoomed-out
    // map closed (+0x5C6).
    [[nodiscard]] bool running() const noexcept { return running_; }
    [[nodiscard]] float panel_time() const noexcept { return time_; }

private:
    bool running_ = false;
    float time_ = 0;
};

class MedalBox {
public:
    static constexpr const char* kPanel = "medals_interface";
    static constexpr const char* kOpenSound = "FE_MD_IN";    // 0x8954B0
    static constexpr const char* kCloseSound = "FE_MD_OUT";  // 0x8954BC
    static constexpr float kSlideSeconds = 1.0f / 6.0f;      // panel group 0
    static constexpr float kPressSeconds = 1.0f;             // "PRESS ~cross ..." shows after it
    static constexpr unsigned kTextMedal = 0x19F;            // + medal
    static constexpr unsigned kTextWon = 0x1A3, kTextPress = 0x1A4;

    // 0 bronze, 1 silver, 2 gold, 3 ultimate; false (nothing opens) otherwise.
    bool open(int medal) noexcept;
    // `accept`: the accept button is down. True when this closes the box: the
    // caller plays kCloseSound. The button counts from the first frame.
    bool step(float seconds, bool accept) noexcept;

    [[nodiscard]] bool running() const noexcept { return running_; }
    // The game stays paused until the box has left the screen, which is after
    // running() turns false.
    [[nodiscard]] bool pauses_game() const noexcept { return visible(); }
    [[nodiscard]] bool visible() const noexcept { return running_ || closing_; }
    [[nodiscard]] float panel_time() const noexcept { return closing_ ? kSlideSeconds - slide_ : slide_; }
    [[nodiscard]] bool press_visible() const noexcept { return visible() && press_ <= 0; }
    [[nodiscard]] int medal() const noexcept { return medal_; }
    [[nodiscard]] const char* image() const noexcept;

private:
    bool running_ = false, closing_ = false;
    float slide_ = kSlideSeconds, press_ = 0;
    int medal_ = 0;
};

// The last two are set up when their pack (PK_VMG_HOT_PURSUIT) comes in, so a
// new script starts with new ones. Both keep the original's quirk: a show()
// during the leaving animation does not cancel it.
class PursuitMeter {
public:
    static constexpr const char* kPanel = "mg_hotpursuit_indicator";
    static constexpr const char* kFrame = "mg_hp_indicator_frame";
    static constexpr const char* kBar = "mg_hp_indicator_bar_use";
    static constexpr const char* kFlash = "mg_hp_indicator_anim_only";
    static constexpr float kSlideSeconds = 0.4f;  // panel group 0
    static constexpr int kMaxLevel = 6;           // 0x615C9F; five fill the bar

    void show(bool on) noexcept;
    void raise() noexcept { if (on_ && level_ < kMaxLevel) ++level_; }
    void lower() noexcept { if (on_ && level_ > 0) --level_; }
    void step(float seconds) noexcept;

    [[nodiscard]] bool visible() const noexcept { return on_; }
    [[nodiscard]] int level() const noexcept { return level_; }
    // The part of the bar shown, from the left: level * 0.2 [0x8930E4], 0..1.
    [[nodiscard]] float fill() const noexcept;
    [[nodiscard]] float panel_time() const noexcept { return backwards_ ? kSlideSeconds - slide_ : slide_; }

private:
    bool on_ = false, leaving_ = false, backwards_ = false;
    int level_ = 0;
    float slide_ = 0;
};

class ScoreWidget {
public:
    static constexpr const char* kPanel = "highscoretracking";
    static constexpr const char* kText = "highscore_01";
    static constexpr float kSlideSeconds = 0.1f;  // panel group 0
    static constexpr int kLimit = 9999999;        // 0x615D02
    static constexpr float kCountRate = 4.0f;     // [0x8930C0]: a change takes 1/4 s

    void show(bool on) noexcept;  // on: the score starts at 0 again
    void set(int score) noexcept;
    void step(float seconds) noexcept;

    [[nodiscard]] bool visible() const noexcept { return on_; }
    [[nodiscard]] int shown() const noexcept { return shown_; }
    [[nodiscard]] int score() const noexcept { return target_; }
    [[nodiscard]] float panel_time() const noexcept { return backwards_ ? kSlideSeconds - slide_ : slide_; }

private:
    bool on_ = false, leaving_ = false, backwards_ = false;
    int shown_ = 0, target_ = 0, from_ = 0;
    float slide_ = 0;
};

struct RaceHud {
    RaceMeter meter;
    RaceAnnouncer announcer;
    MedalBox medal;
    PursuitMeter pursuit;
    ScoreWidget score;
};

}  // namespace openusm::world

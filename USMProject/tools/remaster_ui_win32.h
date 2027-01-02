#pragma once
#include "controller_state.h"

// Remastered interface: a visual layer only.
//
// The viewer keeps the retail state machines (front end, pause menu, saves,
// missions, unlockables) and describes what they show with the plain structs
// below; Painter draws them with antialiased GDI+ shapes and text at the
// window's own resolution. Nothing here reads or changes game state, and the
// retail drawing stays available (option "Interfaz remasterizada").
//
// Layout units are 1920x1080, centred in the window. Texts are wide strings;
// *words* between asterisks are highlighted and [A] draws a button.
// NATIVE: no retail address backs this file.

#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

#include "format/dds_image.h"

namespace openusm::remaster {

using Image = format::DdsImage;

enum class Sign { None, Warning, Info, Token, Medal, Save, Goal, Exit, Suit, Call, Sound, Pad, Keys, Picture, Display,
                  Interface, Credits };
enum class Theme { Spider, Venom, Rival, Carnage };

struct Hint { std::wstring key, label; };
struct PhotoHud {
    Theme theme = Theme::Spider;
    std::wstring title, pose, status, framing, pose_controls;
    std::optional<float> position;
    bool failed = false;
    std::vector<Hint> actions;
};
// Clickable area in window pixels; `id` is the row the caller gave it.
struct Zone { float left, top, right, bottom; int id; };
inline constexpr int kPreviousTabZone = 1900, kNextTabZone = 1901;
inline constexpr int kWearSuitZone = -101, kWornSuitZone = -102, kTurnSuitZone = -103;
inline constexpr int kSliderZone = 3000;  // + the row: the track of its slider
inline constexpr int kOptionSectionZone = 4000;

struct Health {
    float value = 1, recent = 0;  // recent: the trail of the last hits
    float pulse = 0;              // 0..1, beats while the hero is nearly out
    float length = 1;             // of the bar itself: Spider-Man's grows with his health level
    Theme theme = Theme::Spider;
    const Image* portrait = nullptr;
};
struct Note { std::wstring title, body, extra; Sign sign = Sign::Goal; };
struct Tip { std::wstring title, body; Sign sign = Sign::Info; std::wstring key{}; };  // key: what closes it
struct Dialog {
    std::wstring title, body, left, right;  // an empty right leaves one answer
    bool left_selected = false;
    Sign sign = Sign::Warning;
};
struct Track {
    float hero = 0, rival = -1;
    Theme theme = Theme::Spider;
    const Image* hero_portrait = nullptr;
    const Image* rival_portrait = nullptr;
};
struct ChaseTrack {
    float progress = 0;
    float reveal = 0;
    Theme hero = Theme::Spider;
    const Image* hero_portrait = nullptr;
    const Image* target_portrait = nullptr;
    bool unknown_quarry = false;
};

struct Hud {
    std::optional<Health> hero, boss, third;  // third: an ally's, painted under the hero's
    bool room_for_boss = false;  // the boss bar is painted apart, keep its place
    float retail_above = 0;      // the objective goes below this, under retail widgets
    float edge_inset = 0;        // extra horizontal margin in layout units
    float map_space = 0;         // width beside the minimap in layout units, zero when hidden
    bool map_left = true;
    std::optional<Note> objective;
    std::optional<Tip> tip;        // these two are painted apart, as cards
    std::optional<Dialog> dialog;
    std::optional<Track> track;
    std::optional<ChaseTrack> chase;
    std::wstring subtitle, timer, score;
    int alert = -1;  // 0..5: how many of the pursuit's five marks are lit
};

struct Row {
    enum class Kind { Command, Value, Slider, Keys };
    std::wstring label, value;
    Kind kind = Kind::Command;
    float level = 0;
    std::array<std::wstring,3> keys;
    bool enabled = true;
    int id = 0;
};

// Title, main menu, pause root and other plain lists over the city.
struct Menu {
    std::wstring small_title, title;
    std::vector<Row> rows;
    std::size_t selected = 0;
    Theme theme = Theme::Spider;
    std::optional<Note> card;
    std::wstring status, status_extra, prompt, notice;
    std::vector<Hint> hints;
    bool wordmark = false;
};

struct Category { std::wstring label; Sign sign = Sign::None; };
enum class OptionExample {
    City, Light, Shadow, Outline, Detail, Distance, Sky, Fog, Rain, Traffic, Pedestrians, Glow,
    Screen, Smooth, Frames, Sync, Memory, Hud, Margin, MapSide, Map, Caption, FineText, FineArt, Enemy, Hero, Boss, Timer,
    Menus, Gallery, Loading, Dialog, Audio, Vibration, TurnX, TurnY, Sensitivity, Keys, Speed, Language, Unlocks
};
struct OptionSample {
    std::wstring value;
    float amount = 0;
    unsigned mode = 0;
    std::array<std::wstring,3> keys{};
    bool operator==(const OptionSample& other) const {
        return value == other.value && amount == other.amount && mode == other.mode && keys == other.keys;
    }
};
struct OptionComparison {
    OptionExample example = OptionExample::City;
    OptionSample before, after;
    std::array<const Image*,2> captures{};
    bool keep_edges = false, changed = false;
};
struct OptionSection { const wchar_t* name; std::size_t first, count; };
struct Options {
    std::wstring title, heading;
    std::vector<Category> categories;
    std::size_t category = 0;
    bool choosing_category = false;
    std::vector<Row> rows;
    std::size_t selected = 0, first = 0, visible = 9;
    int column = -1;  // chosen key column
    std::array<std::wstring,3> column_titles;
    Theme theme = Theme::Spider;
    std::wstring help_title, help, action, notice;
    Sign sign = Sign::Info;
    std::vector<OptionSection> sections;
    std::size_t section = 0;
    std::optional<OptionComparison> comparison;
    std::vector<Hint> hints;
};

struct Slot { std::wstring name, detail, date; float progress = -1; bool used = false; };
struct Saves {
    std::wstring title, heading, help_title, help, action;
    std::vector<Slot> slots;
    std::size_t selected = 0;
    std::vector<Hint> hints;
};

struct Letters { std::wstring title, name; std::size_t cursor = 0; std::wstring notice; std::vector<Hint> hints; };

// Red-tab screens: characters, costumes, covers, landmarks, concept art, goals.
struct Tile {
    const Image* image = nullptr;
    bool locked = false, equipped = false;
    // The suit gallery assigns the palette independently of the save slot.
    enum class Style { Arachnoman, Peter, Hood, Classic, Black, Wrestling, Venom, Emblem, Mod };
    Style style = Style::Mod;
    std::wstring label{};
    bool mod = false;
};
struct SuitGoal { std::wstring label; int value, target; };
struct Fact { std::wstring label, value; };
struct Gallery {
    enum class Form { Portrait, Wide, Covers, Suits };
    std::vector<std::wstring> tabs;
    std::size_t tab = 0;
    Form form = Form::Portrait;
    const Image* big = nullptr;
    bool big_locked = false;
    std::vector<Tile> tiles;
    std::vector<SuitGoal> requirements;
    Hint wear, turn;
    std::size_t first_row() const {
        const auto total = (tiles.size()+columns-1)/columns;
        const auto row = selected/columns;
        return std::min(row > rows/2 ? row-rows/2 : 0,total > rows ? total-rows : 0);
    }
    std::size_t worn_index = 0;
    std::wstring worn_name;  // for the current hero when the active tile is off screen
    struct SuitMods {
        std::size_t enabled = 0, disabled = 0, errors = 0, replacements = 0;
        bool safe_mode = false;
    } suit_mods;
    std::vector<std::wstring> track_names; // bonus index
    std::size_t selected = 0, columns = 5, rows = 4;
    std::wstring name, badge, info, counter, notice;
    std::vector<Fact> facts;
    std::wstring previous_key = L"LB", next_key = L"RB";
    std::vector<Hint> hints;
    Theme theme = Theme::Spider;
};

struct Goal { std::wstring label, note, value; float progress = 0; };
struct Goals {
    std::vector<std::wstring> tabs;
    std::size_t tab = 0;
    std::wstring current_title, current;
    std::vector<Goal> goals;
    std::wstring side_title;  // with no goals the messages take the wide side
    std::wstring previous_key = L"LB", next_key = L"RB";
    std::vector<std::wstring> messages;
    std::vector<Hint> hints;
};

// The city map (M) and the icons it shares with the minimap.
enum class Pin { Hero, Venom, Mission, Goal, Race, RaceGoal, Storm, StormGoal, Combat, CombatGoal, Citizen, Enemy, Boss,
                 Hospital, Event, Dot };
struct Map {
    struct Filter { std::wstring label; std::optional<Pin> pin; int count = -1; bool on = true, locked = false; };
    struct Clock {
        float hour = 12;             // 0..24
        int mode = 1, over = 0;      // 1 cycle, 2 day, 3 sunset, 4 night, 5 rain; the zone under the mouse
        bool locked = false;         // the story owns the hour
        std::wstring phase, note, advance_key;
    };
    std::wstring title, legend, place_label, place, tip, tip_note;
    std::vector<Filter> filters;
    std::size_t selected = 0;
    bool focus = false;              // the keys move over the legend
    int over = -1;                   // the row under the mouse
    Clock clock;
    std::vector<Hint> hints;
};
// A marker of the minimap, in shares of its picture. `foot`: where it touches the ground.
struct MiniPin {
    Pin pin = Pin::Dot;
    float x = 0, y = 0, foot = 0, angle = 0, ring = 0, ring_alpha = 0;
    std::uint32_t color = 0;
    friend bool operator==(const MiniPin& a, const MiniPin& b) {
        const auto all = [](const MiniPin& p) { return std::tie(p.pin,p.x,p.y,p.foot,p.angle,p.ring,p.ring_alpha,p.color); };
        return all(a) == all(b);
    }
};

struct CreditLine { std::wstring text; float y = 0, scale = 1; bool heading = false; };

class Painter {
public:
    static constexpr float kTrack = 280, kTrackPast = 20;  // a slider's length, and how far past it the mouse still takes it
    Painter();
    ~Painter();
    Painter(const Painter&) = delete;
    Painter& operator=(const Painter&) = delete;

    // Starts a transparent window-sized picture.
    void set_prompt_layout(pad::PromptLayout layout);
    void mods_prompts(bool tools);
    void begin(unsigned width, unsigned height);
    // Same, but only a layout rectangle of that window. Returns the window
    // pixel of its corner.
    std::array<int,2> begin_area(unsigned window_width, unsigned window_height, float x, float y, float w, float h);
    // Straight-alpha RGBA, valid until the next begin().
    const Image& finish();
    [[nodiscard]] const std::vector<Zone>& zones() const;

    // Covers the window with a picture (cropped to fit), under a tint.
    void backdrop(const Image& image, std::uint32_t tint = 0, bool contain = false);
    void tint(std::uint32_t argb);
    // static menu skyline only, before drawing the active rows.
    struct Skyline { unsigned width = 0, height = 0; std::vector<std::uint32_t> pixels; };
    void menu_skyline(const Image& image, Skyline& background);
    // A picture at a window pixel rectangle (retail widgets kept as they are).
    void picture(const Image& image, float left, float top, float width, float height);
    // The minimap: `map` is the retail map without its frame; `marks` its
    // compass and markers, reaching `spread` (shares of the map) past each
    // side. Keep the same inset at either bottom corner.
    static constexpr float kMapX = 8, kMapY = 806, kMapWidth = 312, kMapHeight = 248;
    void minimap(const Image& map, const Image& marks, std::array<float,2> spread, const std::vector<MiniPin>& pins = {},
                 bool map_changed = true, bool marks_changed = true, bool left = true);

    // The city map, in pieces that repaint on their own: the page under the
    // icons (veil, grid, title, rail), then each panel in its area.
    static constexpr float kMapRailX = 1822, kMapRailTop = 502, kMapRailFoot = 832, kMapRow = 56;
    static constexpr std::array<float,4> kMapClock{1384,38,486,264}, kMapPlace{60,98,700,96}, kMapHeightMark{0,0,124,56},
                                          kMapHints{0,986,1920,90};
    static constexpr int kMapZoneFilter = 100, kMapZoneMode = 200, kMapZoneAdvance = 210, kMapZoneLevel = 300,
                         kMapZoneIn = 310, kMapZoneOut = 311;
    static std::array<float,4> map_filters_area(const Map& view) {
        return {50,226,400,66+24+kMapRow*static_cast<float>(view.filters.size())};
    }
    void map(const Map& view);
    void map_hints(const Map& view);
    void map_filters(const Map& view);
    void map_clock(const Map& view);
    void map_place(const Map& view);
    void map_height(const std::wstring& text);
    std::array<float,2> map_tip_size(const Map& view);
    void map_tip(const Map& view);
    void map_compass(float radius);
    // One icon alone, in a square picture.
    const Image& pin(Pin which, unsigned pixels);
    const Image& pin_ring(unsigned pixels);

    // A separate chase card still reserves its space above the timer and score.
    void hud(const Hud& view, bool draw_chase = true);
    void photo_hud(const PhotoHud& view);
    // One health bar alone, inside kBarWidth x kBarHeight at its top corner.
    static constexpr float kBarWidth = 672, kBarHeight = 204;
    void health(const Health& view, bool boss);
    void title(const Menu& view);
    void menu(const Menu& view);
    void options(const Options& view);
    void mods_rect(float,float,float,float,std::uint32_t,bool); // MODS: page and bars
    void mods_label(const std::wstring&,float,float,float,float,std::uint32_t); // MODS: type
    void saves(const Saves& view);
    void letters(const Letters& view);
    void gallery(const Gallery& view);
    void goals(const Goals& view);
    void credits(const std::vector<CreditLine>& lines, const std::vector<Hint>& hints);
    void legal(const std::wstring& text);
    void loading(const std::wstring& heading, const std::wstring& name, float seconds);
    // A question and a tip, alone: their caller moves them. area() is the
    // layout rectangle (x, y, w, h) each of them needs.
    void dialog(const Dialog& view);
    void tip(const Tip& view);
    std::array<float,4> area(const Dialog& view);
    std::array<float,4> area(const Tip& view);
    void fps(const std::vector<std::wstring>& lines);

    // The font families in use, for the log.
    [[nodiscard]] std::string font_report() const;

private:
    struct State;
    std::unique_ptr<State> s_;
};

// Retail strings are Latin-1.
std::wstring latin(std::string_view text);
// "CALIDAD GENERAL" -> "Calidad general", keeping acronyms and names.
std::wstring sentence(std::wstring text);

}  // namespace openusm::remaster

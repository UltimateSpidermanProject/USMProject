#pragma once

// N20 / U26: the zoomed-out city map (IGOZoomOutMap, IGO +0x44, and its panel
// "zoom_map" in GAME.PCPACK), ported from USM.exe. The map is the real city
// seen from above by the free ("marky") camera, with panel icons on top.
//
// Evidence (VERIFIED, PC_EXE, unless marked):
//  * Toggle 0x638570: input action 0x73 (0x6386E0, device axis 0x15 at
//    0x605812). Opening saves the game camera and its look point (0x619270)
//    and sends the camera to height 500 (0x619550); closing (0x6194A0) brings
//    it back over the saved position, then down.
//  * Zoom 0x619550: levels 1..4, camera height level * 500 (0x883C74).
//  * Camera step 0x57AB90: every frame the camera covers 1/speed of the way
//    to its target, at least half a metre; speed 5, or 2.5 on the way down.
//  * Pan 0x63A760: level * 5 m per frame along the view's axes, kept within
//    x -1300..600 and z -1600..1600 (0x895C14..0x895C20).
//  * Icons 0x632360 and 0x636210, legend 0x62CC00 / 0x621410 / 0x621860 /
//    0x621A80 / 0x6125E0, altitude bar 0x632020.
// INFERENCE: one retail frame is 1/30 s (kFrame); the port steps at that rate.

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace openusm::world::zoom_map {

using Vec3 = std::array<float, 3>;

inline constexpr float kFrame = 1.0f / 30.0f;
inline constexpr float kLevelHeight = 500.0f;     // 0x883C74
inline constexpr int kMinLevel = 1, kMaxLevel = 4;  // 0x61956B
inline constexpr float kPan = 5.0f;               // 0x871BD8, 0x87EAD0
inline constexpr float kSmallIconHeight = 1850.0f;  // 0x8930D0
inline constexpr float kIconShrink = 0.25f;       // 0x96B4A0 = 1 / 4 (0x854330)
inline constexpr std::string_view kSlideIn = "FE_MM_SLIDE_IN", kSlideOut = "FE_MM_SLIDE_OUT",
                                  kZoomSound = "FE_GENERIC_LRSCROLL";

// Panel text ids (globaltext, not the script part).
inline constexpr unsigned kTextLegend = 11, kTextResume = 3;  // nav bar, 0x6363BE / 0x6363D3
inline constexpr unsigned kTextAll = 426, kTextSpiderMan = 427, kTextVenom = 428, kTextCitizen = 429,
                          kTextEnemy = 430, kTextBoss = 431, kTextCombat = 432, kTextHospital = 433,
                          kTextMission = 434, kTextRace = 435, kTextStorm = 436;

// color32 values of the legend, as 0xAARRGGBB (byte 0 is blue).
inline constexpr unsigned kLegendColor = 0xFFC87238u;     // 0x636281
inline constexpr unsigned kSelectedColor = 0xFFE6D03Fu;   // 0x6362E7, also the altitude text 0x645503

enum class Icon {
    Hero, Citizen, Enemy, MissionStart, MissionWaypoint, RaceStart, RaceWaypoint, StormStart, StormWaypoint,
    Hospital, Boss, Venom, Combat, CombatWaypoint, MedalIndicator,
};
// "zm_icon_0500_<name>" (40 x 40) or "zm_icon_2000_<name>" (14 x 14).
[[nodiscard]] std::string icon_quad(Icon icon, bool small);

// 0x636210's jump table 0x636A18: the minimap dot types that have an icon.
[[nodiscard]] std::optional<Icon> dot_icon(int type) noexcept;
// 0x6367B7: token_def types 4 and 5 are races, 6 combat tours, 8 storm races.
[[nodiscard]] std::optional<Icon> token_icon(int token_type) noexcept;
// 0x632360: the legend row that hides the icon.
enum class Filter { All, Hero, Citizen, Enemy, Mission, Race, Storm, Boss, Hospital, Combat };
inline constexpr std::size_t kFilterCount = 10;
[[nodiscard]] Filter icon_filter(Icon icon) noexcept;

// Icon scale above 500 m (0x6323A5): 1 - (height / 500 - 1) / 4. Above 1850 m
// the small icons show instead, unscaled.
[[nodiscard]] float icon_scale(float height) noexcept;

struct LegendRow {
    unsigned text = 0;
    std::optional<Icon> icon;
    Filter filter = Filter::All;
};
struct LegendState {
    bool venom = false;         // hero type 2 (0x62CC64)
    bool mission = false;       // 0x612760: a mission runs and g_mission_status != 2
    int mission_type = -1;      // g_mission_type (0x5BAFF0); 4 = story mission
};
[[nodiscard]] std::vector<LegendRow> legend(const LegendState& state);
[[nodiscard]] std::optional<Icon> activity_start(std::string_view script) noexcept;
// OpenCity also runs background scripts through its mission manager.
[[nodiscard]] LegendState roam_legend(bool venom, std::string_view script, int type,
                                      int status, bool mapped_objective) noexcept;

struct Input {                  // one frame; the buttons are edges
    bool toggle = false;        // action 0x73
    bool close = false;         // action 0x63
    bool zoom_in = false;       // action 0x60; toggles the row in the legend
    bool zoom_out = false;      // action 0x62
    bool legend = false;        // action 0x61
    float pan_x = 0, pan_y = 0; // right and up, -1..1
    float drag_x = 0, drag_y = 0;  // mouse drag in pixels (0x638AD0)
};

struct Pose {
    Vec3 eye{}, look{}, up{0, 1, 0};
};

// A selected start lives only in the current city. No mission is started
// and no script-owned markers or save data are changed by selecting it.
struct Destination {
    Icon icon;
    Vec3 position;
    [[nodiscard]] int minimap_type() const noexcept;
};

class ZoomMap {
public:
    // True while the camera belongs to the map (+0x5C4 or +0x5C3, 0x55F320).
    [[nodiscard]] bool active() const noexcept { return open_ || moving_; }
    // The panel shows only until the way back starts (0x634369).
    [[nodiscard]] bool open() const noexcept { return open_; }
    [[nodiscard]] int level() const noexcept { return level_; }
    [[nodiscard]] const Pose& pose() const noexcept { return pose_; }
    [[nodiscard]] float height() const noexcept { return pose_.eye[1]; }
    [[nodiscard]] bool legend_visible() const noexcept { return legend_visible_; }
    [[nodiscard]] std::size_t selected() const noexcept { return selected_; }
    [[nodiscard]] const std::vector<LegendRow>& rows() const noexcept { return rows_; }
    [[nodiscard]] bool shows_starts() const noexcept { return shows_starts_; }
    [[nodiscard]] const std::optional<Destination>& destination() const noexcept { return destination_; }
    [[nodiscard]] bool tracking(const Destination& d) const noexcept;
    bool toggle_destination(const Destination& d) noexcept;
    void update_destination(const Vec3& hero, bool activity_started) noexcept;
    [[nodiscard]] bool shown(Filter filter) const noexcept { return filters_[static_cast<std::size_t>(filter)]; }
    // Seconds since the legend highlight or the altitude splash restarted.
    [[nodiscard]] float highlight_time() const noexcept { return highlight_time_; }
    // The splash shows while the camera rests at a level's height (0x632180).
    [[nodiscard]] std::optional<float> splash_time() const noexcept { return splash_time_; }

    void start(const Pose& game_camera, const Vec3& hero, const LegendState& legend);
    // `right` and `up` are the view's axes. Advances whole retail frames.
    void step(const Input& input, float seconds, const Vec3& right, const Vec3& up);
    [[nodiscard]] std::vector<std::string_view> take_sounds();
    void reset() noexcept { *this = {}; }

private:
    void set_level(int level);
    void close();
    void toggle_row();
    void scroll_legend(float axis);
    void frame(const Input& input, const Vec3& right, const Vec3& up);
    bool approach();

    bool open_ = false, moving_ = false, returning_ = false;  // +0x5C4, +0x5C3, +0x5C7
    int level_ = 0;                                           // +0x5B0
    float speed_ = 5.0f;                                      // +0x5C8
    Pose pose_{}, saved_{};
    Vec3 target_{}, look_target_{};                           // +0x578, +0x584
    std::vector<LegendRow> rows_;
    bool shows_starts_ = true;
    std::optional<Destination> destination_;
    std::array<bool, kFilterCount> filters_{true, true, true, true, true, true, true, true, true, true};  // UI +0x1E4
    bool legend_visible_ = false;                             // UI +0x230
    std::size_t selected_ = 0;                                // UI +0x1DC
    float repeat_ = 0, highlight_time_ = 0, accumulator_ = 0;
    Input pending_{};  // buttons and drag not yet seen by a retail frame
    int shown_height_ = -1;
    std::optional<float> splash_time_;
    std::vector<std::string_view> sounds_;
};

}  // namespace openusm::world::zoom_map

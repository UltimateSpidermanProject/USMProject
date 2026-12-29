#pragma once

// In-game HUD widgets recovered from USM.exe (IGOFrontEnd, 0x648B40):
//   * thug_health (IGO +0x28): the skull / health bar over enemies (U05);
//   * entity_tracker / POI icons (IGO +0x54): minimap dots and the arrow
//     target (U26, U27);
//   * the 3D US_ARROW guidance entity (U27);
//   * FEMultiLineText::MakeBox word wrap (U28).
// Every rule carries its retail address. Tags: VERIFIED (read from the
// code), INFERENCE (reasoned), UNKNOWN.

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace openusm::world::hud {

using Vec3 = std::array<float, 3>;

// ---------------------------------------------------------------------------
// thug_health (ctor 0x61B530, Init 0x644250, Update 0x6301F0, Draw 0x61B7D0)
// ---------------------------------------------------------------------------

// The panel and its five icons, looked up by Init 0x644250 (VERIFIED strings
// 0x898418..0x8983BC). Object layout: +4 panel, +8 green, +0xC yellow,
// +0x10 red, +0x14 skull, +0x18 web.
inline constexpr std::string_view kThugHealthPanel = "healthbar_thug";
inline constexpr std::array<std::string_view, 5> kThugHealthIcons{
    "thug_health_green", "thug_health_yellow", "thug_health_red", "thug_health_skull", "thug_health_web"};

inline constexpr int kThugHealthSlotCount = 30;         // 0x61B53F, 0x60E3BE: 30 slots of 0x1C bytes
inline constexpr int kThugWebBlinkDefaultPeriod = 20;   // 0x60E3D4 (alloc) and 0x61B96F (not unconscious)
inline constexpr int kThugWebBlinkMinimumPeriod = 4;    // 0x61B942
inline constexpr float kThugWebBlinkPeriodScale = 20.0f;  // 0x889854
inline constexpr double kThugRedBelow = 0.33;           // double 0x895180
inline constexpr double kThugYellowBelow = 0.66;        // double 0x895178

enum class ThugIcon : std::uint8_t { Green, Yellow, Red, Skull, Web };

// The per-entity inputs Draw 0x61B7D0 reads from the damage_interface
// (entity vtable +0x118) and the AI state.
struct ThugHealthInput {
    float hit_points = 0;        // damage_interface +0x1FC
    float max_hit_points = 0;    // damage_interface +0x204 (bounded max)
    float subdual = 0;           // damage_interface +0x21C
    // The state behind entity vtable +0x48 -> +0xC -> +0x10 has the hash of
    // "unconscious" (global 0x96C2AC). VERIFIED compare; the two floats it
    // reads are state +0x1C and +0x30 (INFERENCE: time in state / duration).
    bool unconscious = false;
    float unconscious_time = 0;      // state +0x1C
    float unconscious_duration = 1;  // state +0x30
};

struct ThugHealthDraw {
    std::array<bool, 5> on{};  // TurnOn (PanelQuad vtable +0x5C) per ThugIcon
    std::optional<int> blink_period;  // written to slot +0x14 on the web path only
};

// Draw 0x61B7D0, the icon selection for one active, visible slot. The web
// icon is lit while blink_counter < period / 2 (integer halving, 0x61B959).
[[nodiscard]] ThugHealthDraw thug_health_draw(const ThugHealthInput& input, int blink_counter) noexcept;

// One slot: +0 active, +1 visible, +0x4 cached world position, +0x10 entity
// handle, +0x14 blink period, +0x18 blink counter.
struct ThugHealthSlot {
    bool active = false;
    bool visible = false;
    std::uint32_t entity = 0;
    Vec3 position{};
    int blink_period = 0;
    int blink_counter = 0;
};

class ThugHealthSlots {
public:
    // 0x60E3B0: first inactive slot -> active, visible, period 20, counter 0.
    // Full table: returns the sentinel -1 (thug_health +0 is set to -1 by the
    // ctor 0x61B536 and the caller compares the slot index against it).
    int allocate() noexcept;
    void release(int slot) noexcept;                          // 0x60E3F0
    void set_entity(int slot, std::uint32_t entity) noexcept;  // 0x60E410
    void set_visible(int slot, bool visible) noexcept;        // 0x618ED6 (byte +1)
    // Update 0x6301F0: for every active, visible slot the counter advances
    // and wraps to 0 once its previous value reached the period.
    void update() noexcept;
    [[nodiscard]] ThugHealthSlot* slot(int index) noexcept;
    [[nodiscard]] const ThugHealthSlot* slot(int index) const noexcept;
    [[nodiscard]] int active_count() const noexcept;

private:
    std::array<ThugHealthSlot, kThugHealthSlotCount> slots_{};
};

// os_developer_options ints 0x3A..0x3C (names 0x936A28.., defaults
// 0x936B58..0x936B60): THUG_HEALTH_UI_SCALE_MIN_DISTANCE = 1,
// _MAX_DISTANCE = 11, _MIN_PERCENT = 25 (x 0.01, 0x870F1C).
struct ThugHealthScaleOptions {
    int min_distance = 1;
    int max_distance = 11;
    int min_percent = 25;
};

// 0x61B5AF..0x61B74E: the icon scale from the hero-to-entity distance.
[[nodiscard]] float thug_health_scale(float distance, const ThugHealthScaleOptions& options = {}) noexcept;

// 0x60E470: the world point the widget is projected from.
//   BIP01 HEAD (0x95B9DC) found       -> head position, y + 0.9 (0x87EB6C)
//   else entity vtable +0x64 true     -> origin, y + vtable+0x28() * 0.5 (0x870D44)
//   else                              -> origin, y + 1.2 (0x87EB80)
[[nodiscard]] Vec3 thug_health_anchor(const Vec3& origin, const std::optional<Vec3>& head,
                                      const std::optional<float>& radius) noexcept;

// The widget is an overlay. Check the camera's sightline to the icon and its
// owner so neither a wall nor a low cover that hides the owner leaks the icon.
[[nodiscard]] bool thug_health_visible(const Vec3& eye, const Vec3& anchor, const std::optional<Vec3>& head,
                                       const std::function<bool(const Vec3&, const Vec3&)>& line_clear);

// ---------------------------------------------------------------------------
// entity_tracker POI icons (0x63AB90 / 0x641120 set_type, jump table 0x63AE64)
// ---------------------------------------------------------------------------

struct Rgb {
    std::uint8_t r = 0, g = 0, b = 0;
};

// The icon tint per poi type (0..19), else (200,200,200). color32 byte 0 is
// blue: SetColor 0x616310 stores the dword unchanged as the quad's D3DCOLOR
// vertex colour (0x77ADC0, 0x783300; declaration 0x973950 has type 4 =
// D3DDECLTYPE_D3DCOLOR). The medal colours 0x937B2C..0x937B38 (bronze,
// silver, gold) agree. VERIFIED.
[[nodiscard]] Rgb poi_icon_color(int type) noexcept;
// 0x63AD70: type 0 uses mini_map_items "map_icon_spidey" (minimap widget
// +0x378); every other type "map_icon_others" (+0x37C).
[[nodiscard]] std::string_view poi_icon_quad(int type) noexcept;
// 0x63AD98: types 15 and 16 add a second item with "minimap_ring" (+0x380).
[[nodiscard]] bool poi_icon_has_ring(int type) noexcept;
// 0x641225 -> 0x618E60 -> 0x618E6E: set_poi_icon always asks for the health
// widget, and the widget is granted only when the poi type is 2.
[[nodiscard]] bool poi_icon_grants_health_widget(int type) noexcept;

struct EntityTracker {
    std::uint32_t entity = 0;
    int poi_type = 2;             // poi object +0x20; 0x640F10 starts at 2
    bool poi_active = false;      // tracker +0x8, set_poi_active 0x6774F0 -> 0x60BC90
    bool mini_map_active = true;  // dot +0x24, set_mini_map_active 0x677370
    int health_slot = -1;         // tracker +0xC
};

// IGO entity_tracker_manager (+0x54). The CHUCK natives of class 12 forward
// here (mission_natives table, operator() addresses in the comments).
class EntityTrackers {
public:
    explicit EntityTrackers(ThugHealthSlots& slots) noexcept : slots_(&slots) {}
    std::uint32_t create(std::uint32_t entity);              // create_entity_tracker 0x677650
    void destroy(std::uint32_t tracker);                     // destroy_entity_tracker
    void set_poi_icon(std::uint32_t tracker, int type);      // 0x677480 -> 0x641120
    void set_poi_active(std::uint32_t tracker, bool on);     // 0x6774F0 -> 0x60BC90
    void set_mini_map_active(std::uint32_t tracker, bool on);  // 0x677370
    void set_health_widget_active(std::uint32_t tracker, bool on);  // 0x677570 -> 0x618E60
    [[nodiscard]] const EntityTracker* find(std::uint32_t tracker) const;
    [[nodiscard]] const std::vector<std::pair<std::uint32_t, EntityTracker>>& all() const { return trackers_; }
    // 0x62EE10: the first tracker (list order) with poi_active whose entity
    // is alive gives the arrow target; 0x62EEB0 raises manager +0x4C, the
    // flag 0x635670 needs to show US_ARROW.
    [[nodiscard]] std::optional<std::uint32_t> arrow_target(
        const std::function<bool(std::uint32_t)>& alive) const;

private:
    EntityTracker* get(std::uint32_t tracker);
    void health_widget(EntityTracker& tracker, bool on);
    ThugHealthSlots* slots_;
    std::uint32_t next_ = 1;
    std::vector<std::pair<std::uint32_t, EntityTracker>> trackers_;
};

// ---------------------------------------------------------------------------
// US_ARROW (entity_tracker_manager draw 0x635670, called by 0x55D8DD)
// ---------------------------------------------------------------------------

inline constexpr std::string_view kUsArrowEntity = "US_ARROW";  // 0x895A2C, looked up by 0x5E0D40
inline constexpr float kUsArrowForward = 2.0f;   // 0x63581A: forward row doubled
inline constexpr float kUsArrowUp = 0.7f;        // 0x87EEDC times the up row
inline constexpr float kUsArrowSpinRate = 3.0f;  // 0x87EBC4 rad/s (0x635593)
inline constexpr float kUsArrowSpinWrap = 6.2831854820251465f;  // 0x87EE00

// The arrow's position: hero translation + 2 * forward row (po +0x20)
// + 0.7 * up row (po +0x10). VERIFIED 0x6357E0..0x635887.
[[nodiscard]] Vec3 us_arrow_position(const Vec3& hero, const Vec3& hero_up, const Vec3& hero_forward) noexcept;
// 0x635570: the spin angle (global 0x96BA78) advances by dt * 3 unless the
// byte 0x9682E0 +0x16C is set (INFERENCE: game paused), and is stored as 0
// once it exceeds 2 pi.
[[nodiscard]] float us_arrow_spin(float angle, float dt, bool paused) noexcept;
// Local +z aims at the target, with the fixed up/down frames from 0x5BDFE0.
// The subsequent spin (0x5BD480) rotates about that local z axis.
[[nodiscard]] std::array<float, 16> us_arrow_transform(const Vec3& position, const Vec3& target, float spin) noexcept;

// ---------------------------------------------------------------------------
// FEMultiLineText::MakeBox 0x62EAD0 - word wrap
// ---------------------------------------------------------------------------

// Splits at " -\n\r" (0x895888). A '-' or ' ' delimiter stays at the end of
// its word ("-" 0x88F740, " " 0x87AE54); '\n' forces a break after the word.
// A word starting with "\f[" (0x895884) switches the font (atoi of the rest,
// stored in +0x18) and loses its first 4 characters. A word that would make
// the line wider than max_width starts a new line. Each committed line is
// trimmed of " \n\t\r" (0x891264). Font 6 lays out nothing (0x62EAEB).
// The measure callback is 0x628D10 (font, scale +0x3C, +0x6C): it gets the
// word and the current font.
struct WrappedText {
    std::vector<std::string> lines;
    int final_font = 0;
};
[[nodiscard]] WrappedText make_box_lines(std::string_view text, float max_width, int font,
                                         const std::function<float(std::string_view, int)>& measure);

// SetText 0x633AB0 after MakeBox: the text keeps min(lines, +0x84) lines
// (0x633B80..0x633B95); MakeBox stores no line past +0x84 either.
[[nodiscard]] std::size_t make_box_kept_lines(std::size_t lines, std::uint32_t max_lines) noexcept;

// Line layout 0x6182D0, in the 640x480 panel space. Flag 0x10 left aligns
// at x0, 0x20 right aligns, else the line is centred; 0x40 puts line 0's
// top at y0, 0x80 puts the last line's bottom at y0, else the block is
// centred on y0. spacing is +0x74; glyph_height is the height of " "
// (0x87AE54) at the text's scale, divided by screen_height / 480
// (0x97268C, 0x88E878). The 0x965BDC bias is subtracted from y.
struct TextLineOrigin {
    float x, y;
};
[[nodiscard]] TextLineOrigin text_line_origin(std::size_t index, std::size_t count, float line_width, float x0,
                                              float y0, float spacing, float glyph_height,
                                              std::uint32_t flags) noexcept;

// The big text box (Init 0x643DE9..0x643E1C: +0x7C tb_body_text_generic_EMPTY,
// +0x80 tb_body_text_scroll_EMPTY). Its SetText 0x60D960 lays the text out
// in the scroll text and keeps it there (+0xA0 = 1) when it has more lines
// than the generic text keeps (+0x84, getter 0x43D9C0); otherwise the text
// goes to the generic text. The small box's SetText 0x60D440 has no switch.
[[nodiscard]] bool dialog_uses_scroll_text(std::size_t lines, std::uint32_t generic_max_lines) noexcept;

// U28 VERIFIED: the scroll text's window (fe_dialog_text, vtable 0x893E78).
// The text is clipped to the tb_body_text_scroll_template quad (Draw
// 0x60D881, scissor 0x76B6D0 with +0xEC..+0xF8), and the bars, arrows and
// spider are drawn unless it has exactly 5 lines (+0xA1, 0x60DA6B), which fit.
// SetText 0x60D960 puts the spider (+0xD8) back at its first place. Up and
// down (0x61B2C0, 0x61B3C0) set +0xA2 / +0xA3 until released (0x60D910), and
// each Update 0x62FEE0 then moves the spider 4 (0x8930C0) between its own
// quad (+0xB8) and tb_scroll_spider_icon_end_marker (+0xC8).
inline constexpr std::size_t kDialogWindowLines = 5;
inline constexpr float kDialogScrollStep = 4.0f;  // layout units per 1/30 s frame
[[nodiscard]] constexpr bool dialog_has_scroll_bar(std::size_t lines) noexcept { return lines != kDialogWindowLines; }
// The spider's distance from its first place after `frames` of holding a
// direction (-1 up, 1 down).
[[nodiscard]] float dialog_scroll_move(float at, int direction, float frames, float travel) noexcept;
// 0x6300B7..0x630123: how far the text is moved, 0 at the top and
// window - text height (0x617E80: glyph height + (lines - 1) * spacing) at
// the end.
[[nodiscard]] float dialog_scroll_offset(float at, float travel, float text_height, float window) noexcept;

// The threat assessment meter (fe +0x24, ctor 0x6199E0, panel "tam_poi" loaded at
// 0x643400): what marks whom a script asks to rescue, with the time he has left
// as a ring that empties clockwise from three o'clock. At most four at once.
inline constexpr std::size_t kThreatMeterSlots = 4;
inline constexpr std::array<const char*, 4> kThreatGauges{"TAM_meter_gauge_01", "TAM_meter_gauge_02", "TAM_meter_gauge_03",
                                                          "TAM_meter_gauge_04"};
// 0x61A1D8..0x61A32E with TAM_SCALE_MIN_DISTANCE 1, MAX_DISTANCE 11 and
// MIN_PERCENT 50 (developer options 0x37..0x39, defaults at 0x936B4C).
[[nodiscard]] float threat_meter_scale(float distance) noexcept;
// 0x60CB10: another value of this is another FE_TAM_COUNTDOWN (0x619B20).
[[nodiscard]] int threat_meter_tick(float state) noexcept;
inline constexpr float kThreatRingerState = 0.3f;  // +0x10: FE_TAM_RINGER once under it
// Quarter `gauge` (0..3) at `state`, 0x62F240: nothing to change (Full), not drawn
// (Hidden), or a wedge. Its leading corner has gone `edge` of the way to the outer
// one or, past the outer corner, both are `edge` of the way to the trailing one.
struct ThreatGauge {
    enum class Shape { Full, Hidden, Outer, Trailing } shape = Shape::Full;
    float edge = 0;
};
[[nodiscard]] ThreatGauge threat_meter_gauge(float state, std::size_t gauge) noexcept;
// The corners {centre, leading, outer, trailing} of each gauge's quad (PCPACK_DIRECTORY).
inline constexpr std::array<std::array<std::size_t, 4>, 4> kThreatCorners{{{1, 0, 2, 3}, {1, 0, 2, 3}, {2, 3, 1, 0}, {2, 3, 1, 0}}};
// 0x619CE0: where the icon goes. `right`, `up`, `ahead` are the point in the
// camera's axes, `tan_x`, `tan_y` half the picture's. Off the picture it stays at
// the edge with the arrow on, which points left at angle 0. `extra` widens a
// picture wider than the 640 units.
struct ThreatPlace {
    float x = 0, y = 0;
    std::optional<float> arrow;
};
[[nodiscard]] ThreatPlace threat_meter_place(float right, float up, float ahead, float tan_x, float tan_y,
                                             float extra = 0) noexcept;

}  // namespace openusm::world::hud

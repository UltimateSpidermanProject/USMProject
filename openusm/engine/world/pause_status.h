#pragma once

// U24: the pause menu's status page (0x60FF30, vtable 0x8940A0): AWARDS,
// GAME STATS and CITY GOALS over the values of game_data_meat. The rows, the
// texts, the cursor and the scroll are ported from USM.exe; the page itself
// is drawn by the viewer. A value without an address is tagged.

#include <array>
#include <cstddef>
#include <functional>
#include <string>
#include <string_view>

namespace openusm::world::pause {

enum class StatusMode : int { Awards = 0, Stats = 1, Goals = 2 };  // +0xEC, 0x62AA50

inline constexpr int kStatusVisibleRows = 6;  // +0xFC = 2 .. +0x100 = 7 (0x60FF30)

// game_data_meat fields by the name set_game_info_num / get_game_info_num
// use (0x573AE0 / 0x575930) and their offset inside the meat.
struct StatusField {
    std::string_view name;
    std::size_t offset;  // game_settings offset - 0x340
};
extern const std::array<StatusField,17> kAwardFields;       // 0x60EEA0: bytes +0x3AE..+0x3BE
extern const std::array<StatusField,21> kStatFields;        // 0x60F530: dwords +0x3C0..+0x410
extern const std::array<StatusField,4> kGoalCounts;         // +0x414..+0x420
extern const std::array<StatusField,4> kGoalMaxima;         // +0x424..+0x430
extern const std::array<StatusField,4> kGoalTotalCounts;    // +0x434..+0x440
extern const std::array<StatusField,4> kGoalTotalMaxima;    // +0x444..+0x450
// Rows 5..9 and 15..17 are floats, truncated (0x822160) before printing.
[[nodiscard]] bool stat_is_float(int row) noexcept;

// WEB_FLUID_USED (+0x3E4): the hero's combat_state adds 0.1 (0x573AA0 at
// 0x457398) every time it makes a queued combat move the current one.
inline constexpr float kFluidPerMove = 0.1f;

// MILES_LOCOMOTION_JUMPED (+0x404, 0x573A40): when jump_state ends (0x449FA0)
// in one of the four super jump types (15..18), the distance from the jump's
// first position (0x469BA4) without its part along the actor's up.
class SuperJumpDistance {
public:
    using Vec3 = std::array<float,3>;
    // Once a step: whether the actor is in jump_state, the jump's type now,
    // its position and its up. Returns the metres to add.
    [[nodiscard]] float step(bool jumping, int jump_type, const Vec3& position, const Vec3& up) noexcept;

private:
    bool jumping_ = false;
    int type_ = 0;
    Vec3 first_{};
};

// The page's cursor. `first` is +0x128, `row` +0x110 (the element) and
// `nav` +0x12C (the focus is on the bar under the page).
struct StatusCursor {
    int first = 0;
    int row = 0;
    bool nav = false;

    // 0x62AA50: a page opens on its first row.
    void reset() noexcept { *this = {}; }
    // OnUp 0x61D0F0 / OnDown 0x61D250. The retail pair only handles the six
    // rows on screen: with a longer list the element runs past the window
    // while the highlight wraps (down), and up from the bar indexes a text
    // past the table. The mouse scrolls it (0x61D880 / 0x61D8E0). NATIVE: here
    // the keys use those two functions at the window's ends.
    // The message log's pair (0x61FCC0 / 0x61FE80) does scroll with the keys,
    // the same way, over eight rows.
    // Returns true when the element changed (the retail pair's sound test).
    bool up(int rows, int visible = kStatusVisibleRows) noexcept;
    bool down(int rows, int visible = kStatusVisibleRows) noexcept;
};

using StatusValue = std::function<double(const StatusField&)>;
using StatusText = std::function<std::string(unsigned)>;  // GLOBALTEXT by id

struct StatusPage {
    StatusMode mode = StatusMode::Awards;
    StatusValue value;
    StatusText text;
    // +0x414.. instead of the totals: a story episode is running and
    // 0x5C5920 is false (0x60F980).
    bool episode_goals = false;

    [[nodiscard]] static int rows(StatusMode mode) noexcept;   // 17 / 21 / 4
    [[nodiscard]] std::string header() const;                  // texts 151 / 223 / 275
    [[nodiscard]] std::string left(int row) const;             // 0x6101B0
    [[nodiscard]] std::string right(int row) const;            // 0x610210
    [[nodiscard]] std::string description(int row) const;      // 0x610290
    [[nodiscard]] bool goal_complete(int row) const;           // 0x60FE80
    // The five scroll quads show only when the list is longer (0x61D747).
    [[nodiscard]] bool scrolls() const noexcept { return rows(mode) > kStatusVisibleRows; }
    // The spider icon's place between the icon and the end marker.
    [[nodiscard]] float scroll_fraction(int row) const noexcept;
};

}  // namespace openusm::world::pause

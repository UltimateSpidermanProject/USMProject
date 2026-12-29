#pragma once

// Glass houses: the boxes a script keeps the hero inside of (.GLS resources,
// key type 39). Outside of them the hero is jumped back with a message.
//
// Ported from the PC executable (USM.exe, image base 0x400000). VERIFIED:
//   * file (handler 0x5730A0): +0 name hash, +8 count, +0x14 count boxes of
//     0x48 bytes: +4 centre, +0x18 three rows, +0x3C half extents;
//   * a point is inside a house when it is inside one of its boxes, each
//     |row . (p - centre)| <= half (0x52BD30, 0x532FA0);
//   * add_glass_house puts a house in one of three lists (0x544120; 0 by
//     default, the city's own is 2) and only the first list that is not empty
//     counts (0x532FF0). With none, every point is inside (0x538570);
//   * glass_house_inode (0x455E40) keeps the last inside position; while the
//     hero is outside and not already in that jump, the locomotion check
//     0x478E5A starts jump type 14 toward it and shows global text 102 for
//     2 s (0x455F00, 0x91F6D0) with FE_Glass_Wall_Fail_1.

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "core/result.h"
#include "world/world_types.h"

namespace openusm::world::glass_house {

inline constexpr std::uint32_t kKeyType = 39;
inline constexpr std::uint32_t kMessageText = 102;  // 0x455F29
inline constexpr float kMessageSeconds = 2.0f;      // 0x91F6D0
inline constexpr const char* kMessageSound = "FE_Glass_Wall_Fail_1";  // 0x87EA48's use at 0x455F75
inline constexpr int kLists = 3;                    // 0x96007C..0x9600AC

struct Box {
    Point center{};
    std::array<Point, 3> rows{};
    Point half{};
};
using House = std::vector<Box>;

[[nodiscard]] Result<House> parse_house(const std::uint8_t* data, std::size_t size);
[[nodiscard]] bool contains(const House& house, const Point& point) noexcept;

// One add_glass_house. `name` is the resource's lower-case name.
struct Entry {
    std::string name;
    int list = 0;
};

// The lists the scripts fill (glass_house_manager).
class Lists {
public:
    void add(const std::string& name, int list);
    void remove(const std::string& name);  // the first one of that name, lists in order (0x5384A0)
    void clear() { entries_.clear(); }
    [[nodiscard]] const std::vector<Entry>& entries() const noexcept { return entries_; }
    // The houses that count now; empty when there is no limit.
    [[nodiscard]] std::vector<std::string> active() const;

private:
    std::vector<Entry> entries_;
};

// The hero's side (glass_house_inode).
struct Watch {
    bool outside = false;
    Point last_inside{};
    float message = 0;  // seconds left

    void step(bool inside, const Point& hero, float seconds) noexcept;
    // 0x478E5A; `returning`: the hero is in a jump of type 14.
    [[nodiscard]] bool jump_back(bool returning) const noexcept { return outside && !returning; }
    void jumped() noexcept;  // 0x455F00 and 0x478E89
};

}  // namespace openusm::world::glass_house

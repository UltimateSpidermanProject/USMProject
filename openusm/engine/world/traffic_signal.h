// N28: retail traffic signals (traffic_signal_mgr), ported from USM.exe.
//
// One global cycle drives every light and every ambient car. There is no
// per-junction signal object and no link from a light entity to a junction:
//   * the manager (state 0x921D74, timer 0x95CAA0, green axis 0x95C86C) is
//     advanced once per frame by world_dynamics_system::frame_advance
//     (0x5583AE, same body as 0x5565F0) and switches state when the timer
//     reaches zero (switch_to_next_state 0x5528D0);
//   * a light entity carries a 0/1 group (traffic_light_interface +0xC,
//     un_mashed at 0x4FC228..0x4FC277) and shows IFL frame 0/1/2 on itself
//     and its LIGHT01 / PEDLIGHT01 children (0x54E020 -> vtable +0x268 =
//     actor::ifl_lock);
//   * a car takes its group from the parity of the junction road it arrives
//     on (road record byte +0x14, 0x6BCCBC) and stops at the lane end while
//     its group is not green (0x6D2647 -> 0x6BCCA0, state 8/9).
// Pure logic module: no I/O, no retail process, no reference source.
#pragma once

#include <cstdint>

namespace openusm::world {

// switch_to_next_state 0x5528D0. VERIFIED: state 1 -> 2 writes 30.0
// (0x552910: 0x41F00000) and flips the green axis (0x5528F9..0x55291A);
// state 2 -> 1 writes 4.0 (0x5528ED: 0x40800000); state 0 changes nothing.
inline constexpr float kTrafficSignalGreenSeconds = 30.0f;
inline constexpr float kTrafficSignalYellowSeconds = 4.0f;
// .data 0x921D74 = 1 (file image); timer 0x95CAA0 and axis 0x95C86C are bss.
inline constexpr int kTrafficSignalInitialState = 1;

// IFL frame a light shows: OBJ_TRFFC_SIGNAL lists signal_01 (red), _02
// (yellow), _03 (green); OBJ_TRFFC_WALK lists walk_02, walk_02, walk_03
// (CITY_ARENA, PCPACK_DIRECTORY; colours read from the DXT1 frames).
inline constexpr int kTrafficLightRed = 0;
inline constexpr int kTrafficLightYellow = 1;
inline constexpr int kTrafficLightGreen = 2;

struct TrafficSignalManager {
    int state = kTrafficSignalInitialState;  // 0x921D74
    int green_axis = 0;                      // 0x95C86C
    float timer = 0;                         // 0x95CAA0
};

// Group of a light: add_traffic_light stores (field_C != 0) (0x54E15A) and
// the update reduces it with (v != 0 && v != 2) (0x55295D..0x55297D).
[[nodiscard]] int traffic_light_group(std::uint32_t interface_value) noexcept;
// Group of a car: (road byte != 0 && road byte != 2) on the road record of the
// junction the lane enters (0x6BCCB7..0x6BCCD1). Road byte +0x14 equals the
// road's index 0..3 in all 1716 CITY_ARENA records (PCPACK_DIRECTORY).
[[nodiscard]] int traffic_road_group(unsigned road) noexcept;

// Frame for a group, the per-light loop of 0x5528D0 (0x55297F..0x5529C2).
[[nodiscard]] int traffic_light_frame(const TrafficSignalManager& signals, int group) noexcept;
// 0x6BCCA0: the car's group is not green.
[[nodiscard]] bool traffic_signal_not_green(const TrafficSignalManager& signals, int group) noexcept;
// 0x6BCCF0: the yellow predicate (true for the green axis in state 1). The
// desired-speed rule (0x6D4C40) tests it only when 0x6BCCA0 returned false,
// which together need state 0: a state the cycle never enters.
[[nodiscard]] bool traffic_signal_yellow(const TrafficSignalManager& signals, int group) noexcept;

// 0x5528D0 without the light loop; the caller then refreshes every
// registered light with traffic_light_frame (lights are rewritten only here,
// and once when registered: add_traffic_light 0x54E178 passes the raw state
// 0x921D74 as the frame).
void switch_traffic_signals(TrafficSignalManager& signals) noexcept;
// 0x5565F0: timer -= dt; at timer <= 0 the timer is clamped to 0 and the
// state switches. Returns true when a switch happened this frame.
bool advance_traffic_signals(TrafficSignalManager& signals, float seconds) noexcept;

}  // namespace openusm::world

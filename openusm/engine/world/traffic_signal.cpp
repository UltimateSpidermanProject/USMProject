#include "world/traffic_signal.h"

namespace openusm::world {

int traffic_light_group(std::uint32_t interface_value) noexcept {
    const std::uint32_t stored = interface_value != 0 ? 1u : 0u;   // 0x54E15C setne
    return stored != 0 && stored != 2 ? 1 : 0;                      // 0x55296B..0x55297D
}

int traffic_road_group(unsigned road) noexcept {
    return road != 0 && road != 2 ? 1 : 0;                          // 0x6BCCBC..0x6BCCD1
}

int traffic_light_frame(const TrafficSignalManager& s, int group) noexcept {
    int frame = kTrafficLightGreen;                                 // ebp = 2 (0x55296B)
    // 0x552984..0x55299C: same axis -> state != 2, other axis -> state != 0.
    if (group == s.green_axis ? s.state != 2 : s.state != 0) frame = kTrafficLightRed;
    // 0x5529B0..0x5529C2: same axis -> state == 1, other axis -> state == 0.
    if (group == s.green_axis ? s.state == 1 : s.state == 0) frame = kTrafficLightYellow;
    return frame;
}

bool traffic_signal_not_green(const TrafficSignalManager& s, int group) noexcept {
    return group == s.green_axis ? s.state != 2 : s.state != 0;     // 0x6BCCD3..0x6BCCE9
}

bool traffic_signal_yellow(const TrafficSignalManager& s, int group) noexcept {
    return group == s.green_axis ? s.state == 1 : s.state == 0;     // 0x6BCD23..0x6BCD39
}

void switch_traffic_signals(TrafficSignalManager& s) noexcept {
    switch (s.state) {                                              // 0x5528D8 sub/dec/dec
    case 1:
        s.state = 2;                                                // 0x552906
        s.timer = kTrafficSignalGreenSeconds;                       // 0x552910
        s.green_axis = s.green_axis == 0 ? 1 : 0;                   // 0x5528FF sete
        break;
    case 2:
        s.state = 1;                                                // 0x5528E3
        s.timer = kTrafficSignalYellowSeconds;                      // 0x5528ED
        break;
    default:
        break;                                                      // state 0: no change
    }
}

bool advance_traffic_signals(TrafficSignalManager& s, float seconds) noexcept {
    s.timer -= seconds;                                             // 0x5565F6
    if (s.timer < 0.0f) s.timer = 0.0f;                             // 0x55660D (0x871780 = 0.0)
    if (s.timer > 0.0f) return false;                               // 0x55662D
    switch_traffic_signals(s);
    return true;
}

}  // namespace openusm::world

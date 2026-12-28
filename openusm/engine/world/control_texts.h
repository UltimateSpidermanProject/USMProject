#pragma once

// NATIVE: the retail texts name the buttons with tokens ("~cross") that the
// game replaces, but the sticks, R3, SELECT and START of the PlayStation pad
// are written out in all five languages, and the PC game left them so. Here
// they become tokens too, for whoever draws the text to put the key in use.
//
// The texts are Latin-1 and in capitals, as in GLOBALTEXT.

#include <string>
#include <string_view>

namespace openusm::world {

inline constexpr std::string_view kMoveToken = "~move";   // the four walking keys
inline constexpr std::string_view kStartToken = "~start", kSelectToken = "~select", kCameraToken = "~r3";

struct ControlTextOptions {
    bool gamepad = false;   // the sticks keep their names
    bool map_left = false;  // the minimap is at the lower left, not the lower right
};

[[nodiscard]] std::string control_texts(std::string_view text, const ControlTextOptions& options = {});

}  // namespace openusm::world

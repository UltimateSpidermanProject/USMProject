// NATIVE: the retail Bink decoder (binkw32.dll) is 32-bit only. A 64-bit viewer
// runs it in movie_bridge32.exe and shares the picture through this block.
#pragma once
#include <windows.h>
#include <cstdint>

namespace openusm::movie_bridge {

inline constexpr std::uint32_t kMagic = 0x4D425332u;
inline constexpr std::uint32_t kMaxWidth = 1920, kMaxHeight = 1080;
enum class Command : std::uint32_t { None, Wait, Advance, Mute, Quit };

// Fixed-size fields only: both sides must agree whatever their pointer size.
struct Shared {
    std::uint32_t magic;
    std::uint32_t ready;                  // 1 opened, 2 failed
    std::uint32_t width, height, frames;
    std::uint32_t command, last;          // last: this Advance is the final frame
    std::int32_t result;
    std::uint8_t pixels[kMaxWidth*kMaxHeight*4u];  // Bink's persistent BGRX surface
};
static_assert(sizeof(Shared) == 32u+kMaxWidth*kMaxHeight*4u);

}  // namespace openusm::movie_bridge

#pragma once
// N33: what a hero does by himself is the state his ALS is in. A category that
// is not here (a blow, a reaction, an interaction) is nobody's locomotion.
#include <cstdint>
#include <optional>

namespace openusm::world::als {

enum class Movement : std::uint8_t {
    Ground, Land, LandRun, Launch, SuperLaunch, Air, DoubleJump, SwingLaunch, Swing, SwingExit, Crawl, Zip,
};

// The categories are the ones of the two heroes' own graphs (SPIDERMAN and
// VENOM ALS images, PCPACK_DIRECTORY).
[[nodiscard]] std::optional<Movement> movement_of(std::uint32_t category, std::uint32_t state) noexcept;

// The part of a clip that its last step played, in clips (1 is its end).
struct ClipSpan {
    float before = 0, after = 0;
    bool started = false;  // the clip began in this step, at `before`
    bool loops = false;
    // Whether a signal at `at` (0..1) fell in it.
    [[nodiscard]] bool passes(float at) const noexcept;
};

// The span between two readings of the controller's clock. A loop's clock may
// have gone back to the start.
[[nodiscard]] ClipSpan clip_span(float before, float after, bool started, bool loops) noexcept;

}  // namespace openusm::world::als

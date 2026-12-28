#pragma once

// The rain of the mission scripts.
//
// Rain is not part of a time of day: it is the script class `rain_system`,
// compiled into S01_FATHERS_PRIDE, S13_FINAL_BATTLE and S13_ENDING_IGC, whose
// main functions call start_rain(). VERIFIED: bytecode of the three scripts;
// no other of the 94 scripts holds the class. The numbers below are its
// literals. The effects are the entities fx_rainfall and fx_rainsplash (AEPS
// systems) and fx_rainpuddle (a flat mesh with a 4 frame IFL).
//
// A script thread yields with wait_frame(), one game frame. INFERENCE: the
// step here is 1/30 s, the frame the game was authored for.

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string_view>
#include <vector>

namespace openusm::world::rain {

using Vec3 = std::array<float, 3>;

inline constexpr float kRange = 20.0f;             // +44
inline constexpr float kDrop = -99.0f;             // +48, ray length
inline constexpr std::size_t kSplashes = 40;       // make_splashes(40)
inline constexpr std::size_t kPuddles = 30;        // make_puddles(30)
inline constexpr std::size_t kSplashesPerThread = 8;  // start_ground_splashing(8)
inline constexpr int kPuddleFrames = 4;            // ifl_lock(random(4))
inline constexpr float kPuddleAlpha = 0.5f;
inline constexpr float kStep = 1.0f / 30.0f;

// The mission scripts that hold the class.
[[nodiscard]] bool script_has_rain(std::string_view script) noexcept;

struct Floor {
    Vec3 point{}, normal{0, 1, 0};
};
struct View {
    Vec3 camera{}, right{1, 0, 0}, up{0, 1, 0}, forward{0, 0, 1};  // chase_cam
    Vec3 hero{};
    std::function<std::optional<Floor>(const Vec3& from, const Vec3& to)> cast;  // col_check
    std::function<bool(const Vec3&)> seen;  // !was_occluded_last_frame()
};

struct Splash {
    Vec3 position{};
    bool visible = false;
};
struct Puddle {
    Vec3 position{};
    float scale = 1, rotation = 0, alpha = 0;
    int frame = 0;
    bool visible = false;
};

class RainSystem {
public:
    explicit RainSystem(std::uint32_t seed = 1);
    // Runs the threads for `seconds` in steps of kStep.
    void advance(float seconds, const View& view);
    [[nodiscard]] const std::array<Splash, kSplashes>& splashes() const noexcept { return splashes_; }
    [[nodiscard]] const std::array<Puddle, kPuddles>& puddles() const noexcept { return puddles_; }
    // rain_follow: the point 5 m over and 6.7 m ahead of the camera around
    // which the drops land.
    [[nodiscard]] static Vec3 emitter_box(const View& view) noexcept;

private:
    enum class Phase { Place, Occluded, Flatness, Fade, Next };
    struct Thread {
        std::size_t index = 0, corner = 0, puddle = 0;
        Phase phase = Phase::Place;
        int wait = 0, faded = 0;
        Vec3 point{};
    };
    float random(float limit) noexcept;  // float_random(num)
    void step(Thread& thread, std::size_t first, const View& view);
    void place_puddle(Thread& thread, const View& view);

    std::array<Splash, kSplashes> splashes_{};
    std::array<Puddle, kPuddles> puddles_{};
    std::array<Thread, kSplashes / kSplashesPerThread> threads_{};
    std::uint32_t seed_;
    float time_ = 0;
};

}  // namespace openusm::world::rain

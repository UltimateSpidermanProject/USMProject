#include "world/als_movement.h"

#include <cmath>

#include "core/retail_string_hash.h"

namespace openusm::world::als {

std::optional<Movement> movement_of(std::uint32_t category, std::uint32_t state) noexcept {
    static constexpr struct Row { std::uint32_t category; Movement movement; } rows[]{
        {retail_hash("Idle_Walk_Run"),Movement::Ground},
        {retail_hash("Jump_Land"),Movement::Land},
        {retail_hash("Jump_Launch"),Movement::Launch},
        {retail_hash("Super_Jump_Launch"),Movement::SuperLaunch},
        {retail_hash("Super_Wall_Jump_Launch"),Movement::SuperLaunch},
        {retail_hash("Instant_Super_Wall_Jump_Launch"),Movement::SuperLaunch},
        {retail_hash("Jump_In_Air"),Movement::Air},
        {retail_hash("Jump_Dive_Fall"),Movement::Air},
        {retail_hash("Jump_Release"),Movement::Air},
        {retail_hash("Jump_Off_Wall"),Movement::Air},
        {retail_hash("Jump_Off_Wall_Fly"),Movement::Air},
        {retail_hash("Jump_Off_Ceiling_Fly"),Movement::Air},
        {retail_hash("Wall_Crawl_To_Air"),Movement::Air},
        {retail_hash("Crawl_Big_Jump_To_Normal_Big_Jump_Fly"),Movement::Air},
        {retail_hash("Jump_Double"),Movement::DoubleJump},
        {retail_hash("Jump_To_Swing"),Movement::SwingLaunch},
        {retail_hash("Swing_Launch"),Movement::SwingLaunch},
        {retail_hash("Swing"),Movement::Swing},
        {retail_hash("Swing_Reel_Up"),Movement::Swing},
        {retail_hash("Swing_Sticky_Hang_Left"),Movement::Swing},
        {retail_hash("Swing_Sticky_Hang_Right"),Movement::Swing},
        {retail_hash("Swing_Sticky_Hang_Left_Push_Off"),Movement::Swing},
        {retail_hash("Swing_Sticky_Hang_Right_Push_Off"),Movement::Swing},
        {retail_hash("Swing_Bounce_Left"),Movement::Swing},
        {retail_hash("Swing_Bounce_Right"),Movement::Swing},
        {retail_hash("Jump_From_Swing"),Movement::SwingExit},
        {retail_hash("Crawling"),Movement::Crawl},
        {retail_hash("Crawl_Transition"),Movement::Crawl},
        {retail_hash("Web_Zip"),Movement::Zip},
    };
    static constexpr std::uint32_t to_run[]{retail_hash("StdJumpLandToRun"),retail_hash("IdlJumpLandToRun"),
                                        retail_hash("SoftJmpLandToRun")};
    for (const auto& row : rows) {
        if (row.category != category) continue;
        if (row.movement == Movement::Land)
            for (const auto id : to_run) if (id == state) return Movement::LandRun;
        return row.movement;
    }
    return std::nullopt;
}

bool ClipSpan::passes(float at) const noexcept {
    if (started && at == before) return true;
    if (loops) return std::floor(after-at) > std::floor(before-at);
    return at > before && at <= after;
}

ClipSpan clip_span(float before, float after, bool started, bool loops) noexcept {
    if (before > after) before = loops && !started ? before-std::ceil(before-after) : after;
    return {before,after,started,loops};
}

}  // namespace openusm::world::als

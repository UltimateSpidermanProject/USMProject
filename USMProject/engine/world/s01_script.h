#pragma once

// S01 "Father's Pride": the two rules of its retail scripts the viewer still
// has to apply itself. The mission runs on its own CHUCK script
// (s01_fathers_pride, PK_S01_FATHERS_PRIDE.PCPACK) like every other chapter;
// "@xxxx" is the word offset of the instruction in that bytecode
// (docs/audits/S01_AUDITORIA.md). Every value carries VERIFIED / INFERENCE / UNKNOWN.

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace openusm::world::s01 {

// finger_of_god: set_render_color (0,1,0) @01d4, wait_change_render_color @0281.
inline constexpr std::uint32_t kBeaconRgb = 0x00ff00u;
// flicker @036c: alpha -= 0.1 per frame while > 0.1, then += 0.1 per frame
// while < 1, then delay 0.5 s. VERIFIED steps; the frame rate is the caller's
// (INFERENCE: 30 Hz script frames).
[[nodiscard]] inline float beacon_alpha(float seconds, float frame_rate = 30.0f) noexcept {
    // Replays the float steps of the script once per cycle.
    float alpha = 1.0f;
    int down = 0, up = 0;
    while (alpha > 0.1f) { alpha -= 0.1f; ++down; }
    while (alpha < 1.0f) { alpha += 0.1f; ++up; }
    const float frame = 1.0f / frame_rate;
    const float cycle = static_cast<float>(down + up) * frame + 0.5f;
    float t = std::fmod(std::max(0.0f, seconds), cycle);
    const int f = static_cast<int>(t / frame);
    if (f < down) return std::max(0.0f, 1.0f - 0.1f * static_cast<float>(f + 1));
    if (f < down + up) return std::min(1.0f, 1.0f - 0.1f * static_cast<float>(down) +
                                                 0.1f * static_cast<float>(f - down + 1));
    return 1.0f;
}

// venom_s01 Feed_Loop: activate sets a 1.5 HP budget (@0205); deactivate adds
// it to Venom's HIT_POINTS when HP < MAX (@0210). The per-frame heal branch
// needs +0x10, which nothing sets. VERIFIED.
inline constexpr float kFeedLoopHeal = 1.5f;
[[nodiscard]] inline float feed_loop_end_hp(float hp, float max_hp) noexcept {
    return hp < max_hp ? hp + kFeedLoopHeal : hp;
}

}  // namespace openusm::world::s01

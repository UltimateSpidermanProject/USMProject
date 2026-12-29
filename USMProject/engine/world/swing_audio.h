#pragma once

// Retail web-swing audio, as a pure per-frame function.
//
// Ported from the PC executable (USM.exe, image base 0x400000). Tags follow
// Evidence: VERIFIED = read from the disassembly or the shipped data with the
// address/offset given, INFERENCE = argued, UNKNOWN = not recovered.
//
// What the retail game plays around web swinging (PC_EXE):
//
//  1. The "whoosh" wind loop, ALWAYS, driven by the hero's speed.
//     sound frame 0x559380 ends with whoosh_update 0x556210 (call 0x55985F).
//     Wave "spide027" (string 0x88ADE8), instance type 2 (0x5562B9), started
//     with play() 0x551810 (2D, not play_3d) and volume 0 (0x556300). Every
//     frame (no dt): speed = |hero velocity| (hero = world+0x230, velocity via
//     physical vtable+0x128 -> 0x4CA0D0; zero vector 0x95C968 when the hero has
//     no physical interface), clamped to [speed_min, speed_max], t =
//     (speed-min)/(max-min); target volume = vmin + (vmax-vmin)t clamped to
//     [0,1]; target pitch = pmin + (pmax-pmin)t (no clamp). Each approaches its
//     target by at most interp_rate per call (0x556438..0x556483,
//     0x556510..0x55655B). The written volume is current*mute, mute = 0 while
//     the flags [[0x937B18]+0x44]+0x5C3/+0x5C4 are set (0x5563BA); the written
//     pitch is current*time_scale (hero vtable+0x110 -> 0x5025C0, or
//     world+0x158, default 1.0 at 0x555574). set_volume 0x54D8F0 and set_pitch
//     0x54D7A0 store the WRITTEN value back as the instance's current value
//     (+0x18 / +0x1C), so the next frame approaches from the muted/scaled
//     value. Defaults (0x921D58..0x921D6C, volume min BSS 0x95C864 = 0):
//     speed 20..60, volume 0..1, pitch 1..2, rate 0.05. The script setters
//     set_whoosh_*_range (natives class 0 slots 333..336, 0x66EB50..0x66EBE0)
//     are called by no shipped script (measured, see swing_audio.cpp).
//     When the hero is absent the volume is forced to 0 (0x556585).
//
//  2. The "SWING" web sound, when the web fires.
//     fire_new_web 0x478820(play=1) calls 0x45C7B0 at 0x4789AB, which plays
//     the hero's web-sound record "SWING" (global 0x959294) toward the swing
//     anchor (0x9580A4) through 0x556EC0. swing_state finalize (0x4843C0) plays
//     the same record at 0x484405 when the swing ends with the web NOT fired
//     (swing_inode+0x54 == 0). The record (entity data, 32 bytes, ULTIMATE_
//     SPIDERMAN.PCPACK offset 0x924C0) is {SWING, fire=web_shot,
//     travel=web_swing, impact=web_shot_impact, 7.0}
//     (6.5 for Peter without the suit; read from the entity). 0x556D00:
//       a. fire group played on the hero (0x4DE370: vol 1, pitch 1);
//       b. travel group started as a 3D instance (type 0x19, 0x551B70) at the
//          hero position (0x551870), and kept in a node with
//          time = total = 7.0 (the record's) / |hero - anchor| (0x556EAC: fdivr, the record
//          float divided by the distance);
//       c. every sound frame (0x551C20 -> 0x5331E0 -> 0x520CC0) time -= dt
//          (clamped at 0), the travel instance moves to
//          hero + (anchor - hero) * (1 - time/total); when time <= 0 the impact
//          group is played on the hero (0x520E43 -> 0x4DE370) and the node
//          is removed. A node whose hero is gone is dropped silently.
//     The web zip uses the same machinery with record "ZIP" (0x45D5DE):
//     {ZIP, WEB_ZIP, null_3d, null_3d, 10.0}.
//
//  3. Group playback (0x4C8A00 -> 0x540CF0, 0x4BBD10 -> 0x5296C0): a wave is
//     drawn by weight from a per-group bag; picked waves are removed while the
//     group's no_repeat word is non-zero, and the bag refills when it is empty
//     or when more than no_repeat (> 0) waves have been taken. Pitch is
//     1 + (2 r - 1) * pitch_variance with r = rand()/32767; volume is 1.0.
//     rand is msvcrt rand (IAT 0x86F2E8 -> "rand").
//
// Not code-driven here (signal-driven or generic, see swing_audio.cpp):
//   swing exit clips carry SOUND_GROUP signals (leap_short / flip); landing is
//   the generic JUMP_LAND surface event (0x4587A8); wall attach is
//   ATTACH_TO_WALL (0x45AC24). No web tension/creak sound exists in the swing
//   code (measured census, swing_audio.cpp).

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include "format/entity_sounds.h"
#include "world/world_types.h"

namespace openusm::world {

// The volume of the JUMP_LAND sound: 0 at no fall, 1 from 10 m, by the metres
// fallen since he began to go down (jump_state +0x90 at 0x458A3B, +0x78 at
// 0x458A7D; the limits are physical_interface +0xDC..+0xE4, set only by its
// constructor 0x4DF32C; 0x48C560 at 0x45873F). Nothing plays at 0 (0x458753).
[[nodiscard]] float jump_land_volume(float metres_fallen) noexcept;

struct WhooshParams {
    const char* wave = "spide027";  // 0x88ADE8
    float speed_min = 20.0f;        // 0x921D58
    float speed_max = 60.0f;        // 0x921D5C
    float volume_min = 0.0f;        // 0x95C864 (BSS, never written by data)
    float volume_max = 1.0f;        // 0x921D60
    float pitch_min = 1.0f;         // 0x921D64
    float pitch_max = 2.0f;         // 0x921D68
    float interp_rate = 0.05f;      // 0x921D6C, per sound frame (not per second)
};

enum class SwingSoundRole : std::uint8_t { Whoosh, WebFire, WebTravel, WebImpact };
enum class SwingSoundAction : std::uint8_t { Play, Update, Stop };

// One request for the audio layer. `voice` ties Update/Stop to the Play that
// started it (Whoosh is always voice 1). For Update only volume, pitch and
// position change.
struct SwingSoundEvent {
    SwingSoundRole role = SwingSoundRole::Whoosh;
    SwingSoundAction action = SwingSoundAction::Play;
    std::uint32_t voice = 0;
    RetailStringHash wave = 0;   // WBK key (0: the group drew nothing)
    float volume = 1.0f;
    float pitch = 1.0f;
    bool loop = false;           // spide027 WBK flags 0x09 vs one-shots 0x01 (bit 3, INFERENCE)
    bool positional = false;     // false: 2D / attached to the hero
    Point position{};            // valid when positional
};

struct SwingAudioFrame {
    float dt = 0;                // seconds since the previous sound frame
    Point hero_position{};
    Point hero_velocity{};
    bool hero_present = true;    // hero entity valid and active (0x556237..0x556254)
    bool muted = false;          // the +0x5C3/+0x5C4 pause flags (INFERENCE: pause/menu)
    float time_scale = 1.0f;     // world+0x158 / hero time scale
    // Gameplay events of this frame, applied before the sound frame
    // (INFERENCE on the ordering: game update runs before 0x559F7F).
    bool web_fired = false;            // fire_new_web ran (SwingStepResult::web_fired)
    bool swing_ended_unfired = false;  // swing ended with swing_inode+0x54 == 0
    bool web_zip_fired = false;        // web zip launched (record "ZIP", 0x45D5DE)
    Point anchor{};                    // swing anchor 0x9580A4 / zip target
    // The hero's own sounds and his draw from one of their groups (0x4C8A00,
    // format::SoundGroupBag). Without them only the wind sounds.
    const format::EntitySounds* sounds = nullptr;
    std::function<std::optional<format::SoundGroupBag::Draw>(RetailStringHash group)> draw{};
};

class SwingAudio {
public:
    explicit SwingAudio(WhooshParams params = {}) noexcept;

    // One frame: gameplay events, then whoosh_update (0x556210, inside
    // 0x559380), then the web-sound nodes (0x551C20 -> 0x5331E0); that is the
    // retail order 0x559F7F, 0x559F87.
    [[nodiscard]] std::vector<SwingSoundEvent> frame(const SwingAudioFrame& input);

    // 0x556EC0/0x556D00 alone: plays the hero's web sound `name` toward the anchor.
    void fire_web(RetailStringHash name, const SwingAudioFrame& input, std::vector<SwingSoundEvent>& out);

    [[nodiscard]] float whoosh_volume() const noexcept { return whoosh_volume_; }
    [[nodiscard]] float whoosh_pitch() const noexcept { return whoosh_pitch_; }
    [[nodiscard]] bool whoosh_started() const noexcept { return whoosh_started_; }
    [[nodiscard]] std::size_t travelling_webs() const noexcept { return nodes_.size(); }

private:
    struct Node {
        std::uint32_t voice = 0;
        RetailStringHash impact = 0;
        Point target{};
        float time_left = 0;
        float total = 0;
        bool travel_playing = false;
    };

    void whoosh(const SwingAudioFrame& input, std::vector<SwingSoundEvent>& out);
    void nodes(const SwingAudioFrame& input, std::vector<SwingSoundEvent>& out);

    WhooshParams params_;
    bool whoosh_started_ = false;
    float whoosh_volume_ = 0;   // instance +0x18 (last written value)
    float whoosh_pitch_ = 1.0f; // instance +0x1C (INFERENCE: a new instance starts at 1.0)
    std::uint32_t next_voice_ = 2;
    std::vector<Node> nodes_;
};

}  // namespace openusm::world

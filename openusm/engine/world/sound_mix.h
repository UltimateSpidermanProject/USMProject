#pragma once

// The retail 3D mix as pure rules: volume groups, voice gain, distance,
// panning, voice pools and ducking. tools/game_audio_win32 applies them.
//
// Ported from the PC executable (image base 0x400000). Evidence labels.
// The game drives its NSL library (0x798000..0x79F000), which hands every
// voice to DirectSound; 3D voices are DirectSound3D buffers with the default
// algorithm (GUID of zeros) and no EAX, reverb or occlusion property set
// (0x79D0C0). What DirectSound3D itself does with those values is not in the
// executable. It was measured on Windows 11 with a -48 dBFS tone and a
// loopback capture; those numbers are tagged DIFFERENTIAL.

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

#include "world/world_types.h"

namespace openusm::world::sound {

// 0x921D18, in table order. A wave belongs to the group its WBK entry names.
enum class Group : std::uint8_t { Sfx, Ambient, Music, Voice, Scene, Cinematic, Movie, Interface };
inline constexpr std::size_t kGroupCount = 8;
[[nodiscard]] std::optional<Group> group_from_name(std::string_view name) noexcept;
[[nodiscard]] const char* group_name(Group group) noexcept;

// The options menu has two sliders. "Music" sets group 2 (0x5827C0, 0x610A70);
// "game sound" sets every other group (0x582740, 0x610A10). VERIFIED.
[[nodiscard]] constexpr bool is_music_slider(Group group) noexcept { return group == Group::Music; }

// WBK entry flags (+0x05), read at 0x798240 callers. VERIFIED.
inline constexpr std::uint8_t kWave3d = 0x01, kWaveStreamed = 0x02, kWaveLoop = 0x08, kWavePriority = 0x20;

// 0x79C090: the product of every factor is clamped to [0.0001, 1] and written
// as integer hundredths of a decibel. VERIFIED.
[[nodiscard]] int millibels(float volume) noexcept;
[[nodiscard]] float gain_from_millibels(int value) noexcept;
[[nodiscard]] float voice_gain(float volume) noexcept;  // both steps; 0 stays 0
// 0x79C1xx: the playback rate stays inside 100..200000 Hz. VERIFIED.
[[nodiscard]] float voice_rate(float hertz) noexcept;

// ---- Distance and panning ----------------------------------------------------

struct Listener {
    Point position{};
    Point forward{0, 0, 1};
    Point up{0, 1, 0};
};

// 0x79D0C0: DirectSound3D min >= 0.1, max >= min + 0.1. VERIFIED. The culling
// distance is the authored max; the buffer's own max is 3x that (0x8BF478), so
// it never acts inside the audible range. The rolloff factor is 2 because no
// wave stores parameter 0x1C (0 of 12,068). VERIFIED.
inline constexpr float kRolloff = 2.0f;
struct Range {
    float near_distance = 0, far_distance = 0;
};
[[nodiscard]] Range sanitize(Range range) noexcept;

// 0x5516D0..: a 3D voice is inaudible from `far` on. A one-shot is freed there;
// a loop gives its voice back past 1.1 * far and takes one again inside far.
inline constexpr float kLoopRelease = 1.1f;
[[nodiscard]] bool audible(float distance, float far_distance) noexcept;
[[nodiscard]] bool loop_keeps_voice(bool has_voice, float distance, float far_distance) noexcept;

// min / (min + rolloff * (d - min)). DIFFERENTIAL: seven distances from 0.1x to
// 10x of min agree within 1.5 %.
[[nodiscard]] float attenuation(float distance, float near_distance, float rolloff = kRolloff) noexcept;

struct StereoGain {
    float left = 1, right = 1;
};
// DIFFERENTIAL: constant power, no front/back or height difference; at 90
// degrees only the near speaker sounds. The table holds one quadrant in steps
// of 15 degrees. A centred 3D voice reaches each speaker at 0.4074 of a 2D one.
inline constexpr float kCentre3d = 0.4074f;
[[nodiscard]] StereoGain pan_gain(float side) noexcept;  // -1 full left, 1 full right
// `side` for a source: its bearing around the listener's up axis. A source on
// that axis, or at the listener, is centred.
[[nodiscard]] float side_of(const Listener& listener, const Point& source) noexcept;
[[nodiscard]] StereoGain spatial_gain(const Listener& listener, const Point& source, Range range) noexcept;

// ---- Ducking -----------------------------------------------------------------

// 0x551C20: while a SCENE or MOVIE sound plays every other voice is silent;
// else while a CINEMATIC plays the others drop to half. SCENE, MOVIE and
// CINEMATIC voices, the two ambient beds and sounds with dampen_guard
// (0x67F120) are exempt. VOICE lines duck nothing. VERIFIED.
struct Playing {
    bool scene = false, movie = false, cinematic = false;
};
[[nodiscard]] float duck(const Playing& playing, Group group, bool exempt) noexcept;

// ---- Voice pools -------------------------------------------------------------

// 0x79B7E0 with the library's voice table. VERIFIED.
enum class Pool : std::uint8_t { StreamedMono3d, StreamedMono2d, Resident3d, Resident2d, StreamedMusic, StreamedBed };
inline constexpr std::size_t kPoolCount = 6;
inline constexpr std::array<std::size_t, kPoolCount> kPoolLimit{6, 6, 36, 36, 1, 2};
inline constexpr std::size_t kVoiceCap = 64;
[[nodiscard]] Pool pool_of(std::uint8_t flags, unsigned channels, std::uint32_t rate) noexcept;

struct PoolVoice {
    Pool pool{};
    std::uint32_t wave = 0;
    bool priority = false;
};
// Where a new voice goes: a free slot, the slot of a victim, or nowhere.
struct Admission {
    bool admitted = false;
    std::optional<std::size_t> victim;  // index into `voices`
};
// A full pool refuses the voice unless it carries the priority flag, which
// takes the first voice of that pool without the flag.
[[nodiscard]] Admission admit(const PoolVoice* voices, std::size_t count, const PoolVoice& candidate) noexcept;
// 0x551C20: a refused one-shot asks again for 15 sound frames, then dies; a
// loop or a priority sound keeps waiting. VERIFIED.
inline constexpr int kRetryFrames = 15;

// ---- Group fades of the menus --------------------------------------------------

// 0x50FA50(mask, target, seconds, pause). Opening the pause menu (0x54FCA5)
// fades groups 0..6 to 0 in 0.1333 s and pauses them; coming back (0x53A8C5)
// raises every group to 1 in 0.5 s. VERIFIED.
inline constexpr float kPauseFadeOut = 0.1333f, kPauseFadeIn = 0.5f;
[[nodiscard]] constexpr bool pauses_with_menu(Group group) noexcept { return group != Group::Interface; }

}  // namespace openusm::world::sound

#pragma once

// What the open city plays by itself: the ambient beds of the audio boxes, the
// city music and the sounds of a traffic car. Pure state machines; the caller
// owns the voices.
//
// Ported from the PC executable (image base 0x400000) and the CITY_ARENA
// script. Evidence labels; values are VERIFIED unless marked.

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include "format/audio_box.h"
#include "format/pc_scene.h"
#include "world/world_types.h"

namespace openusm::world::city_audio {

// ---- Ambient beds ------------------------------------------------------------

struct BedWeight {
    std::uint32_t sound = 0;
    float weight = 0;
};

struct PairWeight {
    float a = 0.5f, b = 0.5f;
};
// 0x53E840: the crossfade of two overlapping boxes. The line through both
// centres enters each box from the other one's side; the listener is projected
// on the segment between those two entries. A listener at B's entry hears only
// A. Boxes the line misses, or with one centre, split evenly.
[[nodiscard]] PairWeight pair_weight(const Point& listener, const format::AudioBox& a,
                                     const format::AudioBox& b) noexcept;
// 0x552610: the exterior boxes around the listener, or the interior ones when
// there is none. One exterior box plays alone; of more, the two with the
// highest summed pair weight share the bed (0x552360). Interior boxes split it
// evenly (0x5525A0). `clock_seconds` picks the ambient of a box (0x510060).
[[nodiscard]] std::vector<BedWeight> select_beds(const std::vector<format::AudioBox>& boxes,
                                                 const Point& listener, std::uint32_t clock_seconds);

// 0x559380 / 0x5591C0: at most two beds sound (0x921D70). A track rises from
// silence and moves linearly to each new target.
struct BedTrack {
    std::uint32_t id = 0, sound = 0;
    float volume = 0;
    bool playing = false;  // the voice exists
    bool ending = false;   // fading to nothing

    float from = 0, target = 0, duration = 0, remaining = 0, age = 0;
};

class BedMixer {
public:
    static constexpr std::size_t kMaxPlaying = 2;       // 0x921D70
    static constexpr float kSlowFade = 0.25f, kFastFade = 0.166667f;

    // Advances the fades and applies the wanted beds. Tracks that ended are
    // gone from tracks() afterwards.
    void update(float seconds, const std::vector<BedWeight>& wanted);
    void clear() noexcept { tracks_.clear(); }
    [[nodiscard]] const std::vector<BedTrack>& tracks() const noexcept { return tracks_; }

private:
    std::vector<BedTrack> tracks_;
    std::uint32_t next_id_ = 1;
};

// ---- Ground material -----------------------------------------------------------

// The terrain type index of the box face at `point` (0x4BC9E0: the face whose
// axis has the largest share of the half extent). Empty when no box is within
// `reach` of the point: the ground is then an entity mesh.
[[nodiscard]] std::optional<std::uint8_t> terrain_at(const std::vector<format::PcTerrainBox>& boxes,
                                                     const Point& point, float reach = 0.3f) noexcept;

// ---- City music --------------------------------------------------------------

// open_city_music_manager of CITY_ARENA: both heroes and every district share
// the four loops. A track waits 30 + random(30) s, or 3 s when a script asked
// to switch; it plays 300 s, fades out in 1 s, and 30 s later the wait starts
// again. The wait only counts while ambient music is allowed.
inline constexpr std::array<const char*, 4> kCityLoops{
    "CIT_01SH01_MUS_Cityloop_1", "CIT_01SH01_MUS_Cityloop_2",
    "CIT_01SH01_MUS_Cityloop_3", "CIT_01SH01_MUS_Cityloop_4"};
inline constexpr int kMusicWait = 30, kMusicWaitRandom = 30, kMusicSwitchWait = 3;
inline constexpr float kMusicPlay = 300, kMusicFade = 1, kMusicGap = 30;

class CityMusic {
public:
    enum class Action : std::uint8_t { None, Start, FadeOut };
    struct Step {
        Action action = Action::None;
        std::size_t loop = 0;  // kCityLoops index, for Start
    };
    // `random(n)` returns 0..n-1. `allowed` is g_ambient_music_allowed.
    using Random = std::function<int(int)>;

    // g_switch_to_open_city_music: the next wait takes 3 s.
    void switch_now() noexcept { switch_ = true; if (phase_ == Phase::Waiting) phase_ = Phase::Idle; }
    Step update(float seconds, bool allowed, const Random& random);
    [[nodiscard]] bool playing() const noexcept { return phase_ == Phase::Playing; }

private:
    enum class Phase : std::uint8_t { Idle, Waiting, Playing, Gap };
    Phase phase_ = Phase::Idle;
    float timer_ = 0;
    bool switch_ = false;
};

// ---- Traffic cars --------------------------------------------------------------

// 0x6D1850: only cars within 50 units of the listener have a sound inode.
inline constexpr float kCarAudible = 50.0f;
inline constexpr float kLoopThreshold = 0.01f;  // a loop below it is stopped

struct CarLoops {
    float idle = 0, driving = 0, driving_pitch = 1;       // 0x6BB690..0x6BB8A2
    float tire_straight = 0, tire_corner = 0;             // 0x6C2AC0
};
// `speed` in units per second, `corner` 0..1 = |steering|.
[[nodiscard]] CarLoops car_loops(float speed, float corner) noexcept;

// N34 VERIFIED: the car's update 0x6D38B0 gives its sound inode the steering
// (+0x14 = |steering| clamped to 1, 0x6D42A7) and the skid (+0x18, 0x6D401F),
// the volume of the "tireskid" loop (0x6C2D1E). The skid is 0 unless the car
// drives for a script (type +0x1C4, 0x6D562B) faster than 1; then it is the
// larger of steering^2 * 1.25 (+0xF4, 0x6D8772) * speed * 0.02 and
// (brake - 0.75) * 4.
[[nodiscard]] float tire_skid(float steering, float speed, float brake, bool scripted) noexcept;
// The steering (0..1) behind a turn seen from outside: the car turns
// speed * sin(steering * 0.698) / wheelbase a second (0x6D3C1A..0x6D3C87).
// INFERENCE: used backwards, because the viewer's cars follow their lanes.
[[nodiscard]] float steering_of_turn(float radians_per_second, float speed, float wheelbase) noexcept;
inline constexpr float kSteeringRate = 7.5f;  // 0x8A5D44: how fast the steering moves, a second
// 0x6D42AF: the car plays "stopped" (0x6BB9E0) when its speed falls through 0.5.
[[nodiscard]] constexpr bool car_stops(float before, float now) noexcept { return before > 0.5f && now <= 0.5f; }

// Sound groups of the default traffic car (its entity in CITY_ARENA). The big
// vehicles use the Hummer waves.
inline constexpr std::array<const char*, 3> kCarIdle{
    "VH_USM_Engine_Idleloop01", "VH_USM_Engine_Idleloop02", "VH_USM_Engine_Idleloop03"};
inline constexpr std::array<const char*, 3> kCarDriving{
    "VH_USM_Engine_Loop01", "VH_USM_Engine_Loop02", "VH_USM_Engine_Loop03"};
inline constexpr const char* kBigCarIdle = "VH_Hummer_Engine_Idle";
inline constexpr const char* kBigCarDriving = "VH_Hummer_Engine_MedFast";
inline constexpr const char* kTireStraight = "vh_TireSteady_Loop";
inline constexpr const char* kTireCorner = "vh_TireTorque_Loop";
inline constexpr std::array<const char*, 2> kTireSkid{"VH_SKID_ASPHALT_EDIT1", "VH_SKID_ASPHALT_EDIT2"};
inline constexpr std::array<const char*, 4> kCarStopped{
    "vh_CarStop_1", "vh_CarStop_2", "vh_CarStop_3", "vh_CarStop_5"};
inline constexpr std::array<const char*, 2> kCarHorn{"VH_CAR_HORN_3_LOOP", "VH_CAR_HORN_2_LOOP"};

// The horn. honk(true) (0x6BB970) arms it when the timer has run out and it is
// quiet; honk(false) cuts it. 0x6D0090: an armed horn is the driver shouting
// one time in 20 (then 10 s of nothing), else it sounds with chance 0.75 for
// `length`; a finished horn pauses and arms itself again. After each use one
// time in three the pause becomes 2 +- 1.25 s, the length 0.75 +- 0.5 s.
// INFERENCE: both start at their centre; the constructor value was not found.
struct CarHorn {
    float timer = 0, pause = 2, length = 0.75f;
    bool armed = false, sounding = false;
};
enum class HornAction : std::uint8_t { None, Start, Stop, Shout };
// `rand` is msvcrt rand (0..32767).
[[nodiscard]] HornAction update_horn(CarHorn& horn, float seconds, bool honk, const std::function<int()>& rand);

}  // namespace openusm::world::city_audio

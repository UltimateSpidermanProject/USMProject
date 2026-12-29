#include "world/sound_mix.h"

#include <algorithm>
#include <cmath>

namespace openusm::world::sound {
namespace {

constexpr std::array<const char*, kGroupCount> kNames{
    "SFX", "AMBIENT", "MUSIC", "VOICE", "SCENE", "CINEMATIC", "MOVIE", "INTERFACE"};

float dot(const Point& a, const Point& b) noexcept { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

}  // namespace

std::optional<Group> group_from_name(std::string_view name) noexcept {
    for (std::size_t i = 0; i < kNames.size(); ++i)
        if (name == kNames[i]) return static_cast<Group>(i);
    return std::nullopt;
}

const char* group_name(Group group) noexcept { return kNames[static_cast<std::size_t>(group)]; }

int millibels(float volume) noexcept {
    const float clamped = std::clamp(std::isfinite(volume) ? volume : 0.0f, 0.0001f, 1.0f);
    return static_cast<int>(2000.0 * std::log10(static_cast<double>(clamped)));
}

float gain_from_millibels(int value) noexcept {
    return static_cast<float>(std::pow(10.0, static_cast<double>(value) / 2000.0));
}

float voice_gain(float volume) noexcept { return volume > 0 ? gain_from_millibels(millibels(volume)) : 0.0f; }

float voice_rate(float hertz) noexcept { return std::clamp(hertz, 100.0f, 200000.0f); }

Range sanitize(Range range) noexcept {
    range.near_distance = std::max(range.near_distance, 0.1f);
    range.far_distance = std::max(range.far_distance, range.near_distance + 0.1f);
    return range;
}

bool audible(float distance, float far_distance) noexcept { return distance < far_distance; }

bool loop_keeps_voice(bool has_voice, float distance, float far_distance) noexcept {
    return has_voice ? distance <= far_distance * kLoopRelease : distance < far_distance;
}

float attenuation(float distance, float near_distance, float rolloff) noexcept {
    if (!(distance > near_distance)) return 1;
    return near_distance / (near_distance + rolloff * (distance - near_distance));
}

StereoGain pan_gain(float side) noexcept {
    // Share of the power that moved to the near speaker, at bearings of 0, 15
    // .. 90 degrees (|side| is the sine of the bearing).
    static constexpr std::array<float, 7> kMoved{0.0f, 0.1259f, 0.2696f, 0.4117f, 0.5832f, 0.7669f, 1.0f};
    const float amount = std::clamp(std::abs(side), 0.0f, 1.0f);
    const float step = std::asin(amount) * (6.0f / 1.57079633f);
    const auto low = std::min<std::size_t>(static_cast<std::size_t>(step), 5);
    const float moved = kMoved[low] + (kMoved[low + 1] - kMoved[low]) *
                        std::clamp(step - static_cast<float>(low), 0.0f, 1.0f);
    const float far_speaker = kCentre3d * std::sqrt(1 - moved);
    const float near_speaker = kCentre3d * std::sqrt(1 + moved);
    return side >= 0 ? StereoGain{far_speaker, near_speaker} : StereoGain{near_speaker, far_speaker};
}

float side_of(const Listener& listener, const Point& source) noexcept {
    const Point delta{source[0] - listener.position[0], source[1] - listener.position[1],
                      source[2] - listener.position[2]};
    // Left-handed, as DirectSound3D: right = up x forward.
    const auto& f = listener.forward;
    const auto& u = listener.up;
    const Point right{u[1] * f[2] - u[2] * f[1], u[2] * f[0] - u[0] * f[2], u[0] * f[1] - u[1] * f[0]};
    const float x = dot(delta, right), z = dot(delta, f);
    const float flat = std::hypot(x, z);
    return flat > 1e-4f ? std::clamp(x / flat, -1.0f, 1.0f) : 0.0f;
}

StereoGain spatial_gain(const Listener& listener, const Point& source, Range range) noexcept {
    const auto limits = sanitize(range);
    const Point delta{source[0] - listener.position[0], source[1] - listener.position[1],
                      source[2] - listener.position[2]};
    const float level = attenuation(std::sqrt(dot(delta, delta)), limits.near_distance);
    auto gain = pan_gain(side_of(listener, source));
    gain.left *= level;
    gain.right *= level;
    return gain;
}

float duck(const Playing& playing, Group group, bool exempt) noexcept {
    if (exempt || group == Group::Scene || group == Group::Movie || group == Group::Cinematic) return 1;
    if (playing.scene || playing.movie) return 0;
    return playing.cinematic ? 0.5f : 1.0f;
}

Pool pool_of(std::uint8_t flags, unsigned channels, std::uint32_t rate) noexcept {
    const bool positional = (flags & kWave3d) != 0;
    if ((flags & kWaveStreamed) == 0) return positional ? Pool::Resident3d : Pool::Resident2d;
    if (channels > 1) return rate > 24000 ? Pool::StreamedMusic : Pool::StreamedBed;
    return positional ? Pool::StreamedMono3d : Pool::StreamedMono2d;
}

Admission admit(const PoolVoice* voices, std::size_t count, const PoolVoice& candidate) noexcept {
    std::size_t used = 0;
    std::optional<std::size_t> victim;
    for (std::size_t i = 0; i < count; ++i) {
        if (voices[i].pool != candidate.pool) continue;
        ++used;
        if (!victim && !voices[i].priority) victim = i;
    }
    if (used < kPoolLimit[static_cast<std::size_t>(candidate.pool)] && count < kVoiceCap) return {true, std::nullopt};
    if (candidate.priority && victim) return {true, victim};
    return {};
}

}  // namespace openusm::world::sound

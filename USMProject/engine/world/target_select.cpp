#include "world/target_select.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace openusm::world::targeting {
namespace {

float dot(const Vec3& a, const Vec3& b) noexcept { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Vec3 cross(const Vec3& a, const Vec3& b) noexcept {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}

constexpr float kDegrees = 0.0174532924f;
constexpr float kMaxVision = 75.0f;       // vt+0x84
constexpr float kDeadDistance = 0.75f;    // 0x87EA34
constexpr float kDeadDot = 0.1f;          // 0x8A47B0
constexpr float kDeadEllipse = 0.9f;      // 0x87EB6C
constexpr float kMaxViable = 95.0f;       // 0x8A47A8

}  // namespace

Vec3 quick_aim(bool on_surface, const Vec3& stick, const Vec3& forward, const Vec3& up) noexcept {
    const bool pushed = dot(stick, stick) >= 1.0e-4f;
    if (on_surface) return pushed ? stick : forward;
    Vec3 aim = pushed ? stick : Vec3{forward[0] * 0.5f, forward[1] * 0.5f, forward[2] * 0.5f};
    for (std::size_t k = 0; k < 3; ++k) aim[k] -= up[k];
    const float length = std::sqrt(dot(aim, aim));
    if (length > 1.0e-5f)
        for (auto& axis : aim) axis /= length;
    return aim;
}

bool valid_target(const Candidate& candidate, bool include_dead) noexcept {
    return (!candidate.dead || include_dead) && !candidate.subdued;
}

Pick score_target(const Params& p, const Vec3& actor, const Vec3& aim, const Candidate& candidate) noexcept {
    Pick pick{candidate.id, kNoRank, std::numeric_limits<float>::max()};
    // 0x698042: seen from one aim length behind the actor.
    Vec3 to{};
    for (std::size_t k = 0; k < 3; ++k) to[k] = candidate.position[k] - (actor[k] - aim[k]);
    float distance = std::sqrt(dot(to, to));
    if (distance > 0.01f)
        for (auto& axis : to) axis /= distance;
    float facing = dot(to, aim);
    const float vision = std::min(p.vision_range, kMaxVision);
    if (vision > distance) {
        if (candidate.dead) {
            distance *= kDeadDistance;
            facing += kDeadDot;
        }
        // 0x69814C: an ellipsoid whose near end is the actor.
        const float half_length = p.ellipse_length * 0.5f, half_width = p.ellipse_width * 0.5f;
        const Vec3 side = cross(aim, {0.0f, 1.0f, 0.0f});  // 0x937D94
        const Vec3 third = cross(aim, side);
        Vec3 d{};
        for (std::size_t k = 0; k < 3; ++k) {
            d[k] = candidate.position[k] - (actor[k] + aim[k] * half_length);
            if (candidate.dead) d[k] *= kDeadEllipse;
        }
        const float a = dot(d, aim) / half_length, b = dot(d, side) / half_width, c = dot(d, third) / half_width;
        if (a * a + b * b + c * c < 1.0f) pick.rank = 0;
        else if (facing > std::cos(p.close_vision_angle * kDegrees) && distance < p.close_vision_range) pick.rank = 1;
        else if (facing > std::cos(p.vision_angle * kDegrees) && vision > distance) pick.rank = 2;
        else if (distance < p.touch_range) pick.rank = 3;
    }
    if (pick.rank == kNoRank && p.viable_radius > distance && distance < kMaxViable) pick.rank = 4;
    pick.distance = distance;
    return pick;
}

std::optional<Pick> find_target(const Params& params, const Vec3& actor, const Vec3& aim,
                                const std::vector<Candidate>& candidates, bool include_dead,
                                const SightTest& clear, int max_rank) {
    Pick best{0, kNoRank, std::numeric_limits<float>::max()};
    for (const auto& candidate : candidates) {
        if (!valid_target(candidate, include_dead)) continue;
        auto pick = score_target(params, actor, aim, candidate);
        const auto better = [&] {
            return pick.rank < best.rank || (pick.rank == best.rank && pick.distance < best.distance);
        };
        // 0x6983E5: only a would-be best is worth the ray; a blocked one may
        // still be known about (rank 5).
        if (pick.rank != kNoRank) {
            if (!better()) continue;
            if (clear && !clear(candidate)) pick.rank = kNoRank;
        }
        if (pick.rank == kNoRank && params.aware_radius > pick.distance) pick.rank = 5;
        if (pick.rank != kNoRank && better()) best = pick;
    }
    if (best.rank > max_rank) return std::nullopt;
    return best;
}

}  // namespace openusm::world::targeting

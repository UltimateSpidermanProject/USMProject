#include "world/carnage_arena.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace openusm::world::ai {
namespace {

using Vec3 = CarnageArena::Vec3;

struct Ring {
    Vec3 a, b;
    float radius;
};
constexpr std::array<Ring, CarnageArena::kRings> kRing{{
    {{-13.5f, -100.0f, 3191.0f}, {14.5f, -100.0f, 3193.5f}, 15.0f},
    {{-13.5f, -100.0f, 3157.0f}, {14.5f, -100.0f, 3155.0f}, 15.0f},
    {{16.25f, -100.0f, 3162.0f}, {16.25f, -100.0f, 3185.0f}, 8.0f},
    {{-6.0f, -100.0f, 3162.0f}, {-6.0f, -100.0f, 3185.0f}, 8.0f},
    {{-31.0f, -100.0f, 3162.0f}, {-31.0f, -100.0f, 3185.0f}, 5.0f},
}};
constexpr std::array<Vec3, CarnageArena::kPlatforms> kCentre{{
    {30.5f, -79.0f, 3173.5f}, {4.8f, -88.0f, 3173.5f}, {-19.5f, -89.25f, 3173.5f},
}};
constexpr std::array<Vec3, CarnageArena::kPlatforms> kHalf{{
    {6.0f, 2.0f, 8.5f}, {3.0f, 2.0f, 5.0f}, {6.5f, 2.0f, 2.0f},
}};

// Transition codes (boss_graph.h, 0x96CEB0).
constexpr int kPatrol = 5, kJump = 6, kJump1 = 7, kWebzip = 0xC, kMelee1 = 0x10, kRanged = 0x1B;

float square(const Vec3& a, const Vec3& b) noexcept {
    const float x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
    return x * x + y * y + z * z;
}

// 0x5C31D0 and the point it stands for.
Vec3 nearest(const Vec3& a, const Vec3& b, const Vec3& at) noexcept {
    const Vec3 way{b[0] - a[0], b[1] - a[1], b[2] - a[2]};
    const float length = way[0] * way[0] + way[1] * way[1] + way[2] * way[2];
    if (length <= 1e-6f) return a;
    const float t = std::clamp(((at[0] - a[0]) * way[0] + (at[1] - a[1]) * way[1] + (at[2] - a[2]) * way[2]) / length, 0.0f, 1.0f);
    return {a[0] + t * way[0], a[1] + t * way[1], a[2] + t * way[2]};
}

}  // namespace

Vec3 CarnageArena::platform(int which) noexcept { return kCentre[static_cast<std::size_t>(std::clamp(which, 0, kPlatforms - 1))]; }

int CarnageArena::platform_under(const Vec3& at, float margin_x, float margin_y, float margin_z) noexcept {
    for (std::size_t i = 0; i < kCentre.size(); ++i)
        if (std::abs(at[0] - kCentre[i][0]) <= std::max(0.0f, kHalf[i][0] + margin_x) &&
            std::abs(at[1] - kCentre[i][1]) <= std::max(0.0f, kHalf[i][1] + margin_y) &&
            std::abs(at[2] - kCentre[i][2]) <= std::max(0.0f, kHalf[i][2] + margin_z)) return static_cast<int>(i);
    return -1;
}

Vec3 CarnageArena::ring_centre(int ring, const Vec3& at) noexcept {
    const auto& r = kRing[static_cast<std::size_t>(std::clamp(ring, 0, kRings - 1))];
    return nearest(r.a, r.b, at);
}

float CarnageArena::ring_excess(int ring, const Vec3& at) noexcept {
    const float radius = kRing[static_cast<std::size_t>(std::clamp(ring, 0, kRings - 1))].radius;
    return square(ring_centre(ring, at), at) - radius * radius;
}

int CarnageArena::nearest_ring(const Vec3& at, float reach) noexcept {
    float best = reach * reach;
    int found = -1;
    for (int i = 0; i < kRings; ++i)
        if (const float excess = ring_excess(i, at); excess <= best) {
            best = excess;
            found = i;
        }
    return found;
}

Vec3 CarnageArena::safe_point(const Vec3& hero) noexcept {
    const std::array<Vec3, 7> places{kCentre[0], kCentre[1], kCentre[2], kRing[0].a, kRing[0].b, kRing[1].a, kRing[1].b};
    return *std::max_element(places.begin(), places.end(), [&](const Vec3& a, const Vec3& b) { return square(a, hero) < square(b, hero); });
}

int CarnageArena::platform_on_the_way(const Vec3& from, const Vec3& to, float reach) noexcept {
    float best = reach * reach;
    int found = -1;
    for (std::size_t i = 0; i < kCentre.size(); ++i) {
        const auto way = nearest(from, to, kCentre[i]);
        // 0x7049C0: the point of the box nearest to it, on the level.
        const float x = std::max(0.0f, std::abs(way[0] - kCentre[i][0]) - kHalf[i][0]);
        const float z = std::max(0.0f, std::abs(way[2] - kCentre[i][2]) - kHalf[i][2]);
        if (const float gap = x * x + z * z; gap < best) {
            best = gap;
            found = static_cast<int>(i);
        }
    }
    return found;
}

void CarnageArena::circle_start(const Vec3& self, float health_ratio) noexcept {
    ring = std::max(0, nearest_ring(self, 10000.0f));
    sequences = whips = 0;
    circling = 0.0f;
    health_at_start = health_ratio;
}

void CarnageArena::follow(const Vec3& hero) noexcept {
    centre = ring_centre(ring, hero);
    radius = kRing[static_cast<std::size_t>(std::clamp(ring, 0, kRings - 1))].radius - 3.0f;  // 0x938BC0
}

int CarnageArena::circle_over(float health_ratio, int most, float timeout, float loss) const noexcept {
    if (sequences >= most || (timeout >= 0.0f && circling > timeout)) return 1;
    return health_at_start - health_ratio > loss ? 2 : 0;
}

Vec3 CarnageArena::next_place(const Vec3& self, const Vec3& hero) const noexcept {
    const float x = centre[0] - self[0], z = centre[2] - self[2], length = std::sqrt(x * x + z * z);
    if (length <= 1e-4f) return self;
    const float dx = x / length, dz = z / length;
    const Vec3 here{centre[0] - radius * dx, centre[1], centre[2] - radius * dz};
    // The chord of a third of the ring, at 30 degrees from its diameter.
    constexpr float kCos = 0.8660254f, kSin = 0.5f;
    const float chord = 1.7320508f * radius;
    const std::array<Vec3, 3> places{{
        {here[0] + 2.0f * radius * dx, here[1], here[2] + 2.0f * radius * dz},
        {here[0] + chord * (dx * kCos - dz * kSin), here[1], here[2] + chord * (dz * kCos + dx * kSin)},
        {here[0] + chord * (dx * kCos + dz * kSin), here[1], here[2] + chord * (dz * kCos - dx * kSin)},
    }};
    float best = std::numeric_limits<float>::max();
    Vec3 to = self;
    for (const auto& p : places) {  // 0x707670
        const float far = square(p, hero);
        if (far < 7.5f * 7.5f || far > 20.0f * 20.0f) continue;
        const float score = std::abs(far - 15.0f * 15.0f) - 3.0f * std::min(5.0f, square(nearest(self, p, hero), hero));
        if (score < best) {
            best = score;
            to = p;
        }
    }
    return to;
}

std::optional<CarnageArena::Choice> CarnageArena::choose(const Vec3& self, const Vec3& hero) noexcept {
    const auto moves = [&] {
        ++sequences;
        whips = 0;
    };
    // Up on a platform: the blow of the platform beside him, a leap from
    // anywhere else.
    if (const int his = platform_under(hero); his >= 0) {
        moves();
        return Choice{his == platform_under(self) ? kMelee1 : kJump1, hero};
    }
    if (ring_excess(ring, hero) > 3.0f * 3.0f)  // 0x939020
        if (const int other = nearest_ring(hero, 3.0f); other >= 0) {
            ring = other;
            moves();
            return Choice{kPatrol, {hero[0], kRing[static_cast<std::size_t>(other)].a[1], hero[2]}};
        }
    const float gap = square(self, hero);
    if (whips == 0 && gap > 0.0f && gap < 25.0f * 25.0f) {
        ++whips;
        return Choice{kRanged, hero};
    }
    const auto to = next_place(self, hero);
    if (const float way = square(to, self); way > 5.0f * 5.0f) {
        moves();
        return Choice{way > 15.0f * 15.0f ? kWebzip : kJump, to};
    }
    if (gap > 0.0f && gap < 20.0f * 20.0f) {
        ++whips;
        return Choice{kRanged, hero};
    }
    return std::nullopt;
}

void CarnageArena::leg_start(const Vec3& self) noexcept {
    waypoint = goal;
    by_platform = false;
    if (done) return;
    const int which = platform_on_the_way(self, goal, 2.0f);
    if (which < 0 || platform_under(self, 1.0f, 0.0f, 1.0f) == which) return;
    waypoint = kCentre[static_cast<std::size_t>(which)];
    by_platform = true;
}

int CarnageArena::leg_check(const Vec3& self, float time, bool stuck) const noexcept {
    if (done) return 1;
    const float gap = square(waypoint, self);
    if (by_platform && gap < 4.0f * 4.0f) return kPatrol;  // the next leg
    if (gap >= 25.0f * 25.0f || std::abs(waypoint[1] - self[1]) > 2.0f) return kJump;
    if (gap >= 15.0f * 15.0f) return kWebzip;
    return time > 0.2f && stuck ? 2 : 0;
}

}  // namespace openusm::world::ai

#include "world/electro_posts.h"

#include <algorithm>
#include <cmath>

namespace openusm::world::ai {
namespace {
using Vec3 = std::array<float, 3>;
float squared(const Vec3& a, const Vec3& b) noexcept {
    const float x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
    return x * x + y * y + z * z;
}
constexpr float kCloser = 2.0f;  // 0x939060
}  // namespace

void ElectroPosts::to_ally(const Vec3& ally) noexcept {
    goal = {ally[0], ally[1] + 1.0f, ally[2]};  // 0x939068
    arrival = 2.5f;                             // 0x93906C
    x0 = 0.0f; v0 = 2.0f; x1 = v1 = 30.0f;      // 0x96F668, 0x939070..0x939078
    leg = Leg::kNone;
}

void ElectroPosts::to_target(const Vec3& target) noexcept {
    goal = {target[0], target[1] + 10.0f, target[2]};  // 0x93907C
    arrival = 30.0f;                                   // 0x939080
    x0 = v0 = 5.0f; x1 = v1 = 30.0f;                   // 0x939084..0x939090
    leg = Leg::kNone;
}

void ElectroPosts::to_sign(const Vec3& front) noexcept {
    goal = front;
    arrival = 3.0f;  // 0x9390A4
    x0 = 5.0f; v0 = 5.0f; x1 = 15.0f; v1 = 30.0f;  // 0x9390A0..0x939094
    leg = Leg::kNone;
}

int ElectroPosts::nearest(const std::vector<ElectroPost>& posts, const Vec3& to, int except) noexcept {
    int best = -1;
    float gap = 0.0f;
    for (std::size_t i = 0; i < posts.size(); ++i) {
        if (static_cast<int>(i) == except) continue;
        const float d = squared(posts[i].at, to);
        if (best < 0 || d < gap) { best = static_cast<int>(i); gap = d; }
    }
    return best;
}

int ElectroPosts::way_by_posts(const std::vector<ElectroPost>& posts, const Vec3& self, const Vec3& to) noexcept {
    const int first = nearest(posts, self);
    if (first < 0 || !posts[static_cast<std::size_t>(first)].clear) return -1;
    const float whole = squared(to, self), in = squared(posts[static_cast<std::size_t>(first)].at, self);
    if (!(in + kCloser < whole)) return -1;
    const int last = nearest(posts, to);
    if (last < 0 || last == first) return -1;
    const float out = squared(posts[static_cast<std::size_t>(last)].at, to);
    return std::sqrt(in) + std::sqrt(out) + kCloser < std::sqrt(whole) ? last : -1;
}

bool ElectroPosts::worth_it(const std::vector<ElectroPost>& posts, const Vec3& self, const Vec3& target, float gap_min,
                            float gap_max) noexcept {
    const float gap = squared(self, target);
    if (gap <= gap_min * gap_min || gap >= gap_max * gap_max) return false;
    const int first = nearest(posts, self), last = nearest(posts, target);
    if (first < 0 || first == last) return false;
    const auto& post = posts[static_cast<std::size_t>(first)];
    return squared(post.at, self) < gap && squared(posts[static_cast<std::size_t>(last)].at, target) < gap &&
           std::abs(post.at[1] - self[1]) < 3.0f;  // 0x938C58
}

int ElectroPosts::pick_exit(const std::vector<ElectroPost>& posts, const Vec3& self, const Vec3& target, int except, float desired,
                            combo::RetailRand& rand) noexcept {
    int best = -1;
    float least = 3.4e38f;
    const float sx = self[0] - target[0], sz = self[2] - target[2];
    for (std::size_t i = 0; i < posts.size(); ++i) {
        if (static_cast<int>(i) == except) continue;
        const float x = posts[i].at[0] - target[0], z = posts[i].at[2] - target[2];
        // +0x1C, the angle between him and the post seen from the target: 75 degrees is best.
        float turn = std::abs(75.0f - std::atan2(sx * z - sz * x, sx * x + sz * z) * 57.2958f);
        if (turn > 180.0f) turn = 360.0f - turn;
        const float score = turn * turn + 225.0f * static_cast<float>(rand.next()) * 3.05185094e-05f +
                            0.25f * std::abs(squared(posts[i].at, target) - desired * desired) + (posts[i].clear ? 0.0f : 1.0e6f);
        if (score < least) { least = score; best = static_cast<int>(i); }
    }
    return best;
}

bool ElectroPosts::leg_blocked(float gap, float dt) noexcept {
    if (gap < leg_best - 0.05f) {
        leg_best = gap;
        leg_held = 0.0f;
    } else {
        leg_held += dt;
    }
    return leg == Leg::kStraight && leg_held > 1.5f;
}

void ElectroPosts::leg_start(const std::vector<ElectroPost>& posts, const Vec3& self, bool suited) noexcept {
    leg_best = 1e9f;
    leg_held = 0.0f;
    if (leg == Leg::kNone && !suited) {
        if (const int out = way_by_posts(posts, self, goal); out >= 0) {
            in_post = nearest(posts, self);
            out_post = out;
            leg = Leg::kToPost;
            return;
        }
    }
    leg = Leg::kStraight;
}

ElectroPosts::Vec3 ElectroPosts::leg_goal(const std::vector<ElectroPost>& posts) const noexcept {
    return leg == Leg::kToPost && in_post >= 0 && static_cast<std::size_t>(in_post) < posts.size()
        ? posts[static_cast<std::size_t>(in_post)].at : goal;
}

float ElectroPosts::leg_speed(float gap) const noexcept {  // 0x6B6CC0
    return v0 + (v1 - v0) * std::sqrt(std::clamp((gap - x0) / (x1 - x0), 0.0f, 1.0f));
}

}  // namespace openusm::world::ai

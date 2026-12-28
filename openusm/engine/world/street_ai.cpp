#include "world/street_ai.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <queue>
#include <utility>

namespace openusm::world::ai {

namespace {

StreetVec minus(const StreetVec& a, const StreetVec& b) noexcept { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
StreetVec plus(const StreetVec& a, const StreetVec& b, float k) noexcept {
    return {a[0] + b[0] * k, a[1] + b[1] * k, a[2] + b[2] * k};
}
float dot(const StreetVec& a, const StreetVec& b) noexcept { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
float length(const StreetVec& a) noexcept { return std::sqrt(dot(a, a)); }
float draw(combo::RetailRand& rand) noexcept { return static_cast<float>(rand.next()) * 3.05185094e-05f; }
// 0x693340: an angle of 360 or more sees everything.
float cosine(float degrees) noexcept { return degrees >= 360.0f ? -1.0f : std::cos(degrees * 0.0174532924f); }

}  // namespace

std::optional<SightPick> pick_target(const Sight& sight, const StreetVec& self, const StreetVec& forward,
                                     const std::vector<SightTarget>& targets, const ClearLine& clear, int worst) {
    constexpr int kNone = 7;
    const float range = std::min(sight.vision_range, 75.0f), aware = std::min(sight.aware_radius, 75.0f);
    std::optional<SightPick> best;
    int best_rank = kNone;
    float best_distance = 3.40282347e+38f;
    for (const auto& target : targets) {
        const auto way = minus(target.position, self);
        const float d = length(way);
        if (sight.perfect) {  // 0x697F8F
            if (d >= best_distance) continue;
            best_rank = 3;
            best_distance = d;
            best = SightPick{target.id, 3, d};
            continue;
        }
        int rank = kNone;
        if (d < range) {
            // An ellipse on the ground that starts at him and lies ahead.
            const auto from_middle = minus(target.position, plus(self, forward, 0.5f * sight.ellipse_length));
            const float along = dot(from_middle, forward) / (0.5f * sight.ellipse_length);
            const float side = (from_middle[0] * forward[2] - from_middle[2] * forward[0]) / (0.5f * sight.ellipse_width);
            const float up = from_middle[1] / (0.5f * sight.ellipse_width);
            const float ahead = d > 0.01f ? dot(way, forward) / d : 1.0f;
            if (along * along + side * side + up * up < 1.0f) rank = 0;
            else if (ahead > cosine(sight.close_angle) && d < sight.close_range) rank = 1;
            else if (ahead > cosine(sight.vision_angle)) rank = 2;
            else if (d < sight.touch_range) rank = 3;
        }
        if (rank == kNone && d < sight.viable_radius) rank = 4;
        const bool better = rank < best_rank || (rank == best_rank && d < best_distance);
        if (rank != kNone && better && clear && !clear(self, target.position)) rank = kNone;
        if (rank == kNone && d < aware) rank = 5;  // 0x698466
        if (rank == kNone || !(rank < best_rank || (rank == best_rank && d < best_distance))) continue;
        best_rank = rank;
        best_distance = d;
        best = SightPick{target.id, rank, d};
    }
    return best && best->rank <= worst ? best : std::nullopt;
}

float next_selection(const Sight& sight, combo::RetailRand& rand) noexcept {
    return sight.selection_time < 0.0f ? -1.0f : sight.selection_time * (0.9f + 0.2f * draw(rand));
}

float fear_value(FearEvent event, combo::RetailRand& rand) noexcept {
    // 0x6907D0..0x690F60: the middle and how far a draw goes from it.
    static constexpr float kValues[][2]{{-0.15f, 0.05f}, {-0.25f, 0.0f}, {-0.05f, 0.05f}, {-0.1f, 0.05f},
                                        {-0.15f, 0.1f},  {-0.2f, 0.1f},  {-0.2f, 0.1f},   {-0.15f, 0.1f},
                                        {-0.35f, 0.2f},  {-0.5f, 0.2f},  {0.0f, 0.0f},    {0.75f, 0.0f}};
    const auto& value = kValues[static_cast<std::size_t>(event)];
    return value[0] + (2.0f * draw(rand) - 1.0f) * value[1];
}

void FearInode::feel(FearEvent event, float amount, combo::RetailRand& rand) noexcept {
    const float value = fear_value(event, rand) * amount;
    if (event < FearEvent::Separator) {
        courage = std::max(-1.0f, courage + value * internal_fear_mul);
        wait = 0.0f;
        calm = 0.5f;
    } else {
        courage = std::min(1.0f, courage + value * internal_bravado_mul);
        wait = 0.5f;
        calm = 0.1f;
    }
}

void FearInode::step(float seconds, bool fleeing, bool cowering, combo::RetailRand& rand) noexcept {
    wait -= seconds;
    if (wait <= 0.0f) {
        wait = 0.25f;
        if (courage < morale_break_value - 0.0001f && !fleeing_forced && !fleeing_stop_forced && !cowering_forced && !cowering &&
            !fleeing) {
            // 0x689160: the lower his courage, the surer.
            const float chance = (courage - morale_break_value) / (-1.0f - morale_break_value) * morale_break_chance;
            if (draw(rand) <= chance) {
                if (fleeing_enabled && (!cowering_enabled || draw(rand) <= flee_chance_vs_cower)) fleeing_forced = true;
                else if (cowering_enabled) cowering_forced = true;
            }
        }
    } else if (threat && fleeing_entity_forced) {
        fleeing_forced = true;
    }
    calm -= seconds;
    if (calm > 0.0f) return;
    calm = 0.0f;
    if (courage < 0.0f) courage = std::min(0.0f, courage + fear_decrement_speed * seconds);
    else if (bravado_increment_speed > 0.0001f) courage = std::min(1.0f, courage + bravado_increment_speed * seconds);
    else courage = 0.0f;
}

bool FearInode::starts_to_flee() const noexcept {
    return threat && fleeing_forced && (fleeing_stop_disabled || (fleeing_enabled && !fleeing_stop_forced));
}

bool FearInode::keeps_fleeing() const noexcept {
    return fleeing_stop_disabled || (fleeing_enabled && !fleeing_stop_forced && threat);
}

void FearInode::chased(bool on) noexcept {
    if (on) {
        threat = true;
        cowering_enabled = false;
    } else {
        threat = false;  // 0x460A44: nobody left to run from
    }
    fleeing_forced = on;
    fleeing_stop_forced = !on;
    fleeing_stop_disabled = on;
}

void FearInode::obeyed() noexcept {
    if (fleeing_forced) fleeing_entity_forced = false;
    fleeing_forced = fleeing_stop_forced = cowering_forced = false;
}

std::optional<StreetVec> flee_point(const FleeWay& way, const StreetVec& self, const StreetVec& threat, const Ray& ray) {
    auto away = minus(self, threat);
    const float apart = length(away);
    if (apart > 1e-5f) for (auto& v : away) v /= apart;
    auto out = plus(threat, away, way.desired);
    if (const auto wall = ray ? ray(self, out) : std::nullopt) {
        out = plus(wall->point, wall->normal, 0.1f);
        auto normal = wall->normal;
        auto best = out;
        auto leg = minus(out, self);
        float farthest = dot(leg, leg), run = farthest;
        for (int i = 0; i < way.reflections && run < way.reflect_within * way.reflect_within && run > 0.0001f; ++i) {
            // The way back, mirrored in the wall.
            StreetVec back{};
            const float size = std::sqrt(run);
            for (std::size_t k = 0; k < 3; ++k) back[k] = -leg[k] / size;
            const float twice = 2.0f * dot(back, normal) / std::max(dot(normal, normal), 1e-6f);
            StreetVec next{};
            for (std::size_t k = 0; k < 3; ++k) next[k] = normal[k] * twice - back[k];
            const float unit = length(next);
            if (unit > 1e-5f) for (auto& v : next) v /= unit;
            const auto from = out;
            out = plus(from, next, std::min(99.0f, way.desired));
            bool blocked = false;
            if (const auto other = ray(from, out)) {
                out = plus(other->point, other->normal, 0.1f);
                normal = other->normal;
                blocked = true;
            }
            const auto gone = minus(out, self);
            if (dot(gone, gone) > farthest) {
                farthest = dot(gone, gone);
                best = out;
            }
            if (!blocked) break;
            leg = minus(out, from);
            run = dot(leg, leg);
        }
        out = best;
    }
    const auto gone = minus(out, self);
    if (dot(gone, gone) <= way.least * way.least) return std::nullopt;
    return out;
}

std::optional<StreetVec> FleeInode::step(float seconds, const StreetVec& self, const StreetVec& threat, const Ray& ray) {
    time += seconds;
    const auto hidden = [&] { return ray && ray(threat, self).has_value(); };  // 0x6B4E94
    if (state == State::Cower) {  // cower_failure, five seconds
        if (time >= 5.0f) state = State::Done;  // exit_layer_always
        return std::nullopt;
    }
    if (state == State::Done) return std::nullopt;
    if (state == State::Running) {
        const auto left = minus(goal, self);
        const auto moved = minus(self, held_at);
        if (dot(moved, moved) > 0.25f) held_at = self, held = 0.0f;
        // NATIVE: the retail goto keeps to the quad paths and never ends in the
        // corner of a doorstep. Stopped there for 1.5 s he turns round, past
        // whoever is after him.
        else if ((held += seconds) >= 1.5f) {
            held = 0.0f;
            if (const auto back = flee_point(kFleeLayer, self, plus(self, minus(self, threat), 1.0f), ray)) goal = *back, time = 0.0f;
        }
        // INFERENCE: ten seconds on one way is a way he cannot walk.
        if (std::hypot(left[0], left[2]) > 2.0f && time < 10.0f) return goal;
        state = State::Begin;
    }
    time = 0.0f;
    if (hidden()) {
        state = State::Done;  // exit_layer_on_success
        return std::nullopt;
    }
    if (const auto to = flee_point(kFleeLayer, self, threat, ray)) {
        goal = *to;
        held_at = self;
        held = 0.0f;
        state = State::Running;
        return goal;
    }
    state = State::Cower;
    return std::nullopt;
}

bool follow_caught(const FollowInode& follow, const StreetVec& self, const StreetVec& target,
                   const StreetVec& target_forward) noexcept {
    const auto gap = minus(self, plus(target, target_forward, -2.0f));
    return dot(gap, gap) < follow.exit_distance * follow.exit_distance;
}

std::vector<StreetVec> way_round(const StreetVec& from, const StreetVec& to, const ClearLine& clear, int reach) {
    if (!clear || reach < 1) return {};
    if (clear(from, to)) return {to};
    const int side = 2 * reach + 1;
    struct Node {
        float cost = 3.40282347e+38f;
        int before = -1;
        bool done = false;
    };
    std::vector<Node> nodes(static_cast<std::size_t>(side) * static_cast<std::size_t>(side));
    const auto place = [&](int i) {
        return StreetVec{from[0] + static_cast<float>(i % side - reach), from[1], from[2] + static_cast<float>(i / side - reach)};
    };
    const auto left = [&](int i) {
        const auto p = place(i);
        return std::hypot(to[0] - p[0], to[2] - p[2]);
    };
    using Entry = std::pair<float, int>;
    std::priority_queue<Entry, std::vector<Entry>, std::greater<>> open;
    const int start = reach * side + reach;
    nodes[static_cast<std::size_t>(start)].cost = 0.0f;
    open.push({left(start), start});
    int best = start;
    bool arrives = false;
    while (!open.empty() && !arrives) {
        const int at = open.top().second;
        open.pop();
        auto& node = nodes[static_cast<std::size_t>(at)];
        if (node.done) continue;
        node.done = true;
        if (left(at) < left(best)) best = at;
        if (at != start && left(at) < 1.5f && clear(place(at), to)) {
            best = at;
            arrives = true;
            break;
        }
        for (int dz = -1; dz <= 1; ++dz)
            for (int dx = -1; dx <= 1; ++dx) {
                const int x = at % side + dx, z = at / side + dz;
                if ((!dx && !dz) || x < 0 || z < 0 || x >= side || z >= side) continue;
                const int next = z * side + x;
                auto& other = nodes[static_cast<std::size_t>(next)];
                const float cost = node.cost + (dx && dz ? 1.41421356f : 1.0f);
                if (other.done || cost >= other.cost || !clear(place(at), place(next))) continue;
                other.cost = cost;
                other.before = at;
                open.push({cost + left(next), next});
            }
    }
    if (best == start) return {};
    std::vector<StreetVec> steps;
    if (arrives) steps.push_back(to);
    for (int i = best; i != start; i = nodes[static_cast<std::size_t>(i)].before) steps.push_back(place(i));
    std::reverse(steps.begin(), steps.end());
    // Only the corners: each time, the farthest step he can go straight to.
    std::vector<StreetVec> corners;
    StreetVec at = from;
    for (std::size_t i = 0; i < steps.size();) {
        std::size_t far = i;
        for (std::size_t k = i + 1; k < steps.size() && clear(at, steps[k]); ++k) far = k;
        corners.push_back(at = steps[far]);
        i = far + 1;
    }
    return corners;
}

}  // namespace openusm::world::ai

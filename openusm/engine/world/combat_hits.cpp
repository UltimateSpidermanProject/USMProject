#include "world/combat_hits.h"

#include <algorithm>
#include <cmath>

#include "core/retail_string_hash.h"

namespace openusm::world::combat {
namespace {

// The retail tests run on the x87 stack with float operands; double keeps the
// extended-precision intermediates closer than float would.
double D(float f) noexcept { return static_cast<double>(f); }

double dist2(const Vec3& a, const Vec3& b) noexcept {
    const double dx = D(a[0]) - D(b[0]);
    const double dy = D(a[1]) - D(b[1]);
    const double dz = D(a[2]) - D(b[2]);
    return dx * dx + dy * dy + dz * dz;
}

double len2(const Vec3& v) noexcept { return D(v[0]) * D(v[0]) + D(v[1]) * D(v[1]) + D(v[2]) * D(v[2]); }

double sq(double v) noexcept { return v * v; }

}  // namespace

// ---- hit window -------------------------------------------------------------

void HitWindow::attack_begin(std::uint32_t node, const Vec3& world_position) {
    nodes_.push_back(HitNode{node, world_position});
}

void HitWindow::attack_end(std::uint32_t node) {
    const auto it = std::find_if(nodes_.begin(), nodes_.end(), [&](const HitNode& n) { return n.node == node; });
    if (it != nodes_.end()) nodes_.erase(it);
}

std::vector<Vec3> HitWindow::sample(const std::vector<Vec3>& current, float radius, std::size_t cap) {
    std::vector<Vec3> out;
    // 0x468413: (r * 1.5)^2 on the x87 stack, stored as a float.
    const double scaled = D(radius) * D(kSampleGapScale);
    const float limit = static_cast<float>(scaled * scaled);
    const std::size_t n = std::min(current.size(), nodes_.size());
    for (std::size_t i = 0; i < n; ++i) {
        const Vec3& cur = current[i];
        Vec3& prev = nodes_[i].previous;
        if (out.size() < cap) {
            out.push_back(cur);
            if (out.size() < cap && dist2(prev, cur) > D(limit)) {
                // 0x4684E4..0x46857D: prev + (cur - prev) * 0.5 on the x87
                // stack, each component stored as a float.
                Vec3 mid{};
                for (std::size_t k = 0; k < 3; ++k)
                    mid[k] = static_cast<float>(D(prev[k]) + (D(cur[k]) - D(prev[k])) * D(kSampleMidpoint));
                out.push_back(mid);
            }
        }
        prev = cur;  // 0x468580: always
    }
    return out;
}

bool HitSet::contains(std::uint32_t id) const noexcept {
    return std::find(ids_.begin(), ids_.end(), id) != ids_.end();
}

void HitSet::insert(std::uint32_t id) { ids_.push_back(id); }

bool spheres_overlap(const Vec3& p, float r1, const Vec3& c, float r2) noexcept {
    return dist2(p, c) < sq(D(r1) + D(r2));
}

HitTest test_hit_candidate(const std::vector<Vec3>& samples, const Vec3& attacker_position, float radius,
                           const HitVictim& victim, const HitSet& hit_set) noexcept {
    HitTest t;
    // a. 0x468763..0x4687B6: attacker position against victim position.
    if (!(dist2(attacker_position, victim.position) < sq(D(radius) + D(kBroadPhasePad)))) {
        t.reject = HitReject::OutOfBroadPhase;
        return t;
    }
    // b. 0x4687BC: the per-state hit set.
    if (hit_set.contains(victim.id)) {
        t.reject = HitReject::AlreadyHit;
        return t;
    }
    // c. 0x4687F5..0x468971: nearest sample, the minimum kept as a float.
    float best = kNearestSeed;
    std::optional<std::size_t> best_index;
    for (std::size_t i = 0; i < samples.size(); ++i) {
        const double d = dist2(samples[i], victim.position);
        if (d < D(best)) {
            best = static_cast<float>(d);
            best_index = i;
        }
    }
    if (!best_index || !(D(best) < sq(D(radius) + D(kNearestSamplePad)))) {
        t.reject = HitReject::NoSampleNear;
        return t;
    }
    // d. 0x4685B0: sphere of radius r at the sample against the victim volumes.
    const Vec3& p = samples[*best_index];
    bool overlap = false;
    for (const auto& v : victim.volumes) {
        if (spheres_overlap(p, radius, v.center, v.radius)) {
            overlap = true;
            break;
        }
    }
    if (!overlap) {
        t.reject = HitReject::NoOverlap;
        return t;
    }
    t.hit = true;
    t.sample_index = *best_index;
    t.hit_point = p;
    return t;
}

float hero_capsule_hit_radius(const Vec3& left_calf, const Vec3& right_calf, const Vec3& pelvis, const Vec3& head,
                              const Vec3& spine) noexcept {
    float axis = 0.0f;
    for (std::size_t i = 0; i < 3; ++i) {
        const float base = 0.25f * (left_calf[i] + right_calf[i]) + 0.5f * pelvis[i], end = 0.75f * head[i] + 0.25f * spine[i];
        axis += (end - base) * (end - base);
    }
    return 0.5f * std::sqrt(axis) + kHeroCapsuleRadius;
}

std::vector<ComboHit> check_for_hits(HitWindow& window, const std::vector<Vec3>& node_positions,
                                     std::uint32_t attacker_id, const Vec3& attacker_position, float radius,
                                     const std::vector<HitVictim>& victims, HitSet& hit_set,
                                     std::optional<std::uint32_t> combat_target_id) {
    std::vector<ComboHit> hits;
    if (!window.open()) return hits;  // 0x4772A4: node count <= 0
    const auto samples = window.sample(node_positions, radius);
    for (std::size_t i = 0; i < victims.size(); ++i) {
        const auto& v = victims[i];
        if (v.id == attacker_id) continue;  // 0x47735D
        const auto t = test_hit_candidate(samples, attacker_position, radius, v, hit_set);
        if (!t.hit) continue;
        hit_set.insert(v.id);  // 0x47738F
        hits.push_back(ComboHit{i, t.hit_point, combat_target_id && *combat_target_id == v.id});
    }
    return hits;
}

std::vector<PedestrianHit> check_pedestrian_hits(const std::vector<Vec3>& samples, const Vec3& attacker_position,
                                                 float radius, float damage, std::vector<Pedestrian>& pedestrians,
                                                 HitSet& pedestrian_set) {
    std::vector<PedestrianHit> hits;
    const double reach2 = sq(D(kPedestrianHitRadius) + D(radius));
    for (std::size_t i = 0; i < pedestrians.size(); ++i) {
        auto& p = pedestrians[i];
        if (p.skipped || p.dead) continue;
        if (!(dist2(attacker_position, p.position) < sq(D(radius) + D(kBroadPhasePad)))) continue;
        if (pedestrian_set.contains(p.id)) continue;
        for (const auto& s : samples) {
            if (!(dist2(s, p.position) < reach2)) continue;
            // 0x72E2F2: hp -= damage; <= 0 -> 0 and dead.
            p.hit_points = -damage + p.hit_points;
            bool killed = false;
            if (p.hit_points <= 0.0f) {
                p.hit_points = 0.0f;
                p.dead = true;
                killed = true;
            }
            pedestrian_set.insert(p.id);  // 0x72E3F8
            hits.push_back(PedestrianHit{i, s, killed});
            break;
        }
    }
    return hits;
}

// ---- reaction ---------------------------------------------------------------

Vec3 retail_normalize(const Vec3& v) noexcept {
    const double l2 = len2(v);
    if (!(l2 > D(kNormalizeEpsilon))) return v;
    const double inv = 1.0 / std::sqrt(l2);
    return {static_cast<float>(inv * D(v[0])), static_cast<float>(inv * D(v[1])), static_cast<float>(inv * D(v[2]))};
}

namespace {

// 0x454BCE / 0x454D4E: a direction below 1e-4 squared is replaced by
// normalize(victim - attacker) when the attacker resolves.
Vec3 reaction_direction(const ReactionRequest& q) noexcept {
    if (!(len2(q.direction) < D(kReactionDirEpsilon)) || !q.attacker_position) return q.direction;
    const Vec3 d{q.victim_position[0] - (*q.attacker_position)[0], q.victim_position[1] - (*q.attacker_position)[1],
                 q.victim_position[2] - (*q.attacker_position)[2]};
    return retail_normalize(d);
}

void store_payload(PendingReaction& r, const ReactionRequest& q, const Vec3& dir) noexcept {
    r.attacker_category = q.attacker_category;
    r.move_class = q.move_class;
    r.attacker_id = q.attacker_id;
    r.direction = dir;
    r.flag_b0 = q.flag_b0;
}

}  // namespace

bool request_hit_reaction(PendingReaction& r, const ReactionRequest& q) noexcept {
    if (q.category == 0) return false;            // 0x454B87: empty string_hash
    if (!q.force && r.hit_gate) return false;     // 0x454B95
    r.hit_category = q.category;                  // +0x90
    r.hit_stamp = q.frame_stamp;                  // +0x88
    r.hit_latch = r.hit_gate;                     // +0x85
    const Vec3 dir = reaction_direction(q);
    if (r.special_stamp == -1) store_payload(r, q, dir);  // 0x454C7F
    return true;
}

bool request_special_reaction(PendingReaction& r, const ReactionRequest& q) noexcept {
    if (q.category == 0) return false;
    if (!q.force && r.special_gate) return false;
    r.special_category = q.category;              // +0x94
    r.special_stamp = q.frame_stamp;              // +0x8C
    r.special_latch = r.special_gate;             // +0x86
    store_payload(r, q, reaction_direction(q));
    return true;
}

void clear_hit_reaction(PendingReaction& r) noexcept {
    r.hit_stamp = -1;
    r.hit_latch = false;
    if (r.special_stamp == -1) {
        r.attacker_category = 0;
        r.move_class = kClearedMoveClass;
        r.attacker_id = 0;
        r.direction = {0.0f, 0.0f, 1.0f};  // 0x91F4F4
    }
}

HitReactionResult react_to_hit(PendingReaction& r, const HitReactionInput& in) noexcept {
    HitReactionResult out;
    ReactionRequest q;
    q.category = in.reaction;  // vt+0xF4 default 0x445390: identity
    q.attacker_category = in.attacker_category;
    q.move_class = in.move_class;
    q.attacker_id = in.attacker_id;
    q.direction = in.direction;
    q.flag_b0 = false;
    q.force = in.force;
    q.attacker_position = in.attacker_position;
    q.victim_position = in.victim_position;
    q.frame_stamp = in.frame_stamp;
    out.hit_requested = request_hit_reaction(r, q);

    // vt+0x128, base 0x4677F0.
    if (r.busy) {
        clear_hit_reaction(r);
        out.base = BaseReact::Busy;
        out.returned = true;
        return out;
    }
    if (in.victim_has_attacker_category) {
        ReactionRequest s = q;
        s.category = in.avoid_category;
        s.flag_b0 = false;
        request_special_reaction(r, s);
        clear_hit_reaction(r);
        out.base = BaseReact::Special;
        out.returned = true;
        return out;
    }
    if (in.reaction == retail_hash("Feed_Loop_By_Venom") && in.feed_reject_category) {  // 0x467893
        ReactionRequest s = q;
        s.category = in.feed_reject_category;
        s.flag_b0 = false;
        request_special_reaction(r, s);
        clear_hit_reaction(r);
        out.base = BaseReact::FeedRejected;
        out.returned = true;
        out.attacker_burst = in.feed_burst_damage;  // 0x46798C: his own damage_inode, 0x444DA0
        return out;
    }
    out.base = BaseReact::None;
    out.returned = false;
    return out;
}

HitReactionInput reaction_input_for(const combo::ComboMove& move, std::uint32_t attacker_id,
                                    const Vec3& attacker_position, const Vec3& victim_position,
                                    std::int32_t frame_stamp) noexcept {
    HitReactionInput in;
    in.reaction = move.results_field_8;
    in.attacker_category = move.category_hash;
    in.avoid_category = move.results_field_c;
    in.move_class = move.move_class;
    in.attacker_id = attacker_id;
    in.direction = {0.0f, 0.0f, 0.0f};
    in.force = true;
    in.attacker_position = attacker_position;
    in.victim_position = victim_position;
    in.frame_stamp = frame_stamp;
    return in;
}

// ---- orientated_react -------------------------------------------------------

std::optional<Vec3> orientated_react_facing(float param55, float param57) noexcept {
    // 0x4A236B: (p55 * -1, 0, p57 * -1), normalised, then |v|^2 > 1e-4.
    const Vec3 v = retail_normalize({param55 * -1.0f, 0.0f, param57 * -1.0f});
    const double l2 = D(v[0]) * D(v[0]) + D(v[2]) * D(v[2]);
    if (!(l2 > D(kReactionDirEpsilon))) return std::nullopt;
    return v;
}

// ---- subdual ----------------------------------------------------------------

bool subdual_defeat(float subdual, float hit_points) noexcept {
    return subdual > kReactionDirEpsilon && hit_points < kReactionDirEpsilon;  // 1e-4 = 0x8711FC
}

}  // namespace openusm::world::combat

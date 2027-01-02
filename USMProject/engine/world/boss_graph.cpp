#include "world/boss_graph.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

#include "core/retail_string_hash.h"

namespace openusm::world::ai {

namespace {

using Vec3 = BossSenses::Vec3;
constexpr float kRadians = 0.0174532924f;  // 0x870F14

// 0x96CEB0, codes 0..0x4A.
constexpr std::array<const char*, 0x4B> kNames{
    "exit_request", "success", "failure", "interrupt", "threat", "patrol", "jump", "jump_1", "jump_2", "jump_3", "jump_4",
    "jump_5", "webzip", "webzip_1", "webzip_2", "melee", "melee_1", "melee_2", "melee_3", "melee_4", "melee_5", "melee_6",
    "melee_7", "melee_8", "melee_9", "melee_10", "melee_11", "ranged", "ranged_1", "ranged_2", "ranged_3", "ranged_4",
    "ranged_5", "ranged_6", "ranged_7", "ranged_8", "ranged_9", "ranged_10", "ranged_11", "grab", "grab_1", "grab_2",
    "teleport", "retaliate_1", "retaliate_2", "chase", "chase_1", "changed_tgt", "launch", "land", "dodge", "dodge_2",
    "react", "recharge", "flee_near", "flee_near_1", "flee_near_2", "flee_near_3", "flee_far", "wait", "point", "spot",
    "freeze", "taunt", "cheer", "subdued", "reset", "attach", "obstacle", "nav_jump", "feed", "stand", "fall", "crawl",
    "transition"};

float flat_distance(const Vec3& a, const Vec3& b) noexcept { return std::hypot(a[0] - b[0], a[2] - b[2]); }
float distance(const Vec3& a, const Vec3& b) noexcept {
    return std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
}
Vec3 along(const Vec3& from, const Vec3& direction, float metres) noexcept {
    return {from[0] + direction[0] * metres, from[1] + direction[1] * metres, from[2] + direction[2] * metres};
}
// Cosine between the boss's forward row and the line to a point, both unit.
float facing_cosine(const Vec3& forward, const Vec3& self, const Vec3& point) noexcept {
    const float d = distance(self, point);
    if (d < 1e-4f) return 1.0f;
    return ((point[0] - self[0]) * forward[0] + (point[1] - self[1]) * forward[1] + (point[2] - self[2]) * forward[2]) / d;
}
// The boss's x row: its sign tells the side of the target (0x703BC0).
float side_of(const Vec3& forward, const Vec3& self, const Vec3& point) noexcept {
    return (point[0] - self[0]) * forward[2] - (point[2] - self[2]) * forward[0];
}

}  // namespace

const char* transition_name(int value) noexcept {
    return value >= 0 && static_cast<std::size_t>(value) < kNames.size() ? kNames[static_cast<std::size_t>(value)] : nullptr;
}

const GraphParam* GraphState::find(std::uint32_t hash_of) const noexcept {
    for (const auto& p : params)
        if (p.name == hash_of) return &p;
    return nullptr;
}
float GraphState::number(const char* param, float fallback) const noexcept {
    const auto* p = find(retail_hash(param));
    if (!p) return fallback;
    float f;
    std::memcpy(&f, &p->bits, 4);
    return f;
}
int GraphState::integer(const char* param, int fallback) const noexcept {  // 0x6CDF50
    const auto* p = find(retail_hash(param));
    return p ? static_cast<int>(p->bits) : fallback;
}
std::uint32_t GraphState::hash(const char* param) const noexcept {
    const auto* p = find(retail_hash(param));
    return !p ? 0u : p->text.empty() ? p->bits : retail_hash(p->text);
}
const GraphState* BossGraph::find(std::uint32_t hash) const noexcept {
    for (const auto& s : states)
        if (s.name == hash) return &s;
    return nullptr;
}

BossGraph read_boss_graph(const format::AiStateGraph& graph, std::uint32_t name) {
    BossGraph out;
    out.name = name;
    if (graph.field_1c) out.initial = graph.field_1c->words[3];
    for (const auto& s : graph.states) {
        GraphState state;
        state.name = s.words[3];
        state.flags = s.words[4];
        state.type = s.words[5];
        for (const auto& p : s.params) {
            GraphParam param{p.name_hash, p.value_bits, {}};
            if (p.type == 3) {
                const auto* text = reinterpret_cast<const char*>(p.tail.data());
                param.text.assign(text, std::find(text, text + p.tail_size, '\0'));
            }
            state.params.push_back(std::move(param));
        }
        out.states.push_back(std::move(state));
    }
    return out;
}

bool graph_supported(const BossGraph& graph) noexcept {
    if (!graph.find(graph.initial)) return false;
    return std::any_of(graph.states.begin(), graph.states.end(), [](const auto& s) {
        return s.type == 0xF6 || s.type == 0xC8 || s.type == 0xC3 || s.type == 0xD3 || s.type == 0x1CB || s.type == 0x1CD ||
               s.type == 0x3B || s.type == 0x3C || s.type == 0x3D || s.type == 0x1B2 ||
               s.type == 0x1BD || s.type == 0x1C1 || s.type == 0x2A || s.type == 0x87 || s.type == 0x88 ||
               s.type == 0x8A || s.type == 0x8C || s.type == 0xDE || s.type == 0xEF || s.type == 0x51 || s.type == 0x7C || s.type == 0x76 ||
               s.type == 0xBD || s.type == 0x2B || s.type == 0x2C || s.type == 0xCA || s.type == 0x13 || s.type == 0x19 || s.type == 0x26 ||
               s.type == 0x18E || s.type == 0x86 || s.type == 0x38 || s.type == 0x43 || s.type == 0x4E || s.type == 0x19C ||
               s.type == 0x79 || s.type == 0x71 || s.type == 0x6F || s.type == 0x70 || s.type == 0x1BE;
    }) || graph.name == retail_hash("rhino_chase");
}

Next next_state(const GraphState& state, int value) noexcept {
    if (value == code::kInteraction) return {Next::Kind::kState, retail_hash("interaction")};
    const auto* name = transition_name(value);
    if (!name) return {};
    const auto to = [&](const GraphParam* p) -> Next {
        if (p->bits == retail_hash("previous_state")) return {Next::Kind::kPrevious, 0};
        return {Next::Kind::kState, p->bits};
    };
    if (const auto* p = state.find(retail_hash("to_state_always"))) return to(p);
    if (state.find(retail_hash("exit_layer_always"))) return {Next::Kind::kExitLayer, 0};
    if (const auto* p = state.find(retail_hash("to_state_on_" + std::string(name)))) return to(p);
    if (state.find(retail_hash("exit_layer_on_" + std::string(name)))) return {Next::Kind::kExitLayer, 0};
    return {};
}

int exit_code(const GraphState& state, int value) noexcept {
    const auto* p = state.find(retail_hash("exit_layer_always"));
    if (const auto* name = transition_name(value); !p && name) p = state.find(retail_hash("exit_layer_on_" + std::string(name)));
    const auto own = p ? static_cast<std::int32_t>(p->bits) : -1;
    return own < 0 ? value : own ? code::kSuccess : code::kFailure;
}

int signal_code(const GraphState& state, const std::vector<std::uint32_t>& raised) noexcept {
    if (raised.empty()) return 0;
    for (const int value : {code::kSuccess, code::kFailure, code::kInterrupt, 0x1B, 0x1C, 0x1D, 0x1E, 0x1F, 0x20, 0x21, 0x22, 0x23, 0x24}) {
        const auto* name = transition_name(value);
        const auto signal = name ? state.hash(("to_" + std::string(name) + "_on_signal").c_str()) : 0u;
        if (signal && std::find(raised.begin(), raised.end(), signal) != raised.end()) return value;
    }
    return 0;
}

bool bowls_over(const BossSenses& in, float radius) noexcept {
    const auto& v = in.velocity;
    const float x = in.target[0] - in.self[0], y = in.target[1] - in.self[1], z = in.target[2] - in.self[2];
    return in.target_alive && in.target_running && std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]) > 1.0f &&
           v[0] * x + v[1] * y + v[2] * z > 0.0f && std::sqrt(x * x + z * z) < radius;
}

Bowled bowl_over(const BossSenses& in, float force, float damage) noexcept {
    const float x = in.target[0] - in.self[0], z = in.target[2] - in.self[2], d = std::max(std::sqrt(x * x + z * z), 1e-3f);
    return {{x / d * force, force / 3.0f, z / d * force}, damage};
}

// ---- Shocker --------------------------------------------------------------

void ShockerInode::init(float knock_delay, float ranged, float knock_distance, float ranged_reach) noexcept {
    knockback_delay = knockback_time = knock_delay;  // 0x6DD5C0: both timers start full
    ranged_delay = ranged_time = ranged;
    knockback_distance = knock_distance;
    ranged_distance = ranged_reach;
    since_reaction = 1000.0f;
}

std::optional<ShockerInode::Answer> ShockerInode::answer(std::int32_t move_class, bool whole, bool reacts,
                                                         combo::RetailRand& rand) noexcept {
    const auto roll = [&] {  // 0x6FEA10
        return Answer{static_cast<int>(rand.next()) * 2 / 32768 ? retail_hash("Dodge_Rt") : retail_hash("Dodge_Lt")};
    };
    if (move_class >= 4 && move_class <= 6) {
        if (whole || exposed) {  // 0x71EAA0
            exposed = false;
            return Answer{retail_hash("Shock_Himself"), self_shock};
        }
        return reacts ? roll() : Answer{};  // 0x71EA5B, 0x71EA76
    }
    if (rejects) return roll();  // 0x71EB6D
    return std::nullopt;
}

void ShockerInode::tick(const BossSenses& in) noexcept {
    since_reaction = in.target_reacting ? 0.0f : since_reaction + in.dt;
    knockback_time += in.dt;
    ranged_time += in.dt;
}

BossOrder ShockerInode::order(const BossSenses& in) const noexcept {
    BossOrder out;
    if (!in.target_alive) {
        out.stop = true;
        return out;
    }
    out.face_target = true;
    if (in.target_visible && flat_distance(in.self, in.target) <= knockback_distance) out.stop = true;
    else {
        out.go = in.target;  // 0x6DD946, speed and radius -1: the defaults
        out.speed = 4.0f;    // default_goto_speed 0x937D44
        out.arrival = 1.5f;  // default_goto_radius 0x937D48
    }
    return out;
}

std::optional<int> ShockerInode::check(const BossSenses& in, float since_attack) noexcept {
    if (!in.target_alive) return code::kFailure;
    if (since_attack <= 0.2f || since_reaction <= 0.5f || !in.target_visible) return std::nullopt;
    const float d = flat_distance(in.self, in.target);
    if (knockback_time >= knockback_delay && d <= knockback_distance) {  // 0x6DD740
        knockback_time = 0.0f;
        exposed = true;  // 0x6DDACB
        return code::kMelee;
    }
    if (ranged_time >= ranged_delay && d <= ranged_distance) {  // 0x6DD770
        ranged_time = 0.0f;
        exposed = true;  // 0x6DDAFD
        return code::kRanged;
    }
    return std::nullopt;
}

// ---- Rhino ----------------------------------------------------------------

const std::array<RhinoRow, 10>& rhino_rows() noexcept {
    static const std::array<RhinoRow, 10> rows{{
        {code::kMelee1, false, 1.0f, 0.0f, 0.0f, 4.0f, 0.0f, 4.5f, -70.0f, 25.0f},
        {code::kMelee2, false, 1.0f, 0.0f, 0.0f, 4.0f, 0.0f, 4.5f, -25.0f, 70.0f},
        {code::kMelee1, false, 1.0f, 0.7f, 0.0f, 5.0f, 0.0f, 3.5f, -70.0f, 25.0f},
        {code::kMelee2, false, 1.0f, 0.7f, 0.0f, 5.0f, 0.0f, 3.5f, -25.0f, 70.0f},
        {code::kMelee9, false, 0.2f, 0.5f, 0.0f, 6.0f, 0.0f, 4.5f, -85.0f, 85.0f},
        {code::kMelee10, false, 0.2f, 0.5f, 0.0f, 6.0f, 0.0f, 4.5f, -85.0f, 85.0f},
        {code::kMelee11, false, 0.2f, 0.5f, 0.0f, 6.0f, 0.0f, 4.5f, -85.0f, 85.0f},
        {code::kRanged2, false, 0.5f, 1.0f, 5.0f, 20.0f, 10.0f, 15.0f, -70.0f, 70.0f},
        {code::kMelee3, true, 0.5f, 0.5f, 0.0f, 5.0f, 0.0f, 3.0f, -180.0f, 180.0f},
        {code::kRanged2, true, 0.5f, 1.0f, 5.0f, 20.0f, 10.0f, 15.0f, -180.0f, 180.0f},
    }};
    return rows;
}

bool RhinoInode::tick(const BossSenses& in) noexcept {
    fight_time += in.dt;
    // 0x72DB79: the distance ramp 3..18 maps to 1..1 in the shipped data.
    if (!window) opening -= in.dt;
    bool changed = false;
    if (window_delay > 0.0f) {
        window_delay -= in.dt;
        if (window_delay <= 0.0f) window = changed = true;  // RHINO_WINDOW_OPEN 0x72DC0B
    }
    if (window_left > 0.0f && !in.target_climbing) {
        opening = 10.0f;  // 0x938294
        window_left -= in.dt;
        if (window_left <= 0.0f) {  // RHINO_WINDOW_CLOSE 0x72DC8F
            window = false;
            changed = true;
        }
    }
    return changed;
}

BossOrder RhinoInode::idle_order(const BossSenses& in) noexcept {
    BossOrder out;
    if (in.state_time > 0.4f) clock += in.dt;
    if (window && window_left <= 0.0f) window_left = 20.0f;  // 0x938290
    if (!in.target_alive) {
        out.stop = true;
        return out;
    }
    if (!window && flat_distance(in.self, in.target) > 3.0f) {
        out.go = in.target;
        out.speed = 2.7f;
    } else {
        out.stop = true;
    }
    // While the sparks expose his back, don't mirror Spider-Man's
    // sidestep with the general idle turn. The window's own attack rows
    // still let Rhino defend himself and turn when they fire.
    out.face_target = !window;  // 0x7036ED turns him over 0.2 s
    return out;
}

std::optional<int> RhinoInode::idle_check(const BossSenses& in, combo::RetailRand& rand) noexcept {
    // Code 0x1C throws a car (world/object_throw); 0x6CAEE0 finds the nearest.
    if (!in.target_alive) return code::kFailure;
    if (fight_time < 5.0f) {
        window_delay = 25.0f;
        // 0x7038BF: the fight opens with a car, wherever the hero stands (the
        // least distance, 0x96F098, is never written: 0). With none within
        // reach of select_prop (30 m) the layer would end at once.
        return !window && !in.target_reacting && in.car_distance < 30.0f ? std::optional<int>(code::kRanged1) : std::nullopt;
    }
    if (in.target_climbing && (window || opening > 0.4f))  // 0x703A38, 0x703A84
        return in.car_distance < 40.0f ? code::kRanged1 : code::kChase;
    if (in.ridden) return code::kAttach;  // 0x703AA6
    const float d = distance(in.self, in.target);
    // 0x703C96..0x703DCB: out of reach for a while, with a car beside him.
    car_wait = std::max(0.0f, car_wait - in.dt);
    if (!window && d > 10.0f && car_wait > 1.2f) {
        if (in.car_distance < 7.0f) return code::kRanged1;
    } else {
        car_wait += 1.5f * in.dt;
    }
    const float ground = facing_cosine(in.forward, in.self, in.target);
    float angle = std::acos(std::clamp(ground, -1.0f, 1.0f));
    if (side_of(in.forward, in.self, in.target) < 0.0f) angle = -angle;
    const float ahead = distance(in.self, along(in.target, in.target_velocity, 0.3f));  // 0x938B2C
    if (!window && in.target_airborne && in.state_time > 0.4f && ahead < 4.5f && std::abs(angle) < 75.0f * kRadians)
        return code::kMelee4;  // 0x703FA8, Impale
    if (d < 14.0f && opening < 0.0f) {  // 0x703FE1
        opening = 10.0f;
        if (window) window_left = 20.0f;
        else window_delay = 1.5f;
        return code::kRanged6;
    }
    if (in.state_time <= 0.4f || in.target_reacting) return std::nullopt;
    std::array<int, 10> open{};
    std::size_t count = 0;
    for (std::size_t i = 0; i < rhino_rows().size(); ++i) {
        const auto& r = rhino_rows()[i];
        const float then = distance(in.self, along(in.target, in.target_velocity, r.prediction));
        if (d <= r.min_distance || d >= r.max_distance || then <= r.min_predicted || then >= r.max_predicted) continue;
        if (angle <= r.min_angle * kRadians || angle >= r.max_angle * kRadians || r.window != window) continue;
        if (clock - used[static_cast<std::size_t>(r.code)] <= r.cooldown) continue;
        open[count++] = r.code;
    }
    if (!count) return std::nullopt;
    const int chosen = open[static_cast<std::size_t>(rand.next()) % count];  // 0x48AC80
    used[static_cast<std::size_t>(chosen)] = clock;
    return chosen;
}

std::uint32_t RhinoInode::Ride::step(bool hit, std::uint32_t category, float state_time, float dt) noexcept {
    static const auto big = retail_hash("BigHit"), out = retail_hash("BigHitOut"), react = retail_hash("HitReact"),
                      slam = retail_hash("Back_Body_Slam");
    std::uint32_t ask = 0;
    if (state_time > 1.4f && phase == 1 && category != big && category != out && category != react && category != slam && !struck)  // 0x938AFC
        ask = slam;
    if (hit) {
        since_hit = 0.0f;
        if (struck) {
            ++hits;
        } else {
            struck = true;
            hits = 0;
            phase = 3;
            if (category != slam) ask = big;
        }
    } else if (phase == 3) {
        since_hit += dt;
        if (since_hit > 0.8f || hits > 10) {  // 0x938AF8, 0x938AF4
            phase = 1;
            ask = out;
        }
    }
    return ask;
}

BossOrder RhinoInode::charge_idle_order(const BossSenses& in) const noexcept {
    BossOrder out;
    if (!in.target_alive) return out;
    if (flat_distance(in.self, in.target) > 3.0f) {
        out.go = in.target;
        out.speed = out.arrival = 1.0f;
    } else {
        out.stop = true;
    }
    out.face_target = true;
    return out;
}

std::optional<int> RhinoInode::charge_idle_check(const BossSenses& in) const noexcept {
    if (!in.target_alive) return std::nullopt;
    if (in.ridden) return code::kAttach;  // 0x6E169E
    if (facing_cosine(in.forward, in.self, in.target) > 0.7f &&
        distance(in.self, along(in.target, in.target_velocity, 0.6f)) < 3.0f)
        return side_of(in.forward, in.self, in.target) < 0.0f ? code::kMelee1 : code::kMelee2;
    // 0x6E18E0 would answer code 0x1D nearer than the global 0x96EE48, which
    // nothing writes: 0, so it never does.
    if (distance(in.self, in.target) > 6.0f) return code::kChase;
    return std::nullopt;
}

std::optional<int> RhinoInode::charge_face_check(const BossSenses& in) const noexcept {
    if (!in.target_alive) return code::kFailure;
    if (in.target_reacting) return std::nullopt;
    if (facing_cosine(in.forward, in.self, in.target) > std::cos(45.0f * kRadians)) return code::kSuccess;
    if (in.state_time > 2.5f) return code::kSuccess;
    return std::nullopt;
}

void RhinoInode::charge_start(const BossSenses& in) noexcept {
    heading = in.forward;
    charge_time = 0.0f;
    window = false;  // 0x701DA6
    window_left = window_delay = 0.0f;
}

BossOrder RhinoInode::charge_order(const BossSenses& in) noexcept {
    charge_time += in.dt;
    // 0x702015: he keeps homing while the target is within 65 degrees of a
    // point 2.5 m ahead of him.
    if (in.target_alive && facing_cosine(in.forward, along(in.self, in.forward, 2.5f), in.target) > std::cos(65.0f * kRadians)) {
        const float d = std::max(flat_distance(in.self, in.target), 1e-3f);
        heading = {(in.target[0] - in.self[0]) / d, 0.0f, (in.target[2] - in.self[2]) / d};
    }
    BossOrder out;
    out.go = along(in.self, heading, 5.0f);
    out.speed = 5.0f;  // 0x7024C0
    out.arrival = 1.0f;
    out.heading = heading;
    return out;
}

std::optional<int> RhinoInode::charge_check(const BossSenses& in) const noexcept {
    if (charge_time > 20.0f) return code::kFreeze;
    if (in.wall_ahead) return code::kLand;
    if (in.target_alive && distance(along(in.self, in.forward, 6.0f), in.target) < 4.0f) return code::kRanged;
    if (in.self[0] + in.forward[0] * 10.0f < kSquareWest && in.forward[0] < -0.1f) return code::kLand;  // 0x6E1E25, 0x6E1E48
    if (in.state_time > 15.0f) return code::kSuccess;
    return std::nullopt;
}

BossOrder RhinoInode::retaliate_order(const BossSenses& in) noexcept {
    clock += in.dt;  // 0x704251
    BossOrder out;
    if (!in.target_alive) {
        out.stop = true;
        return out;
    }
    const auto towards = [](const Vec3& from, const Vec3& to) {
        const float d = std::max(distance(from, to), 1e-3f);
        return Vec3{(to[0] - from[0]) / d, (to[1] - from[1]) / d, (to[2] - from[2]) / d};
    };
    Vec3 way = towards(along(in.self, in.forward, 2.5f), in.target);  // 0x938B54
    // 0x6C53A0: where something at 30 m/s from here meets the target.
    const auto& v = in.target_velocity;
    const Vec3 gap{in.target[0] - in.self[0], in.target[1] - in.self[1], in.target[2] - in.self[2]};
    const float a = v[0] * v[0] + v[1] * v[1] + v[2] * v[2] - 30.0f * 30.0f;
    const float b = 2.0f * (v[0] * gap[0] + v[1] * gap[1] + v[2] * gap[2]);
    const float c = gap[0] * gap[0] + gap[1] * gap[1] + gap[2] * gap[2];
    if (const float root = b * b - 4.0f * a * c; root >= 0.0f && std::abs(a) > 1e-3f) {
        float first = (-b - std::sqrt(root)) / (2.0f * a), second = (-b + std::sqrt(root)) / (2.0f * a);
        if (first > second) std::swap(first, second);
        const float t = first < 0.0f ? second : first;
        const auto there = along(in.target, v, t);
        if (t > 0.0f && facing_cosine(in.forward, in.self, there) > std::cos(65.0f * kRadians)) way = towards(in.self, there);  // 0x938B50
    }
    out.go = along(in.self, way, 10.0f);
    out.speed = 3.0f;  // 0x704607
    out.heading = way;
    return out;
}

std::optional<int> RhinoInode::retaliate_check(const BossSenses& in) noexcept {
    if (dashes >= 2) return code::kSuccess;  // 0x938888
    if (!in.target_alive) return std::nullopt;
    const Vec3 v{in.target_velocity[0], 0.0f, in.target_velocity[2]};
    if ((in.target[0] - in.self[0]) * in.forward[0] + (in.target[2] - in.self[2]) * in.forward[2] <= 0.0f) return std::nullopt;
    // 0x5C3240: his way from a quarter of a second to a second from now passes
    // within 10 m of a point 2 m ahead of the Rhino.
    const auto from = along(in.target, v, 0.25f), to = along(in.target, v, 1.0f), here = along(in.self, in.forward, 2.0f);
    const Vec3 leg{to[0] - from[0], to[1] - from[1], to[2] - from[2]};
    const float length = leg[0] * leg[0] + leg[1] * leg[1] + leg[2] * leg[2];
    const float t = length <= 0.0f ? 0.0f
                                   : std::clamp(((here[0] - from[0]) * leg[0] + (here[1] - from[1]) * leg[1] +
                                                 (here[2] - from[2]) * leg[2]) / length, 0.0f, 1.0f);
    if (distance(along(from, leg, t), here) >= 10.0f) return std::nullopt;  // 0x938878
    ++dashes;
    return code::kRanged4;
}

std::optional<int> RhinoInode::hit_wall_check(const BossSenses& in) const noexcept {
    if (!in.target_alive || distance(in.self, in.target) <= 10.0f) return code::kSuccess;
    return facing_cosine(in.forward, in.self, in.target) > 0.7f ? code::kRanged : code::kRanged1;
}

BossOrder RhinoInode::tank_order(const BossSenses& in) noexcept {
    BossOrder out;
    if (!in.tank) {
        out.stop = true;
        return out;
    }
    out.go = in.tank;
    out.speed = 3.0f;
    return out;
}

std::optional<int> RhinoInode::tank_check(const BossSenses& in) noexcept {
    return in.tank_in_reach ? std::optional<int>(code::kInteraction) : std::nullopt;
}

BossOrder RhinoInode::punch_order(const BossSenses& in) noexcept {
    BossOrder out;
    if (!in.target_alive || in.ridden) return out;  // 0x6DFCF2
    // 0x6DFDCB: he only follows a hero within 10 m of the wet cement, the
    // segment 0x96EE34 .. 0x96EE28 on the floor plane of the map.
    constexpr BossSenses::Vec3 a{-1260.0f, 0.0f, -649.0f}, b{-1230.0f, 0.0f, -631.0f};
    const BossSenses::Vec3 ab{b[0] - a[0], 0.0f, b[2] - a[2]};
    const float t = std::clamp(((in.target[0] - a[0]) * ab[0] + (in.target[2] - a[2]) * ab[2]) / (ab[0] * ab[0] + ab[2] * ab[2]),
                               0.0f, 1.0f);
    const BossSenses::Vec3 near{a[0] + ab[0] * t, 0.0f, a[2] + ab[2] * t};
    // Cement and the lure zone are both in the street plane. Map elevation
    // and Spider-Man's jump must not shift the zone away from its trigger.
    if (flat_distance(in.target, near) < 10.0f) {
        out.go = in.target;
        out.speed = out.arrival = 3.0f;
    }
    out.face_target = true;
    return out;
}

std::optional<int> RhinoInode::punch_check(const BossSenses& in) noexcept {
    const auto leave = [this] {
        pounds = 0;
        return std::optional<int>(code::kSuccess);
    };
    if (pounds >= 3) return leave();
    if (!in.target_alive) return std::nullopt;
    if (in.ridden) return code::kAttach;  // 0x6DFF73
    const float d = flat_distance(in.self, in.target);
    if (d > 70.0f || in.state_time > 3.0f) return leave();
    static constexpr float kWait[]{2.0f, 1.0f, 1.0f};  // 0x938834
    if (in.do_not_punch || in.state_time <= kWait[pounds] || d >= 6.0f) return std::nullopt;
    ++pounds;
    return in.in_cement ? code::kMelee6 : code::kMelee3;
}

// ---- Wolverine ------------------------------------------------------------

namespace {
// 0x6C5DD0 -> 0x6C5C30: how far past the edge of the table a point is, `offset`
// from its origin. The box has no height: the edge is met along the whole
// direction, up and down included.
float past_edge(const PoolTable& t, const std::array<float, 3>& offset) noexcept {
    const float length = std::sqrt(offset[0] * offset[0] + offset[1] * offset[1] + offset[2] * offset[2]);
    float edge = 999999.0f;  // 0x6C5D05
    if (std::abs(offset[0]) > 1e-4f) edge = std::min(edge, t.half_x * length / std::abs(offset[0]));
    if (std::abs(offset[2]) > 1e-4f) edge = std::min(edge, t.half_z * length / std::abs(offset[2]));
    return length - edge;
}

// 0x6F8340: the point of the way to the target nearest to the table's middle,
// when it is over the table; 0.8 m inside its edge (0x938A20).
std::optional<std::array<float, 3>> over_table(const PoolTable& t, const std::array<float, 3>& self, const std::array<float, 3>& way) noexcept {
    const float length = std::sqrt(way[0] * way[0] + way[1] * way[1] + way[2] * way[2]);
    if (length < 1e-3f) return std::nullopt;
    const std::array<float, 3> dir{way[0] / length, way[1] / length, way[2] / length};
    const float along = (t.at[0] - self[0]) * dir[0] + (t.at[1] - self[1]) * dir[1] + (t.at[2] - self[2]) * dir[2];
    if (along <= 0.0f || along > length) return std::nullopt;
    std::array<float, 3> p{self[0] + dir[0] * along, self[1] + dir[1] * along, self[2] + dir[2] * along};
    const std::array<float, 3> offset{p[0] - t.at[0], p[1] - t.at[1], p[2] - t.at[2]};
    const float past = past_edge(t, offset);
    if (past >= 0.0f) return std::nullopt;
    const float gap = std::sqrt(offset[0] * offset[0] + offset[1] * offset[1] + offset[2] * offset[2]);
    if (past > -0.8f && gap > 1e-4f)
        for (std::size_t k = 0; k < 3; ++k) p[k] -= offset[k] / gap * 0.8f;
    return p;
}
}  // namespace

void WolverineInode::look_for_table(const Vec3& self, const Vec3& target, const Vec3& target_forward, bool target_alive) noexcept {
    if (tables.empty()) return;
    const int now = static_cast<int>(table_turn++ % tables.size());
    const auto& t = tables[static_cast<std::size_t>(now)];
    if (on_table == now) on_table = -1;
    if (table == now) table = -1;
    const Vec3 offset{self[0] - t.at[0], self[1] - t.at[1], self[2] - t.at[2]};
    if (offset[0] * offset[0] + offset[1] * offset[1] + offset[2] * offset[2] >= 100.0f) return;  // 0x939198
    if (past_edge(t, offset) < 0.7f && t.at[1] + 1.0f < self[1]) {  // 0x72C89A
        on_table = now;
        return;
    }
    if (!target_alive) return;
    const Vec3 way{target[0] - self[0], target[1] - self[1], target[2] - self[2]};
    const auto landing = over_table(t, self, way);
    if (!landing || !over_table(t, self, {way[0] + 0.2f * target_forward[0], way[1], way[2] + 0.2f * target_forward[2]})) return;
    if (table >= 0) {  // 0x72C96E: only a nearer one takes its place
        const auto& other = tables[static_cast<std::size_t>(table)].at;
        const float x = other[0] - self[0], y = other[1] - self[1], z = other[2] - self[2];
        if (offset[0] * offset[0] + offset[1] * offset[1] + offset[2] * offset[2] >= x * x + y * y + z * z) return;
    }
    table = now;
    table_landing = *landing;
}

bool WolverineInode::jumps_on_table(const Vec3& self, const Vec3& target, bool target_alive) const noexcept {
    if (table < 0 || table == on_table) return false;
    const auto squared = [&](const Vec3& p) {
        const float x = p[0] - table_landing[0], y = p[1] - table_landing[1], z = p[2] - table_landing[2];
        return x * x + y * y + z * z;
    };
    if (target_alive && squared(target) < 2.25f) return false;  // 0x8A4A34
    const float d = squared(self);
    return d > table_min * table_min && d < table_max * table_max;
}

int WolverineInode::leaves_table(const Vec3& self, const Vec3& target, bool target_alive, bool clear) const noexcept {
    if (jumps_on_table(self, target, target_alive)) return code::kJump1;
    const float x = target[0] - self[0], y = target[1] - self[1], z = target[2] - self[2];
    return target_alive && clear && x * x + y * y + z * z < 36.0f ? code::kJump2 : code::kJump3;  // 0x8A73A4
}

WolverineInode::Vec3 WolverineInode::off_table(const Vec3& self, const Vec3& target) const noexcept {
    if (target_behind_bar && in_bar) return {self[0] + 6.0f, self[1], self[2]};
    const Vec3 way{target[0] - self[0], target[1] - self[1], target[2] - self[2]};
    const float length = std::max(1e-3f, std::sqrt(way[0] * way[0] + way[1] * way[1] + way[2] * way[2]));
    Vec3 p{self[0] + way[0] / length * 5.0f, self[1] + way[1] / length * 5.0f, self[2] + way[2] / length * 5.0f};  // 0x9391B0
    for (const auto& t : tables) {  // 0x72C9F0: not onto another table
        const Vec3 offset{p[0] - t.at[0], p[1] - t.at[1], p[2] - t.at[2]};
        const float gap = std::sqrt(offset[0] * offset[0] + offset[1] * offset[1] + offset[2] * offset[2]);
        const float past = past_edge(t, offset);
        if (gap >= 4.0f || gap < 1e-4f || past >= 1.3f) continue;
        p[0] += offset[0] / gap * (1.3f - past);
        p[2] += offset[2] / gap * (1.3f - past);
        return p;
    }
    const float x = p[0] - target[0], y = p[1] - target[1], z = p[2] - target[2];
    const float left = std::sqrt(x * x + y * y + z * z);
    if (left < 1.2f)  // 0x9391AC: and not into him
        for (std::size_t k = 0; k < 3; ++k) p[k] -= way[k] / length * (1.2f - left);
    return p;
}

void WolverineInode::tick(const BossSenses& in) noexcept {
    // 0x728020: when a blow starts, unless he is dodging one or in a reaction.
    const unsigned blow = in.target_attacks ? in.target_blow + 1 : 0;
    reacting = in.reacting;
    since_blow += in.dt;
    if (opening > 0.0f && (opening -= in.dt) <= 0.0f) opened = 0.0f;  // 0x6F88B0
    if (healing) enter_mode(5);  // 0x72F889
    else if (mode == 5) swap_mode();
    if (mode == 1 && mode_state == 0x1E2 && in.state_time >= reject_time) {  // 0x71AAD0
        swap_mode();
        enter_mode(2);
    }
    const auto within = [](const Vec3& p, float x0, float x1, float z0, float z1) { return p[0] > x0 && p[0] < x1 && p[2] > z0 && p[2] < z1; };
    target_behind_bar = in.target_alive && within(in.target, -45.0f, -42.0f, -1171.0f, -1160.0f);  // 0x6F7A80
    in_bar = within(in.self, -45.0f, -40.5f, -1172.0f, -1159.0f);                                  // 0x72F9BA
    const float d = distance(in.self, in.target);
    guard = guarded(in.target_alive, d);
    // 0x728200: only with his guard up does he look, 25 m for a tentacle.
    const bool looks = guard && d < (in.target_attack_class == 1 ? 25.0f : 5.0f);
    const bool starts = blow != 0 && blow != blow_seen && looks && mode != 4 && !in.reacting;
    if (blow == 0 || starts || mode == 4) blow_seen = blow;
    since_attack_seen = starts ? 0.0f : since_attack_seen + in.dt;
    if (starts) {  // 0x719D00
        if (healing && in.target_attack_class == 1) avoid_seen = retail_hash("Tentacle_Slash");
        else if (phase == 1 && avoids % 3 == 0)  // 0x6F8A40: to the side of the hero he is on
            avoid_seen = in.target_forward[2] * (in.self[0] - in.target[0]) - in.target_forward[0] * (in.self[2] - in.target[2]) > 0.0f
                             ? retail_hash("Dodge_Roll_Left") : retail_hash("Dodge_Roll_Right");
        else avoid_seen = retail_hash("Block");
    }
    // INFERENCE: +0x4C runs while the target is out of a blow's height; the
    // consumer 0x6F7D80 calls a target 1.5 m higher unreachable.
    out_of_reach = in.target_alive && in.target[1] > in.self[1] + 1.5f ? out_of_reach + in.dt : 0.0f;
}

BossOrder WolverineInode::idle_order(const BossSenses& in) noexcept {
    // 0x72EE70: from the health ratio on he wants the next room.
    if (!interaction_started && in.health_ratio < room_switch_ratio) room_switch = true;
    BossOrder out;
    if (!in.target_alive) {
        out.stop = true;
        return out;
    }
    out.face_target = true;
    const float d = distance(in.self, in.target);
    if (out_of_reach > out_of_reach_min) {  // 0x6F8C40
        if (d < 3.0f) out.stop = true;
        else {
            out.go = in.target;
            out.speed = 3.0f;
            out.arrival = 1.0f;
        }
        return out;
    }
    too_close = d < standoff_min ? too_close + in.dt : 0.0f;  // 0x72D0C8
    // 0x72D100: he keeps the middle of the stand-off ring, at 4 m/s.
    const float ring = (standoff_min + standoff_max) * 0.5f;
    if (d > 1e-3f) {
        const Vec3 away{(in.self[0] - in.target[0]) / d, 0.0f, (in.self[2] - in.target[2]) / d};
        const Vec3 place = along(in.target, away, ring);
        if (flat_distance(place, in.self) > 1.0f) {  // 0x9391A8
            out.go = Vec3{place[0], in.self[1], place[2]};
            out.speed = 4.0f;
            out.arrival = 0.5f;
        } else {
            out.stop = true;
        }
    }
    return out;
}

std::optional<int> WolverineInode::idle_check(const BossSenses& in) noexcept {
    if (!in.target_alive) return std::nullopt;
    if (room_switch) return in.target_running && !interaction_started ? std::optional<int>(code::kMelee2) : std::nullopt;
    const float d = distance(in.self, in.target);
    if (since_attack_seen < 0.1f) return d > 6.0f ? code::kJump1 : code::kDodge;  // 0x728443
    if ((in.altitude <= 0.0f && on_table >= 0) || (in_bar && !tables.empty())) return code::kLand;  // 0x6F85E0, 0x7284C9
    if (jumps_on_table(in.self, in.target, in.target_alive)) return code::kJump;
    if (in.state_time <= 0.5f || in.target_airborne) return std::nullopt;
    if (out_of_reach > out_of_reach_min) return code::kMelee5;
    if (in.target[1] > in.self[1] + 1.5f) return std::nullopt;
    if (d > standoff_min && d < standoff_max && in.state_time > 2.0f) return code::kMelee1;  // 0x6F8D00
    if (too_close > 0.3f) return code::kMelee4;                                             // 0x7285E6
    return std::nullopt;
}

const std::array<CarnageRow, 10>& carnage_rows() noexcept {
    // The sides are cosines of 100, 30, 120 and 60 degrees. A third pair, the
    // way the target faces, is -1..1 in every row.
    static constexpr float kC100 = -0.17364824f, kC30 = 0.8660254f;
    static constexpr std::array<CarnageRow, 10> rows{{
        {0, code::kMelee1, {0, 4}, {-2, 2}, {0, 4}, {-2, 2}, {-1, 1, 0}, {-1, 1, 0}},
        {1, code::kMelee2, {1, 5}, {-2, 2}, {1, 3}, {-2, 2}, {-1, 1, 0}, {-1, 1, 0}},
        {2, code::kMelee3, {3, 10}, {-2, 2}, {3, 6}, {-2, 2}, {kC100, 1, 0}, {kC100, 1, 0}},
        {3, code::kMelee4, {3, 6}, {-2, 2}, {4, 6}, {-2, 2}, {kC30, 1, 0}, {kC100, 1, 0}},
        {3, code::kMelee5, {2, 6}, {-2, 2}, {2, 6}, {-2, 2}, {-0.5f, 1, 0}, {kC100, 1, 1}},
        {3, 0x15, {2, 6}, {-2, 2}, {2, 6}, {-2, 2}, {-0.5f, 1, 0}, {kC100, 1, -1}},
        {4, 0x28, {2, 7}, {-2, 2}, {4, 7}, {-2, 2}, {-1, 1, 0}, {-1, 1, 0}},
        {5, 0x29, {6, 14}, {-2, 2}, {8, 15}, {-2, 2}, {0.5f, 1, 0}, {0.5f, 1, 0}},
        {6, 0x0D, {7, 20}, {-2, 2}, {10, 25}, {-2, 2}, {0.5f, 1, 0}, {0.5f, 1, 0}},
        {7, code::kJump1, {20, 50}, {-50, 50}, {15, 40}, {-50, 50}, {0.5f, 1, 0}, {0.5f, 1, 0}},
    }};
    return rows;
}

void CarnageInode::tick(const BossSenses& in, combo::RetailRand& rand) noexcept {
    side_wait -= in.dt;
    if (side_wait < 0.0f) {
        side_wait = 2.0f;                                 // 0x9388A0
        side = static_cast<int>(rand.next()) * 2 / 32768 == 0 ? -1.0f : 1.0f;    // 0x6E42F0
    }
    if (!in.target_reacting)  // 0x6E4224
        for (auto& t : timers) t += in.dt;
    // 0x704E90 .. 0x704F90, his combat_inode's frame.
    const int kind = !in.target_attacks ? -1 : in.target_attack_class == 1 ? 1 : in.target_attack_class == 0xC ? 2 : 0;
    if (since_dodge >= 0.0f) since_dodge += in.dt;
    if (kind < 0) dodge_roll = static_cast<float>(rand.next()) * 3.05185094e-05f;
    if (dodge_window >= 0.0f) dodge_window = std::max(0.0f, dodge_window - in.dt);
    since_reaction = in.reacting ? 0.0f : since_reaction + in.dt;
    reacting = in.reacting;
    target_attacks = kind >= 0;
    own_health = in.health_ratio;
    target_distance = distance(in.self, in.target);
    since_floored += in.dt;
    since_whole += in.dt;
    if (!reacting && footing <= 0.0f && since_floored > 0.1f) footing = 1.0f;
    if (footing <= 0.0f) since_whole = 0.0f;
    // 0x6E44E0 with 0x704F90: may he, and is the blow meant for him? The blow
    // must come from within 5 m, 20 m for a tentacle (0x6E46C0).
    const bool may = kind >= 0 && since_reaction >= 0.5f && dodge_window != 0.0f &&
                     dodge_roll <= dodge_odds[static_cast<std::size_t>(kind)];
    dodge_seen = may && distance(in.self, in.target) <= (kind == 1 ? 20.0f : 5.0f);
    dodge_seen_time = dodge_seen ? 0.0f : dodge_seen_time + in.dt;
}

std::optional<std::uint32_t> CarnageInode::dodges(std::uint32_t category, std::int32_t move_class, combo::RetailRand& rand) const noexcept {
    if (category == retail_hash("Enter_Prop_Physics") || category == retail_hash("Fd_Feed")) return std::nullopt;
    if (!(since_floored > 1.0f && since_whole < 1.5f)) {  // just up again he dodges everything
        // 0x6E44E0; an actor who strikes without a combat state counts as dodged.
        const std::size_t kind = move_class == 1 ? 1 : move_class == 12 ? 2 : 0;
        if (target_attacks && (since_reaction < 0.5f || dodge_window == 0.0f || dodge_roll > dodge_odds[kind])) return std::nullopt;
        if (target_attacks && kind == 1 && target_distance > 20.0f) return std::nullopt;  // 0x72A2EC
    }
    switch (static_cast<int>(rand.next()) * 3 / 32768) {  // 0x71FE00
    case 0: return retail_hash("dodge_left");
    case 1: return retail_hash("dodge_right");
    default: return retail_hash("jump_over");
    }
}

bool CarnageInode::shrugs_off(std::uint32_t category) const noexcept {
    return category != retail_hash("Claw_3") && mark[0] - own_health >= trigger[0];
}

bool CarnageInode::floored_by(std::uint32_t category, std::uint32_t reaction_category) noexcept {
    const bool held = reaction_category == retail_hash("Grab3_Punch_By_Venom") || reaction_category == retail_hash("Grab3_Grab_By_Venom") ||
                      reaction_category == retail_hash("Fd_Grab_By_Venom");
    if (!held && (category == retail_hash("Grab1") || category == retail_hash("Grab2") || category == retail_hash("Grab3"))) return false;
    if (footing < 0.0f) return false;  // 0x6E4490
    footing -= held ? 1.2f : category == retail_hash("Claw_3") ? 0.9f : 0.35f;  // 0x939160
    if (footing > 0.0f) return false;
    since_floored = 0.0f;
    return !held;  // the grab keeps its own reaction
}

void CarnageInode::dodge_parameters(const GraphState& state) noexcept {
    dodge_window = state.number("can_dodge_timer", dodge_window);
    dodge_odds[0] = state.number("dodge_odd_claw", dodge_odds[0]);
    dodge_odds[1] = state.number("dodge_odd_tentacle", dodge_odds[1]);
    dodge_odds[2] = state.number("dodge_odd_grab", dodge_odds[2]);
}

void CarnageInode::parameters(const GraphState& state, float health_ratio) noexcept {
    if (state.number("reset_retaliation", 0.0f) != 0.0f) {
        mark = {health_ratio, health_ratio};  // 0x6FFAD0
        trigger = {1, 1};
    }
    trigger[0] = state.number("retaliate_1_trigger", trigger[0]);
    trigger[1] = state.number("retaliate_2_trigger", trigger[1]);
}

Vec3 CarnageInode::ahead(const BossSenses& in) noexcept {
    // At 20 m/s he needs this long to get there, at most a second.
    return along(in.target, in.target_velocity, std::min(1.0f, distance(in.self, in.target) / 20.0f));
}

Vec3 CarnageInode::zip_aim(const Vec3& from, const BossSenses& in) noexcept {
    const auto to = along(in.target, in.target_velocity, std::min(0.25f, distance(in.self, in.target) / 30.0f));
    const float x = to[0] - from[0], z = to[2] - from[2], length = std::sqrt(x * x + z * z);
    const float part = length * length > 0.001f ? std::clamp(length, 5.0f, 20.0f) / length : 1.0f;
    return {from[0] + x * part, from[1] + std::clamp(to[1] - from[1], 0.0f, 1.0f), from[2] + z * part};
}

float CarnageInode::ZipArc::gain(float from, float to) const noexcept {
    const auto height = [this](float at) { return rise * std::sqrt(time > 0.0f ? std::clamp(at / time, 0.0f, 1.0f) : at > 0.0f ? 1.0f : 0.0f); };
    return std::max(0.0f, height(to) - height(from));
}

CarnageInode::ZipArc CarnageInode::zip_arc(float distance) noexcept {
    return {std::min(1.5f, 0.1f * distance), 0.5f * distance / 30.0f};
}

std::optional<Vec3> CarnageInode::kick_way(const Vec3& from, const Vec3& to, const Vec3& at) noexcept {
    const Vec3 way{to[0] - at[0], to[1] - at[1], to[2] - at[2]};
    const float length = distance(to, at);
    if (length <= 0.001f || (at[0] - from[0]) * way[0] + (at[1] - from[1]) * way[1] + (at[2] - from[2]) * way[2] <= 0.0f)
        return std::nullopt;
    return Vec3{way[0] / length, way[1] / length, way[2] / length};
}

BossOrder CarnageInode::idle_order(const BossSenses& in, bool circles) const noexcept {
    BossOrder out;
    if (!in.target_alive) {
        out.stop = true;
        return out;
    }
    const auto place = ahead(in);
    out.face_target = true;
    out.go = place;
    out.speed = 10.0f;
    out.arrival = circles ? 0.5f : 2.5f;
    const float d = flat_distance(in.self, place);
    if (circles && d < 15.0f && d > 1e-3f) {  // 0x72054E: 20 degrees round him, a metre closer
        const float reach = std::min(d - 1.0f, 5.0f), angle = 20.0f * 0.01745329f * side;
        const float x = (in.self[0] - place[0]) / d, z = (in.self[2] - place[2]) / d;
        out.go = Vec3{place[0] + reach * (x * std::cos(angle) + z * std::sin(angle)), place[1],
                      place[2] + reach * (z * std::cos(angle) - x * std::sin(angle))};
    }
    return out;
}

std::optional<int> CarnageInode::idle_check(const BossSenses& in, const GraphState& state, combo::RetailRand& rand) noexcept {
    if (dodge_seen_time < 0.1f && since_dodge > 0.5f) return code::kDodge;  // 0x72032F
    if (!in.target_alive) return code::kFailure;
    for (std::size_t i = 0; i < mark.size(); ++i)  // 0x71F110
        if (mark[i] - in.health_ratio >= trigger[i]) return 0x2B + static_cast<int>(i);
    // 0x705520: a target 2 m up is leapt at whatever the timers say. Retail
    // measures the lower of his height and the floor he last stood on
    // (physical_interface +0xF8); INFERENCE: a hero in the air is not up there.
    if (!in.target_airborne && in.target[1] - in.self[1] > 2.0f) {
        timers[7] = 0.0f;
        return code::kJump1;
    }
    const auto place = ahead(in);
    const float d = flat_distance(in.self, in.target), next = flat_distance(in.self, place);
    if (d > state.number("dist_attack_now", 2.0f) && in.state_time < state.number("min_time_to_attack", 0.0f))
        return std::nullopt;
    static constexpr const char* kTimers[]{"kick_timer_min", "claw_close_timer_min", "claw_far_timer_min", "leap_timer_min",
                                           "slam_timer_min", "yank_timer_min", "webzip_timer_min", "jump_timer_min"};
    const auto within = [](float v, const float (&range)[2]) { return v >= range[0] && v <= range[1]; };
    const auto faces = [&](const Vec3& to, float reach_to, const float (&wanted)[3]) {  // 0x72FFB0
        const float s = 1.0f / std::max(0.01f, reach_to), x = (to[0] - in.self[0]) * s, z = (to[2] - in.self[2]) * s;
        const float cosine = in.forward[0] * x + in.forward[2] * z, cross = in.forward[2] * x - in.forward[0] * z;
        return cross * wanted[2] >= 0.0f && cosine >= wanted[0] && cosine <= wanted[1] + 1e-4f;
    };
    std::array<const CarnageRow*, 10> fits{};
    int count = 0;
    for (const auto& row : carnage_rows())
        if (timers[static_cast<std::size_t>(row.timer)] >= state.number(kTimers[row.timer], 10000.0f) && within(d, row.distance) &&
            within(in.target[1] - in.self[1], row.height) && within(next, row.next_distance) &&
            within(place[1] - in.self[1], row.next_height) && faces(in.target, d, row.side) && faces(place, next, row.next_side))
            fits[static_cast<std::size_t>(count++)] = &row;
    if (!count) return std::nullopt;
    const auto& row = *fits[static_cast<std::size_t>(static_cast<int>(rand.next()) * count / 32768)];  // 0x7059B6
    timers[static_cast<std::size_t>(row.timer)] = 0.0f;                         // 0x720443
    return row.code;
}

void VenomInode::tick(const BossSenses& in) noexcept {
    attack_time -= in.dt;
    // 0x71BD92: the engage timer only runs while the target is out of a
    // blow's height, 8 m in S01 and 6 m elsewhere.
    if (in.target_alive && std::abs(in.target[1] - in.self[1]) > (s01 && !s08 ? 8.0f : 6.0f)) engage_time -= in.dt;
    prop_wait -= in.dt;  // 0x71BB2D
    if (s11 && sable && distance(in.self, *sable) > engage_distance) engage_time -= in.dt;
}

bool VenomInode::wants_prop(const BossSenses& in) noexcept {
    const float d = distance(in.self, in.target);
    if (!s11 || prop_wait > 0.0f || d < 10.0f || d >= 95.0f) return false;
    prop_wait = prop_delay;
    return true;
}

bool VenomInode::wants_sable(const BossSenses& in) const noexcept {
    return s11 && sable && engage_time <= 0.0f && distance(in.self, *sable) > engage_distance;
}

bool VenomInode::floored_by(std::uint32_t category) const noexcept {
    return s01 && !s08 && !retaliates && (category == retail_hash("Punch3") || category == retail_hash("Kick3"));
}

Vec3 VenomInode::falls_along(const Vec3& self, const Vec3& blow) const noexcept {
    if (!spark) return blow;
    const Vec3 to{(*spark)[0] - self[0], (*spark)[1] - self[1], (*spark)[2] - self[2]};
    return std::abs(to[0] * blow[0] + to[1] * blow[1] + to[2] * blow[2]) < 0.7f ? to : blow;
}

void VenomInode::s01_enter() noexcept {
    attack_time = attack_delay;
    engage_time = engage_delay;
    air_attack = false;
}

BossOrder VenomInode::s01_order(const BossSenses& in) const noexcept {
    auto out = idle_order(in);
    if (s08 || in.target[1] - in.self[1] < 6.0f) out.go = Vec3{in.target[0], in.self[1], in.target[2]};
    else out.go.reset();
    return out;
}

std::optional<int> VenomInode::s01_check(const BossSenses& in) noexcept {
    const float now = in.target[1] - in.self[1];
    const float then = now + in.target_velocity[1] * prediction;  // +0x84
    if (!s08 && engage_time <= 0.0f) {                            // 0x6FC1E0
        air_attack = true;
        return code::kJump3;
    }
    if (s01 && s08) {  // 0x6FB7F0
        if (std::abs(then) < 8.0f) engage_time = std::min(2.0f, engage_time + 0.1f);
        if (engage_time <= 0.0f) return code::kJump2;
    }
    if (distance(in.self, in.target) > 15.0f && std::abs(now) <= 2.0f && std::abs(then) <= 2.0f) {  // 0x6FB4E0
        attack_time = attack_delay;  // 0x6FB070
        return code::kJump;
    }
    return std::nullopt;
}

BossOrder VenomInode::idle_order(const BossSenses& in) const noexcept {
    BossOrder out;
    out.face_target = true;
    out.go = in.target;
    out.speed = 1.0f + 15.0f * std::clamp((distance(in.self, in.target) - 3.5f) / 16.5f, 0.0f, 1.0f);  // 0x71E441
    out.arrival = approach;
    return out;
}

std::optional<int> beetle_idle_check(const BossSenses& in, const GraphState& state, combo::RetailRand& rand) noexcept {
    if (!in.target_alive) return code::kFailure;
    if (in.state_time < state.number("idle_time_min", 0.0f) || in.target_reacting) return std::nullopt;  // 0x6F4FC0
    const float d = distance(in.self, in.target);
    std::array<int, 5> fits{};
    int count = 0;
    for (int band = 1; band <= 5; ++band) {
        const auto name = "dist_range_" + std::to_string(band);
        const auto* low = state.find(retail_hash(name + "_min"));
        const auto* high = state.find(retail_hash(name + "_max"));
        if (low && high && d >= state.number((name + "_min").c_str(), 0.0f) && d <= state.number((name + "_max").c_str(), 0.0f))
            fits[static_cast<std::size_t>(count++)] = code::kRanged1 + band - 1;
    }
    if (!count) return std::nullopt;
    return fits[static_cast<std::size_t>(static_cast<int>(rand.next()) * count / 32768)];
}

int VenomInode::roof_phase(float health_ratio) noexcept {
    const float percent = health_ratio * 100.0f;
    return percent > 66.0f ? 1 : percent > 33.0f ? 2 : 3;
}

BossOrder VenomInode::roof_order(const BossSenses& in) const noexcept {
    // He stands and reaches; he walks in only in the second phase, after two
    // attacks, at a target within 10 m on his own level.
    auto out = idle_order(in);
    if (roof_phase(in.health_ratio) != 2 || attacks < 2 || distance(in.self, in.target) > 10.0f ||
        std::abs(in.target[1] - in.self[1]) >= 1.0f)
        out.go.reset();
    return out;
}

bool VenomInode::roof_grab(const BossSenses& in) const noexcept {
    return roof_phase(in.health_ratio) >= 2 && std::abs(in.target[1] - in.self[1]) < 1.0f &&
           distance(in.self, along(in.target, in.target_velocity, prediction)) <= 6.0f;
}


std::uint32_t VenomInode::idle_chain(const BossSenses& in) const noexcept {
    if (attack_time > 0.0f || !in.target_alive) return 0;
    const float d = distance(in.self, along(in.target, in.target_velocity, prediction));  // +0x48
    return d < 5.0f ? retail_hash("PPT_Combo") : d < 12.0f ? retail_hash("TTT_Combo") : 0;
}

// ---- Green Goblin ---------------------------------------------------------

namespace {
[[nodiscard]] float chance(combo::RetailRand& rand) noexcept { return static_cast<float>(rand.next()) * 3.05185094e-05f; }
template <std::size_t N>
[[nodiscard]] int one_of(const std::array<int, N>& codes, int count, combo::RetailRand& rand) noexcept {
    return codes[static_cast<std::size_t>(static_cast<int>(rand.next()) * count / 32768)];
}
}  // namespace

void GoblinInode::tick(const BossSenses& in) noexcept {
    since_jump += in.dt;
    since_taunt += in.dt;
    since_target_hurt = in.target_reacting ? 0.0f : since_target_hurt + in.dt;
    unseen = in.target_visible ? 0.0f : unseen + in.dt;
}

void GoblinInode::reset_jumps(combo::RetailRand& rand) noexcept {
    jump_threshold = chance(rand) < 0.33f ? 2 : 1;
    fireballs = jump_step = 0;
}

void GoblinInode::enter_phase(const GraphState& s, int which, combo::RetailRand& rand) noexcept {
    if (which == phase) return;
    phase = which;
    const float low = s.number("move_timer_min", 0.0f), high = s.number("move_timer_max", 0.0f);
    move_timer = low + (high - low) * chance(rand);
    melee_min = s.number("melee_dist_min", 0.0f);
    melee_max = s.number("melee_dist_max", 0.0f);
    jump_frequency = s.number("jump_attack_frequency", 0.0f);
    jump_min = s.number("jump_attack_dist_min", 0.0f);
    jump_max = s.number("jump_attack_dist_max", 0.0f);
    fireball_min = s.number("fireball_dist_min", 0.0f);
    fireball_max = s.number("fireball_dist_max", 0.0f);
    crazy_chance = s.number("crazy_run_attack_probability", 0.0f);
    crazy_max = s.number("crazy_run_attack_dist_max", 0.0f);
    since_jump = 0.0f;
    since_taunt = 1000.0f;
    reset_jumps(rand);
}

BossOrder GoblinInode::idle_order(const BossSenses& in) const noexcept {
    BossOrder out;
    out.face_target = true;
    if (distance(in.self, in.target) > 0.75f * melee_min) {
        out.go = in.target;
        out.speed = phase == 3 ? 0.05f : 2.0f;
        out.arrival = 1.0f;
    } else {
        out.stop = true;
    }
    return out;
}

bool GoblinInode::taunts(const BossSenses& in) const noexcept {
    return distance(in.self, in.target) <= 30.0f && since_target_hurt <= 3.0f && since_target_hurt < since_taunt;
}

std::optional<int> GoblinInode::phase2_check(const BossSenses& in, combo::RetailRand& rand) noexcept {
    if (!invulnerable) return code::kRecharge;
    if (!in.target_alive) return code::kFailure;
    if (taunts(in)) return code::kTaunt;
    // 0x6E96E0
    const float d = distance(in.self, in.target);
    std::array<int, 5> codes{code::kMelee1, code::kMelee2, code::kMelee3, 0, 0};
    if (d <= melee_min) return one_of(codes, 3, rand);
    std::optional<int> pick;
    if (d > fireball_max) {
        if (in.state_time > 0.5f && in.target_visible && !in.target_climbing) pick = code::kJump;
    } else if (in.state_time > move_timer) {
        int count = 0;
        if (d <= melee_max || (d < crazy_max && chance(rand) < crazy_chance)) count = 3;
        const auto add = [&](int value) { codes[static_cast<std::size_t>(count++)] = value; };
        if (d >= jump_min && d <= jump_max && since_jump > jump_frequency && !in.target_climbing && in.target_visible)
            add(code::kJump);
        if (d >= fireball_min && d <= fireball_max && in.target_visible) add(code::kRanged);
        if (count > 0) pick = one_of(codes, count, rand);
    }
    if (pick) return pick;
    if (unseen > 0.25f && in.state_time > 0.25f) return code::kJump2;
    return std::nullopt;
}

std::optional<int> GoblinInode::phase3_check(const BossSenses& in, combo::RetailRand& rand) noexcept {
    if (!invulnerable) return code::kRecharge;
    if (in.state_time <= 0.1f || !in.target_alive) return std::nullopt;
    if (taunts(in)) {
        reset_jumps(rand);
        return code::kTaunt;
    }
    // 0x6E9C80: two or three fire jumps in a row, then the big one.
    if (jump_step == 3) {
        reset_jumps(rand);
        return code::kJump2;
    }
    if (jump_step > 0) {
        if (in.state_time <= 0.15f) return std::nullopt;
        ++jump_step;
        return code::kJump1;
    }
    const float d = distance(in.self, in.target);
    if (d > melee_min && in.state_time <= move_timer) return std::nullopt;
    if (d <= melee_min || d < melee_max)
        return one_of(std::array<int, 4>{code::kMelee4, code::kMelee5, code::kMelee6, code::kMelee6}, 4, rand);
    if (d >= jump_min && d <= jump_max && !in.target_climbing && !in.target_swinging && fireballs >= jump_threshold) {  // 0x6E9B10
        ++jump_step;
        return code::kJump1;
    }
    if (in.target_swinging && fireballs >= 2) {  // 0x6E9A80
        fireballs = 0;
        return code::kJump3;
    }
    if (d >= fireball_min && d <= fireball_max) {  // 0x6E9BE0
        ++fireballs;
        return code::kRanged1;
    }
    return std::nullopt;
}

int GoblinInode::pick_fireball() noexcept {
    if (fireballs >= 3) {  // 0x6EA510
        fireballs = 0;
        return code::kRanged2;
    }
    ++fireballs;
    return code::kRanged1;
}

namespace {
// 0x6FF5D0: a grab, or a blow of Venom's to somebody he holds.
[[nodiscard]] bool is_grab(std::uint32_t category, std::uint32_t reaction_category) noexcept {
    for (const char* grab : {"Grab1", "Grab2", "Grab3"})
        if (category == retail_hash(grab)) return true;
    for (const char* held : {"Grab3_Punch_By_Venom", "Grab3_Grab_By_Venom", "Fd_Grab_By_Venom"})
        if (reaction_category == retail_hash(held)) return true;
    return false;
}
}  // namespace

bool BeetleInode::grabbed(std::uint32_t reaction_category, float distance) noexcept {
    return reaction_category == retail_hash("grab2_by_venom") && distance <= 15.0f;  // 0x9390E4
}

bool BeetleInode::dodges(std::uint32_t category, std::uint32_t reaction_category, float distance) noexcept {
    return !grabbed(reaction_category, distance) && is_grab(category, reaction_category);
}

bool BeetleInode::falls(std::uint32_t category) noexcept {
    footing -= category == retail_hash("Claw_3") ? 0.7f : 0.4f;  // 0x9390DC
    if (footing > 0.0f) return false;
    footing = 0.5f;
    return true;
}

// ---- Silver Sable ---------------------------------------------------------

namespace {
constexpr std::array<std::array<float, 2>, 4> kSableLanes{{{-160, -157}, {-173, -161}, {-187, -174}, {-192, -188}}};
constexpr std::array<float, 10> kSableGaps{-274, -302, -329, -356, -384, -410, -439, -467, -493, -512};
constexpr float kSableLeap = 15.0f, kSableShootFrom = 6.0f, kSableTooFar = 50.0f;  // max_jump_dist, shoot_start_range_min, too_far_dist
[[nodiscard]] float lane_middle(std::size_t lane) noexcept { return (kSableLanes[lane][0] + kSableLanes[lane][1]) * 0.5f; }
[[nodiscard]] BossSenses::Vec3 on_bridge(BossSenses::Vec3 p) noexcept {  // 0x6F0530
    p[2] = std::clamp(p[2], lane_middle(3), lane_middle(0));
    return p;
}
// `to`, or the point `limit` metres on the way there.
[[nodiscard]] BossSenses::Vec3 at_most(const BossSenses::Vec3& from, const BossSenses::Vec3& to, float limit) noexcept {
    const float d = distance(from, to);
    const float k = d > limit ? limit / d : 1.0f;
    return {from[0] + (to[0] - from[0]) * k, from[1] + (to[1] - from[1]) * k, from[2] + (to[2] - from[2]) * k};
}
}  // namespace

void SableInode::find_lane(float z, int& lane) noexcept {
    for (std::size_t i = 0; i < kSableLanes.size(); ++i)
        if (z >= kSableLanes[i][0] && z <= kSableLanes[i][1]) lane = static_cast<int>(i);
}

BossSenses::Vec3 SableInode::lane_change(const Vec3& from, int own, int hero) noexcept {
    float x = kSableGaps[0];
    for (const float gap : kSableGaps)
        if (std::abs(gap - from[0]) < std::abs(x - from[0])) x = gap;
    const auto at = [&](std::size_t lane) { return Vec3{x, from[1], lane_middle(lane)}; };
    if (own == 0 || own == 3) {  // to the gap along her own lane first, then across
        const auto gap = at(static_cast<std::size_t>(own));
        return distance(gap, from) > 3.0f ? gap : at(own == 3 ? 2 : 1);
    }
    if (own == (hero >= own ? 2 : 1)) return at(own == 2 ? 3 : 0);
    return {from[0], from[1], lane_middle(own == 2 ? 1 : 2)};
}

void SableInode::tick(const BossSenses& in) noexcept {
    if (!placed) origin = in.self;
    target_jumps = in.target_airborne && !in.target_climbing && !in.target_swinging;
    on_lanes = in.self[2] >= kSableLanes[3][0] - 5.0f && in.self[2] <= kSableLanes[0][1] + 5.0f;
    placed = true;
    if (pause > 0.0f) pause -= in.dt;
    stunned = in.target_reacting ? 0.25f : std::max(0.0f, stunned - in.dt);
    since_blow += in.dt;
    since_hit += in.dt;
    for (auto* clock : {&retaliates, &shot_wait, &jump_wait})
        if (*clock >= 0.0f) *clock -= in.dt;
    if (shots_hold > 0.0f && (shots_hold -= in.dt) <= 0.0f) shots = 0;
    if ((blows_hold -= in.dt) <= 0.0f) {  // 0x724CB4
        blows = 0;
        blows_hold = 3.0f;
    }
    if (!on_lanes) own_lane = hero_lane = 0;  // NATIVE: a fight elsewhere has no lanes
    if (on_lanes) find_lane(in.self[2], own_lane);
    if (on_lanes && in.target_alive) find_lane(in.target[2], hero_lane);
}

bool SableInode::out_of_reach(const BossSenses& in) noexcept {
    return in.target_climbing || in.target_swinging || in.target[1] > 45.0f;
}

int SableInode::melee(float d, combo::RetailRand& rand) const noexcept {
    if (own_lane != hero_lane) {
        const auto inner = [](int lane) { return lane == 1 || lane == 2; };
        return inner(own_lane) && inner(hero_lane) && d < 10.0f ? code::kJump1 : code::kChase1;
    }
    const float pick = chance(rand);
    if (d >= 4.0f) return code::kMelee5;
    if (d > 2.0f) return pick < 0.5f ? code::kMelee1 : code::kMelee3;
    if (d > 1.5f) return code::kMelee2;
    if (pick < 0.25f) return code::kMelee4;
    return pick < 0.75f ? code::kMelee6 : code::kMelee8;  // the melee_9 after them needs a draw over 1.75
}

std::optional<int> SableInode::idle_check(const BossSenses& in, combo::RetailRand& rand) noexcept {
    if (pause > 0.0f || stunned > 0.0f) return std::nullopt;
    const float d = distance(in.self, in.target);
    if (!in.target_alive || d > kSableTooFar) return code::kFleeNear;
    if (!in.target_visible) {
        unseen += in.dt;
        if (unseen <= 1.0f) return std::nullopt;
        if (own_lane != hero_lane) return code::kChase;
        return out_of_reach(in) ? code::kRanged1 : code::kChase1;
    }
    unseen = 0.0f;
    if (retaliates > 0.0f && d < kSableShootFrom) {
        pause = 0.1f;
        retaliates = 0.0f;
        blows = 0;
        answering = true;
        return code::kMelee7;
    }
    if (in.target_airborne) return std::nullopt;
    if ((d > kSableShootFrom && shot_wait <= 0.0f) || out_of_reach(in)) {  // 0x7251A2
        shots_hold = shot_wait = 5.0f;
        return ++shots <= 3 ? std::optional<int>(code::kRanged1) : std::nullopt;
    }
    const float facing = d > 1e-4f ? ((in.target[0] - in.self[0]) * in.forward[0] + (in.target[2] - in.self[2]) * in.forward[2]) / d : 1.0f;
    if (!((facing > 0.707f && since_hit > 1.0f) || std::abs(in.target[1] - in.self[1]) < 10.0f)) return std::nullopt;
    if (d <= 10.0f) {
        pause = 0.1f;
        return melee(d, rand);
    }
    if (jump_wait > 0.0f) return std::nullopt;
    if (d >= kSableLeap) return code::kChase;
    jump_wait = 5.0f;
    destination = at_most(in.self, in.target, kSableLeap);
    if (on_lanes) destination = on_bridge(destination);
    return code::kJump1;
}

std::optional<int> SableInode::chase_check(const BossSenses& in) noexcept {
    if (!in.target_alive) return code::kFailure;
    if (own_lane != hero_lane) {
        destination = lane_change(in.self, own_lane, hero_lane);
        return code::kFailure;
    }
    if (out_of_reach(in)) return code::kSuccess;
    auto to = at_most(in.self, in.target, kSableLeap);
    if (on_lanes) to = on_bridge(to);
    if (distance(in.self, to) < 2.5f) return code::kSuccess;
    destination = to;
    return code::kFailure;
}

std::optional<int> SableInode::return_check(const BossSenses& in) noexcept {
    constexpr float kFar = 40.0f;  // too_far_dist, this state's own default
    if (!in.target_alive) return std::nullopt;
    if (distance(origin, in.target) < kFar) return code::kSuccess;
    // UNKNOWN: the radius 0x687AB0 reads here; the same 40 m is used.
    if (distance(origin, in.self) < kFar - 5.0f) return in.target_visible ? std::optional<int>(code::kRanged1) : std::nullopt;
    destination = at_most(in.self, on_lanes && (own_lane == 0 || own_lane == 3) ? lane_change(in.self, own_lane, own_lane) : origin, kSableLeap);
    return code::kFleeNear;
}

bool SableInode::telegraphs(float dt) noexcept {
    if (telegraph_wait > 0.0f) telegraph_wait -= dt;
    if (blows < count_block || telegraph_wait > 0.0f) return false;
    telegraph_wait = kTelegraphEvery;
    return true;
}

namespace {
// 0x6FF700: Venom's tentacles leave her no room for the flip.
bool is_tentacle(std::uint32_t category) noexcept {
    static constexpr std::array kTentacles{retail_hash("Tentacle_1"), retail_hash("Tentacle_2"), retail_hash("Tentacle_3"), retail_hash("Tentacle_4"),
                                           retail_hash("Tentacle_5"), retail_hash("Tentacle_Step_1"), retail_hash("Jump_Tentacle")};
    return std::find(kTentacles.begin(), kTentacles.end(), category) != kTentacles.end();
}
// Left below `left`, right below `right`, else back.
std::uint32_t roll_of(float draw, float left, float right) noexcept {
    if (draw < left) return retail_hash("DodgeRollLeft_Category");
    return draw < right ? retail_hash("DodgeRollRight_Category") : retail_hash("DodgeFlipBack_Category");
}
float unit_draw(combo::RetailRand& rand) noexcept { return static_cast<float>(rand.next()) * 3.0518509e-5f; }  // 0x87E690
}  // namespace

std::uint32_t SableInode::counter_way(std::uint32_t category, combo::RetailRand& rand) const noexcept {
    const float draw = unit_draw(rand);
    if (!target_jumps && !rolls) return retail_hash("Block");
    return is_tentacle(category) ? roll_of(draw, 0.5f, 2.0f) : roll_of(draw, 0.4f, 0.8f);
}

std::uint32_t SableInode::avoid_way(std::uint32_t category, combo::RetailRand& rand) noexcept {
    const float draw = unit_draw(rand);
    return is_tentacle(category) ? roll_of(draw, 0.5f, 2.0f) : roll_of(draw, 0.25f, 0.5f);
}

std::optional<std::uint32_t> SableInode::blow(std::uint32_t category, std::uint32_t reaction_category, combo::RetailRand& rand) noexcept {
    const bool fresh = since_blow > 0.5f || category != last_blow;
    filled = fresh && blows == count_block - 1;
    const bool first = first_blows > 0;
    if (first) --first_blows;                              // 0x711A93
    else if (fresh && blows < count_max) ++blows;          // 0x7117C3
    blows_hold = 2.0f;
    const bool grab = is_grab(category, reaction_category);
    countered = !answering && !grab && blows >= count_stop;
    const bool avoids = countered || (!answering && (grab || first || blows >= count_block));
    if (fresh) {
        last_blow = category;
        since_blow = 0.0f;
        if (!avoids && !answering) since_hit = 0.0f;
    }
    if (!avoids) return std::nullopt;
    if (countered) {
        retaliates = 5.0f;
        return counter_way(category, rand);
    }
    return grab ? retail_hash("DodgeRight_Category") : avoid_way(category, rand);
}

float BossSenses::target_distance() const noexcept { return distance(self, target); }

float GradualHeal::step(float dt) noexcept {
    if (!active()) return 0.0f;
    const float spent = std::max(0.0f, 1.0f - left / amount);
    const float points = (rate_start + (rate_end - rate_start) * spent) * dt;
    left -= points;
    return points;
}

// The defaults of the parameters no graph sets (0x71ADBA..0x71AE53).
namespace {
constexpr float kLeapMin = 5.5f, kLeapMax = 7.5f, kBigJumpMin = 10.0f, kBigJumpInterval = 1.5f;
constexpr float kHealStart = 6.0f;  // heal_start_dist_min, 0x700EE0
}  // namespace

BossOrder WolverineInode::rage_order(const BossSenses& in) const noexcept {
    BossOrder out;
    if (!in.target_alive) {
        out.stop = true;
        return out;
    }
    out.face_target = true;
    if (out_of_reach > out_of_reach_min) {  // 0x71B1D0
        if (distance(in.self, in.target) < 3.0f) out.stop = true;
        else {
            out.go = in.target;
            out.speed = 1.0f;
            out.arrival = 3.0f;
        }
        return out;
    }
    // 0x71B295: the place half a second ahead; from 7.5 m he closes to 5.5 m.
    const Vec3 ahead = along(in.target, in.target_velocity, 0.5f);
    const float d = distance(in.self, ahead);
    if (d <= kLeapMax) {
        out.stop = true;
        return out;
    }
    const Vec3 away{(in.self[0] - ahead[0]) / d, (in.self[1] - ahead[1]) / d, (in.self[2] - ahead[2]) / d};
    out.go = along(ahead, away, kLeapMin);
    out.speed = 8.0f;
    out.arrival = 2.0f;
    return out;
}

std::optional<int> WolverineInode::rage_check(const BossSenses& in) noexcept {
    if (!in.target_alive) return std::nullopt;
    const float d = distance(in.self, along(in.target, in.target_velocity, 0.5f));
    if (out_of_reach > out_of_reach_min)  // 0x71AEF4: hurt and left alone he heals
        return in.health_ratio < 1.0f && distance(in.self, in.target) >= kHealStart ? code::kRecharge : code::kMelee3;
    if (since_attack_seen < 0.1f && d < 6.0f) return code::kJump1;  // 0x71AFA8
    if (d > kBigJumpMin) {                                        // 0x71AFBC
        if (in.target[1] > in.self[1] + 2.0f) return std::nullopt;
        big_jump_wait += in.dt;
        return big_jump_wait > kBigJumpInterval ? std::optional<int>(code::kJump) : std::nullopt;
    }
    if (in.target_airborne || in.target[1] > in.self[1] + 1.5f || in.target_reacting) return std::nullopt;
    if (d < kLeapMin) return code::kMelee1;
    if (d < kLeapMax) return code::kMelee2;
    return std::nullopt;
}

int WolverineInode::pick_slash(const BossSenses& in) const noexcept {
    const float d = distance(in.self, along(in.target, in.target_velocity, 0.1f));
    return !in.target_alive || d > 4.0f ? code::kFailure : d > 1.5f ? code::kMelee2 : code::kMelee1;
}

int WolverineInode::clearing(const BossSenses& in, bool wall_behind) noexcept {
    if (!in.target_alive || distance(in.self, along(in.target, in.target_velocity, 0.2f)) > 3.0f) return code::kFailure;
    // Code 0x12 (throw and heal, 0x701110) needs the healing inode's amount: not ported.
    const bool third = clears % 3 == 0;
    if (third && wall_behind) return code::kMelee2;  // 0x72D822: the count stays
    ++clears;
    return third ? code::kMelee1 : code::kMelee2;
}

int WolverineInode::post_dodge(const BossSenses& in) const noexcept {
    if (room_switch) return in.target_running && !interaction_started ? code::kMelee3 : code::kFailure;
    if (!in.target_alive || in.target[1] > in.self[1] + 1.5f) return code::kFailure;
    return dodged ? code::kMelee1 : code::kMelee2;  // 0x71AC52
}

void WolverineInode::recover(float dt) noexcept {
    footing = std::min(1.0f, footing + dt / 8.0f);
    since_thrown += dt;
}

void WolverineInode::enter_mode(int to) noexcept {
    if (mode != to) last_mode = std::exchange(mode, to);
}

void WolverineInode::swap_mode() noexcept { std::swap(mode, last_mode); }

void WolverineInode::state_starts(unsigned type, const GraphState& state) noexcept {
    // 0x71AA88, 0x71A9F8, 0x71AB76, 0x71AAA0: the end of a dodge or a telegraph.
    if ((mode_state >= 0x1D0 && mode_state <= 0x1D2) || mode_state == 0x1E2) swap_mode();
    mode_state = type;
    if (type == 0x1CB) {  // 0x719EBE
        phase = 1;
        enter_mode(0);
    } else if (type == 0x1CD) {
        phase = 2;  // 0x71AE59
    } else if (type == 0x1CC || type == 0x1DF) {
        enter_mode(3);  // 0x6F9204
    } else if (type >= 0x1D0 && type <= 0x1D2) {
        enter_mode(4);  // 0x6F9BB1, 0x71A961, 0x6FA510
        if (type == 0x1D2) ++avoids;
    } else if (type == 0x1E2) {
        reject_time = state.number("reject_time", -1.0f);
        enter_mode(reject_time > 0.0f ? 1 : 2);  // 0x6FA1D5
    }
}

bool WolverineInode::guarded(bool target_alive, float target_distance) const noexcept {
    if (phase == 1 && (((mode == 0 || mode == 1) && opening <= 0.0f) || (target_behind_bar && !in_bar))) return true;  // 0x719BE0
    if (phase == 2 && target_alive && target_distance > 6.0f) return true;
    return healing;
}

std::optional<std::uint32_t> WolverineInode::blocks(std::uint32_t category, std::int32_t move_class) noexcept {
    if ((guard || (!reacting && since_thrown < 1.5f)) && since_attack_seen >= 0.1f) {
        if (healing && move_class == 1) return retail_hash("Tentacle_Slash");
        if (avoids % 3 != 0) ++avoids;  // 0x72CDEB
        return retail_hash("Block");
    }
    if (move_class == 12 && (category == retail_hash("Grab1") || category == retail_hash("Grab2") ||  // 0x72CEB5
                             category == retail_hash("Grab_Out_of_Range")))
        return retail_hash("Block");
    return std::nullopt;
}

void WolverineInode::opens(std::uint32_t category, std::int32_t move_class) noexcept {
    const bool fresh = category != last_blow || since_blow > 0.5f;  // 0x72CD08
    if (fresh) {
        last_blow = category;
        since_blow = 0.0f;
    }
    if (!fresh || move_class == 1) return;
    if (opening > 0.0f) opened += 1.0f;
    if (opened <= 2.0f) opening = 1.0f;  // 0x938A2C, 0x938A28
}

bool WolverineInode::thrown_by(std::uint32_t category, std::int32_t move_class) noexcept {
    if (move_class == 12) return false;
    footing -= category == retail_hash("Claw_3") ? 0.5f : 0.35f;  // 0x9391A0
    if (footing >= 0.0f) return false;
    footing = 1.0f;
    since_thrown = 0.0f;
    return true;
}

void WolverineInode::grapple() noexcept {
    interaction_started = true;  // 0x7194DC
    room_switch = false;         // 0x71B4C6
}

// ---- Electro ---------------------------------------------------------------

float root_ramp(float x, float x0, float a, float x1, float b) noexcept {
    return a + (b - a) * std::sqrt(std::clamp((x - x0) / (x1 - x0), 0.0f, 1.0f));
}

void ElectroInode::tick(const BossSenses& in) noexcept {
    since_hurt += in.dt;
    since_answer += in.dt;
    since_shock += in.dt;
    since_thrown += in.dt;
    since_target_hurt = in.target_reacting ? 0.0f : since_target_hurt + in.dt;
    // 0x6E6F00: seen, and at his height.
    unseen = in.target_visible && std::abs(in.self[1] - in.target[1]) < 5.0f ? 0.0f : unseen + in.dt;
    if (last_health >= 0.0f && in.health_ratio < last_health - 1e-5f) {  // 0x6E7985
        since_hurt = 0.0f;
        ++hurts;
    }
    last_health = in.health_ratio;
    think_left -= in.dt;
    attack_wait -= in.dt;
    // 0x6E6430: five seconds on one side, then the other way.
    sweep += in.dt * sweep_way;
    if (sweep > 5.0f) sweep_way = -1.0f;
    else if (sweep < -5.0f) sweep_way = 1.0f;
    // NATIVE: without Spider-Man he guards the place where the fight found him.
    if (!ally) ally = in.self;
}

BossOrder ElectroInode::order(const BossSenses& in) const noexcept {
    BossOrder o;
    if (!in.target_alive) return o;
    o.fly = o.face_target = true;
    if (suited) {  // 0x721BA0: on the line from Spider-Man to where the hero will be
        const auto& from = *ally;
        const float x = in.target[0] + 0.5f * in.target_velocity[0] - from[0], z = in.target[2] + 0.5f * in.target_velocity[2] - from[2];
        const float d = std::max(std::hypot(x, z), 1e-3f), keep = 10.0f + 30.0f * caution(in);  // 0x709250
        const float k = (d - keep) / d;
        o.go = Vec3{from[0] + x * k, from[1] + 1.0f, from[2] + z * k};
        const float gap = std::hypot(std::hypot((*o.go)[0] - in.self[0], (*o.go)[1] - in.self[1]), (*o.go)[2] - in.self[2]);
        o.speed = root_ramp(gap, 20.0f, 20.0f, 0.0f, 3.0f);  // 0x7091F0
        o.arrival = 0.5f;
        return o;
    }
    // 0x6E7060, 0x709780, 0x709800, 0x6E71C0
    Vec3 to{};
    for (std::size_t i = 0; i < 3; ++i) to[i] = in.target[i] + 0.25f * in.target_velocity[i];
    float x = in.self[0] - to[0], z = in.self[2] - to[2];
    const float d = std::hypot(x, z);
    if (d < 1.0f) { x = -in.forward[0]; z = -in.forward[2]; }
    else { x /= d; z /= d; }
    const float c = caution(in), keep = near_distance + (far_distance - near_distance) * c, above = fly_min + (fly_max - fly_min) * c;
    const float side = sweep > 0.0f ? 3.0f : -3.0f;
    o.go = Vec3{to[0] + x * keep + z * side, std::max(in.self[1] - in.altitude, to[1]) + above, to[2] + z * keep - x * side};
    const float gap = std::hypot(std::hypot((*o.go)[0] - in.self[0], (*o.go)[1] - in.self[1]), (*o.go)[2] - in.self[2]);
    o.speed = root_ramp(gap, 3.0f, 3.0f, 30.0f, 30.0f);  // 0x709910
    o.arrival = 0.5f;
    return o;
}

bool ElectroInode::wants_sign() const noexcept {
    return !suited && health < drain_trigger && std::any_of(signs.begin(), signs.end(), [](const auto& s) { return s.lit; });
}

int ElectroInode::nearest_sign(const Vec3& self) const noexcept {
    int best = -1;
    float least = 0.0f;
    for (std::size_t i = 0; i < signs.size(); ++i) {
        if (!signs[i].lit) continue;
        const float x = signs[i].at[0] - self[0], z = signs[i].at[2] - self[2], d = x * x + z * z;  // 0x722E44
        if (best < 0 || d < least) { best = static_cast<int>(i); least = d; }
    }
    return best;
}

bool ElectroInode::left_alone(float near, float far, float blows, float throws) const noexcept {
    if (!charge || !ally) return false;
    const float d = std::hypot((*ally)[0] - hero[0], (*ally)[2] - hero[2]);
    if (near > 0.0f && d < near) return false;
    if (far > 0.0f && d > far) return true;
    return since_hurt >= blows && since_thrown >= throws;
}

bool ElectroInode::leaves_hero(const BossSenses& in) const noexcept {
    if (!charge) return false;
    if (!suited) return left_alone(to_ally, -1.0f, unhurt, calm);
    if (unseen > 2.0f) return true;                // 0x938C0C
    const float r = in.health_ratio;               // 0x938BF0..0x938C08
    return left_alone(20.0f - 10.0f * r, 75.0f, 10.0f - 5.0f * r, 5.0f);
}

bool ElectroInode::returns_to_hero(const BossSenses& in) const noexcept {
    if (!suited) return !left_alone(to_hero, -1.0f, unhurt, -1.0f);
    const float r = in.health_ratio;               // 0x938C7C..0x938C8C
    const bool answered = since_answer < since_hurt;  // 0x70A646
    return !left_alone(20.0f - 15.0f * r, 70.0f - 20.0f * r, answered ? 0.0f : 5.0f, 0.0f);
}

std::optional<int> ElectroInode::suited_check(const BossSenses& in, combo::RetailRand& rand) noexcept {
    if (!in.target_alive) return std::nullopt;
    Vec3 at{};
    for (std::size_t i = 0; i < 3; ++i) at[i] = in.target[i] + (i == 1 ? 0.0f : 0.5f * in.target_velocity[i]);
    const float x = at[0] - in.self[0], y = at[1] - in.self[1], z = at[2] - in.self[2], gap = x * x + y * y + z * z;
    // 0x6E6BA0. INFERENCE: its combat_inode +0x32C is a blow of the hero, who looks at him from under 25 m.
    if (since_hurt >= 2.0f && in.target_attacks && gap < 625.0f) return code::kDodge;
    if (leaves_hero(in)) return code::kChangedTarget;
    if (since_hurt < 0.5f) return code::kRanged2;  // 0x6E6E80
    if (unseen >= 0.5f || since_target_hurt < 3.0f || gap <= 25.0f || gap >= 10000.0f) return std::nullopt;
    if (in.state_time <= 0.5f + caution(in)) return std::nullopt;
    static constexpr int kBolts[]{code::kRanged2, code::kRanged3, code::kRanged4};
    return kBolts[static_cast<int>(rand.next()) * 3 / 32768];
}

std::optional<int> ElectroInode::unsuited_check(const BossSenses& in, combo::RetailRand& rand) noexcept {
    if (think_left > 0.0f || !in.target_alive) return std::nullopt;
    think_left = think;
    const float x = in.target[0] + 0.25f * in.target_velocity[0] - in.self[0], z = in.target[2] + 0.25f * in.target_velocity[2] - in.self[2];
    const float y = std::abs(in.target[1] + 0.25f * in.target_velocity[1] - in.self[1]);
    const float ground = std::hypot(x, z), gap = std::hypot(ground, y);
    if (wants_sign()) return code::kRecharge;  // 0x709980
    if (leaves_hero(in)) return code::kChangedTarget;
    Vec3 at{};
    for (std::size_t i = 0; i < 3; ++i) at[i] = in.target[i] + 0.25f * in.target_velocity[i];
    if (ElectroPosts::worth_it(posts, in.self, at, teleport_min, teleport_max)) return code::kTeleport;  // 0x7099E0
    if (1.2f * fly_max <= y) return std::nullopt;
    if (since_hurt < 0.5f && since_hurt < since_answer) {  // 0x6E7760
        int ways[2]{}, count = 0;
        if (gap >= stream_min && gap <= stream_max && hurts >= 5) {
            ways[count++] = code::kRetaliate2;
            hurts = 0;  // 0x708050
            since_answer = 0.0f;
        }
        if (y < 10.0f && ground >= bolt_min && ground <= bolt_max) ways[count++] = code::kRanged1;
        if (count) return ways[static_cast<int>(rand.next()) * count / 32768];
    }
    if (attack_wait > 0.0f) return std::nullopt;
    attack_wait = wait_min + (wait_max - wait_min) * static_cast<float>(rand.next()) * 3.05185094e-05f;
    if (ground < bolt_min || ground > bolt_max) return std::nullopt;
    return rand.next() < 16384 ? code::kRanged1 : code::kRanged2;
}

bool ElectroInode::reaction(bool reacting, std::uint32_t category, float state_time, float hit_points, float dt) noexcept {
    health = hit_points;
    if (!reacting) {
        stunned = false;  // 0x70B5D3 -> 0x7083F0
        reaction_time = 0.0f;
        return false;
    }
    if (!stunned) {  // 0x7082B0
        stunned = true;
        stun_clock = 0.0f;
        stun_health = hit_points;
        stun_limit = stun_time;
    } else if (state_time < reaction_time && !suited) {
        stun_limit = stun_clock + stun_extra;  // struck again: 0x70B589 -> 0x708540
    }
    reaction_time = state_time;
    if (category != retail_hash("Reaction_Recover")) return false;
    stun_clock += dt;  // 0x7081C2
    return state_time > stun_limit || spent();  // 0x723192
}

bool ElectroInode::dodges(std::uint32_t reaction_category) const noexcept {
    if (reaction_category == retail_hash("grab1_by_venom")) return true;  // 0x6FF620
    for (const char* held : {"Grab3_Punch_By_Venom", "Grab3_Grab_By_Venom", "Fd_Grab_By_Venom"})  // 0x6FF520
        if (reaction_category == retail_hash(held)) return false;
    return spent();
}

bool ElectroInode::falls(std::uint32_t category, std::uint32_t reaction_category) noexcept {
    for (const char* grab : {"Grab1", "Grab2", "Grab3", "Fd_Feed"})  // 0x6FF470, 0x6FF870
        if (category == retail_hash(grab)) return false;
    for (const char* held : {"Grab3_Punch_By_Venom", "Grab3_Grab_By_Venom", "Fd_Grab_By_Venom"})
        if (reaction_category == retail_hash(held)) return false;
    footing -= category == retail_hash("Claw_3") ? 1.01f : 0.4f;  // 0x938BE0
    if (footing > 0.0f) return false;
    footing = 0.5f;
    return true;
}

float ElectroInode::shocks_attacker() noexcept {
    if (suited || shock <= 0.0f || since_shock < 1.0f) return 0.0f;
    since_shock = 0.0f;
    return shock;
}

// ---- the Beetle in the air --------------------------------------------------

namespace {

using V3 = BossSenses::Vec3;

float gap3(const V3& a, const V3& b) noexcept { return std::hypot(std::hypot(a[0] - b[0], a[1] - b[1]), a[2] - b[2]); }

// 0x6BDC00: `radius` from `around`, `degrees` further round than `from` is.
V3 orbit(const V3& from, const V3& around, float degrees, float radius, float height) noexcept {
    const float x = from[0] - around[0], z = from[2] - around[2], d = std::max(std::hypot(x, z), 1e-3f);
    const float a = degrees * 0.0174533f, c = std::cos(a), s = std::sin(a);
    return {around[0] + (x * c + z * s) / d * radius, around[1] + height, around[2] + (z * c - x * s) / d * radius};
}

// 0x6AE610(point, speed, radius, how often it is given again, flags).
BossOrder fly_to(const V3& to, float speed, float arrival) noexcept {
    BossOrder o;
    o.fly = true;
    o.go = to;
    o.speed = speed;
    o.arrival = arrival;
    return o;
}

// 0x9384E4..F8: half the cage and half the hall, round 0x9387D8.
constexpr V3 kCage{21.0f, 17.0f, 21.0f}, kHall{43.0f, 35.0f, 43.0f};

V3 held(const V3& point, const V3& half, const V3& part) noexcept {
    V3 to{};
    for (std::size_t i = 0; i < 3; ++i) {
        const float reach = half[i] * part[i];
        to[i] = std::clamp(point[i], BeetleInode::kCenter[i] - reach, BeetleInode::kCenter[i] + reach);
    }
    return to;
}

}  // namespace

V3 BeetleInode::in_cage(const V3& point, const V3& part) noexcept { return held(point, kCage, part); }
V3 BeetleInode::in_hall(const V3& point, const V3& part) noexcept { return held(point, kHall, part); }

void BeetleInode::behind_start(const BossSenses& in) noexcept {
    point = in.target;
    front = in.target_forward;
    side = 1.0f;
    side_left = 0.0f;
}

BossOrder BeetleInode::behind(const BossSenses& in) noexcept {
    // 0x716610: the target's place three quarters of a second ago, his height
    // reached in a quarter of a second, and where he looked a fifth ago.
    const float floor = std::max(in.target[1], in.target_ground);
    const float climb = std::min(1.0f, in.dt / 0.25f);  // 0x938E40; the way down has its own, INFERENCE the same
    point = {in.target[0] - 0.75f * in.target_velocity[0], std::max(point[1] + (in.target[1] - point[1]) * climb, floor),
             in.target[2] - 0.75f * in.target_velocity[2]};
    point = in_cage(point, {0.9f, 1.1f, 0.9f});  // 0x938E34
    const float turn = std::min(1.0f, in.dt / 0.2f);
    for (std::size_t i = 0; i < 3; ++i) front[i] += (in.target_forward[i] - front[i]) * turn;
    side_left -= in.dt;
    if (side_left <= 0.0f) {  // 0x6F5C40, once a second: the short way to his back
        side_left = 1.0f;
        const float x = in.self[0] - point[0], z = in.self[2] - point[2];
        side = z * -front[0] - x * -front[2] > 0.0f ? 1.0f : -1.0f;
    }
    const float speed = 30.0f + 10.0f * std::clamp((in.state_time - 1.0f) / 2.0f, 0.0f, 1.0f);  // 0x716580
    return fly_to(in_hall(orbit(in.self, point, 45.0f * side, 8.0f, 3.0f), {0.9f, 0.45f, 0.9f}), speed, 0.0f);  // 0x7165B0, 0x938E18; radius 0x96F6B0, never set
}

BossOrder BeetleInode::overhead(const BossSenses& in) const noexcept {
    return fly_to(in_hall({in.target[0] + 30.0f * in.forward[0], std::max(in.target[1], in.target_ground) + 7.0f,
                           in.target[2] + 30.0f * in.forward[2]}, {0.65f, 0.45f, 0.65f}), 30.0f, 5.0f);  // 0x938E4C, 0x9390FC
}

std::optional<int> BeetleInode::overhead_check(const BossSenses& in) const noexcept {
    // The way on is always taken for clear: 0x52EE20 only asks for 3 m of it.
    if (in.state_time <= 0.1f) return std::nullopt;
    if (!in.target_alive) return code::kFailure;
    const float away = std::hypot(in.self[0] - in.target[0], in.self[2] - in.target[2]);
    return in.state_time > 1.0f && away > 25.0f ? std::optional<int>(code::kSuccess) : std::nullopt;
}

BossOrder BeetleInode::to_center(const BossSenses& in, float height, float speed, float radius) noexcept {
    return fly_to({kCenter[0], height > 0.0f ? kCenter[1] - 19.0f + height : in.self[1], kCenter[2]}, speed, radius);
}

BossOrder BeetleInode::idle(const BossSenses& in) noexcept {
    const V3 to{kCenter[0], in.self[1], kCenter[2]};
    auto o = fly_to(to, 5.0f * std::clamp(gap3(to, in.self) / 5.0f, 0.0f, 1.0f), 0.2f);
    o.face_target = true;
    return o;
}

BossOrder BeetleInode::escape(const BossSenses& in) const noexcept {
    const float x = in.self[0] + 10.0f * in.forward[0] - in.target[0], z = in.self[2] + 10.0f * in.forward[2] - in.target[2];
    const float d = std::max(std::hypot(x, z), 0.01f), reach = std::max(d + 5.0f, 30.0f);
    constexpr V3 part{0.9f, 0.8f, 0.9f};  // 0x938ED4
    const V3 to{in.target[0] + x / d * reach, in.target[1] + 3.0f, in.target[2] + z / d * reach};
    return fly_to(caged ? in_cage(to, part) : in_hall(to, part), 30.0f, 8.0f);  // 0x939120
}

void BeetleInode::turn_start(combo::RetailRand& rand) noexcept {
    turn_side = rand.next() < 16384 ? 1.0f : -1.0f;
    turn_wait = 0.5f + 2.0f * static_cast<float>(rand.next()) * 3.05185094e-05f;
}

BossOrder BeetleInode::turn_back(const BossSenses& in) const noexcept {
    V3 around{};
    for (std::size_t i = 0; i < 3; ++i) around[i] = in.target[i] + 0.25f * in.target_velocity[i];
    constexpr V3 part{0.9f, 1.0f, 0.9f};  // 0x938EF0
    const V3 to = orbit(in.self, in_cage(around, {0.9f, 1.1f, 0.9f}), 45.0f * turn_side, 25.0f, 6.0f);  // 0x938F08
    return fly_to(caged ? in_cage(to, part) : in_hall(to, part), 25.0f, 0.0f);  // radius 0x96F6B4, never set
}

BossOrder BeetleInode::charge(const BossSenses& in) noexcept {
    // 0x6C5480 meets him where he will be. INFERENCE: at the speed of a straight charge.
    const float ahead = gap3(in.target, in.self) / 40.0f;
    for (std::size_t i = 0; i < 3; ++i) aim[i] = in.target[i] + ahead * in.target_velocity[i];
    aim[1] = std::max(aim[1], in.target_ground);  // 0x7188BC: never lower than he stands. Heights here are the feet's
    const float x = aim[0] - in.self[0], z = aim[2] - in.self[2];
    const float whole = std::max(gap3(aim, in.self), 1e-3f);
    const float off = std::acos(std::clamp((x * in.forward[0] + z * in.forward[2]) / whole, -1.0f, 1.0f));
    const float speed = 40.0f - 30.0f * std::clamp(off / 1.5707964f, 0.0f, 1.0f);
    // 0x7189DC: nine metres towards it; his flight (world/flight_motion) turns him.
    const float flat = std::max(std::hypot(x, z), 1e-3f);
    constexpr V3 whole_of{1.0f, 1.0f, 1.0f};  // 0x938F20
    const V3 to{in.self[0] + x / flat * 9.0f, aim[1] + 1.0f, in.self[2] + z / flat * 9.0f};
    return fly_to(caged ? in_cage(to, whole_of) : in_hall(to, whole_of), speed, 0.5f);  // 0x939134
}

std::optional<int> BeetleInode::charge_check(const BossSenses& in) const noexcept {
    if (!in.target_alive) return code::kFailure;
    if (struck) return code::kSuccess;
    // Past half a second a target behind him is a miss.
    if (in.state_time > 0.5f && (aim[0] - in.self[0]) * in.forward[0] + (aim[2] - in.self[2]) * in.forward[2] < 0.0f)
        return code::kFailure;
    return std::nullopt;
}

namespace {
float unit(combo::RetailRand& rand) noexcept { return static_cast<float>(rand.next()) * 3.05185094e-05f; }
}  // namespace

V3 BeetleInode::path_node(int which) noexcept {
    // INFERENCE for the names of the two numbers: 21 is half the pit, 43 half
    // of what is over it; the ring runs three quarters of the way out.
    constexpr float reach = 21.0f + (43.0f - 21.0f) * 0.75f;
    static constexpr float kX[]{0, 1, 1, 1, 0, -1, -1, -1}, kZ[]{1, 1, 0, -1, -1, -1, 0, 1};
    if (which < 0) return kCenter;
    return {kCenter[0] + kX[which] * reach, kCenter[1], kCenter[2] + kZ[which] * reach};
}

void BeetleInode::path_start(const BossSenses& in) noexcept {
    const V3 before_him{in.self[0] + in.forward[0], in.self[1], in.self[2] + in.forward[2]};
    const auto off = [](const V3& a, const V3& b) { return std::hypot(a[0] - b[0], a[2] - b[2]); };
    int nearest = 0;
    for (int i = 1; i < 8; ++i)
        if (off(path_node(i), before_him) < off(path_node(nearest), before_him)) nearest = i;
    node = nearest;
    if (nearest % 2 == 1) {  // a corner: the neighbour that lies better ahead of him
        const auto ahead = [&](int i) { return facing_cosine(in.forward, in.self, path_node(i)); };
        const int before = nearest - 1, after = (nearest + 1) % 8;
        node = ahead(before) > ahead(after) ? before : after;
    }
    // 0x716120: round the side whose next node lies nearer the hero.
    way = gap3(in.target, path_node((nearest + 1) % 8)) > gap3(in.target, path_node((nearest + 7) % 8)) ? -1 : 1;
    passed = 1;
}

BossOrder BeetleInode::path(const BossSenses& in, combo::RetailRand& rand) noexcept {
    V3 to = path_node(node);
    // 0x6F5730: drawn to the hero, five metres at most, 25 over the middle.
    const float x = in.target[0] - to[0], z = in.target[2] - to[2], d = std::hypot(x, z);
    if (const float shift = std::min(d, node < 0 ? 25.0f : 5.0f); d > 1e-3f) {
        to[0] += x / d * shift;
        to[2] += z / d * shift;
    }
    height_left -= in.dt;
    if (height_left < 0.0f) {
        height = 6.0f + 4.0f * unit(rand);
        height_left = 1.5f + 1.5f * unit(rand);
    }
    to[1] = in.target[1] + height;
    to = in_hall(to, {0.9f, 0.7f, 0.9f});  // 0x938DBC
    // Slower the nearer they come: him in a second, the hero in a quarter.
    const float px = in.target[0] + 0.25f * in.target_velocity[0] - in.self[0] - in.velocity[0];
    const float pz = in.target[2] + 0.25f * in.target_velocity[2] - in.self[2] - in.velocity[2];
    return fly_to(to, root_ramp(std::hypot(px, pz), 0.0f, 10.0f, 30.0f, 30.0f), 0.5f);
}

bool BeetleInode::path_done(const BossSenses& in) noexcept {
    const V3 to = path_node(node);
    const float x = in.target[0] - to[0], z = in.target[2] - to[2], d = std::max(std::hypot(x, z), 1e-3f);
    const float shift = std::min(d, node < 0 ? 25.0f : 5.0f);
    if (std::hypot(to[0] + x / d * shift - in.self[0], to[2] + z / d * shift - in.self[2]) > 10.0f) return false;
    if (node < 0) return true;
    ++passed;
    if (node % 2 == 0 && passed > 2) {  // 0x9389B8, 0x9389B4
        const bool inside = std::abs(in.target[0] - kCenter[0]) < 21.0f && std::abs(in.target[1] - kCenter[1]) < 35.0f &&
                            std::abs(in.target[2] - kCenter[2]) < 21.0f;
        const float facing = (in.target[0] - in.self[0]) * in.forward[0] + (in.target[2] - in.self[2]) * in.forward[2];
        if (passed > 6 || (inside && facing < 0.0f)) {
            node = -1;
            return false;
        }
    }
    node = (node + way + 8) % 8;
    return false;
}

void BeetleInode::bombs_start(const GraphState& state, combo::RetailRand& rand) noexcept {
    bombs = true;
    bomb_can = state.number("timer_can", 0.0f);
    bomb_must = state.number("timer_must", 0.0f);
    bomb_mine = state.number("weight_mine", 0.0f);
    bomb_smoke = state.number("weight_smoke", 0.0f);
    bomb_again(rand);
}

// INFERENCE: some moment between the two times.
void BeetleInode::bomb_again(combo::RetailRand& rand) noexcept { bomb_wait = bomb_can + (bomb_must - bomb_can) * unit(rand); }

bool BeetleInode::drops_mine(combo::RetailRand& rand) const noexcept {
    const float mine = unit(rand) * bomb_mine;
    return unit(rand) * bomb_smoke < mine;
}

V3 BeetleInode::corner_point(int which) noexcept {
    static constexpr float kX[]{1, 1, -1, -1}, kZ[]{1, -1, -1, 1};
    const auto i = static_cast<std::size_t>(std::clamp(which, 0, 3));
    return {kCenter[0] + kX[i] * 21.0f * 0.75f, kCenter[1] - 10.0f, kCenter[2] + kZ[i] * 21.0f * 0.75f};
}

void BeetleInode::corner_tick(const BossSenses& in, combo::RetailRand& rand) noexcept {
    corner_time += in.dt;
    if (!in.target_alive) return;
    float most = 0.0f;
    for (int i = 0; i < 4; ++i) {
        const auto at = corner_point(i);
        const float gap = std::max(gap3(at, in.self), 1e-5f);
        const float dot = ((at[0] - in.self[0]) * in.forward[0] + (at[1] - in.self[1]) * in.forward[1] + (at[2] - in.self[2]) * in.forward[2]) / gap;
        // From 180 to 150 degrees off his front it is worth up to 50 m squared.
        const float behind = std::clamp((dot + 1.0f) / (1.0f - 0.8660254f), 0.0f, 1.0f);
        const V3 hero{in.target[0] + 0.5f * in.target_velocity[0], in.target[1] + 0.5f * in.target_velocity[1],
                      in.target[2] + 0.5f * in.target_velocity[2]};
        const float away = gap3(hero, at), worth = unit(rand) * 10.0f + away * away + behind * 2500.0f;
        if (worth > most) {
            most = worth;
            best_corner = i;
        }
    }
}

void BeetleInode::corner_start() noexcept {
    if (corner != best_corner) {
        corner = best_corner;
        corner_time = 0.0f;
    }
    corner_look = 1.5f;
}

BossOrder BeetleInode::to_corner(const BossSenses& in) noexcept {
    if (in.state_time < 5.0f) {
        corner_look -= in.dt;
        if (corner_look < 0.0f && best_corner != corner) {
            corner_look = 1.5f;
            corner = best_corner;
            corner_time = 0.0f;
        }
    }
    const auto to = corner_point(corner);
    const float d = gap3(to, in.self);
    return fly_to(to, 15.0f + 25.0f * std::clamp((d * d - 100.0f) / 1500.0f, 0.0f, 1.0f), 6.0f);  // 0x48C560, 0x938E94
}

BossOrder BeetleInode::keep_corner(const BossSenses& in) const noexcept {
    auto o = fly_to(corner_point(corner), 2.0f, 1.0f);  // 0x9389DC, 0x9389E0
    o.heading = V3{kCenter[0] - in.self[0], 0.0f, kCenter[2] - in.self[2]};
    return o;
}

void BeetleInode::thrown_tick(const std::optional<ThrownThing>& now, const Vec3& self, float dt) noexcept {
    thrown_age += dt;
    const int kind = !now ? 0 : now->flies ? 2 : 1;
    if (kind == 0) {
        thrown_kind = 0;
        return;
    }
    const Vec3 before = thrown.at;
    const bool fresh = thrown_kind == 0 || (kind == 2 && !thrown.flies);
    if (fresh) {  // 0x6DE830
        thrown_kind = kind;
        thrown_age = 0.0f;
    }
    thrown = *now;
    if (fresh || thrown_kind < 2) return;
    const auto& v = thrown.velocity;
    if (thrown_kind == 3 || v[0] * v[0] + v[1] * v[1] + v[2] * v[2] < 0.25f) {  // 0x71F75D, 0x71F871
        thrown_kind = 4;  // forgotten, until another one
        return;
    }
    // 0x5C3240: how near the last frame's way took it, and the next one's will.
    const Vec3 to{2.0f * thrown.at[0] - before[0], 2.0f * thrown.at[1] - before[1], 2.0f * thrown.at[2] - before[2]};
    float along = 0.0f, length = 0.0f;
    for (std::size_t k = 0; k < 3; ++k) {
        along += (self[k] - before[k]) * (to[k] - before[k]);
        length += (to[k] - before[k]) * (to[k] - before[k]);
    }
    const float t = length > 1e-6f ? std::clamp(along / length, 0.0f, 1.0f) : 0.0f;
    float d = 0.0f;
    for (std::size_t k = 0; k < 3; ++k) {
        const float gap = before[k] + (to[k] - before[k]) * t - self[k];
        d += gap * gap;
    }
    if (d < 9.0f) thrown_kind = 3;  // 0x938FD4
}

bool BeetleInode::dodges_thrown(const Vec3& self) const noexcept {
    if (thrown_kind != 2 || thrown_age <= 1.0f / 30.0f) return false;
    const auto& v = thrown.velocity;
    if (v[0] * v[0] + v[1] * v[1] + v[2] * v[2] <= 25.0f) return false;
    const Vec3 to{self[0] - thrown.at[0], self[1] - thrown.at[1], self[2] - thrown.at[2]};
    if (to[0] * to[0] + to[1] * to[1] + to[2] * to[2] >= 1600.0f) return false;  // 0x938ABC
    if (to[0] * v[0] + to[2] * v[2] <= 0.0f) return false;
    // Seen from above, its way of the next 0.75 s within 5 m of him.
    const float x = 0.75f * v[0], z = 0.75f * v[2], length = std::max(x * x + z * z, 1e-6f);
    const float t = std::clamp((to[0] * x + to[2] * z) / length, 0.0f, 1.0f);
    return (to[0] - x * t) * (to[0] - x * t) + (to[2] - z * t) * (to[2] - z * t) < 25.0f;
}

float BeetleInode::dodge_side(const Vec3& self) const noexcept {
    const float x = self[0] - thrown.at[0], z = self[2] - thrown.at[2], gap = std::max(std::hypot(x, z), 1e-3f);
    const float fast = std::max(std::hypot(thrown.velocity[0], thrown.velocity[2]), 1e-3f);
    return (z * thrown.velocity[0] - x * thrown.velocity[2]) / (gap * fast);
}

std::optional<int> BeetleInode::sweep_check(const BossSenses& in) noexcept {
    if (!in.target_alive) return code::kFailure;
    if (in.state_time < 0.3f && in.target_reacting) return std::nullopt;
    if (sweeps >= sweep_max) return code::kSuccess;  // 0x6F6590 ends it as the next one is chosen
    const float x = in.self[0] - in.target[0], z = in.self[2] - in.target[2];
    if (sweeps >= 2 && x * x + z * z < 64.0f) return code::kFailure;
    ++sweeps;
    return sweeps == 1 ? code::kRanged1 : sweeps == 2 ? code::kRanged2 : code::kRanged3;
}

int BeetleInode::corner_check(const BossSenses& in) const noexcept {
    if (!in.target_alive) return code::kFailure;
    const float off = std::hypot(in.target[0] - in.self[0], in.target[2] - in.self[2]);
    if (off < 5.0f && std::abs(in.target[1] - in.self[1]) < 2.0f) return code::kMelee1;
    if (off < 20.0f && best_corner != corner && corner_time > 5.0f) return code::kSuccess;
    return code::kRanged1;
}

}  // namespace openusm::world::ai

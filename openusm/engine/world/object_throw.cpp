#include "world/object_throw.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>

#include "core/retail_string_hash.h"

namespace openusm::world::object_throw {
namespace {
constexpr Vec3 kCarHigh{5, 2, 7}, kCarLow{-5, -1, -7};
// Each name stands for every entity of its packs that begins with it.
constexpr std::array kKinds{
    Kind{"vcl_wolvcycle", {2, 2, 2}, {-2, -2, -2}, 2000, 0, true},
    Kind{"vcl_modcar", kCarHigh, kCarLow, 1000, 50, true},
    Kind{"vcl_checkercab", kCarHigh, kCarLow, 1000, 50, true},
    Kind{"vcl_blingsuv", kCarHigh, kCarLow, 2000, 200, true},
    Kind{"vcl_hummer", kCarHigh, kCarLow, 2000, 200, true},
    Kind{"ce_inta_crates", kCarHigh, kCarLow, 1000, 1, false},
    Kind{"ce_inta_forklift", kCarHigh, kCarLow, 1000, 1, false},
    Kind{"zga_containerb", {3, 2, 3}, {-6, -2, -3}, 1000, 10, false},
    Kind{"zga_hospbed", {2, 1, 2}, {-2, -1, -2}, 1000, 10, false},
    Kind{"zga_monitor", {3, 2, 3}, {-3, -1, -3}, 1000, 10, false},
    Kind{"zga_tank", {2, 2, 2}, {-2, -2, -2}, 1000, 10, false},
    Kind{"zgb_carnage_lamp", {2, 2, 2}, {-2, -1, -1}, 1000, 10, false},
    Kind{"zgb_carnage_screen", {2, 2, 2}, {-2, -3, -2}, 1000, 10, false},
    Kind{"zgb_hospbed", {2, 2, 2}, {-2, -1, -2}, 1000, 10, false},
    Kind{"zgc_bench", {2, 2, 3}, {-2, -1, -3}, 1000, 10, false},
    Kind{"zgc_plant", {2, 2, 2}, {-2, -2, -2}, 1000, 10, false},
    Kind{"zgc_trashcan", {2, 2, 2}, {-2, -2, -2}, 1000, 10, false},
    Kind{"zgd_generator", {4, 2, 4}, {-4, -1, -4}, 1000, 10, false},
    // S13's roof: setup_s13_throw_entities puts 75 of them on QH's marks.
    Kind{"qh_barrel", kCarHigh, kCarLow, 500, 5000, false},
    Kind{"qh_ac", kCarHigh, kCarLow, 500, 5000, false},
    Kind{"qh_powerbox", kCarHigh, kCarLow, 500, 5000, false},
};
// The longer name first: electro_nosuit is also an electro.
constexpr std::array kResponses{
    Response{"carnage", 20, "Enter_Prop_Physics", false, 3},
    Response{"electro_nosuit", 25, "WOUNDED_CAR", true, 3},  // is_in_history: the last three
    Response{"electro", 20, "WOUNDED_CAR", true, 3},
    Response{"sable", 20, "WOUNDED_CAR", true, 3},
    Response{"beetle", 10, "Big_Hit", true, 8},
    Response{"gmu_sable_merc", 20, "Enter_Prop_Physics", true, 0},
    Response{"gang_", 20, "Enter_Prop_Physics", true, 0},
    Response{"usm", 10, "Enter_Prop_Physics", true, 4},
    Response{"spiderman", 10, "Enter_Prop_Physics", true, 4},
};

std::string plain(std::string_view name) {
    if (const auto cut = name.find_last_of("\\/"); cut != std::string_view::npos) name.remove_prefix(cut + 1);
    std::string out(name);
    for (auto& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}
float squared(const Vec3& a, const Vec3& b) noexcept {
    const float x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
    return x * x + y * y + z * z;
}
}  // namespace

const Kind* find_kind(std::string_view entity) noexcept {
    const auto name = plain(entity);
    for (const auto& kind : kKinds)
        // The rooms name theirs with the room first: ZG_INT_A_ZGA_TANK01.
        if (name.find(kind.name) != std::string::npos) return &kind;
    return nullptr;
}

const Kind* find_furniture(std::uint32_t broken, std::uint32_t mesh) noexcept {
    for (const auto& kind : kKinds) {
        if (kind.vehicle) continue;
        const std::string name(kind.name);
        if ((broken && broken == retail_hash((name + "_prop").c_str())) || (mesh && mesh == retail_hash((name + "000").c_str()))) return &kind;
    }
    return nullptr;
}

bool in_reach(const Kind& kind, const Vec3& object, float yaw, const Vec3& self) noexcept {
    const float dx = self[0] - object[0], dz = self[2] - object[2], s = std::sin(yaw), c = std::cos(yaw);
    const Vec3 local{dx * c - dz * s, self[1] - object[1], dx * s + dz * c};
    for (std::size_t i = 0; i < 3; ++i)
        if (local[i] < kind.low[i] || local[i] > kind.high[i]) return false;
    return true;
}

bool is_ahead(const Vec3& self, const Vec3& forward, const Vec3& object) noexcept {
    return (object[0] - self[0]) * forward[0] + (object[1] - self[1]) * forward[1] + (object[2] - self[2]) * forward[2] >= 0.0f;
}

Vec3 velocity(const Vec3& object, const Vec3& target) noexcept {
    const Vec3 way{target[0] - object[0], target[1] - object[1], target[2] - object[2]};
    const float d = std::sqrt(squared(object, target));
    if (d < 1e-3f) return {};
    const float speed = 15.0f + 15.0f * std::clamp((d - 10.0f) / 10.0f, 0.0f, 1.0f);  // 0x91F730..0x91F73C
    const float time = d / speed;
    const float up = (way[1] + 0.5f * kGravity * kGravityFactor * time * time) / time;  // 0x4BDB20
    return {way[0] / time, std::min(up, 50.0f), way[2] / time};                         // 0x91F72C
}

Vec3 open_aim(const Vec3& self, const Vec3& forward) noexcept {  // 0x91F7AC, 0x91F7B0
    return {self[0] + 30.0f * forward[0], self[1] + 30.0f * forward[1] + 10.0f, self[2] + 30.0f * forward[2]};
}

std::optional<std::uint32_t> choose_offered(const Vec3& eye, const Vec3& look, const std::vector<Offered>& offered,
                                            std::uint32_t scripted) noexcept {
    std::optional<std::uint32_t> best;
    float least = 0.0f;
    for (const auto& one : offered) {
        if (scripted && one.id == scripted) return scripted;
        const float x = one.position[0] - eye[0], z = one.position[2] - eye[2];
        const float turn = std::abs(std::atan2(look[2] * x - look[0] * z, look[0] * x + look[2] * z));
        if (!best || turn < least) best = one.id, least = turn;
    }
    return best;
}

float impact_damage(float mass, float normal_speed) noexcept {
    if (mass < 7.5f) return 0.0f;                                                 // 0x91FD30
    return std::max(0.0f, std::round((std::abs(normal_speed) - 5.0f) * 2.0f));    // 0x91FD2C, 0x91FD28
}

bool takes_shield(const Vec3& from, const Vec3& to, const Vec3& speed, const Vec3& him) noexcept {
    if (squared(speed, {}) < kUnshieldSpeed * kUnshieldSpeed) return false;  // 0x71F75D
    const Vec3 way{to[0] - from[0], to[1] - from[1], to[2] - from[2]};       // 0x5C3240
    const float length = squared(way, {});
    const float t = length > 0.0f ? std::clamp(((him[0] - from[0]) * way[0] + (him[1] - from[1]) * way[1] +
                                                (him[2] - from[2]) * way[2]) / length, 0.0f, 1.0f) : 0.0f;
    return squared({from[0] + way[0] * t, from[1] + way[1] * t, from[2] + way[2] * t}, him) < kUnshieldRadius * kUnshieldRadius;
}

const Response* response(std::string_view character) noexcept {
    const auto name = plain(character);
    for (const auto& r : kResponses)
        if (name.rfind(r.who, 0) == 0) return &r;
    return nullptr;
}

bool Lift::step(bool action, bool done) noexcept {
    switch (phase) {
    case Phase::kPrepare:  // 0x4632B0
        if (!action && !done) return false;
        phase = Phase::kHeld;
        return true;
    case Phase::kHeld:  // 0x485D60
        if (!action && !done) return false;
        phase = Phase::kFree;
        threw = true;
        return true;
    case Phase::kFree:  // 0x4755E0
        if (!done) return false;
        phase = Phase::kOver;
        return true;
    default: return false;
    }
}

std::optional<Selection> select(const std::vector<Candidate>& objects, const SelectInput& in) {
    std::optional<Selection> best;
    float least = 0.0f;
    for (const auto& o : objects) {
        if (o.broken || o.up < 0.9f) continue;
        const float own = squared(o.position, in.self), his = squared(o.position, in.target);
        if (own < in.min_distance * in.min_distance || own > in.max_distance * in.max_distance) continue;
        if (his > 9025.0f) continue;  // 95 m
        const float score = 0.25f * his + 0.75f * own;
        if (best && score >= least) continue;
        if (in.clear && (!in.clear(in.self, o.position) || !in.clear(o.position, in.target))) continue;
        // 0x47EC70: the side of its collision box that looks at him, abreast of
        // where he is, offset_distance 1 m out (0x6CF710). INFERENCE: the half
        // metre he keeps from the corners.
        const float s = std::sin(o.yaw), c = std::cos(o.yaw);
        const float dx = in.self[0] - o.position[0], dz = in.self[2] - o.position[2];
        float across = dx * c - dz * s, along = dx * s + dz * c;
        const auto beside = [](float from, float half) { const float m = std::max(0.0f, half - 0.5f); return std::clamp(from, -m, m); };
        if (std::abs(across) > std::abs(along)) {
            across = std::copysign(o.half_width + 1.0f, across);
            along = beside(along, o.half_length);
        } else {
            along = std::copysign(o.half_length + 1.0f, along);
            across = beside(across, o.half_width);
        }
        const Vec3 stand{o.position[0] + across * c + along * s, o.position[1], o.position[2] - across * s + along * c};
        if (in.standable && !in.standable(stand)) continue;
        least = score;
        best = Selection{o.id, o.position, stand};
    }
    return best;
}

float approach_speed(float distance) noexcept { return distance > kApproachSplit ? 3.0f : 1.0f; }

}  // namespace openusm::world::object_throw

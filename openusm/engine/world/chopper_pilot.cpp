#include "world/chopper_pilot.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <utility>

#include "core/retail_string_hash.h"
#include "format/ai_state_graph.h"
#include "format/pc_script.h"
#include "format/pcpack_payload.h"
#include "world/als_mocomp.h"

namespace openusm::world {
namespace {

// speed, speed_min, brake, goto, predict, around, min height, y, xz, teleport, attack: every, xz, y; the flight.
constexpr ChopperProfile kSableCopter{60, 2, 60, 3, 3, 8, 6, 6, 12, 15, 30, 60, 1.5f, 3.5f, 5, 40, 1, 15,
                                      {15, 30, 1000, 0.12f, 0.3f, 0.1f, true}, 3};
constexpr ChopperProfile kAirlift{50, 5, 40, 10, 0.25f, 60, 45, 15, 50, 10, 20, 40, 1, 2, 0, 40, -100, 100,
                                  {32, 64, 1000, 0.15f, 0.25f, 0, true}, 10};
constexpr ChopperProfile kJetpack{30, 1, 30, 1.5f, 1.5f, 3, 2.5f, 2, 8, 4, 10, 100, 1.5f, 1, 0, 20, -10, 10,
                                  {6, 20, 1000, 0.2f, 0.4f, 0.5f, true}, 3};

constexpr float kGotoSeconds = 3.0f;   // goto_position's timeout_with_failure
constexpr float kAttackSignal = 4.0f / 30.0f, kAttackClip = 0.4f;  // sblcptr_shootdwlt
constexpr float kOwnSight = 30.0f;     // 0x938D74

float flat(const ScriptVector3& a, const ScriptVector3& b) { return std::hypot(a.x - b.x, a.z - b.z); }

ChopperProfile profile_of(const WorldEntity& e) {
    auto p = *chopper_profile(e.type_name);
    const std::pair<const char*, float*> written[] = {
        {"chopper_min_y_dist_to_target", &p.min_y}, {"chopper_max_y_dist_to_target", &p.max_y},
        {"chopper_min_xz_dist_to_target", &p.min_xz}, {"chopper_max_xz_dist_to_target", &p.max_xz},
        {"chopper_speed", &p.speed}, {"chopper_min_height", &p.min_height}};
    for (const auto& [name, value] : written)
        if (const auto found = e.ai_float.find(name); found != e.ai_float.end()) *value = found->second;
    return p;
}

}  // namespace

const ChopperProfile* chopper_profile(const std::string& type_name) noexcept {
    const auto has = [&type_name](const char* part) { return type_name.find(part) != std::string::npos; };
    if (has("jetpack")) return &kJetpack;
    if (has("airlift")) return &kAirlift;
    return has("copter") ? &kSableCopter : nullptr;
}

std::optional<float> chopper_param(const WorldEntity& entity, const std::string& name) noexcept {
    if (const auto found = entity.ai_float.find(name); found != entity.ai_float.end()) return found->second;
    const auto* p = chopper_profile(entity.type_name);
    if (!p) return std::nullopt;
    const std::pair<const char*, float> known[] = {
        {"chopper_min_y_dist_to_target", p->min_y}, {"chopper_max_y_dist_to_target", p->max_y},
        {"chopper_min_xz_dist_to_target", p->min_xz}, {"chopper_max_xz_dist_to_target", p->max_xz},
        {"chopper_speed", p->speed}, {"chopper_min_height", p->min_height}};
    for (const auto& [key, value] : known)
        if (name == key) return value;
    return std::nullopt;
}

bool chopper_may_attack(const ChopperProfile& p, float since, float plan, float over) noexcept {
    return since >= p.attack_every && plan >= p.attack_min_xz && plan <= p.attack_max_xz && over >= p.attack_min_y && over <= p.attack_max_y;
}

std::optional<ai::EnemyProfile> load_flight_weapon(const std::uint8_t* pack, std::size_t size,
                                                   const format::PcPackDirectory& directory, std::uint32_t entity) {
    const auto view_of = [&](std::uint32_t name, std::uint32_t type) -> std::optional<format::PcPackPayloadView> {
        for (const auto& row : directory.generic_entries)
            if (row.name_hash == name && row.key_type == type && row.payload_size)
                if (const auto view = format::pcpack_payload_view(pack, size, row)) return *view;
        return std::nullopt;
    };
    const auto body = view_of(entity, 4);
    if (!body) return std::nullopt;
    for (const auto& row : directory.generic_entries) {
        if (row.key_type != 56 || !row.payload_size) continue;
        bool his = row.name_hash == entity;
        for (std::size_t i = 0; !his && i + 4 <= body->size; i += 4) {
            const auto* b = body->data + i;
            his = (static_cast<std::uint32_t>(b[0]) | static_cast<std::uint32_t>(b[1]) << 8 | static_cast<std::uint32_t>(b[2]) << 16 |
                   static_cast<std::uint32_t>(b[3]) << 24) == row.name_hash;
        }
        const auto view = his ? view_of(row.name_hash, 56) : std::nullopt;
        if (!view) continue;
        const auto brain = format::parse_base_ai(view->data, view->size);
        if (!brain || !brain->combo) continue;
        auto table = combo::decode_combo_table(view->data, view->size, *brain->combo);
        if (!table) continue;
        ai::EnemyProfile out;
        out.ai_name = row.name_hash;
        out.table = std::move(*table);
        out.chains = combat::decode_chains(view->data, view->size, *brain->combo);
        out.weapon_records = weapon::decode_weapon_records(view->data, view->size, *brain->combo);
        for (const auto& param : brain->params)
            if (param.type == 2 && param.name_hash == retail_hash("team")) out.team = ai_team::team_by_hash(param.value_bits);
        for (const auto& record : out.weapon_records) {
            const auto item = view_of(record.entity, 4), script = view_of(record.entity, 15);
            out.weapons.push_back(item ? weapon::parse_weapon_entity(item->data, item->size) : std::nullopt);
            out.weapon_effects.emplace_back();
            if (!script) continue;
            if (const auto code = format::parse_pc_script(script->data, script->size)) out.weapon_effects.back() = weapon::read_weapon_effects(*code);
        }
        if (!out.chains.empty() && !out.weapons.empty() && out.weapons.front()) return out;
    }
    return std::nullopt;
}

bool ChopperPilots::firing(EntityHandle entity) const {
    const auto found = pilots_.find(entity);
    return found != pilots_.end() && found->second.shooting >= kAttackSignal;
}

float chopper_speed_at(const ChopperProfile& p, float distance) noexcept {
    const float t = std::clamp((distance - p.goto_radius) / (p.brake_radius - p.goto_radius), 0.0f, 1.0f);
    return p.speed_min + (p.speed - p.speed_min) * t;
}

bool ChopperPilots::flies(const WorldEntity& e) noexcept {
    return e.kind == WorldEntity::Kind::Created && !e.base_machines.empty() &&
           (e.base_machines.back() == "chopper_follow" || e.base_machines.back() == "jetpack_follow") && chopper_profile(e.type_name);
}

std::optional<ScriptVector3> ChopperPilots::goal_of(EntityHandle entity) const {
    const auto found = pilots_.find(entity);
    return found == pilots_.end() ? std::nullopt : found->second.goal;
}

void ChopperPilots::step(MissionWorld& world, float seconds, const Clear& open, const std::optional<View>& view,
                         combo::RetailRand& rand) {
    const auto target = world.hero_position();
    if (last_target_ && seconds > 0) {
        const float x = (target.x - last_target_->x) / seconds, z = (target.z - last_target_->z) / seconds;
        if (std::hypot(x, z) < 100.0f) target_velocity_ = {x, 0, z};  // not a teleport
    }
    last_target_ = target;
    const auto one = [&rand] { return static_cast<float>(rand.next()) / 32768.0f; };
    std::set<EntityHandle> flying;
    for (const auto& [handle, entity] : world.entities())
        if (flies(entity)) flying.insert(handle);
    for (auto it = pilots_.begin(); it != pilots_.end();) it = flying.count(it->first) ? std::next(it) : pilots_.erase(it);
    for (const auto handle : flying) {
        auto& e = *world.entity(handle);
        const auto hit_points = e.ifc.find(script_string_hash(std::string("HIT_POINTS")));
        if (e.suspended || e.position.x == -999.0f || (hit_points != e.ifc.end() && hit_points->second <= 0)) continue;
        auto& pilot = pilots_[handle];
        const auto p = profile_of(e);
        pilot.side_time -= seconds;
        if (pilot.side_time < 0) {
            pilot.side_time = p.around_time * (0.75f + 0.5f * one());
            const float angle = one() * 6.2831853f;
            pilot.side = {std::sin(angle), 0, std::cos(angle)};
        }
        const float low = std::max(p.min_height, target.y + p.min_y), high = low + std::max(0.0f, p.max_y - p.min_y);
        const auto clear = [&open](const ScriptVector3& a, const ScriptVector3& b) { return !open || open(a, b); };
        const auto place = [&](const ScriptVector3& side, float radius) -> std::optional<ScriptVector3> {
            const float height = low + (high - low) * one(), turn = one() * 0.52359878f;
            const ScriptVector3 there{target.x + target_velocity_.x * p.predict_time, height,
                                      target.z + target_velocity_.z * p.predict_time};
            std::optional<ScriptVector3> best;
            float likes = -3.4e38f;
            for (int i = 0; i < 3; ++i) {
                const float a = turn + static_cast<float>(i) * 2.0943951f, s = std::sin(a), c = std::cos(a);
                const ScriptVector3 at{there.x + (side.x * c + side.z * s) * radius, height, there.z + (side.z * c - side.x * s) * radius};
                const float length = std::max(0.001f, flat(at, target));
                const float dot = ((at.x - target.x) * side.x + (at.z - target.z) * side.z) / length;
                if (dot <= likes || !clear(target, at)) continue;
                const float x = at.x - e.position.x, y = at.y - e.position.y, z = at.z - e.position.z;
                if (x * x + y * y + z * z < kOwnSight * kOwnSight && !clear(e.position, at)) continue;
                likes = dot;
                best = at;
            }
            return best;
        };
        pilot.away = flat(e.position, target) > p.teleport_xz ? pilot.away + seconds : 0.0f;
        if (pilot.away > p.teleport_time) {
            const auto forward = view ? view->forward : world.entity(MissionWorld::kHero)->facing;
            const bool seen = view && (e.position.x - view->position.x) * forward.x + (e.position.y - view->position.y) * forward.y +
                                              (e.position.z - view->position.z) * forward.z > 0;
            const float n = std::hypot(forward.x, forward.z);
            if (!seen && n > 0.01f)
                if (const auto to = place({-forward.x / n, 0, -forward.z / n}, p.teleport_xz * 0.5f)) {
                    e.position = *to;
                    pilot = {pilot.side, std::nullopt, std::nullopt, pilot.side_time, 0, 0, pilot.since_shot, -1};
                }
        }
        pilot.goal_time += seconds;
        const auto distance = [&e](const ScriptVector3& to) {
            const float x = to.x - e.position.x, y = to.y - e.position.y, z = to.z - e.position.z;
            return std::sqrt(x * x + y * y + z * z);
        };
        if (!pilot.goal || pilot.goal_time > kGotoSeconds || distance(*pilot.goal) < p.goto_radius) {
            const float radius = p.min_xz + (p.max_xz - p.min_xz) * (0.25f + 0.5f * one());
            if (const auto to = place(pilot.side, radius)) pilot.goal = to, pilot.goal_time = 0;
        }
        if (!pilot.flight) pilot.flight.emplace().start({e.facing.x, 0.0f, e.facing.z});
        std::optional<flight::Vec3> way, look;
        float speed = 0.0f;
        if (pilot.goal) {
            const float d = std::max(0.001f, distance(*pilot.goal));
            way = flight::Vec3{(pilot.goal->x - e.position.x) / d, (pilot.goal->y - e.position.y) / d, (pilot.goal->z - e.position.z) / d};
            speed = chopper_speed_at(p, d);
        }
        if (const float x = target.x - e.position.x, z = target.z - e.position.z, n = std::hypot(x, z); n > 0.5f) look = flight::Vec3{x / n, 0, z / n};
        const auto weight = pilot.shooting < 0 ? p.weight : *flight::class_params(0x1EF);
        pilot.flight->step(weight, way, speed, look, seconds);
        const auto velocity = pilot.flight->velocity();
        const float sinks = e.position.y > target.y ? weight.falling_speed : 0.0f;  // to the floor; NATIVE: the target's
        e.position = {e.position.x + velocity[0] * seconds, e.position.y + (velocity[1] - sinks) * seconds, e.position.z + velocity[2] * seconds};
        const float x = target.x - e.position.x, z = target.z - e.position.z, n = std::hypot(x, z);
        pilot.since_shot += seconds;
        if (pilot.shooting < 0) {
            if (chopper_may_attack(p, pilot.since_shot, n, e.position.y - target.y) && (n < 0.5f || (e.facing.x * x + e.facing.z * z) / n > 0.9f) &&
                clear(e.position, target))
                pilot.shooting = pilot.since_shot = 0;
        } else {
            const float before = std::exchange(pilot.shooting, pilot.shooting + seconds);
            if (before < kAttackSignal && pilot.shooting >= kAttackSignal) shots_.push_back(handle);
            if (pilot.shooting >= kAttackClip) pilot.shooting = -1;
        }
        // 0x4A13B0: the body turns to it, about its own up.
        als::Pose pose;
        pose.y = {0.0f, 1.0f, 0.0f};
        pose.z = {e.facing.x, 0.0f, e.facing.z};
        pose.x = {e.facing.z, 0.0f, -e.facing.x};
        const auto turned = als::face_toward(pose, pilot.flight->facing(), pose.y, seconds, 0.99f, pilot.shooting < 0 ? p.turn_rate : 10.0f).z;
        if (const float m = std::hypot(turned[0], turned[2]); m > 0.01f) e.facing = {turned[0] / m, 0, turned[2] / m};
    }
}

}  // namespace openusm::world

#include "world/prop_throw.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "core/retail_string_hash.h"
#include "world/boss_jump.h"

namespace openusm::world {
namespace {
constexpr float kRadians = 0.0174532924f;
constexpr float kLongestThrow = 10.0f;  // NATIVE guard: a prop that finds no floor stops

// The blocks of a node lie one after the other: a name that comes again
// starts the next one.
std::vector<std::vector<const format::PathGraph::Param*>> blocks_of(const format::PathGraph::Node& node) {
    std::vector<std::vector<const format::PathGraph::Param*>> out;
    for (const auto& param : node.params) {
        const auto same = [&](const auto* other) { return other->name == param.name; };
        if (out.empty() || std::any_of(out.back().begin(), out.back().end(), same)) out.emplace_back();
        out.back().push_back(&param);
    }
    return out;
}
}  // namespace

std::optional<ThrowPlan> read_throw_plan(const format::PathGraph::Node& node) {
    ThrowPlan plan;
    plan.category = retail_hash("Throw_Prop");
    if (!node.action) return std::nullopt;
    bool first = true;
    for (const auto& block : blocks_of(node)) {
        const auto find = [&](const char* name) -> const format::PathGraph::Param* {
            const auto hash = retail_hash(name);
            for (const auto* param : block)
                if (param->name == hash) return param;
            return nullptr;
        };
        const auto text = [&](const char* name) { const auto* p = find(name); return p ? p->text : std::string(); };
        const auto number = [&](const char* name, float otherwise) { const auto* p = find(name); return p ? p->number() : otherwise; };
        const auto whole = [&](const char* name, int otherwise) { const auto* p = find(name); return p ? static_cast<int>(p->bits) : otherwise; };
        if (std::exchange(first, false)) {
            plan.count = whole("num_to_throw", 1);
            plan.stops = whole("stop_to_throw", 0) == 1;
            if (const auto category = text("als_category"); !category.empty()) plan.category = retail_hash(category);
        }
        PropThrow data;
        data.prop = text("prop_name");
        data.second = text("prop_name2");
        if (data.prop.empty() && data.second.empty()) continue;
        data.at_entity = text("Throw_at_ent");
        data.at_rest = text("Thrown_ent_at_rest_script");
        if (const auto* p = find("Throw_target_loc1")) data.place[0] = p->vector;
        if (const auto* p = find("Throw_target_loc2")) data.place[1] = p->vector;
        data.physics = whole("use_prop_physics", 0) != 0;
        data.radius = number("Throw_max_radius", data.radius);
        data.xz_angle = number("xz_angle", data.xz_angle);
        data.y_angle = number("y_angle", data.y_angle);
        data.velocity = number("velocity", data.velocity);
        plan.throws.push_back(std::move(data));
    }
    if (plan.throws.empty()) return std::nullopt;
    return plan;
}

ScriptVector3 free_throw_velocity(const PropThrow& data, const ScriptVector3& forward) noexcept {
    const float along = std::cos(data.xz_angle * kRadians), aside = std::sin(data.xz_angle * kRadians);
    const float up = std::sin(data.y_angle * kRadians), level = (1.0f - up) * data.velocity;
    const float x = forward.z, z = -forward.x;  // his right
    return {(x * aside + forward.x * along) * level, up * data.velocity, (z * aside + forward.z * along) * level};
}

bool ThrownProps::start(MissionWorld& world, const PropThrow& data, int thrown, bool snap, const ScriptVector3& self,
                        const ScriptVector3& forward, combo::RetailRand& rand) {
    const auto& name = data.name(thrown);
    const auto handle = name.empty() ? 0 : world.find_named(name);
    auto* prop = handle ? world.entity(handle) : nullptr;
    if (!prop) return false;
    const auto target = data.at_entity.empty() ? 0 : world.find_named(data.at_entity);
    const auto* aim = target ? world.entity(target) : nullptr;
    Prop flight;
    flight.at_rest = data.at_rest;
    flight.owner = prop->owner;
    if (!data.physics) {
        const auto& place = data.place[thrown < 1 ? 0 : 1];
        const ScriptVector3 to = aim ? aim->position : place ? ScriptVector3{(*place)[0], (*place)[1], (*place)[2]} : ScriptVector3{};
        prop->position = self;
        const float t = kPlacedThrowTime;
        flight.time = t;
        flight.end = to;
        flight.velocity = {(to.x - self.x) / t, (to.y - self.y) / t + 0.5f * flight.gravity * t, (to.z - self.z) / t};
    } else {
        if (snap) prop->position = self;
        flight.gravity = ai::kJumpGravity * kThrownPropGravity;
        if (aim) {
            const float turn = static_cast<float>(rand.next() & 0xFF) * 1.41f * kRadians;
            const ai::JumpPoint to{aim->position.x + std::sin(turn) * data.radius, aim->position.y,
                                   aim->position.z + std::cos(turn) * data.radius};
            const auto& from = self;  // 0x6BD4F0: his own place, also when the prop was not snapped
            const auto arc = ai::arc_by_apex({from.x, from.y, from.z}, to, std::max(from.y, to[1]), kThrownPropGravity);
            flight.velocity = {arc.velocity[0], arc.velocity[1], arc.velocity[2]};
        } else {
            flight.velocity = free_throw_velocity(data, forward);
        }
    }
    prop->parent = 0;
    prop->parent_offset.reset();
    prop->prop_physics = true;
    props_[handle] = std::move(flight);
    return true;
}

void ThrownProps::step(MissionWorld& world, float seconds,
                       const std::function<std::optional<float>(const ScriptVector3&)>& floor) {
    // What the scripts launch (S03's crashed cars): gravity times 1, 0x7ADC82.
    std::vector<EntityHandle> launched;
    for (const auto& [handle, e] : world.entities())
        if (e.prop_launch) launched.push_back(handle);
    for (const auto handle : launched) {
        auto* prop = world.entity(handle);
        Prop flight;
        flight.velocity = *std::exchange(prop->prop_launch, std::nullopt);
        flight.owner = prop->owner;
        prop->parent = 0;
        prop->parent_offset.reset();
        props_[handle] = std::move(flight);
    }
    for (auto it = props_.begin(); it != props_.end();) {
        auto& p = it->second;
        auto* prop = world.entity(it->first);
        if (!prop || !prop->prop_physics) {  // gone, or stopped by the script
            it = props_.erase(it);
            continue;
        }
        const float dt = p.time ? std::min(seconds, *p.time) : seconds;
        auto& at = prop->position;
        const float before = at.y;
        at = {at.x + p.velocity.x * dt, at.y + p.velocity.y * dt - 0.5f * p.gravity * dt * dt, at.z + p.velocity.z * dt};
        p.velocity.y -= p.gravity * dt;
        p.age += seconds;
        bool rests = p.age >= kLongestThrow;
        if (p.time) {
            *p.time -= dt;
            if (*p.time <= 0.0f) {
                at = p.end;
                rests = true;
            }
        } else if (p.velocity.y < 0.0f && floor) {
            // Asked from where he was: a fast fall does not pass the floor.
            if (const auto height = floor({at.x, before + 0.5f, at.z}); height && at.y <= *height) {
                at.y = *height;
                rests = true;
            }
        }
        if (!rests) {
            ++it;
            continue;
        }
        const auto handle = it->first;
        const auto done = std::move(p);
        prop->prop_physics = false;
        it = props_.erase(it);
        world.raise(done.time ? "BEETLE_DEVICE_EXPLODE" : "PROP_PHYSICS_STOP", handle);
        if (!done.at_rest.empty()) world.run_script_function(done.at_rest, done.owner);
    }
}

}  // namespace openusm::world

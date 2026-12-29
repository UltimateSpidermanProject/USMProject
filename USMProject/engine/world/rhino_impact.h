#pragma once

#include <cmath>
#include <set>
#include <string_view>
#include <utility>

#include "world/mission_world.h"

namespace openusm::world {

// RHINO in S04_RHINO_PHASE1. The move script starts the particle thread
// before ATTACK. Only ATTACK starts the short radial push on loose props.
struct RhinoImpact {
    enum class Effect { None, Punch, Cement, Release };
    Effect pending = Effect::None;
    float delay = 0;
    bool punch = false;
    ScriptVector3 center{};
    float radius = 0;
    std::set<EntityHandle> launched;

    void activate(std::string_view script) {
        punch = script == "rhino_punch_pound";
        radius = 0;
        launched.clear();
        if (punch) {
            pending = Effect::Punch;
            delay = 0.36f;  // @071f
        } else if (script == "rhino_pre_pound_cement") {
            pending = Effect::Cement;
            delay = 0.18f;  // @0636
        } else if (script == "rhino_unpound_cement") {
            pending = Effect::Release;
            delay = 0;
        }
    }

    Effect advance(float dt) {
        if (pending == Effect::None || (delay -= dt) > 0) return Effect::None;
        return std::exchange(pending, Effect::None);
    }

    void attack(ScriptVector3 hand) {
        if (!punch) return;
        center = hand;
        radius = 4.0f;  // @0ac9..@0afd
    }

    // @0b1a..@0bc1: expand the query to six metres, discard each prop
    // after the first impulse. SD_NUM_5 == 42 excludes people and vehicles.
    void step_props(MissionWorld& world, float dt) {
        if (!radius) return;
        if (radius < 6.0f) radius += dt * 2.0f;
        static const auto kind = script_string_hash("SD_NUM_5");
        for (const auto& [id, e] : world.entities()) {
            const auto tag = e.ifc.find(kind);
            if (tag == e.ifc.end() || tag->second != 42.0f || !e.visible || launched.count(id)) continue;
            const auto& p = e.position;
            const float x = p.x-center.x, y = p.y-center.y, z = p.z-center.z;
            const float d = std::sqrt(x*x + y*y + z*z);
            if (d >= radius || d <= 0.0f) continue;
            const float scale = 25.0f / d;  // @0adb, @0b94
            auto* prop = world.entity(id);
            prop->prop_launch = ScriptVector3{x*scale, y*scale, z*scale};
            prop->prop_physics = true;
            launched.insert(id);
        }
    }
};

}  // namespace openusm::world

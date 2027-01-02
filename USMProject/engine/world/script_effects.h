#pragma once

// What the mission scripts show with effect entities: the particle entities
// they create ("effects\\aeps\\fx_...") played with world/aeps_sim, and an
// executable of which only the effect functions run (S01 is a native mission;
// its storm, the sparks of its power pole and its cables are the script's own).

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/result.h"
#include "format/aeps.h"
#include "world/aeps_sim.h"
#include "world/mission_world.h"

namespace openusm::world {

// The AEPS systems of every particle entity of a MissionWorld.
class ParticleEntities {
public:
    struct Playing {
        std::size_t effect = 0;  // the host's index
        aeps::Instance live;
    };
    struct Entity {
        unsigned shown = 0;
        bool visible = false;
        float rolled = 0.0f;  // of WorldEntity::pre_roll
        std::vector<Playing> playing;
    };
    // The host's effects of an entity resource ("fx_sparks"), null when it has none.
    using Find = std::function<const std::vector<std::size_t>*(const std::string& name)>;
    using Describe = std::function<const format::aeps::System*(std::size_t effect)>;

    // 0x4DE010: showing an entity starts its systems over, hiding it drops
    // them. VERIFIED. New entities are visible (0x67BC10), so they start too.
    void step(const MissionWorld& world, float seconds, const Find& find, const Describe& describe);
    void clear() { entities_.clear(); }
    [[nodiscard]] const std::map<EntityHandle, Entity>& entities() const noexcept { return entities_; }
    // "effects\\aeps\\fx_sparks" -> "fx_sparks"; empty for anything else.
    [[nodiscard]] static std::string effect_name(const std::string& type_name);

private:
    std::map<EntityHandle, Entity> entities_;
    std::uint32_t seed_ = 1;
};

// Camera pulses can start and end between two rendered frames.
class CameraFlashes {
public:
    bool step(const MissionWorld& world);
private:
    std::map<EntityHandle, unsigned> shown_;
};

// Use an explicitly authored cast list, or the list of the effect's parent.
[[nodiscard]] std::uint8_t effect_cast_list(const MissionWorld& world, const WorldEntity& effect,
    const std::vector<std::vector<std::string>>& groups) noexcept;

// A script executable that runs the functions the host asks for. The thread of
// its own constructor (the mission) is dropped before it runs.
class EffectScript {
public:
    struct Bytes {
        const std::uint8_t* data = nullptr;
        std::size_t size = 0;
    };
    struct Source {
        Bytes program, library, game_vars, shared_vars;
        std::string data_object;  // the encounter object whose fields `info` fills
        std::optional<ScriptInstanceInfo> info;
    };
    static Result<std::unique_ptr<EffectScript>> load(const Source& source);

    [[nodiscard]] MissionWorld& world() noexcept { return world_; }
    [[nodiscard]] const MissionWorld& world() const noexcept { return world_; }
    [[nodiscard]] const chuck::Vm& vm() const noexcept { return vm_; }
    [[nodiscard]] chuck::Vm& vm() noexcept { return vm_; }
    // Starts a thread of `function` ("start_effects()"), of the first object
    // that has it or of `object` ("fx_lightning").
    bool start(const std::string& function, const std::string& object = {});
    // Script frames of a sixtieth. NATIVE: retail runs one per game frame; at
    // the 60 a second it was made for, wait_frame() lasts the same.
    void step(float seconds);
    static constexpr float kFrame = 1.0f / 60.0f;

private:
    EffectScript() = default;
    MissionWorld world_;
    chuck::Vm vm_;
    chuck::Executable* executable_ = nullptr;
    float carry_ = 0.0f;
};

}  // namespace openusm::world

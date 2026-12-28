// ---------------------------------------------------------------------------
// openusm - the hero's fights on the script cars: the interactions the event
// scripts put on them, the gunmen inside and the running attach
// (car_combat.h holds the rules and their provenance).
// ---------------------------------------------------------------------------
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "format/ai_interaction.h"
#include "format/generic_rig.h"
#include "world/car_combat.h"
#include "world/mission_world.h"
#include "world/script_traffic.h"

namespace openusm::world {

// How far a car's own origin stands over the road. INFERENCE: its wheels
// touch the ground (vcl_modcar: wheels at -0.4705, radius 0.439).
inline constexpr float kCarOriginHeight = 0.9095f;

class CarFights {
public:
    using Bytes = std::vector<std::uint8_t>;
    struct Sources {
        // Payload of (name hash, generic key type) in a pack.
        std::function<std::optional<Bytes>(const std::string& pack, std::uint32_t name_hash, std::uint32_t type)> resource;
        // The TL type 11 skeleton of a vehicle ("vcl_modcar"); vcl_modcar's
        // measured nodes when unset or missing.
        std::function<std::optional<Bytes>(const std::string& vehicle)> rig;
        // Its origin's height over the road; kCarOriginHeight when unset.
        std::function<std::optional<float>(const std::string& vehicle)> height;
    };
    explicit CarFights(Sources sources) : sources_(std::move(sources)) {}

    // ---- natives
    // The .interact comes from CITY_CAR_COMBAT_PACK, or from the car's own pack
    // (carcombathummer), one of `pushed`.
    void create(EntityHandle car, std::uint32_t name, const std::string& path,
                const std::set<std::string>& pushed = {});  // 4.4 0x66FA00
    void enable(EntityHandle car, std::uint32_t name, bool on);                  // 4.5 / 4.6
    void set_box(EntityHandle car, std::uint32_t name, const ScriptVector3& a, const ScriptVector3& b);  // 4.0
    void set_point(EntityHandle car, std::uint32_t name, const ScriptVector3& offset, float radius);  // 4.2
    void set_button(EntityHandle car, std::uint32_t name, int button);           // 4.9
    void set_gun(EntityHandle car, int node, const std::array<float, 7>& values);  // 7.197
    [[nodiscard]] const std::map<EntityHandle, std::array<car_combat::Gun, 3>>& guns() const noexcept { return guns_; }

    // ---- game
    struct Hero {
        car_combat::Input input;
        ScriptVector3 origin;    // his own origin, not his feet
        bool can_attach = true;  // alive, in control, in no other interaction
        // Hit points lost since the last frame to something else than a gunman
        // are not his concern: only these throw him off (DAMAGED).
        bool damaged = false;
    };
    struct Pose {
        ScriptVector3 position, up{0, 1, 0}, forward{0, 0, 1};
    };
    struct Frame {
        bool attached = false;  // held by a node: use `pose`
        Pose pose;
        std::uint32_t clip = 0;  // start this clip of CITY_CAR_COMBAT_PACK
        bool loop = false;
        bool physical_hit = false;
        bool jumped_off = false;
        bool finished = false;   // the interaction is over
        float hero_damage = 0;   // a gunman hit him
        bool shot_missed = false, sensing = false;
    };
    Frame step(float seconds, const Hero& hero, MissionWorld& world, ScriptTraffic& traffic);

    [[nodiscard]] EntityHandle car() const noexcept { return attach_ ? attach_->car : 0; }
    [[nodiscard]] const car_combat::Attach* attach() const noexcept { return attach_ ? &attach_->state : nullptr; }
    [[nodiscard]] std::optional<Pose> node_pose(EntityHandle car, const std::string& bone, const MissionWorld& world);

private:
    struct Offer {
        std::uint32_t name = 0;
        bool enabled = true;  // +0x44, on from the start (world/interaction.h)
        int button = 0;
        std::optional<std::array<ScriptVector3, 2>> box;
        std::optional<std::pair<ScriptVector3, float>> point;  // offset and radius
        float rest = 0;
        std::shared_ptr<const format::AiInteractionData> data;
    };
    struct Running {
        EntityHandle car = 0;
        std::uint32_t name = 0;
        std::shared_ptr<const format::AiInteractionData> data;
        car_combat::Attach state;
    };
    Offer* offer(EntityHandle car, std::uint32_t name);
    const std::vector<format::RigRestNode>& rig(const std::string& vehicle);
    [[nodiscard]] float height(const WorldEntity& car) const;

    Sources sources_;
    std::map<EntityHandle, std::vector<Offer>> offers_;
    std::map<EntityHandle, std::array<car_combat::Gun, 3>> guns_;
    std::map<std::string, std::shared_ptr<const format::AiInteractionData>> data_;
    std::map<std::string, std::vector<format::RigRestNode>> rigs_;
    std::optional<Running> attach_;
};

}  // namespace openusm::world

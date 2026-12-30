#pragma once

// What the characters of a city script do of their own accord or by the AI
// base machine the script pushed on them, besides the fight itself:
//   electro_fly      follows a path_graph (Johnny Storm's races);
//   electro_chase, beetle_chase, rhino_chase, venom_chase, gg_phase_1
//                    the bosses who run from the hero along one, too;
//   follow_layer     runs after another one (sh09's cop, world/street_ai);
//   puppet_generic, purse_lady, purse_snatcher, beat_down_civ, beat_down_thug
//                    wait for an order in puppet_inode/switch_state;
//   start_in_car, go_to_car   the passengers of AI_CAR_INODE/assigned_car: in
//                    its seat from the start, or on foot to it first; out
//                    once get_out_now is set and the car stands (sic_* and
//                    gtc_* states, signals AI_GET_IN_CAR_FINISHED and
//                    AI_GET_OUT_OF_CAR_FINISHED);
// and, without a machine: whom each one fights (combat target inodes), and
// when he loses heart and runs or cowers (std_fear_inode).
//
// Puppet: the script writes puppet_inode/goto_destination, facing_point,
// goto_speed, goto_radius and switch_state, then waits for
// entity::AI_PUPPET_1 (success, state 0x139 signal_num 1) or _2 (failure).
// NATIVE: everybody walks in a straight line and round what the ray meets;
// the retail goto (0x6AE610) has a path search.

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "world/ai_team.h"
#include "world/arrest.h"
#include "world/chopper_pilot.h"
#include "world/mission_world.h"
#include "world/path_follow.h"
#include "world/street_ai.h"

namespace openusm::world {

class ScriptActors {
public:
    // Payload of a path_graph by name; nullopt when no loaded pack holds it.
    using PathResource = std::function<std::optional<std::vector<std::uint8_t>>(const std::string& name)>;
    // Where a character goes this frame. speed 0: he only turns to `to`.
    struct Way {
        ScriptVector3 to{};
        float speed = 0.0f;
    };
    enum class Mood : std::uint8_t { Calm, Flees, Cowers };
    // Where somebody on the graph ped_base_fake goes, as the street's
    // pedestrians do (world/pedestrians); nullopt: he stands.
    struct Stroll {
        Way way;
        std::string category;  // what he plays instead of walking, or ""
    };
    using Stroller = std::function<std::optional<Stroll>(EntityHandle, const WorldEntity&, float seconds)>;
    void set_stroller(Stroller stroll) { stroll_ = std::move(stroll); }

    void step(MissionWorld& world, float seconds, const PathResource& path);
    // Speed of a script's car; every car stands when unset.
    void set_car_speed(std::function<float(EntityHandle)> speed) { car_speed_ = std::move(speed); }
    // The car he sits in, 0 on foot, and his seat (assigned_seat).
    [[nodiscard]] EntityHandle car_of(EntityHandle entity) const;
    // The world as a segment meets it; open everywhere when unset.
    void set_ray(ai::Ray ray) { ray_ = std::move(ray); }
    // The map and the camera, for the helicopters.
    void set_flight(ChopperPilots::Clear clear, std::optional<ChopperPilots::View> view) {
        flight_clear_ = std::move(clear);
        view_ = view;
    }
    [[nodiscard]] const ChopperPilots& pilots() const noexcept { return pilots_; }
    [[nodiscard]] std::vector<EntityHandle> take_flight_shots() { return pilots_.take_shots(); }
    [[nodiscard]] bool flight_attacks(EntityHandle entity) const { return pilots_.attacks(entity); }
    void set_hero_team(ai_team::Team team) noexcept { hero_team_ = team; }
    // How long a character's clip of an animation category lasts, 0 without
    // one. Setting it says that the host lets them run, so they also speak of
    // it: THUG_RUNA and THUG_CHLO.
    void set_clip_length(std::function<float(EntityHandle, const std::string& category)> length) { clip_length_ = std::move(length); }
    // Chapters can time puppet commands without enabling free-roam chatter.
    void set_puppet_length(std::function<float(EntityHandle, const std::string&)> length) { puppet_length_ = std::move(length); }
    // What the policemen's arrests need of the host; none are made without it.
    void set_arrests(Arrests::Host host) { arrests_.set_host(std::move(host)); }
    [[nodiscard]] const Arrests& arrests() const noexcept { return arrests_; }
    // The characters whose bodies the host moves: along way_of(), if any.
    void set_bodies(std::set<EntityHandle> bodies) { bodies_ = std::move(bodies); }

    // A character whose graph is busy off its path state (Rhino throwing, the
    // goblin's fireball) stays where he is this step.
    void set_held(std::set<EntityHandle> held) { held_ = std::move(held); }
    // The action of the node he stands at, for a state his own graph runs
    // (state THROW_PROPS): true keeps him there. `visit` is new on each arrival.
    using NodeState = std::function<bool(EntityHandle, const format::PathGraph::Node&, unsigned visit)>;
    void set_node_state(NodeState run) { node_state_ = std::move(run); }
    // The follower of a character that is flying its path, else null.
    [[nodiscard]] const PathFollower* path_of(EntityHandle entity) const;
    // Unit direction each flying character moved in this step.
    [[nodiscard]] const std::map<EntityHandle, ScriptVector3>& flying() const noexcept { return flying_; }
    [[nodiscard]] const Way* way_of(EntityHandle entity) const;
    [[nodiscard]] Mood mood_of(EntityHandle entity) const;
    // Whom he fights; 0 when he sees nobody.
    [[nodiscard]] EntityHandle target_of(EntityHandle entity) const;
    // The animation category his state holds ("worry", "cower"), or "".
    [[nodiscard]] std::string category_of(EntityHandle entity) const;
    // He is in a state 0x134 (purse_tug, beat_civ): the .interact the script
    // created should run now.
    [[nodiscard]] bool wants_interaction(EntityHandle entity) const;

private:
    struct Mind {
        ai::FearInode fear;
        ai::FleeInode flight;
        Mood mood = Mood::Calm;
        float cowered = 0.0f;
        float hit_points = -1.0f;
        EntityHandle target = 0;
        float select = 0.0f;      // to the next choice; < 0 keeps the target
        EntityHandle chaser = 0;  // follow_forces_flee
        std::optional<float> goto_speed;  // AI param written by his follower
        EntityHandle follows = 0;
        bool interaction = false;
        float healing = 0.0f;  // hit points given by the state 0x34
        std::string category;
        float play_once = 0.0f;
        float look = -1.0f;    // to the next look for a friend who loses heart, < 0 not drawn yet
        float calling = 0.0f;  // seconds left of the state 0x1AA
        std::string call;      // its category
        enum class Ride : std::uint8_t { None, Inside, Out } ride = Ride::None;
        EntityHandle car = 0;
        float ride_time = 0.0f;
        bool provoked = false;  // a blow took him off his patrol
        float bolted = -1.0f;  // civilian_generic_base: seconds since he saw an enemy, < 0 not yet
    };
    void bystander(MissionWorld& world, EntityHandle handle, WorldEntity& e, float seconds);
    bool passenger(MissionWorld& world, EntityHandle handle, WorldEntity& e, float seconds);
    void think(MissionWorld& world, float seconds, const PathResource& path);
    void patrol(MissionWorld& world, EntityHandle handle, const PathResource& path);
    void follow(MissionWorld& world, EntityHandle handle, WorldEntity& e);
    void stop_following(Mind& mind);
    bool puppet(MissionWorld& world, EntityHandle handle, WorldEntity& e, float seconds);
    void walk(MissionWorld& world, float seconds);

    struct Path {
        std::unique_ptr<PathFollower> follower;
        std::string graph, machine;
        std::int32_t start = -1;
        unsigned changes = 0;    // WorldEntity::machine_changes when it last ran
        bool runs = false;       // a chase machine drives him this frame
        unsigned visits = 0;     // nodes he has arrived at
    };
    Arrests arrests_;
    std::map<EntityHandle, Path> paths_;
    std::map<EntityHandle, ScriptVector3> flying_;
    std::map<EntityHandle, Mind> minds_;
    std::map<EntityHandle, Way> ways_;
    std::set<EntityHandle> bodies_, held_;
    NodeState node_state_;
    std::vector<std::pair<const char*, EntityHandle>> signals_;
    ai::Ray ray_;
    Stroller stroll_;
    ChopperPilots pilots_;
    ChopperPilots::Clear flight_clear_;
    std::optional<ChopperPilots::View> view_;
    std::function<float(EntityHandle)> car_speed_;
    std::function<float(EntityHandle, const std::string&)> clip_length_;
    std::function<float(EntityHandle, const std::string&)> puppet_length_;
    ai_team::Team hero_team_ = ai_team::Team::Spiderman;
    combo::RetailRand rand_;
};

}  // namespace openusm::world

#pragma once

// One enemy's brain: the universal_soldier_melee state graph and its variants
// (gunner, cmdr, cop, SABLE_MERC: the same five states in every pack) driven by
// the character's own BASE_AI parameters, combo chains and animation machine.
//
// The decisions are enemy_combat's; this file owns the order in which they
// run, the playing move and its clip signals:
//
//   Noncombat (0x1AC) --target--> CombatIdle (0x1AB) --token + chain-->
//   MoveToAttack (0x111, 5 s timeout) --in window--> AttackTarget (0x10E)
//   --chain done--> CombatIdle
//
// How a move plays (VERIFIED, combat_state vtable 0x87B1C8):
//   activate 0x456CD0 makes the queued move current and requests its ALS
//   category; the frame check 0x456920 ends it when
//     - the machine has left the move's category (0x444F60), or
//     - move class 16 and the state has run results.field_20 seconds, or
//     - a next move is queued and the clip's CMBT_CHAIN signal is due.
//   The controller (0x476E70) queues the chain's next move as soon as nothing
//   is queued when the link between both is untimed.
//
// The caller owns the body, the clips and the victim.

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "format/pcpack_directory.h"
#include "world/als_machine.h"
#include "world/boss_graph.h"
#include "world/boss_jump.h"
#include "world/combat_hits.h"
#include "world/combat_rules.h"
#include "world/enemy_combat.h"
#include "world/enemy_weapon.h"
#include "world/flight_motion.h"
#include "world/prop_throw.h"
#include "world/object_throw.h"
#include "world/sable_plaza.h"
#include "world/carnage_arena.h"

namespace openusm::world::ai {

using Vec3 = std::array<float, 3>;
using combo::RetailRand;

struct ClipSignal {
    std::uint32_t hash = 0;
    float seconds = 0.0f;
    std::uint32_t node = 0;  // the bone it names (event +0xC)
};
struct MoveClip {
    float duration = 0.0f;
    std::vector<ClipSignal> signals;
};

// An aimed clip of the ALS (meta animation class 0x1E5 / 0x1E6): the state
// plays a blend of an "up" and a "down" clip by the sine of the aim pitch.
// VERIFIED names and limits (als_meta_anim records); the blend itself is
// INFERENCE from them.
struct AimedClip {
    std::array<std::uint32_t, 2> up{}, down{};  // the two sides, equal for 0x1E6
    float min = -1.0f, max = 1.0f;              // sine of the pitch at down / up
};
[[nodiscard]] std::optional<AimedClip> aimed_clip(const als::AlsResource& als, std::uint32_t anim) noexcept;
// Weight of the "up" clips for a pitch sine.
[[nodiscard]] float aim_weight(const AimedClip& clip, float pitch_sine) noexcept;

struct EnemyProfile {
    std::uint32_t ai_name = 0, als_name = 0;
    combat::EnemyCombatParams params;
    combo::ComboTable table;
    std::vector<combat::ComboChain> chains;
    std::shared_ptr<const als::AlsResource> als;
    std::uint32_t idle_state = 0;      // where the machine rests between attacks
    std::uint32_t idle_category = 0;
    float hit_points = 0.0f;           // the entity's own, 0 when unknown
    std::optional<ai_team::Team> team;  // the AI's "team"
    std::vector<weapon::WeaponRecord> weapon_records;
    std::vector<std::optional<weapon::WeaponData>> weapons;    // parallel to weapon_records
    std::vector<weapon::WeaponEffects> weapon_effects;         // parallel
    std::map<std::uint32_t, MoveClip> clips;  // by ALS anim hash, filled by the caller

    // Bosses: their graphs name each attack's chain (state parameter
    // combo_to_use, consumer vtype 0x115) instead of letting choose_chain pick.
    // The ids below are those named chains; empty for a universal_soldier.
    // INFERENCE: this file still picks among them at random; the phase graphs
    // that order them are not ported.
    bool boss = false;
    std::vector<std::size_t> boss_chains;
    float boss_recovery = 0.0f;
    // The graphs of the AI (type 55 rows of the pack) and its float
    // parameters: what EnemyBrain::set_graph runs instead of that choice.
    std::vector<BossGraph> graphs;
    // The machine he starts on: the first of his AI resource's base machines
    // (INFERENCE from the order: rhino_phase1, rhino_phase2, rhino_phase3).
    std::uint32_t first_graph = 0;
    std::map<std::uint32_t, float> numbers;
    [[nodiscard]] const BossGraph* graph(std::uint32_t name) const noexcept;
    [[nodiscard]] float number(const char* param, float fallback) const noexcept;
};

// Reads the profile of `actor` (its mesh / machine name) from one pack: the
// BASE_AI row named like its `entity` or itself, else the one the entity's
// image names, else the one the actor's own machine plays; and the ALS whose
// categories play its moves. nullopt when the pack has no BASE_AI with
// combo chains.
[[nodiscard]] std::optional<EnemyProfile> load_enemy_profile(const std::uint8_t* pack, std::size_t size,
                                                             const format::PcPackDirectory& directory,
                                                             std::uint32_t actor, std::uint32_t entity = 0);

// Every ALS anim the profile's usable chains pass through, in first-use order.
// `duration` gives a clip's length; an anim without one ends the walk of its
// chain, and that chain is removed from the profile (its clip is not in the
// pack that was searched).
[[nodiscard]] std::vector<std::uint32_t> collect_chain_anims(
    EnemyProfile& profile, const std::function<std::optional<float>(std::uint32_t)>& duration);

// Once the clips are filled: a boss keeps only the chains that can hurt (the
// graphs also name taunts, rolls and hit reactions as combo_to_use).
void drop_harmless_boss_chains(EnemyProfile& profile);

// ---------------------------------------------------------------------------
// Perception (vision inode, 0x693340 defaults, classifier 0x697EF0).
// ---------------------------------------------------------------------------
struct Perception {
    float vision_angle = 45.0f, vision_range = 20.0f;             // VERIFIED defaults
    float close_vision_angle = 60.0f, close_vision_range = 3.0f;
    float touch_range = 1.0f, viable_radius = 8.0f, aware_radius = 20.0f;
};
// INFERENCE: the angles are half cones, and every class with a line of sight
// (touch, close cone, cone, viable radius) acquires; the ellipse is not used.
[[nodiscard]] bool perceives(const Perception& p, const Vec3& eye, const Vec3& forward, const Vec3& target,
                             bool line_of_sight) noexcept;

enum class BrainState { kNoncombat, kCombatIdle, kMoveToAttack, kAttackTarget };
[[nodiscard]] const char* to_string(BrainState s) noexcept;

struct BrainInput {
    float dt = 0.0f;
    Vec3 position{}, forward{0, 0, 1};
    Vec3 target{};
    bool target_alive = false;
    bool line_of_sight = true;
    bool alerted = false;    // told about the target (a hit, a script)
    bool can_act = true;     // false while a reaction, a web or a script holds the actor
    combat::EnemyId self = 2, target_id = 1;  // `self` must be unique among the soldiers
    combat::SpacingSlots* slots = nullptr;    // shared by all of them; null: no places
    // For check_for_hits (0x477290): where a bone of his is in the world at a
    // time of a clip (the clip's anim, seconds, the bone), and the target's body.
    // Without them a sweep is decided by distance.
    std::function<std::optional<Vec3>(std::uint32_t, float, std::uint32_t)> bone;
    std::optional<combat::HitVictim> target_body;
    // Read by the boss graphs only (BossSenses).
    Vec3 target_velocity{}, target_forward{0, 0, 1};
    bool target_reacting = false, target_climbing = false, target_swinging = false, target_airborne = false, target_running = false,
         target_attacks = false;
    std::uint32_t target_avoid = 0;                // avoid category of the blow he starts
    std::int32_t target_attack_class = 0;          // move +0x28 of that blow
    unsigned target_blow = 0;                      // which blow of his chain it is: another number, another blow
    bool wall_ahead = false, wall_behind = false;  // solid within 5 m
    float health_ratio = 1.0f;
    // His own flight, for the leaps: off the ground, metres of air under his
    // feet, vertical speed, and the ground height under the target.
    bool airborne = false;
    float altitude = 0.0f, vertical_speed = 0.0f;
    float target_ground = 0.0f;
    std::optional<Vec3> tank;  // S04 phase one (BossSenses)
    bool tank_in_reach = false, in_cement = false, do_not_punch = false;
    std::optional<bool> interaction_over;
    // A chase machine: world/script_actors moves him along his path_graph, and
    // the graph only fights. The signals the script raised on him since his
    // last step (state 0x18E).
    bool on_path = false, path_flies = false, path_leaps = false;
    std::vector<std::uint32_t> raised;
    const format::PathGraph::Node* path_action = nullptr;  // PathFollower::action_node
    const RoofSenses* roof = nullptr;  // S13's Venom (world/venom_roof)
    // S11's Venom: Silver Sable while she lives, and the hero, who is not his
    // target while he goes for her (VenomInode::at_sable).
    std::optional<Vec3> sable;
    Vec3 hero{};
    // S11's Venom: the nearest pedestrian within 75 m he has a way to (0x72D890),
    // and while VenomInode::at_food the one he is after.
    std::optional<Vec3> food;
    // V08's Electro: Spider-Man, whom he may go for (ElectroInode::at_ally),
    // and the lamp posts he travels by.
    std::optional<Vec3> charge;
    const std::vector<ElectroPost>* posts = nullptr;
    const std::vector<ElectroSign>* signs = nullptr;
    std::optional<ThrownThing> thrown;               // what the hero holds or has thrown last
    const std::vector<PoolTable>* tables = nullptr;  // V02's Wolverine
    bool ridden = false, gas_tank = false;           // S04's Rhino: the hero on his back, and gas_tank_exist
    float root = 0.0f, target_root = 0.0f;  // from the feet to the origin of the body, his and the target's
    // What he could throw (world/object_throw), and who asks about the way.
    const std::vector<object_throw::Candidate>* props = nullptr;
    std::function<bool(const Vec3&, const Vec3&)> prop_clear;
    std::function<bool(const Vec3&)> prop_standable;
    float car_distance = 1e9f;
    bool recovering = false;  // held by a hit reaction while the fight is still running
};

struct Strike {
    std::size_t move = 0;
    // Item index that fires, else a melee hit on the target.
    std::optional<std::size_t> weapon;
};

struct BrainOutput {
    Vec3 velocity{};                 // walking order, m/s
    std::optional<Vec3> displacement;  // homing of the playing move, this frame (0x4973D0)
    bool face_target = false;
    std::vector<Strike> strikes;     // delivered this frame
    std::optional<std::size_t> started;  // move that began this frame
    std::vector<ClipSignal> signals;     // of the playing clip, crossed this frame
    const char* voice = nullptr;     // THUG_WATK / THUG_ATKN
    std::optional<BrainState> entered;
    // Boss graphs.
    std::vector<std::uint32_t> graph_states;   // entered this frame, in order
    std::optional<Vec3> heading;               // a charge faces this way
    std::optional<bool> window;                // RHINO_WINDOW_OPEN / _CLOSE
    bool interaction_started = false;          // the inode parameter was set to 1
    bool starts_interaction = false;           // state 0x12C: the interaction in reach begins
    std::optional<float> wall_shock;           // a slam hurts a hero on the wall
    float heal = 0.0f;                         // hit points regained this frame
    std::optional<JumpArc> launch;             // he leaves the ground this frame
    std::optional<JumpHit> jump_hit;           // his leap touches the target
    std::optional<std::size_t> spent_sign;     // Electro has drunk this one dry (BrainInput::signs)
    std::optional<Vec3> place;                 // he is there now (0x4F9070), out of a lamp post
    bool flies = false;                        // `velocity` is three-dimensional, no gravity (flight_layer)
    bool warns_target = false;                 // the hero's spider sense, 0.1 s
    float sense = 0.0f;                        // the same for this long (Sable's telegraph)
    struct Throw {  // state 0xB9 lets go of a prop (world/prop_throw)
        PropThrow data;
        int thrown = 0;
        bool snap = true;
    };
    std::vector<Throw> throws;
    std::vector<const char*> raises;           // signals of this frame: "entity::" ones on him, the rest on nobody
    std::optional<Bowled> bowled;              // Rhino ran into the target
    bool sweep_beam = false;                   // the Beetle's sweeping laser is on
    std::optional<float> back_slam;            // Rhino falls on the hero on his back: the damage
    bool shakes_off = false;                   // ... and raises ANIM_ACTION on himself: off he goes (0x7030C9)
    bool at_copter = false;                    // his target is RoofSenses::copter: the strikes too
};

class EnemyBrain {
public:
    explicit EnemyBrain(std::shared_ptr<const EnemyProfile> profile);

    BrainOutput step(const BrainInput& in, combat::TokenManager& tokens, RetailRand& rand);
    // A reaction took the actor over: attack_target's / move_to_attack's
    // deactivate (0x472430, 0x448B80).
    void interrupt(combat::EnemyId self, combat::TokenManager& tokens);
    [[nodiscard]] int spacing_slot() const noexcept { return slot_; }
    // change_ai_base_machine(str) 0x66AA20: runs that graph from its initial
    // state. False, and nothing changes, when the profile has no graph of that
    // name that this port can run. Setting the running graph again is a no-op.
    bool set_graph(std::uint32_t name);
    [[nodiscard]] std::uint32_t graph() const noexcept { return stack_.empty() ? 0u : stack_.front().graph->name; }
    // The state of the innermost layer.
    [[nodiscard]] std::uint32_t graph_state() const noexcept { return stack_.empty() ? 0u : stack_.back().state->name; }
    [[nodiscard]] WolverineInode& wolverine() noexcept { return wolverine_; }
    [[nodiscard]] VenomInode& venom() noexcept { return venom_; }
    [[nodiscard]] BeetleInode& beetle() noexcept { return beetle_; }
    [[nodiscard]] const VenomInode& venom() const noexcept { return venom_; }
    // A blow of the hero is about to land: the category this boss avoids it
    // with, nullopt when he takes it. Silver Sable in S10, and Wolverine.
    [[nodiscard]] std::optional<std::uint32_t> avoids_blow(const combo::ComboMove& move, RetailRand& rand);
    // The Shocker's own answer to a blow (0x71E980), nullopt when he takes it.
    [[nodiscard]] std::optional<ShockerInode::Answer> answers_blow(const combo::ComboMove& move, bool whole, bool reacts, RetailRand& rand);
    [[nodiscard]] const ShockerInode& shocker() const noexcept { return shocker_; }
    // S01's Venom (0x728900) falls to the third blow of a string and Wolverine
    // (0x72CC80) to the one that takes his footing: the category he reacts with
    // instead of the move's own, nullopt for any other blow.
    [[nodiscard]] std::optional<std::uint32_t> falls_to_blow(const combo::ComboMove& move, RetailRand& rand);
    // He takes the damage and does not react: Carnage or the Beetle about to
    // retaliate, Silver Sable while she does.
    [[nodiscard]] bool shrugs_off(const combo::ComboMove& move) const;
    [[nodiscard]] ElectroInode& electro() noexcept { return electro_; }
    [[nodiscard]] const ElectroInode& electro() const noexcept { return electro_; }
    [[nodiscard]] bool is_electro() const noexcept { return is_electro_; }  // either of the two
    // He hangs in the air (flight_layer): no gravity.
    [[nodiscard]] bool flying() const noexcept { return hover_.has_value(); }
    [[nodiscard]] const RhinoInode& rhino() const noexcept { return rhino_; }
    // On foot along a path: his graph is in a state of its own (a blow, a
    // throw), so the path waits.
    [[nodiscard]] bool holds_path() const noexcept;
    // ScriptActors::NodeState: runs the state THROW_PROPS of the node he stands
    // at. True until it is over.
    [[nodiscard]] bool runs_node(const format::PathGraph::Node& node, unsigned visit);
    // The object of his prop_throw_layer and how far he is with it: kIdle while
    // he walks to it, 0 when there is none.
    struct Throwing {
        std::uint32_t object = 0;
        object_throw::Lift::Phase phase = object_throw::Lift::Phase::kIdle;
    };
    [[nodiscard]] Throwing throwing() const noexcept { return {prop_ ? prop_->id : 0u, lift_.phase}; }
    // One of the leaps of world/boss_jump runs.
    [[nodiscard]] bool leaping() const noexcept { return jump_.active(); }

    [[nodiscard]] BrainState state() const noexcept { return state_; }
    [[nodiscard]] const EnemyProfile& profile() const noexcept { return *profile_; }
    [[nodiscard]] std::optional<std::size_t> move() const noexcept { return move_; }
    [[nodiscard]] std::optional<std::size_t> chain() const noexcept { return combat_.chain; }
    // False once a held gun is let go: the current move, or the one about to
    // start, fires no weapon (0x4573C0 -> 0x454A90), or no move is left (0x467100).
    [[nodiscard]] bool holds_trigger() const noexcept;
    // The machine's clip while an attack plays (also its lead-out), else 0.
    [[nodiscard]] std::uint32_t attack_anim() const noexcept;
    [[nodiscard]] float attack_time() const noexcept;
    [[nodiscard]] bool walking() const noexcept { return walk_.has_value(); }
    [[nodiscard]] const combat::EnemyCombat& combat() const noexcept { return combat_; }

private:
    void enter(BrainState s, BrainOutput& out);
    void order(const combat::MoveOrder& o, const BrainInput& in, RetailRand& rand, BrainOutput& out);
    void start_queued(const BrainInput& in, BrainOutput& out);
    void advance_machine(const BrainInput& in, BrainOutput& out);
    void play(const BrainInput& in, BrainOutput& out);
    void finish_attack(const BrainInput& in, combat::TokenManager& tokens, BrainOutput& out);
    [[nodiscard]] combat::ChainChoiceInput choice(const BrainInput& in) const;
    [[nodiscard]] const MoveClip* clip() const;
    void rest();
    // Plays the started chain. True when it ended this frame.
    bool run_attack(const BrainInput& in, BrainOutput& out);
    void start_chain(std::size_t chain);
    void walk_to_goal(const BrainInput& in, BrainOutput& out);
    void fly_to_goal(const BrainInput& in, BrainOutput& out);

    struct Layer {
        const BossGraph* graph = nullptr;
        const GraphState* state = nullptr;
        std::uint32_t previous = 0;
        float time = 0.0f;
    };
    void step_graph(const BrainInput& in, combat::TokenManager& tokens, RetailRand& rand, BrainOutput& out);
    void enter_graph_state(const GraphState& state, const BossSenses& senses, const BrainInput& in, RetailRand& rand, BrainOutput& out);
    [[nodiscard]] std::optional<int> graph_frame(const BrainInput& in, BossSenses& senses, combat::TokenManager& tokens,
                                                 RetailRand& rand, BrainOutput& out);
    // beetle_bomber_attack: a layer of its own in retail, here beside the state
    // that flies. True while a bomb is being let go.
    bool drop_bombs(const BrainInput& in, combat::TokenManager& tokens, RetailRand& rand, BrainOutput& out);
    // The layer of a laser_sweep state (0x28, 0x29) runs.
    [[nodiscard]] bool sweeping() const noexcept;
    // Ends his prop_throw_layer: the failure it ends with.
    int drop_prop() noexcept;
    void obey(const BossOrder& order, BrainOutput& out);
    // Plays a category outside a combo move. False when no clip of it is loaded.
    bool play_pose(std::uint32_t category);
    // The leaps (world/boss_jump): 0x6B1C90 and 0x6B1FE0 / 0x6A9010.
    void begin_jump(const GraphState& state, const BossSenses& senses, const BrainInput& in);
    [[nodiscard]] std::optional<int> jump_frame(const BrainInput& in, const GraphState& state, BrainOutput& out);

    struct Walk {
        Vec3 dest{};
        float speed = 0.0f, arrival = 0.0f;
    };

    std::shared_ptr<const EnemyProfile> profile_;
    als::AnimationLogicSystem als_;
    combat::EnemyCombat combat_;
    combat::CombatIdle idle_;
    combat::ChainStepper stepper_;
    combat::TargetedStrike strike_;
    BrainState state_ = BrainState::kNoncombat;
    float state_time_ = 0.0f, now_ = 0.0f;
    int slot_ = -1;                    // us_inode +0x6C
    std::optional<float> slot_timer_;  // +0x64
    std::optional<Walk> walk_;
    std::optional<std::size_t> move_, queued_;
    flight::Motion flight_;            // his weight in the air, and
    std::uint32_t flight_class_ = 0;   // the movement of the clip it belongs to
    std::optional<Vec3> there_;        // the point of his order he has reached
    bool uncaught_ = false;  // the chain goes on with a victim it did not catch
    float move_time_ = 0.0f;   // combat_state +0x1C
    float clip_before_ = 0.0f;  // clip time already scanned for signals
    std::uint32_t clip_state_ = 0;
    float chain_reach_ = 0.0f;  // longest attack distance of the running chain
    float detour_ = 1.0f;      // side of the next way round an obstacle
    bool detouring_ = false;
    bool swept_ = false;       // the node sweep of this move has hit
    combat::HitWindow sweep_;  // the bones it goes with
    bool lead_out_ = false;    // the machine still plays an attack's tail
    float homing_speed_ = -1.0f;
    bool signalled_ = false;  // ATTACK / ANIM_ACTION fired last frame (0x4F3800)

    std::vector<Layer> stack_;  // base machine first, then the launched layers
    float since_attack_ = 1000.0f;  // combat_inode +0x32C
    ShockerInode shocker_;
    RhinoInode rhino_;
    bool is_electro_ = false;
    bool is_beetle_ = false;        // one of his idles, which bring his combat_inode
    float target_distance_ = 0.0f;
    WolverineInode wolverine_;
    GradualHeal heal_;
    bool heals_ = false;  // in the healing state, whose exit raises HEAL_DONE
    std::vector<const char*> raises_;  // from the blows since the last step
    CarnageInode carnage_;
    VenomInode venom_;
    GoblinInode goblin_;
    SableInode sable_;
    SablePlaza plaza_;
    ElectroInode electro_;
    BeetleInode beetle_;
    Vec3 position_{};  // his, this frame
    Vec3 speed_{}, last_position_{};  // metres a second
    bool speed_known_ = false;
    bool returned_ = false;  // a hit has just let him go
    ThrowPlan throw_plan_;   // of the state 0xB9
    int thrown_ = 0;
    bool sweep_beam_ = false;
    bool at_copter_ = false;
    unsigned node_visit_ = 0;       // the arrival whose state ran last
    std::uint32_t node_state_ = 0;  // still to be entered
    // The end of a pass layer (0x1F): enough passes or time.
    [[nodiscard]] bool passes_done() const noexcept {
        return beetle_.charges >= beetle_.charge_max || (beetle_.run_limit > 0.0f && beetle_.run_time > beetle_.run_limit);
    }
    float stream_left_ = 0.0f;       // electro_attack_move: the continuous bolt
    bool stream_charged_ = false;
    std::optional<Walk> hover_;  // the point of the air he keeps
    float jump_floor_ = 0.0f;  // his height when the leap was set up
    // Carnage's web zip (carnage_webzip_attack, ai_std_webzip_inode).
    [[nodiscard]] bool zipping() const noexcept;
    [[nodiscard]] std::optional<int> zip_frame(const BrainInput& in, const GraphState& state, const BossSenses& senses, BrainOutput& out);
    Vec3 zip_from_{}, zip_to_{};  // +0x3C, +0x20
    // V12's laboratory (world/carnage_arena): the attack in circles, the way to
    // a point and the places he heals at, with the leap or zip on the way.
    CarnageArena arena_;
    Vec3 arena_to_{};
    // What a state answers although a layer of its own still runs above it.
    [[nodiscard]] std::optional<int> arena_frame(const BrainInput& in, const BossSenses& senses);
    [[nodiscard]] std::optional<int> arena_goes(const CarnageArena::Choice& choice, const BrainInput& in) noexcept;
    float zip_stuck_ = 0.0f;      // Fly +0x3C
    CarnageInode::ZipArc zip_arc_;
    const void* zip_state_ = nullptr;  // the animation the arc counts from: each starts it again (0x4A44D5)
    float zip_time_ = 0.0f;
    std::optional<Vec3> kick_way_;  // where the zip's kick keeps flying
    bool is_zip_flight_ = false;
    bool graph_fresh_ = false;  // the initial state still has to be activated
    std::uint32_t pose_ = 0;  // category of the pose playing
    int wall_hits_ = 0;       // 0x96DAC8
    std::optional<object_throw::Selection> prop_;  // prop_throw_layer
    object_throw::Lift lift_;
    JumpRun jump_;
    std::vector<ClipSignal> pose_signals_;  // of the pose's clip, this frame
    float state_age_ = 0.0f;                // time of the graph state, for a jump
    // What the machine's internal parameters 91..94, 119, 121 and 122 read
    // (0x49CFD0). Shared with the callback, so the brain can be moved.
    struct Air {
        float clip_time = 0.0f, clip_length = 0.0f;
        float vertical_speed = 0.0f, altitude = 0.0f, gravity = 1.0f;
    };
    std::shared_ptr<Air> air_;
};

// 0x71ED40 / 0x6C87E0: where a strafe order goes. nullopt when the drawn point
// is within 4 m of the actor, in which case it keeps its place.
[[nodiscard]] std::optional<Vec3> strafe_destination(const combat::MoveOrder& order, const Vec3& actor,
                                                     RetailRand& rand) noexcept;

}  // namespace openusm::world::ai

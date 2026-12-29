#pragma once

// The bosses' state graphs (PC resource type 55) and the idle states that pick
// their attacks. A boss does not draw a combo chain at random as a soldier
// does: his idle state returns a transition code, the graph's state turns the
// code into the next state, and that state names the chain.
//
// VERIFIED: a check returns a code to mashed_state vt+0x30 (0x6D34F0), which
// reads the parameter "to_state_always" of the current state or else the
// parameter in the table 0x96CEB0 + 4 * code ("exit_layer_*" in 0x96D0C0).
//
// Ported idles: SHOCKER 0xF6, RHINO 0xC8 and his charge layer 0xC1..0xC5,
// WOLVERINE 0x1CB with his ground states, CARNAGE 0x3B..0x3D, VENOM 0x1B2 /
// 0x1BD / 0x1C1, GREEN_GOBLIN 0x87..0x8A and 0x8C,
// SILVER_SABLE 0xDE and 0xEF (world/sable_plaza), CARNAGE's circles 0x38 (world/carnage_arena), ELECTRO 0x7C (suited) and 0x76,
// BEETLE 0x2A on foot, 0x2B and 0x2C in the air. The leaps are in world/boss_jump. `graph_supported` says whether a
// graph can run; the caller keeps its former behaviour for the others.

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "format/ai_state_graph.h"
#include "world/electro_posts.h"
#include "world/combat_rules.h"
#include "world/venom_roof.h"

namespace openusm::world::ai {

// Index into the parameter tables 0x96CEB0 / 0x96D0C0.
namespace code {
constexpr int kSuccess = 1, kFailure = 2, kInterrupt = 3, kJump = 6, kJump1 = 7, kJump2 = 8, kJump3 = 9, kMelee = 0xF, kMelee1 = 0x10,
              kMelee2 = 0x11, kMelee3 = 0x12, kMelee4 = 0x13, kMelee5 = 0x14, kMelee6 = 0x15, kMelee7 = 0x16, kMelee8 = 0x17, kMelee9 = 0x18, kMelee10 = 0x19,
              kMelee11 = 0x1A, kRanged = 0x1B, kRanged1 = 0x1C, kRanged2 = 0x1D, kRanged3 = 0x1E, kRanged4 = 0x1F, kRanged6 = 0x21, kChase = 0x2D, kChase1 = 0x2E, kChangedTarget = 0x2F,
              kLand = 0x31, kDodge = 0x32, kDodge2 = 0x33, kRecharge = 0x35, kRetaliate1 = 0x2B, kRetaliate2 = 0x2C, kFleeNear = 0x36, kFleeNear1 = 0x37, kFleeNear2 = 0x38, kWait = 0x3B, kFreeze = 0x3E, kTaunt = 0x3F, kTeleport = 0x2A, kFeed = 0x46, kAttach = 0x43,
              kInteraction = 0x4B;  // carries the state it goes to: "interaction" (0x6DFB5E)
}
// "to_state_on_melee_2" for 0x11; nullptr past the table.
[[nodiscard]] const char* transition_name(int code) noexcept;

struct GraphParam {
    std::uint32_t name = 0, bits = 0;
    std::string text;  // the serialized string of a type 3 parameter
};
struct GraphState {
    std::uint32_t name = 0, type = 0, flags = 0;
    std::vector<GraphParam> params;
    [[nodiscard]] const GraphParam* find(std::uint32_t hash) const noexcept;
    [[nodiscard]] float number(const char* param, float fallback) const noexcept;
    [[nodiscard]] int integer(const char* param, int fallback) const noexcept;  // the file marks these with type 1
    [[nodiscard]] std::uint32_t hash(const char* param) const noexcept;
};
struct BossGraph {
    std::uint32_t name = 0, initial = 0;
    std::vector<GraphState> states;
    [[nodiscard]] const GraphState* find(std::uint32_t hash) const noexcept;
};
[[nodiscard]] BossGraph read_boss_graph(const format::AiStateGraph& graph, std::uint32_t name);
[[nodiscard]] bool graph_supported(const BossGraph& graph) noexcept;

struct Next {
    enum class Kind { kNone, kState, kPrevious, kExitLayer } kind = Kind::kNone;
    std::uint32_t state = 0;
};
// 0x6D34F0. kNone: the state has no parameter for the code and stays.
[[nodiscard]] Next next_state(const GraphState& state, int code) noexcept;
// 0x6CE2F0: what a layer that ends answers the state that launched it: the
// value of its exit_layer_* parameter, below 0 the code itself, 0 failure,
// above 0 success.
[[nodiscard]] int exit_code(const GraphState& state, int code) noexcept;

// The states that wait for the mission script (0x18E, and 0x14A beside its
// layer). VERIFIED: activate 0x6CE4F0 registers every `to_<code>_on_signal`
// they have, for the 11 codes 0x96CBD0 names; check 0x6CE5D0 answers the first
// of them, in the order of the codes, whose signal was raised on the actor in
// this frame or the last. 0 = none: a signal that comes while he is in another
// state is lost.
[[nodiscard]] int signal_code(const GraphState& state, const std::vector<std::uint32_t>& raised) noexcept;

// What an idle state reads of the world.
struct BossSenses {
    using Vec3 = std::array<float, 3>;
    float dt = 0.0f;
    Vec3 self{}, forward{0, 0, 1};
    Vec3 velocity{};                // his own
    Vec3 target{}, target_velocity{}, target_forward{0, 0, 1};
    float target_ground = 0.0f;     // the floor under him
    bool target_alive = false, target_visible = true;
    bool target_reacting = false;   // his combat_inode +0x82: a reaction is pending
    bool target_climbing = false;   // hero loco mode 2 or 3
    bool target_swinging = false;   // hero loco mode 3 (the names of the modes: INFERENCE)
    bool target_airborne = false;   // physical_interface flag 0x80000
    bool target_running = false;    // on the ground in RUN (0x6F8660)
    bool target_attacks = false;    // starts a blow while he faces the boss
    std::int32_t target_attack_class = 0;  // move +0x28 of that blow (0x6E4653)
    unsigned target_blow = 0;       // which blow of his chain it is
    bool reacting = false;          // a reaction holds the boss himself
    std::uint32_t target_avoid = 0; // avoid category of that blow
    bool wall_ahead = false;        // something solid within 5 m of a charge
    float health_ratio = 1.0f;
    bool ridden = false;            // the hero sits on his back (0x6DF3B0)
    float state_time = 0.0f;
    float altitude = 0.0f;          // metres of air under his feet
    // S04, phase one (RHINO_PHASE1): the gas tank he is after, whether its
    // interaction would take him now, how that one ended, and what the script
    // wrote in his AI (in_the_cement, do_not_punch).
    std::optional<Vec3> tank;
    bool tank_in_reach = false, in_cement = false, do_not_punch = false;
    std::optional<bool> interaction_over;
    float car_distance = 1e9f;      // to the nearest car he could throw (0x6CAEE0)
    [[nodiscard]] float target_distance() const noexcept;
};

// going_to_patrol_node (0xD0), check 0x701740: whoever runs into Rhino on his
// way is bowled over. VERIFIED: the target's own place nearer than
// rhino_collide_radius (level), Rhino faster than 1 m/s and moving towards him,
// and a hero only while his locomotion runs (controller vfunc +0x20, the
// script's spiderman_is_running): the hero is thrown at collide_knockback_force
// m/s away from him and a third of that up, his machine plays
// Bulldozed_By_Rhino and he loses collide_knockback_damage.
[[nodiscard]] bool bowls_over(const BossSenses& in, float radius) noexcept;
struct Bowled {
    BossSenses::Vec3 velocity{};
    float damage = 0.0f;
};
[[nodiscard]] Bowled bowl_over(const BossSenses& in, float force, float damage) noexcept;

// What an idle or charge state does with the body this frame (0x6AE610 goto,
// 0x6A3590 stop, 0x6B4840 face).
struct BossOrder {
    std::optional<BossSenses::Vec3> go;
    float speed = 0.0f, arrival = 0.0f;
    bool stop = false, face_target = false;
    std::optional<BossSenses::Vec3> heading;  // a charge turns its own way
    bool fly = false;                         // `go` is a point of the air (flight_layer)
};

// 0x6DD5C0 / 0x6DD670: the shocker inode.
struct ShockerInode {
    float since_reaction = 1000.0f;                       // +0x1C
    float knockback_time = 0.0f, ranged_time = 0.0f;      // +0x24, +0x2C
    float knockback_delay = 0.0f, ranged_delay = 0.0f;    // +0x28, +0x30
    float knockback_distance = 0.0f, ranged_distance = 0.0f;  // +0x20, +0x34
    // His combat_inode (built by 0x6FE8E0) answers every blow himself, 0x71E980:
    // with `reject_all_attack` he rolls out of all of them, and a web move
    // (class 4..6) that finds him whole, or since he began an attack (+0x330,
    // cleared by the idle at 0x6DD803), makes him fire his own gauntlets to get
    // free: `self_shocked_damage` of his own hit points. PCPACK_DIRECTORY:
    // SHOCKER_S02 has 200 of them, 1 and 50; SHOCKER names neither parameter.
    bool rejects = false;       // +0x328
    float self_shock = 0.0f;    // +0x334
    bool exposed = false;       // +0x330
    struct Answer {
        std::uint32_t category = 0;  // the reaction he plays, 0 for none
        float damage = 0.0f;
    };
    // nullopt: he takes the blow as everybody does. Any answer absorbs it.
    [[nodiscard]] std::optional<Answer> answer(std::int32_t move_class, bool whole, bool reacts, combo::RetailRand& rand) noexcept;
    void init(float knock_delay, float ranged, float knock_distance, float ranged_reach) noexcept;
    void tick(const BossSenses& in) noexcept;
    // 0x6DD830 and 0x6DD9A0. `since_attack` is combat_inode +0x32C.
    [[nodiscard]] BossOrder order(const BossSenses& in) const noexcept;
    [[nodiscard]] std::optional<int> check(const BossSenses& in, float since_attack) noexcept;
};

// 0x9382A0, the attack rows of RHINO's idle (10 of them, count 0x93845C).
struct RhinoRow {
    int code;
    bool window;  // only while his window is open / closed
    float cooldown, prediction, min_distance, max_distance, min_predicted, max_predicted, min_angle, max_angle;
};
[[nodiscard]] const std::array<RhinoRow, 10>& rhino_rows() noexcept;

// The rhino inode and the globals 0x96DAC4..0x96DB14.
struct RhinoInode {
    // 0x938460: the west end of S04's square. He does not run past it (0x6E1E19)
    // and, with the script's is_phase_2, is put back on it (0x72DAC0). VERIFIED.
    static constexpr float kSquareWest = -1050.0f;
    float fight_time = 0.0f;     // 0x96DAE4, from select_target
    float clock = 0.0f;          // 0x96DAE0, runs in the idle past 0.4 s
    float opening = 5.0f;        // 0x938298, the next Opening attack
    float window_delay = 0.0f;   // 0x96DAD0
    float window_left = 0.0f;    // 0x96DAD4
    bool window = false;         // 0x96DAD8, RHINO_WINDOW_OPEN .. _CLOSE
    float charge_time = 0.0f;    // 0x96DAFC
    float car_wait = 0.0f;       // 0x96DAF4, seconds out of reach before he looks for a car
    BossSenses::Vec3 heading{};  // inode +0x30
    std::array<float, 0x4B> used{};  // 0x96D910, clock of the last use by code
    // 0x72DB00. Returns true when the window opened or closed this frame.
    bool tick(const BossSenses& in) noexcept;
    [[nodiscard]] BossOrder idle_order(const BossSenses& in) noexcept;      // 0x703480
    [[nodiscard]] std::optional<int> idle_check(const BossSenses& in, combo::RetailRand& rand) noexcept;  // 0x703750
    [[nodiscard]] BossOrder charge_idle_order(const BossSenses& in) const noexcept;  // 0x6E1400
    [[nodiscard]] std::optional<int> charge_idle_check(const BossSenses& in) const noexcept;  // 0x6E1610
    [[nodiscard]] std::optional<int> charge_face_check(const BossSenses& in) const noexcept;  // 0x6E10B0
    void charge_start(const BossSenses& in) noexcept;                       // 0x701D40
    [[nodiscard]] BossOrder charge_order(const BossSenses& in) noexcept;    // 0x701DE0
    [[nodiscard]] std::optional<int> charge_check(const BossSenses& in) const noexcept;  // 0x6E1BE0
    [[nodiscard]] std::optional<int> hit_wall_check(const BossSenses& in) const noexcept;  // 0x6E21E0
    // Phase one of S04: to the gas tank, and up to three pounds at the hero.
    int pounds = 0;              // 0x96DAF8
    [[nodiscard]] static BossOrder tank_order(const BossSenses& in) noexcept;               // 0x6DF900
    [[nodiscard]] static std::optional<int> tank_check(const BossSenses& in) noexcept;      // 0x6DFA90
    [[nodiscard]] static BossOrder punch_order(const BossSenses& in) noexcept;              // 0x6DFC60
    [[nodiscard]] std::optional<int> punch_check(const BossSenses& in) noexcept;            // 0x6DFEE0
    // What follows a ride (rhino_retaliate, state 0xD3): he runs where the
    // target is going to be and strikes twice.
    int dashes = 0;              // 0x96DB14
    [[nodiscard]] BossOrder retaliate_order(const BossSenses& in) noexcept;                 // 0x704220
    [[nodiscard]] std::optional<int> retaliate_check(const BossSenses& in) noexcept;        // 0x6E2C80
    // The hero on his back (piggy_back, state 0xD1). Its retaliate_1, the back
    // smash against a car, needs the state's +0x34 to be 2 and nothing in
    // 0x6E25B0..0x703480 writes other than 0, 1 and 3: retail never does it.
    struct Ride {
        int phase = 1, hits = 0;  // state +0x34, 0x96DB0C
        bool struck = false;      // 0x96DB08: from the first blow on he slams no more
        float since_hit = 0.0f;   // 0x96DB10
        // Frame 0x702E90. `category` is what he plays; returns the one to ask for, 0: none.
        [[nodiscard]] std::uint32_t step(bool hit, std::uint32_t category, float state_time, float dt) noexcept;
    } ride;
    float ride_health = 1.0f;     // to see the blows: his damage interface's +0x1F8 bit 12
    static constexpr float kSlamDamage = 10.0f;  // 0x938AF0
    [[nodiscard]] int ride_over(float health_ratio, bool gas_tank) const noexcept {         // 0x703417..0x703444
        return !gas_tank && health_ratio < 0.35f ? code::kRetaliate2 : code::kFailure;      // 0x938B00
    }
};

// The wolverine and wolverine_hit_and_run inodes, ground part.
// Carnage. His idles pick a row of the table 0x96E830 (built by 0x85A0E0):
// a timer that must have run, the transition code, and the target's distance,
// height and side now and where he is about to be.
struct CarnageRow {
    int timer, code;
    float distance[2], height[2], next_distance[2], next_height[2];
    float side[3], next_side[3];  // cosine min, max and the wanted side (0: any)
};
[[nodiscard]] const std::array<CarnageRow, 10>& carnage_rows() noexcept;
struct CarnageInode {
    std::array<float, 8> timers{100, 100, 100, 100, 100, 100, 100, 100};  // +0x20, 0x6E4132
    float side_wait = 0.0f, side = 1.0f;          // +0x40, +0x44: he circles, changing every 2 s
    std::array<float, 2> mark{1, 1};              // RETALIATION +0x24: health at the last one
    std::array<float, 2> trigger{1, 1};           // retaliate_N_trigger, +0x2C
    // His combat_inode's dodge (frame 0x71FDC0).
    float dodge_window = 0.0f;                    // +0x340 can_dodge_timer: 0 never, below 0 always
    std::array<float, 3> dodge_odds{0, 0, 0};     // +0x344: claw, tentacle, grab
    float dodge_roll = 0.0f;                      // +0x350
    float since_reaction = 0.0f;                  // +0x338
    float since_dodge = 0.0f;                     // +0x358
    bool dodge_seen = false;                      // +0x354 stamped within 0.1 s
    float dodge_seen_time = 1.0f;
    // His combat_inode's answer to a blow (0x72A120).
    float footing = 1.0f;                         // +0x33C, whole again 0.1 s after he stands up (0x6E4540)
    float since_floored = 1000.0f;                // +0x330
    float since_whole = 1000.0f;                  // +0x334
    bool reacting = false, target_attacks = false;
    float own_health = 1.0f, target_distance = 0.0f;
    [[nodiscard]] std::optional<std::uint32_t> dodges(std::uint32_t category, std::int32_t move_class, combo::RetailRand& rand) const noexcept;
    // The blow that makes him retaliate hurts him and nothing more (0x72A3FB).
    [[nodiscard]] bool shrugs_off(std::uint32_t category) const noexcept;
    [[nodiscard]] bool floored_by(std::uint32_t category, std::uint32_t reaction_category) noexcept;
    void tick(const BossSenses& in, combo::RetailRand& rand) noexcept;                    // 0x6E42C0, 0x6E4260
    void parameters(const GraphState& state, float health_ratio) noexcept;         // 0x6FF950
    void dodge_parameters(const GraphState& state) noexcept;                       // 0x705110, 0x7051C0
    [[nodiscard]] static BossSenses::Vec3 ahead(const BossSenses& in) noexcept;    // 0x704CF0
    // Where his web zip goes, 5 to 20 m from where it started and at most 1 m
    // up (0x705DA0, 0x6C52C0).
    [[nodiscard]] static BossSenses::Vec3 zip_aim(const BossSenses::Vec3& from, const BossSenses& in) noexcept;
    // Parameters 22 and 23 of the zip: he rises so much, by the square root of
    // the time, over what the straight way gives.
    struct ZipArc {
        float rise = 1.5f, time = 0.25f;  // at the hero: 0x938494, 0x938498
        // 0x4A46B0: the height gained from `from` to `to` seconds of one animation.
        [[nodiscard]] float gain(float from, float to) const noexcept;
    };
    // 0x704C70, across V12's laboratory.
    [[nodiscard]] static ZipArc zip_arc(float distance) noexcept;
    // 0x6C0063..0x6C00D3: the way his kick keeps flying, a unit vector to the
    // zip's point; none (speed 0) once he is past the point.
    [[nodiscard]] static std::optional<BossSenses::Vec3> kick_way(const BossSenses::Vec3& from, const BossSenses::Vec3& to,
                                                                 const BossSenses::Vec3& at) noexcept;
    [[nodiscard]] BossOrder idle_order(const BossSenses& in, bool circles) const noexcept;  // 0x720490 / 0x7204E0
    [[nodiscard]] std::optional<int> idle_check(const BossSenses& in, const GraphState& state,
                                                combo::RetailRand& rand) noexcept;         // 0x7202A0, 0x705480
};
// Venom in S01 and S08 (0x1B2) and in S11 (0x1BD). Not ported: feeding on the
// people of the street in S11 (0x72E920).
struct VenomInode {
    // 0x71B760: prediction_time 0.5, approach_distance 3.5, time_to_attack 0.5
    // and engage_timer 0 when the AI does not name them.
    float prediction = 0.5f, approach = 3.5f, attack_delay = 0.5f, attack_time = 0.5f;  // +0x40, +0x54, +0x34
    float engage_delay = 0.0f, engage_time = 0.0f;  // +0x58
    bool s01 = false, s08 = false;                  // parameters venom_s01 (type 1) and venom_s08
    bool air_attack = false;                        // +0x23: this jump ends in Air_Attack
    // +0x24, set by his combat_inode (0x728A12) when a third punch or kick
    // floors him: the idle answers it with Right_Claw at once (0x6FC055).
    bool retaliates = false;
    // 0x6FB640: Punch3 and Kick3 floor him in S01 (never in S08, 0x6FB160).
    // UNKNOWN: +0x30, the count of the string of blows, which has no reader.
    [[nodiscard]] bool floored_by(std::uint32_t category) const noexcept;
    // +0xB8, the entity of the parameter spark_trigger (S01's electric wire):
    // a blow that sends him neither to it nor from it by 0.7 m throws him
    // towards it (0x728A24).
    std::optional<BossSenses::Vec3> spark;
    [[nodiscard]] BossSenses::Vec3 falls_along(const BossSenses::Vec3& self, const BossSenses::Vec3& blow) const noexcept;
    // Feeding (0x71C040, asked by check_feed after every attack): his own
    // health at or under feed_below_percent, and never while the parameter
    // phase is 1. s01_begin (0x6FCDD0) feeds at once when phase is 2.
    // `can_feed`: the caller plays the feed; without it he never starts one.
    bool can_feed = false;
    float feed_below = 0.0f;
    int phase = 0;
    [[nodiscard]] bool wants_feed(float health_ratio) const noexcept {
        return can_feed && !(s01 && phase == 1) && health_ratio * 100.0f <= feed_below;
    }
    void tick(const BossSenses& in) noexcept;       // 0x71BB10
    // 0x71C7F0 and 0x71C990, the idle of S01 and S08.
    void s01_enter() noexcept;
    [[nodiscard]] BossOrder s01_order(const BossSenses& in) const noexcept;
    // 0x6FC000 without the two attacks, which need the chains: codes 9, 8 and 6.
    [[nodiscard]] std::optional<int> s01_check(const BossSenses& in) noexcept;
    [[nodiscard]] BossOrder idle_order(const BossSenses& in) const noexcept;            // 0x71E380
    // The chain to use, 0 while he only closes in (0x6FD9C0).
    [[nodiscard]] std::uint32_t idle_chain(const BossSenses& in) const noexcept;
    // S11. Every prop_throw_timeout he throws something at a hero 10 to 95 m
    // away (0x6FB38E). And he goes for Sable (parameter sable_entity) when he
    // has been engage_distance away from her for engage_timer (0x71BEDC,
    // 0x6FD965), until the hero comes within 10 m of him (0x71C27B).
    bool s11 = false, at_sable = false;             // at_sable: state 0x1C0 and its attack
    bool at_food = false;                           // layer venom_ped_feed: COMBAT_TARGET is a pedestrian (0x71D20E)
    float feed_left = 0.0f;                         // of the ten hit points of this Feed_Loop
    float engage_distance = 0.0f;                   // squared in +0x70
    float prop_delay = 15.0f, prop_wait = 15.0f;    // +0x3C
    std::optional<BossSenses::Vec3> sable;
    [[nodiscard]] bool wants_prop(const BossSenses& in) noexcept;
    [[nodiscard]] bool wants_sable(const BossSenses& in) const noexcept;
    // S13's roof (0x1C1); the helicopter, the platform and the leap are
    // world/venom_roof and need its senses.
    VenomRoof roof;
    int attacks = 0;                                                             // +0x2C
    [[nodiscard]] static int roof_phase(float health_ratio) noexcept;            // 0x71BF24
    [[nodiscard]] BossOrder roof_order(const BossSenses& in) const noexcept;     // 0x71D620, 0x6FB730
    [[nodiscard]] bool roof_grab(const BossSenses& in) const noexcept;           // 0x6FB6E0
};
// The Green Goblin's inode "gg" (0x70B870, ticked by 0x70B990) and the idles
// of his phases in S07.
//
// Both later idles begin by asking whether he can be hurt (actor flag 0x4000
// clear, 0x70C0C7 and 0x70C307) and then go to `vulnerable`. UNKNOWN: what
// sets and clears that flag on him. Every writer of the bit in USM.exe belongs
// to something else, and the invulnerable_timer_* parameters that his
// combat_inode writes (0x72B5F0) have no reader. `invulnerable` therefore
// stays true here and he takes damage as every other enemy does.
struct GoblinInode {
    bool invulnerable = true;
    int phase = 0;                                                // +0x1C
    float move_timer = 0.0f;                                      // +0x6C
    float melee_min = 0.0f, melee_max = 0.0f;                     // +0x70, +0x74
    float jump_frequency = 0.0f, jump_min = 0.0f, jump_max = 0.0f;  // +0x78..+0x80
    float fireball_min = 0.0f, fireball_max = 0.0f;               // +0x84, +0x88
    float crazy_chance = 0.0f, crazy_max = 0.0f;                  // +0x8C, +0x90
    float since_jump = 0.0f;                                      // now - +0x3C
    float since_taunt = 1000.0f;                                  // now - +0x58
    float since_target_hurt = 1000.0f;                            // now - his damage_inode +0x20
    float unseen = 0.0f;                                          // idle state +0x30
    int fireballs = 0, jump_step = 0, jump_threshold = 1;         // +0x48, +0x54, +0x5C
    float wait = 0.0f;                                            // phase 1 idles, +0x30

    void tick(const BossSenses& in) noexcept;
    void enter_phase(const GraphState& state, int which, combo::RetailRand& rand) noexcept;  // 0x70BB70
    void reset_jumps(combo::RetailRand& rand) noexcept;                                      // 0x6E92E0
    // 0x70BF40 and 0x70C460: faces him and walks at 2 m/s, or hardly at all in phase 3.
    [[nodiscard]] BossOrder idle_order(const BossSenses& in) const noexcept;
    [[nodiscard]] std::optional<int> phase2_check(const BossSenses& in, combo::RetailRand& rand) noexcept;  // 0x70C090
    [[nodiscard]] std::optional<int> phase3_check(const BossSenses& in, combo::RetailRand& rand) noexcept;  // 0x70C2D0
    [[nodiscard]] int pick_fireball() noexcept;                                                             // 0x70C5B0
private:
    [[nodiscard]] bool taunts(const BossSenses& in) const noexcept;  // 0x70BAA0
};
// Silver Sable's inode "sable" (init 0x7111D0, tick 0x724560) and combat_inode
// (blows 0x7115C0, tick 0x724C80) in S10, on the bridge. The parameters she reads are not in
// her pack, so the defaults of the code apply.
struct SableInode {
    using Vec3 = BossSenses::Vec3;
    float pause = 0.5f;            // 0x96DBD0: no decision for 0.1 s after one
    float stunned = 0.0f;          // 0x96DABC: 0.25 s after the hero is hurt
    float shot_wait = -1.0f;       // +0x24, shot_interval 5
    float shots_hold = -1.0f;      // +0x28, shot_count_duration 5
    int shots = 0;                 // +0x2C, at most shot_count_max 3
    float jump_wait = -1.0f;       // +0x30, jump_interval 5
    float since_blow = 1000.0f;    // +0x34
    float since_hit = 0.0f;        // +0x38
    std::uint32_t last_blow = 0;   // +0x3C
    float retaliates = 0.0f;       // +0x40, 5 s once asked
    float unseen = 0.0f;           // idle state +0x40
    int blows = 0;                 // combat_inode +0x330
    float blows_hold = 2.0f;       // +0x334
    int own_lane = 0, hero_lane = 0;  // 0x96DAC0, 0x96DAB8
    Vec3 origin{}, destination{};  // where S10 left her, +0x4C
    bool placed = false, on_lanes = false;  // on_lanes: she is on that bridge

    void tick(const BossSenses& in) noexcept;
    // 0x724E40
    [[nodiscard]] std::optional<int> idle_check(const BossSenses& in, combo::RetailRand& rand) noexcept;
    [[nodiscard]] std::optional<int> chase_check(const BossSenses& in) noexcept;   // 0x712AD0
    [[nodiscard]] std::optional<int> return_check(const BossSenses& in) noexcept;  // 0x6F3100
    // 0x7115C0, a blow of the hero. The one that makes attacked_count_counter she
    // stops (`countered`) and retaliates; from attacked_count_block on she gets
    // out of it, as she does of a grab (DodgeRight_Category, 0x7118F8) and of the
    // `first_blows` of a fight. Returns the category she avoids it with.
    [[nodiscard]] std::optional<std::uint32_t> blow(std::uint32_t category, std::uint32_t reaction_category, combo::RetailRand& rand) noexcept;
    // 0x711CF0, the one she answers: Block, but a roll when the hero strikes in a
    // jump (loco modes 6 and 7, set by the jump state at 0x469A5C and asked by
    // 0x449A20), or whatever he does in V09: `rolls`.
    [[nodiscard]] std::uint32_t counter_way(std::uint32_t category, combo::RetailRand& rand) const noexcept;
    // 0x711BA0, the others: she rolls or, half of the times, flips back. Its Block
    // and DodgeRight_Category need 0x96DB20 and 0x96DB21 clear, which no idle leaves.
    [[nodiscard]] static std::uint32_t avoid_way(std::uint32_t category, combo::RetailRand& rand) noexcept;
    bool target_jumps = false;
    bool rolls = false;      // 0x96DB21: V09's idle (0x7138B7) sets it, S10's clears it
    bool countered = false;  // the last blow was the one she answers
    int first_blows = 0;     // 0x96DB24: 2 for a new inode (0x711239), 0 once S10's idle starts
    // Inode +0x1C bit 1 (0x72511B), until her idle starts again: she retaliates,
    // and a blow hurts her and nothing more.
    bool answering = false;
    // attacked_count_max, _counter and _block: S10's idle sets them (0x711FC6),
    // V09 has those of her parameters.
    int count_max = 4, count_stop = 3, count_block = 3;
    bool filled = false;           // the last blow was the one that reached count_block (0x711777)
    // "TELEGRAPH MOVE" (0x724DCA): while she has taken attacked_count_block
    // blows the hero senses her answer, once every 1.5 s.
    static constexpr float kTelegraphSense = 1.0f, kTelegraphEvery = 1.5f;  // 0x724E02, 0x938984
    float telegraph_wait = 0.0f;                                           // +0x338
    [[nodiscard]] bool telegraphs(float dt) noexcept;

    // The four lanes of the bridge, by z (0x6EF260, 0x6EF450); between two of
    // them the last one holds.
    static void find_lane(float z, int& lane) noexcept;
    // 0x6EFB80: lanes connect at ten gaps along x (0x9384A4).
    [[nodiscard]] static Vec3 lane_change(const Vec3& from, int own, int hero) noexcept;

private:
    [[nodiscard]] static bool out_of_reach(const BossSenses& in) noexcept;  // 0x6F0420
    [[nodiscard]] int melee(float d, combo::RetailRand& rand) const noexcept;  // 0x6F1180
};
// Electro's inode "electro" (0x707DE0) in V08: suited (graph
// electro_protect_spidey) he keeps himself between Spider-Man and the hero;
// unsuited (ELECTRO_UNSUITED) he circles the hero in the air.
// Not ported, each for want of something the stage does not have: leaving the
// hero for Spider-Man (0x7090D0, 0x6E7650), the teleports between light poles
// (0x7099E0, 0x722140), draining the signs (0x7081F0) and the car thrown at
// him that takes his shield (0x708A00).
struct ElectroInode {
    using Vec3 = BossSenses::Vec3;
    bool suited = false;                                          // +0x20
    float think = 0.05f, think_left = 0.0f;                       // idle +0x64, +0x68
    float wait_min = 1.0f, wait_max = 2.0f, attack_wait = 0.0f;   // +0x6C, +0x70, +0x74
    float fly_min = 4.0f, fly_max = 6.0f;                         // +0x34, +0x38
    float near_distance = 10.0f, far_distance = 15.0f;            // +0x3C, +0x40
    float bolt_min = 4.0f, bolt_max = 25.0f;                      // +0x4C, +0x50
    float stream_min = 3.0f, stream_max = 60.0f;                  // +0x54, +0x58, the continuous bolt
    float stream_time = 5.0f;                                     // timer_continuous_bolt
    float shock = 0.0f;                                           // +0x94 attacker_damage
    float since_shock = 1000.0f;                                  // +0x98 counts down from 1
    float since_hurt = 1000.0f, since_answer = 1000.0f;           // now - +0x3C, now - +0x34
    int hurts = 0;                                                // +0x40, since his last answer
    float last_health = -1.0f;
    float since_target_hurt = 1000.0f, unseen = 0.0f;
    float sweep = 0.0f, sweep_way = 1.0f;                         // +0x9C, +0xA0
    std::optional<Vec3> ally;                                     // +0x44, Spider-Man
    // V08: he leaves the hero for Spider-Man while the hero keeps away from both.
    bool at_ally = false;                                         // COMBAT_TARGET is `ally` (0x70A3F0)
    bool charge = false;                                          // `ally` is somebody he can go for
    Vec3 hero{};                                                  // +0x48, who may not be his target now
    float to_ally = 0.0f, to_hero = 0.0f;                         // +0x24, +0x28: hero to Spider-Man, metres
    float calm = 0.0f, unhurt = 0.0f;                             // +0x2C since a thing was thrown at him, +0x30 since a blow
    float since_thrown = 1000.0f;                                 // ai_thrown_entity +0x40
    float teleport_min = 1000.0f, teleport_max = 0.0f;            // idle +0x5C, +0x60
    float post_distance = 0.0f;                                   // electro_light_pole +0x38
    std::vector<ElectroPost> posts;
    ElectroPosts way;
    // Without the suit he feeds on a sign when low, then attacks from post to post.
    std::vector<ElectroSign> signs;
    int sign = -1;                                                // electro_power_drainage +0x2C
    float drain_trigger = 0.0f;                                   // +0x88, hit points
    bool drained = false;                                         // state 0x6E +0x3C
    int teleports = 0;                                            // state 0x74 +0x44
    float near_post = 0.0f;                                       // state 0x70 +0x30
    [[nodiscard]] bool wants_sign() const noexcept;               // 0x7081F0
    [[nodiscard]] int nearest_sign(const Vec3& self) const noexcept;  // 0x722D40
    // 0x6E64E0: the hero is `near` to `far` metres from Spider-Man (0: no
    // bound; beyond `far` nothing else counts) and nobody troubles Electro.
    [[nodiscard]] bool left_alone(float near, float far, float blows, float throws) const noexcept;
    [[nodiscard]] bool leaves_hero(const BossSenses& in) const noexcept;    // 0x7090D0, 0x6E7650
    [[nodiscard]] bool returns_to_hero(const BossSenses& in) const noexcept;  // 0x70A560, 0x6E7E00

    // Stunned: from his first reaction (state 0x72, 0x70B4E1) until he has lain
    // in Reaction_Recover for `stun_limit` or has lost `stun_loss` (0x708260).
    // Without the suit nothing else can hurt him: every state of his graph puts
    // the shield back (0x7210B0: entity flag 0x4000, set_invulnerable's), and
    // only V08's hydrants (the mission script) or a car thrown at him (0x708A00,
    // not ported) take it away.
    bool stunned = false;                                         // +0x4C >= 0
    float stun_clock = 0.0f, stun_health = 0.0f;                  // +0x4C, +0x50
    float stun_time = 1.0f, stun_limit = 1.0f;                    // stun_state_timer_max -> +0x58
    float stun_extra = 2.0f, stun_loss = 10.0f;                   // +0x54, +0x5C
    float health = 0.0f, reaction_time = 0.0f;
    float footing = 0.5f;                                         // combat_inode +0x328 (0x9388F0)
    [[nodiscard]] bool shielded() const noexcept { return !suited && !stunned; }
    [[nodiscard]] bool spent() const noexcept { return stunned && stun_health - health > stun_loss; }
    // One frame of his reaction (0x72B3E0), or none. True: he is over it and
    // asks for the category Fly.
    bool reaction(bool reacting, std::uint32_t category, float state_time, float hit_points, float dt) noexcept;
    // 0x7085D0. The category is that of the move, `reaction` the victim's.
    [[nodiscard]] bool dodges(std::uint32_t reaction_category) const noexcept;  // with dodge_car
    [[nodiscard]] bool falls(std::uint32_t category, std::uint32_t reaction_category) noexcept;  // Big_Hit, 0x6E6690

    void tick(const BossSenses& in) noexcept;
    // 0x7080B0. The name is mine: 0 with all his health, 0.75 with none.
    [[nodiscard]] float caution(const BossSenses& in) const noexcept { return 0.75f * (1.0f - in.health_ratio); }
    [[nodiscard]] BossOrder order(const BossSenses& in) const noexcept;   // 0x72AF10, 0x72B1A0
    [[nodiscard]] std::optional<int> suited_check(const BossSenses& in, combo::RetailRand& rand) noexcept;    // 0x72B090, 0x7218E0
    [[nodiscard]] std::optional<int> unsuited_check(const BossSenses& in, combo::RetailRand& rand) noexcept;  // 0x721FB0, 0x7093E0
    // 0x70B280: without the suit, whoever strikes him takes `attacker_damage`,
    // once a second at most. 0 when nothing happens.
    [[nodiscard]] float shocks_attacker() noexcept;
};
// The Beetle in V10's pit (graphs beetle_v10_phase_3 and _6): he circles the
// hero, flies over him, stops, fires; hurt enough he sends his shockwave and
// makes passes with the blade (inode beetle_hit_and_run, layer 0x1F).
// Every point he flies to is held inside the room (0x714C90, 0x714DA0).

// What throw_event tells (0x700650): a thing in somebody's hands (0x485A89) or
// let fly (0x485F42).
struct ThrownThing {
    std::array<float, 3> at{}, velocity{};
    bool flies = false;
};

struct BeetleInode {
    using Vec3 = BossSenses::Vec3;
    static constexpr Vec3 kCenter{477.5f, -82.0f, -1388.0f};  // 0x9387D8, the pit; its floor is 19 m lower
    Vec3 point{}, front{0, 0, 1};       // go_behind +0x3C, +0x30: where he was and looked, a moment late
    float side = 1.0f, side_left = 0.0f;  // +0x4C, +0x48
    int charges = 0, charge_max = 1000000;  // beetle_hit_and_run +0x28, charge_count_max
    float run_time = 0.0f, run_limit = 0.0f;  // of the whole layer
    float turn_side = 1.0f, turn_wait = 1.0f;  // turn_back +0x30, +0x34
    Vec3 aim{};                         // charge +0x34
    bool struck = false;                // charge +0x30
    bool caged = false;                 // beetle_hit_and_run +0x2C, the state's `inside`: the passes stay in the cage

    // `point` held in the cage (0x714C90) or in the hall round it (0x714DA0);
    // `part` is how much of each half size may be used.
    [[nodiscard]] static Vec3 in_cage(const Vec3& point, const Vec3& part) noexcept;
    [[nodiscard]] static Vec3 in_hall(const Vec3& point, const Vec3& part) noexcept;
    void behind_start(const BossSenses& in) noexcept;                    // 0x6F5B10
    [[nodiscard]] BossOrder behind(const BossSenses& in) noexcept;       // 0x727740
    [[nodiscard]] BossOrder overhead(const BossSenses& in) const noexcept;  // 0x7167F0
    [[nodiscard]] std::optional<int> overhead_check(const BossSenses& in) const noexcept;  // 0x7279B0
    [[nodiscard]] static BossOrder to_center(const BossSenses& in, float height, float speed, float radius) noexcept;  // 0x7173E0
    [[nodiscard]] static BossOrder idle(const BossSenses& in) noexcept;  // 0x716340
    [[nodiscard]] BossOrder escape(const BossSenses& in) const noexcept;  // 0x718380
    void turn_start(combo::RetailRand& rand) noexcept;                   // 0x6F6B90
    [[nodiscard]] BossOrder turn_back(const BossSenses& in) const noexcept;  // 0x718610
    [[nodiscard]] BossOrder charge(const BossSenses& in) noexcept;       // 0x718800, 0x718910, 0x718B40
    [[nodiscard]] std::optional<int> charge_check(const BossSenses& in) const noexcept;  // 0x6F6E80

    // BEETLE_BOMBER: a ring of eight nodes round the pit (follow_path, 0x13)
    // and the bombs he drops on the way (beetle_bomber_attack, 0x12).
    // inode ai_thrown_entity (tick 0x71F6E0): +0x20 is 1 while it is held, 2 in
    // the air and 3 once it has passed within 3 m of him.
    int thrown_kind = 0;
    float thrown_age = 0.0f;                     // +0x40
    ThrownThing thrown{};
    bool at_thrown = false;                      // layer beetle_v10_shoot_thrown_entity: COMBAT_TARGET is the thing (0x700C80)
    void thrown_tick(const std::optional<ThrownThing>& now, const Vec3& self, float dt) noexcept;
    [[nodiscard]] bool dodges_thrown(const Vec3& self) const noexcept;  // 0x700870
    [[nodiscard]] float dodge_side(const Vec3& self) const noexcept;    // 0x700AB0

    int node = 0, way = 1, passed = 0;           // +0x34 (-1: across the middle), +0x38, +0x3C
    float height = 5.0f, height_left = 0.0f;     // 0x938DC8, 0x96F45C: over the hero
    bool bombs = false;
    float bomb_wait = 0.0f, bomb_can = 0.0f, bomb_must = 0.0f, bomb_mine = 0.0f, bomb_smoke = 0.0f;
    [[nodiscard]] static Vec3 path_node(int which) noexcept;             // 0x6F5730
    void path_start(const BossSenses& in) noexcept;                      // 0x7274C0
    [[nodiscard]] BossOrder path(const BossSenses& in, combo::RetailRand& rand) noexcept;  // 0x715D30
    [[nodiscard]] bool path_done(const BossSenses& in) noexcept;         // 0x72C290, 0x6F55E0
    void bombs_start(const GraphState& state, combo::RetailRand& rand) noexcept;
    void bomb_again(combo::RetailRand& rand) noexcept;
    [[nodiscard]] bool drops_mine(combo::RetailRand& rand) const noexcept;  // 0x6F53B0: else smoke

    // The corner component (0x716F70): four places over the pit's walls. The
    // best one is far from the hero and not behind the Beetle (0x717140).
    int corner = 0, best_corner = 0;             // +0x1C, +0x20
    float corner_time = 0.0f, corner_look = 0.0f;  // +0x54, 0x96DB2C
    [[nodiscard]] static Vec3 corner_point(int which) noexcept;
    void corner_tick(const BossSenses& in, combo::RetailRand& rand) noexcept;  // 0x717140
    void corner_start() noexcept;                                        // 0x7175D0
    [[nodiscard]] BossOrder to_corner(const BossSenses& in) noexcept;    // 0x717680
    [[nodiscard]] BossOrder keep_corner(const BossSenses& in) const noexcept;  // 0x6F6230
    [[nodiscard]] int corner_check(const BossSenses& in) const noexcept;  // 0x6F6330
    int sweeps = 0, sweep_max = 4;      // beetle_smart_sweep_attack +0x1C, +0x20
    // 0x6F66B0, the state `think` (0x25): first the programmed sweep, then the
    // hand's, again and again while the hero is 8 m away at least. Waits 0.3 s
    // at most for a hero in a reaction.
    [[nodiscard]] std::optional<int> sweep_check(const BossSenses& in) noexcept;

    // His combat_inode's answer to a blow (type 0x15, which his idles bring:
    // 0x726EF0, tick 0x726E90). dodge_car out of every grab, but for
    // grab2_by_venom from 15 m or less, which gets him.
    float footing = 1.0f;               // +0x32C, whole again in 12 s
    [[nodiscard]] static bool grabbed(std::uint32_t reaction_category, float distance) noexcept;
    [[nodiscard]] static bool dodges(std::uint32_t category, std::uint32_t reaction_category, float distance) noexcept;
    [[nodiscard]] bool falls(std::uint32_t category) noexcept;  // Big_Hit, 0x6F4C90
};
// 0x6B6CC0: from `a` at `x0` to `b` at `x1`, by the square root.
[[nodiscard]] float root_ramp(float x, float x0, float a, float x1, float b) noexcept;
// The Beetle's first phase in V10 (0x2A): one of the bands
// dist_range_1..5_min/max that hold the target's distance, at random, as
// ranged_1..5 (0x727270). Not ported: the test that the target has not fallen
// out of the arena (0x6F4FF0). His later phases fly.
[[nodiscard]] std::optional<int> beetle_idle_check(const BossSenses& in, const GraphState& state,
                                                   combo::RetailRand& rand) noexcept;

// A gradual heal (damage_interface 0x4C9010, stepped by 0x4C9220): the rate
// goes from `rate_start` to `rate_end` hit points a second as `amount` runs out.
struct GradualHeal {
    float amount = 0.0f, left = 0.0f, rate_start = 0.0f, rate_end = 0.0f;
    [[nodiscard]] bool active() const noexcept { return left > 0.0001f; }
    [[nodiscard]] float step(float dt) noexcept;  // the hit points of this frame
};
// V02's two pool tables (0x72F6D0: "DG_INT_A_POOL04" and "DG_INT_A_POOL08"), which
// the parameter find_pool_tables has him look for.
struct PoolTable {
    std::array<float, 3> at{};      // the origin of the entity
    float half_x = 0.0f, half_z = 0.0f;
    float top = 0.0f;               // the height of its cloth in the world
};
inline constexpr std::array<const char*, 2> kPoolTables{"DG_INT_A_POOL04", "DG_INT_A_POOL08"};

struct WolverineInode {
    float big_jump_wait = 0.0f;                        // rage idle +0x54
    float standoff_min = 2.5f, standoff_max = 5.0f;    // 0x719980, 0x719AB0
    float out_of_reach_min = 3.0f;                     // 0x719180
    float room_switch_ratio = 0.5f;                    // 0x7192B0, set by the mission script
    float out_of_reach = 0.0f;                         // +0x4C
    float too_close = 0.0f;                            // state +0x54
    float since_attack_seen = 1000.0f;                 // now - combat_inode +0x348, stamped once a blow (0x728020)
    std::uint32_t avoid_seen = 0;                      // +0x350, stamped with it
    unsigned blow_seen = 0;
    // +0x28 and +0x2C: 0 idle, 1 / 2 the telegraph, 3 an attack of his, 4 a
    // dodge (nothing reaches him), 5 healing. +0x24: 1 hit and run, 2 rage.
    int mode = 0, last_mode = 0, phase = 1;
    unsigned mode_state = 0;                           // the type of the state that set it
    void enter_mode(int to) noexcept;
    void swap_mode() noexcept;
    void state_starts(unsigned type, const GraphState& state) noexcept;
    bool healing = false;                              // inode "healing" +0x20
    bool target_behind_bar = false, in_bar = false;    // flags 0x800 (0x6F82D0) and 0x1000: two boxes of V02
    float opening = -1.0f;                             // +0x340: over 0 he is open, 1 s from a blow that lands
    float opened = 0.0f;                               // +0x344: renewed twice at most (0x6F88F0)
    std::uint32_t last_blow = 0;                       // +0x334
    float since_blow = 1000.0f;                        // +0x338
    float reject_time = -1.0f;                         // the telegraph's
    int avoids = 0;                                    // inode wolverine_hit_and_run +0x28
    bool reacting = false;
    // 0x727DE0: he has his guard up. In hit and run whenever he waits and no
    // blow has opened him; raging, only beyond 6 m; always while he heals.
    [[nodiscard]] bool guarded(bool target_alive, float target_distance) const noexcept;
    bool guard = false;                                // the same, this frame
    unsigned clears = 0;                               // +0x80
    bool room_switch = false;                          // flag 0x4000
    bool dodged = false;                               // flag 0x400: the last dodge was no Block
    bool interaction_started = false;                  // param "interaction_started"
    // The table on his way to the target (+0x64, where he would land +0x6C), the
    // one he stands on (+0x68) and whose turn it is to be looked at (+0x78).
    std::vector<PoolTable> tables;
    int table = -1, on_table = -1;
    std::size_t table_turn = 0;
    using Vec3 = std::array<float, 3>;
    Vec3 table_landing{};
    float table_min = 5.0f, table_max = 9.0f;           // jump_on_table_dist_min / _max (0x718CC0, 0x718DF0)
    void look_for_table(const Vec3& self, const Vec3& target, const Vec3& target_forward, bool target_alive) noexcept;  // 0x72C700
    [[nodiscard]] bool jumps_on_table(const Vec3& self, const Vec3& target, bool target_alive) const noexcept;          // 0x7197C0
    [[nodiscard]] int leaves_table(const Vec3& self, const Vec3& target, bool target_alive, bool clear) const noexcept;  // 0x72E7F0
    [[nodiscard]] Vec3 off_table(const Vec3& self, const Vec3& target) const noexcept;                                  // 0x72D4C0
    void tick(const BossSenses& in) noexcept;
    [[nodiscard]] BossOrder idle_order(const BossSenses& in) noexcept;   // 0x72EE70, 0x72E6D0
    [[nodiscard]] std::optional<int> idle_check(const BossSenses& in) noexcept;  // 0x7283E0
    [[nodiscard]] BossOrder rage_order(const BossSenses& in) const noexcept;             // 0x71B120
    [[nodiscard]] std::optional<int> rage_check(const BossSenses& in) noexcept;          // 0x71AE90
    [[nodiscard]] int pick_slash(const BossSenses& in) const noexcept;   // 0x6FA2D0
    [[nodiscard]] int clearing(const BossSenses& in, bool wall_behind) noexcept;  // 0x72D6D0
    [[nodiscard]] int post_dodge(const BossSenses& in) const noexcept;   // 0x71AB90
    void grapple() noexcept;                                             // 0x71B440
    // His combat_inode (0x72CC80, ticked by 0x72CBB0): the blows wear his
    // footing down and the one that takes the last of it throws him.
    float footing = 1.0f;                              // +0x33C, back to 1 in 8 s (0x938F3C)
    float since_thrown = 1000.0f;                      // +0x34C, while he can react
    void recover(float dt) noexcept;
    // He blocks Venom's three opening grabs, and everything with his guard up
    // or for 1.5 s after a throw (0x728070), but not what he has just seen
    // coming. Healing he cuts the tentacle instead (0x6F8970).
    [[nodiscard]] std::optional<std::uint32_t> blocks(std::uint32_t category, std::int32_t move_class) noexcept;
    // 0x72CFDB: a blow that landed opens him.
    void opens(std::uint32_t category, std::int32_t move_class) noexcept;
    [[nodiscard]] bool thrown_by(std::uint32_t category, std::int32_t move_class) noexcept;
};

}  // namespace openusm::world::ai

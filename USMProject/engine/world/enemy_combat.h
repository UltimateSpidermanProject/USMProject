#pragma once

// How retail AI melee enemies fight (thugs, cops, Venom S01).
//
// Pure decision logic recovered from USM.exe. Nothing here owns an entity,
// an animation or a scene: the caller samples positions / ALS state and feeds
// them in, and applies the returned decisions (goto, strafe, chain press).
//
// Driving loop of a melee thug (state graph `universal_soldier_melee`, read
// from the corpus; VERIFIED):
//   combat_idle (vtype 0x1AB) --success--> move_to_attack (0x111)
//   move_to_attack --success--> attack_target (0x10E, cpu_combat_state)
//   attack_target --always--> combat_idle
//   combat_idle --failure--> search ; move_to_attack --failure--> combat_idle
//
// Per frame, for one enemy:
//   tokens.tick(dt)                         (once per frame for the manager)
//   combat.tick(dt)                         recovery + punch-block timers
//   state:
//     COMBAT_IDLE   : idle.tick(...) -> movement order;
//                     idle_check_transition(...) -> success/failure
//     MOVE_TO_ATTACK: move_to_attack_check(...) -> order / success / failure
//     ATTACK_TARGET : chain.frame(...) presses the next move's input word
//                     into the cpu controller (the combo selector consumes
//                     it exactly like a pad press, see combo_system.h)
//
// Every rule carries VERIFIED (read from disassembly / corpus),
// INFERENCE or UNKNOWN. Retail addresses are provenance only.

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "format/ai_state_graph.h"
#include "world/combo_system.h"

namespace openusm::world::combat {

using Vec3 = std::array<float, 3>;  // x, y (up), z
using combo::RetailRand;

// ---------------------------------------------------------------------------
// Parameters (BASE_AI type-56 params, type 0 = float, type 1 = int).
// Defaults are the retail fallbacks passed to the param lookup (0x6CDF10 /
// 0x6CDCA0); VERIFIED per reader address.
// ---------------------------------------------------------------------------

struct EnemyCombatParams {
    // combat_inode / attack recovery (0x445640). VERIFIED default 0.
    float default_attack_recovery_time = 0.0f;
    // 0x4727A0: > 0 disables automatic chain selection. VERIFIED default 0.
    std::int32_t manual_attack_selection = 0;
    // universal_soldier_combat_idle_state activate 0x6FEC20. VERIFIED defaults.
    float min_engage_distance = 5.0f;
    float max_engage_distance = 10.0f;
    std::int32_t hold_position = 0;
    float upd_movement_timer = 1.0f / 3.0f;  // 0x938A70
    // universal_soldier inode init 0x6B3BA0. VERIFIED defaults.
    float desired_combat_radius = 5.0f;
    std::int32_t max_acquired_attack_tokens = 1;
    std::int32_t max_redeemed_attack_tokens = 1;
    float attack_token_release_time = 6.0f;
    // Thug combat inode init 0x467D10 (via 0x4458A0). Values are in 1/30 s
    // frames; the reader multiplies by 1/30 (0x87E6D8). VERIFIED defaults.
    float punch_to_block_timer = 0.0f;
    float punch_to_block_limit = 1.0f;
    float punch_blocking_timer = 0.0f;
    // generic_move_to_attack_state activate 0x448A00: used only if present,
    // else 4.0 (0x91F65C). VERIFIED.
    std::optional<float> move_to_attack_speed;
    // Venom combat idle (0x71C7F0). VERIFIED defaults 0.5 / 0.
    float time_to_attack = 0.5f;
    float engage_timer = 0.0f;
    // Read but not consumed by anything ported here (target selection).
    float target_selection_time = 0.0f;  // UNKNOWN default
};

// Reads the params of one parsed BASE_AI. Absent params keep the defaults.
[[nodiscard]] EnemyCombatParams read_enemy_params(const format::BaseAi& ai) noexcept;

// ---------------------------------------------------------------------------
// Hit points (damage_interface, un_mash 0x4D9E20). Mashed in the entity
// (type-4) resource: the int stream carries HIT_POINTS, MAX_HIT_POINTS,
// MAX_ARMOR, ARMOR; the in-place image keeps them as bounded floats at
// +0x1FC/+0x200/+0x204 and +0x20C/+0x210/+0x214. VERIFIED (corpus):
//   GANG_SKIN_BASE 15, GANG_FTB_BASE 19, GANG_SKIN_LT 30, gang_skin_boss 55,
//   GMU_COP_THIN 30, GMU_COP_FAT 30, venom_s01 150, VENOM (player) 200;
//   armor 0 / max armor 1000 for all of them.
// ---------------------------------------------------------------------------

struct EntityHitPoints {
    float hit_points = 0.0f;
    float max_hit_points = 0.0f;
    float armor = 0.0f;
    float max_armor = 0.0f;
};

// Locates the damage_interface block of one type-4 entity payload by the
// conjunction (in-place bounded floats with min 0, value == max, armor
// within [0, max armor], damage multiplier 1.0 at +0x1D4) AND (the same four
// numbers later in the int stream). Returns the first block that satisfies
// both. INFERENCE: the +0x1D4 multiplier reading; the locator is a scan, not
// a parse of the actor mash.
// `block_offset` receives the payload offset of that damage_interface.
[[nodiscard]] std::optional<EntityHitPoints> find_entity_hit_points(const std::uint8_t* data, std::size_t size,
                                                                     std::size_t* block_offset = nullptr) noexcept;

// SD_NUM_1..SD_NUM_8 of an entity (script_data_interface, 0x8C bytes: numbers at
// +0x0C..+0x28, read by 0x4BE42x..0x4BE686; loader 0x4BEEF0). Scripts tell
// people apart with SD_NUM_5: 16 / 18 / 19 / 27 are men and 17 / 21 / 24 / 25
// women. Found by the conjunction of the block (its empty table mark, then ten
// numbers) AND the same ten numbers again in the stream the loader reads,
// followed by its first string. nullopt without one, or when all are 0.
[[nodiscard]] std::optional<std::array<float, 8>> find_entity_script_numbers(const std::uint8_t* data, std::size_t size) noexcept;

// ---------------------------------------------------------------------------
// Combo chains (combo_system_chain). Corpus layout, VERIFIED:
//   +0x14 name hash, +0x18 finish mode, +0x20 move-index count,
//   +0x2C min attack dist, +0x30 max attack dist (move_to_attack),
//   +0x34/+0x38 3D distance window (selection), +0x3C weight, +0x40 recovery.
//   integers: low 16 bits = move index. telegraphs: 12 bytes {?, start, end}.
// ---------------------------------------------------------------------------

struct Telegraph {
    std::uint32_t field_0 = 0;  // UNKNOWN (0x5D in every corpus record seen)
    float start = 0.0f;         // seconds since the chain started
    float end = 0.0f;
};

struct ComboChain {
    std::uint32_t name_hash = 0;
    std::int32_t finish_mode = 0;  // 0 stop, 1 loop, other: none (0x471AB0)
    std::vector<std::uint16_t> moves;
    float min_attack_distance = 0.0f;
    float max_attack_distance = 0.0f;
    float select_min_distance = 0.0f;
    float select_max_distance = 0.0f;
    float weight = 0.0f;
    float recovery_time = 0.0f;
    std::vector<Telegraph> telegraphs;
};

[[nodiscard]] std::vector<ComboChain> decode_chains(const std::uint8_t* payload, std::size_t size,
                                                    const format::ComboSystem& combo);

// ---------------------------------------------------------------------------
// choose_chain (0x471700) + weighted pick (0x48ACD0). VERIFIED.
// ---------------------------------------------------------------------------

struct ChainChoiceInput {
    float dy = 0.0f;            // target.y - actor.y, SIGNED
    float horizontal = 0.0f;    // xz distance
    float distance = 0.0f;      // 3D distance
    bool has_als = true;        // ALS layer 0 present (vtable+0x14)
    std::uint32_t current_category = 0;  // ALS layer-0 category
    std::optional<float> predicted_distance;  // some bosses check the target at wind-up end
};

// Weight of one chain (0 if rejected). first move = moves[chain.moves[0]].
[[nodiscard]] float chain_weight(const ComboChain& chain, const combo::ComboTable& table,
                                 const ChainChoiceInput& in) noexcept;

// Returns the chosen chain index, or nullopt. One rand() draw iff total > 0.
[[nodiscard]] std::optional<std::size_t> choose_chain(const std::vector<ComboChain>& chains,
                                                      const combo::ComboTable& table,
                                                      const ChainChoiceInput& in,
                                                      RetailRand& rand);

// 0x48ACD0 alone: index of the first positive weight whose cumulative sum is
// >= rand()/32767 * total; nullopt if total <= 0.
[[nodiscard]] std::optional<std::size_t> weighted_pick(const std::vector<float>& weights,
                                                       RetailRand& rand);

// ---------------------------------------------------------------------------
// Thug combat inode timers (vtable 0x87BE38) and recovery (combat_inode).
// ---------------------------------------------------------------------------

struct EnemyCombat {
    // combat_inode
    float recovery = 0.0f;                   // +0x6C
    std::optional<std::size_t> chain;        // +0x74 (index into the chain list)
    bool chain_kind = false;                 // +0x7C == 1
    // thug punch-block sub-object (+0x328)
    float punch_counter = 0.0f;              // f0
    float blocking_time = 0.0f;              // f4
    float punch_increment = 0.0f;            // f8  = punch_to_block_timer / 30
    float punch_limit = 1.0f / 30.0f;        // fC  = punch_to_block_limit / 30
    float block_duration = 0.0f;             // f10 = punch_blocking_timer / 30

    void init(const EnemyCombatParams& p) noexcept;  // 0x467D10 (block part)

    // 0x484380 -> 0x484020. Recovery only counts down while no move plays
    // and none is pending (0x444F30). Clamped at 0. Block timers always.
    void tick(float dt, bool move_playing_or_pending) noexcept;

    // 0x467C30, from the incoming-move hook (vtable+0xDC 0x471960): an
    // incoming move of class 0 (results.field_24) while not blocking feeds the
    // counter; reaching the limit opens a blocking window.
    void on_incoming_move(std::int32_t incoming_move_class) noexcept;

    enum class Reaction { kDefault, kBlock };
    // vtable+0x128 0x467D40 after 0x4677F0: reaction type 2 ends blocking;
    // type 0 while blocking -> block reaction. Types are UNKNOWN by name.
    [[nodiscard]] Reaction on_reaction(std::int32_t reaction_type) noexcept;

    // 0x445640: recovery = chain recovery if > 0, else the param default.
    void set_recovery(const ComboChain* chain, const EnemyCombatParams& p) noexcept;
    void clear_chain() noexcept { chain.reset(); chain_kind = false; }  // 0x445630
};

// 0x4727A0: is there a chain to attack with? manual selection short-circuits
// true. Otherwise chooses one if none is set; on failure recovery = 0.5.
[[nodiscard]] bool ensure_chain(EnemyCombat& c, const EnemyCombatParams& p,
                                const std::vector<ComboChain>& chains, const combo::ComboTable& table,
                                const ChainChoiceInput& in, RetailRand& rand);

// ---------------------------------------------------------------------------
// Attack tokens (universal_soldier MCP, list 0x96BE64 or leader list).
// ---------------------------------------------------------------------------

using EnemyId = std::uint32_t;

struct AttackToken {
    EnemyId owner = 0;
    EnemyId target = 0;
    float key = 0.0f;     // owner->target distance squared
    float timer = 15.0f;  // created at 15 s (VERIFIED)
    bool redeemed = false;
};

class TokenManager {
public:
    // 0x6A2630. Already holding -> true. Counts the live tokens on `target`
    // (timer > 0) and the redeemed ones; refuses when redeemed >= the
    // caller's max_redeemed. Below max_acquired a token is created. At the
    // cap, the tokens are sorted by key (0x68E390); a newcomer whose
    // (sqrt(dist_sq) + 3)^2 beats the key at index max_acquired-1 displaces
    // every holder from that index on. VERIFIED; which tokens take part in
    // the sort (redeemed ones are skipped here) is INFERENCE.
    // Call refresh_key() first for every un-redeemed holder (0x695F70).
    bool acquire(EnemyId owner, EnemyId target, float own_dist_sq, std::int32_t max_acquired,
                 std::int32_t max_redeemed);
    void refresh_key(EnemyId owner, float dist_sq) noexcept;
    void redeem(EnemyId owner, float release_time) noexcept;  // 0x6A04B0
    void release(EnemyId owner) noexcept;                     // 0x69F4C0
    void tick(float dt) noexcept;                             // 0x6A02C0
    [[nodiscard]] bool holds(EnemyId owner) const noexcept;   // 0x68E3E0
    [[nodiscard]] const std::vector<AttackToken>& tokens() const noexcept { return tokens_; }

private:
    std::vector<AttackToken> tokens_;
};

// There is one list for everybody. USM.exe also gives a commander's followers a
// list of their own (0x6A29F0, soldiers of his team within 50 m, 0x68E400),
// but a commander needs a rush_attack or morale_boost state in his graph
// (0x6B3EE8) and none of the 1690 graphs in the PC packs has one, the *_cmdr
// graphs included. VERIFIED (corpus census).

// The eight places around a target (MCP 0x96BE68 +0x30), shared by every
// soldier. VERIFIED.
class SpacingSlots {
public:
    // 0x6AD100: `slot` (us_inode +0x6C) becomes the place nearest to the actor.
    // He owns it when it is free or he is nearer than the owner was when he
    // took it. A place he held before is not given back, as in retail.
    void update(EnemyId owner, int& slot, const Vec3& actor, const Vec3& target, float radius) noexcept;
    // The same function without a combat target.
    void leave(EnemyId owner, int& slot) noexcept;
    // The actor is gone: 0x6A03FF clears the places whose owner died.
    void forget(EnemyId owner) noexcept;
    [[nodiscard]] bool taken_by_other(int slot, EnemyId self) const noexcept;

private:
    struct Place {
        EnemyId owner = 0;  // 0 = free
        float key = 0.0f;   // squared distance of the owner when he took it
    };
    std::array<Place, 8> places_{};
};

// 0x6DDE50 with step 2: the nearer of the places two before and two after.
[[nodiscard]] int neighbour_slot(int slot, const Vec3& actor, const Vec3& target, float radius) noexcept;

// ---------------------------------------------------------------------------
// combat_idle (universal_soldier_combat_idle_state).
// ---------------------------------------------------------------------------

// 8 spacing slots around the target, unit directions (VERIFIED table).
[[nodiscard]] Vec3 combat_spacing_pos(int slot, const Vec3& center, float radius) noexcept;

struct MoveOrder {
    enum class Kind { kNone, kStop, kGoto, kStrafe } kind = Kind::kNone;
    Vec3 dest{};          // goto destination / strafe centre
    float speed = 0.0f;   // goto
    float arrival = 0.0f; // goto arrival radius
    float range_min = 0.0f, range_max = 0.0f;  // strafe radius window
    float angle = 0.0f;   // strafe angle (radians)
    bool voice_watk = false;  // "THUG_WATK" voice line
};

struct IdleInput {
    Vec3 actor{};
    Vec3 target{};
    bool target_reachable = true;  // target vtable+0x6C
    int spacing_slot = -1;         // us_inode +0x6C
    bool slot_taken = false;       // that place belongs to another soldier
    std::int32_t locomotion_state = 0;  // us_inode +0x44 (0x4B skips the strafe)
};

struct CombatIdle {
    float min_engage = 5.0f, max_engage = 10.0f;
    std::int32_t hold_position = 0;
    float upd_movement_timer = 1.0f / 3.0f;
    float movement_timer = 0.0f;  // +0x4C
    int slot = -1;                // +0x40

    void activate(const EnemyCombatParams& p) noexcept;  // 0x6FEC20
    // 0x729680. Returns the movement order for this frame (kNone if the timer
    // has not elapsed). Draws one rand() when it re-arms.
    MoveOrder tick(float dt, const IdleInput& in, float desired_combat_radius, RetailRand& rand) noexcept;
};

// combat_idle check_transition 0x448800 + should_attack 0x6FEDA0.
enum class Transition { kNone, kSuccess, kFailure };
struct IdleCheck {
    Transition result = Transition::kNone;
    bool voice_atkn = false;  // "THUG_ATKN"
};

// `has_target`, `target_invalid` (vtable+0x74), `target_reachable` (+0x6C).
// The token is acquired here; failing to acquire re-arms recovery to
// rand()/32767*2.
[[nodiscard]] IdleCheck idle_check_transition(EnemyId self, EnemyId target, bool has_target, bool target_invalid,
                                              bool target_reachable, float dist_sq_to_target,
                                              EnemyCombat& combat, const EnemyCombatParams& p,
                                              TokenManager& tokens, const std::vector<ComboChain>& chains,
                                              const combo::ComboTable& table, const ChainChoiceInput& in,
                                              RetailRand& rand);

// ---------------------------------------------------------------------------
// move_to_attack (generic_move_to_attack_state).
// ---------------------------------------------------------------------------

struct MoveToAttackStep {
    Transition result = Transition::kNone;
    MoveOrder order;
};

// 0x448A00 activate: the initial goto.
[[nodiscard]] MoveOrder move_to_attack_activate(const ComboChain& chain, const Vec3& target,
                                                const EnemyCombatParams& p) noexcept;

// 0x448C60. `timeout` is the state's +0x1C timer; `us_state` is +0x44 of the
// universal_soldier inode (2 allows the timeout failure). `actor_forward` is
// the actor matrix row +0x20; `flatten` mirrors loco_inode+0x58.
[[nodiscard]] MoveToAttackStep move_to_attack_check(const ComboChain* chain, bool has_target, bool holds_token,
                                                    const Vec3& actor, const Vec3& actor_forward,
                                                    const Vec3& target, float timeout, std::int32_t us_state,
                                                    bool flatten, const EnemyCombatParams& p) noexcept;

// 0x448B80 deactivate when not entering attack_target: recovery, clear, release.
void move_to_attack_abort(EnemyId self, EnemyCombat& combat, const std::vector<ComboChain>& chains,
                          const EnemyCombatParams& p, TokenManager& tokens) noexcept;

// ---------------------------------------------------------------------------
// attack_target: cpu controller chain stepper (0x476D80 / 0x476E70 / 0x471AB0).
// ---------------------------------------------------------------------------

struct ChainFrame {
    // combat (combo_system) side
    bool combat_has_next = false;          // a next move is queued
    bool combat_has_current = false;       // a move is playing
    bool combat_allows_continue = true;    // combat vtable+0xA0 (base: true)
    // ALS side
    bool als_attack_or_action_signal = false;  // 0x4F3800 ATTACK / ANIM_ACTION
    float anim_remaining = 1.0f;               // layer-0 anim vtable+0x50
    float time_to_signal = 0.0f;               // releases the latch when <= 0
    float now = 0.0f;
    float dt = 0.0f;
    bool hero_targeted = false;
};

struct ChainStepper {
    std::optional<std::size_t> chain;   // +0xF8
    std::size_t step = 0;               // +0xFC
    bool latch = false;                 // +0x104
    float start_time = 0.0f;            // +0x100
    std::uint32_t input_word = 0;       // controller +0xEC

    // 0x476D80: starts the chain and presses move 0.
    void set_chain(std::size_t index, const std::vector<ComboChain>& chains, const combo::ComboTable& table,
                   float now) noexcept;
    // 0x476E70. Returns telegraph windows that are active this frame (hero
    // combat vtable+0x5C is called for each).
    std::vector<std::size_t> frame(const std::vector<ComboChain>& chains, const combo::ComboTable& table,
                                   const ChainFrame& f) noexcept;
    void finish(const std::vector<ComboChain>& chains) noexcept;  // 0x471AB0
    // vtable+0x44 0x446A00: read-and-clear the input word.
    std::uint32_t take_input() noexcept { const auto w = input_word; input_word = 0; return w; }
    [[nodiscard]] bool active(const std::vector<ComboChain>& chains) const noexcept;

private:
    void press(const std::vector<ComboChain>& chains, const combo::ComboTable& table) noexcept;  // 0x471A10
};

// 0x467FF0: may `next` follow `cur` without waiting? (next has no links, or a
// link with category == cur.category and mode == 0).
[[nodiscard]] bool chain_link_immediate(const combo::ComboMove& cur, const combo::ComboMove& next) noexcept;

// Input word for a move: data_buttons_to_input(button_mask) | direction_mask.
[[nodiscard]] std::uint32_t move_input_word(const combo::ComboMove& move) noexcept;

}  // namespace openusm::world::combat

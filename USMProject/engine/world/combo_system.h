#pragma once

// Retail melee combo selection (BASE_AI combo_system), ported from the PC
// executable (USM.exe, image base 0x400000).
//
// Evidence labels: VERIFIED = read from the disassembly and,
// where the data is involved, reproduced on the retail BASE_AI corpus;
// INFERENCE = argued from names or usage, not read; UNKNOWN = not recovered and
// never defaulted here.
//
// The retail pipeline, PC_EXE:
//   1. The player controller (vtable 0x87D370) samples six combat buttons every
//      frame (0x4463F0 -> 0x456020): bit i of "triggered" is set when
//      game_button flag bit1 is set, bit i of "held" when flag bit0 is set AND
//      the button's hold time is >= 0.2 s (0x871BD4); flag bit5 suppresses both.
//   2. It keeps a ten-frame history of the hero's forward axis (actor matrix
//      row +0x20, 0x446450) and smooths it with fixed weights (0x446090).
//   3. combat_inode::frame_advance (0x484020) calls check_for_new_move
//      (vtable +0x9C, 0x467140) while the air-attack counter +0x68 is < 2.
//   4. check_for_new_move picks a target, builds the combo input word
//      (controller vtable +0x44, 0x445D00) and calls choose_move (vtable +0x3C,
//      0x476B60), which scores EVERY move (0x471BE0) and keeps the best.
//   5. The chosen move becomes the pending "next move" (+0x44). The state layer
//      starts it later with start_next_move (vtable +0xC8, 0x444F90).
//
// Nothing here plays animations, applies damage or reads packs. The caller
// supplies the per-frame context; the module returns which move is selected,
// which ALS category it plays and the data the move carries.

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/result.h"
#include "format/ai_state_graph.h"

namespace openusm::world::combo {

using Vec3 = std::array<float, 3>;  // x, y (up), z

// ---------------------------------------------------------------------------
// Decoded combo data (one combo_system_move = 0xC8 bytes, VERIFIED layout:
// results at +0x04 size 0x7C, requirements at +0x80 size 0x44).
// ---------------------------------------------------------------------------

// requirements link (0x14 bytes). VERIFIED consumer: 0x468110.
struct ComboLink {
    std::uint32_t category_hash = 0;  // +0x04: ALS layer-0 category the hero must be in
    std::int32_t mode = 0;            // +0x08: 0 = any time, 3 = timed window, other = never matches
    float window_min = 0.0f;          // +0x0C: seconds since the combat signal, inclusive
    float window_max = 0.0f;          // +0x10: seconds since the combat signal, inclusive
};

struct ComboMove {
    // ---- results (move+0x04) ----
    // VERIFIED: the ALS layer-0 category the move plays; 0x444F60 compares the
    // current category against it to decide whether the move is still playing.
    std::uint32_t category_hash = 0;           // +0x08 results.field_4
    std::uint32_t results_field_8 = 0;         // +0x0C VERIFIED (0x4677F0): victim reaction category ("Wounded_Right")
    std::uint32_t results_field_c = 0;         // +0x10 VERIFIED (0x467D40): victim avoid category ("Dodge")
    std::string results_string;                // results.field_10 mString: move script lookup (0x456FC0..0x456FEE)
    float results_field_20 = 0.0f;             // +0x24 amount (0x468AD0, 0x4567B0)
    // VERIFIED behaviours: 13 -> choose_move runs a probe and subtracts 1000
    // when it fails (0x476C39); 15 -> frame_advance drops the current move as
    // soon as such a move is pending (0x48414C). Other values UNKNOWN.
    std::int32_t move_class = 0;               // +0x28 results.field_24
    std::int32_t results_field_28 = 0;         // +0x2C incoming effect (0x471472), 1 excludes variety gain
    // VERIFIED consumer: combat_state 0x4476E0 switches on it (jump table
    // 0x447F98): 4/5/6 compute a homing destination, 4 keeps the attacker's
    // own height, 1 writes no ALS params. See world/combat_motion.h.
    std::int32_t results_field_2c = 0;         // +0x30 combat move kind
    // VERIFIED consumer 0x447CE1: horizontal stand-off from the target (m).
    float results_field_30 = 0.0f;             // +0x34
    // VERIFIED consumer 0x447CC2: vertical stand-off from the target (m).
    float results_field_34 = 0.0f;             // +0x38
    float results_field_3c = 0.0f;             // +0x40 UNKNOWN (retail ctor default 0.3)
    bool keep_target = false;                  // +0x6C VERIFIED: 0x4671D0 reuses the current target
    std::int32_t results_field_6c = 0;         // +0x70 UNKNOWN
    // VERIFIED consumers 0x447A01 (|horizontal distance - field_30| < field_78
    // sets combat_state+0x88) and 0x468C4C (compared with the target-drift
    // accumulator combat_state+0x80). Meaning beyond those tests UNKNOWN.
    float results_field_78 = 0.0f;             // +0x7C (retail ctor default 2.0)

    // ---- requirements (move+0x80) ----
    std::uint32_t direction_mask = 0;          // +0x88 trigger_info.field_4 (input-word bits 21..30, or exact)
    std::uint32_t button_mask = 0;             // +0x8C trigger_info.field_8 (DATA encoding, see data_buttons_to_input)
    std::int32_t target_type = 0;              // +0x94 target_info.field_4 (4, 5 special; else power level)
    std::int32_t target_size = 0;              // +0x98 target_info.field_8 (compared with character_size)
    float range_horizontal_min = 0.0f;         // +0xA0
    float range_horizontal_max = 0.0f;         // +0xA4
    float range_vertical_min = 0.0f;           // +0xA8 compared with |dy|
    float range_vertical_max = 0.0f;           // +0xAC
    std::vector<ComboLink> links;              // +0xB0 mVector
    std::int32_t min_combat_level = 0;         // +0xC4 VERIFIED: compared with the combat level (0x471C2D)
};

struct ComboTable {
    std::vector<ComboMove> moves;   // serialized order == retail move index
    std::size_t chain_count = 0;    // chains/weapons/hashes: decoded counts only, semantics UNKNOWN
    std::size_t weapon_count = 0;
    std::size_t hash_count = 0;
};

// Decodes the moves of a parsed BASE_AI combo_system. `payload` is the same
// bounded type-56 payload given to format::parse_base_ai.
[[nodiscard]] Result<ComboTable> decode_combo_table(const std::uint8_t* payload, std::size_t size,
                                                    const format::ComboSystem& combo);

// ---------------------------------------------------------------------------
// Input encoding.
// ---------------------------------------------------------------------------

// The six controller slots the player controller samples (0x4463F0 loops
// i = 0..5, the get_button jump table 0x467E10 maps them to input-device
// offsets +0x18, +0xE8, +0x80, +0xB4, +0x11C, +0x1B8). Role names are
// INFERENCE from which loco_allow_* parameter gates each bit in 0x445D00 and
// from the move names the data attaches to each bit.
enum class ComboButton : std::uint8_t {
    Jump = 0,     // gated by loco_allow_dodge; data 0x20 ("Combat_Jump", "Web_To_Pole")
    Grab = 1,     // gated by loco_allow_grab;  data 0x10 ("Grab1")
    Punch = 2,    // gated by loco_allow_punch; data 0x01 ("Punch1")
    Kick = 3,     // gated by loco_allow_punch (sic, retail); data 0x02 ("Kick1")
    Web = 4,      // tap gated by loco_allow_web_splat, hold by loco_allow_web_tie; data 0x04 / 0x100
    // VERIFIED: slots 5 and 12 share +0x1B8 (0x467EDA); type 15 tests
    // button 12 at 0x458B60. Control 0x65 (0x469433), axis 19 (0x605725).
    SuperJump = 5,  // data 0x08 (Venom "Loco_Combat_Jump")
};

// Input-word bit layout (VERIFIED from 0x445D00 / 0x446E50):
//   bits 0..5   triggered buttons (bit = 1 << ComboButton)
//   bits 16..21 held >= 0.2 s buttons (1 << (16 + ComboButton))
//   0x10000     also: web held AND jump triggered
//   0x20000     also: jump triggered AND combat_inode vtable+0x58 non-zero
//   0x40000     also: 0 < air_attack_count < 2 AND punch or kick triggered
//   0x200000    no stick direction (collides with held SuperJump, retail)
//   0x00800000/0x01800000, 0x02000000/0x06000000  lateral (mild/strong)
//   0x08000000/0x18000000                         away from facing (mild/strong)
//   0x20000000/0x60000000                         along facing (mild/strong)
inline constexpr std::uint32_t kDirectionNeutral = 0x00200000u;
inline constexpr std::uint32_t kDirectionAny = 0x7FA00000u;

// 0x446E50: maps a move's DATA button mask (+0x8C) to input-word bits.
[[nodiscard]] std::uint32_t data_buttons_to_input(std::uint32_t data_mask) noexcept;

struct ButtonSample {
    bool down = false;        // game_button flag bit0 (INFERENCE: "is down")
    bool triggered = false;   // game_button flag bit1 (INFERENCE: "pressed this frame")
    bool suppressed = false;  // game_button flag bit5: neither bit is reported
    float hold_time = 0.0f;   // game_button +0x1C, compared with 0.2 s
};

// Raw controller state, as produced by 0x4463F0 (pressed in +0x1C, held in +0x20).
struct ButtonWords {
    std::uint32_t triggered = 0;
    std::uint32_t held = 0;
};
[[nodiscard]] ButtonWords sample_buttons(const std::array<ButtonSample, 6>& buttons) noexcept;

// Ten-frame forward-axis history of the player controller. push() mirrors the
// shift in 0x446450 (newest first); smoothed() mirrors 0x446090: weights
// {.05,.05,.05,.05,.05,.35,.35,.05,.05,.05} newest-first, normalized when
// |sum|^2 > 0.01, else entry 3 is used. Starts zeroed (INFERENCE: bss).
class FacingHistory {
public:
    void push(const Vec3& forward) noexcept;
    [[nodiscard]] Vec3 smoothed() const noexcept;
    [[nodiscard]] const std::array<Vec3, 10>& entries() const noexcept { return entries_; }

private:
    std::array<Vec3, 10> entries_{};
};

// Retail parameter gates read in 0x445D00. loco_allow_web_tie has the retail
// default 1 when absent; the other five are read without a default (0x6CDCA0),
// so their absent-value behaviour is UNKNOWN and the caller must supply them.
struct LocoPermissions {
    bool allow_web_tie = true;
    bool allow_web_splat = true;
    bool allow_grab = true;
    bool allow_punch = true;
    bool allow_dodge = true;
};

struct InputFrame {
    ButtonWords buttons;
    Vec3 stick{};                 // controller axis 2 (player: input device +0x3EC). INFERENCE: world stick
    Vec3 smoothed_forward{};      // FacingHistory::smoothed()
    LocoPermissions permissions;
    bool combat_flag_58 = false;  // combat_inode vtable+0x58 (spidey: +0x338; base: 0). UNKNOWN meaning
    std::int32_t air_attack_count = 0;  // combat_inode +0x68
};

// 0x445D00: the combo input word fed to choose_move.
[[nodiscard]] std::uint32_t build_input_word(const InputFrame& frame) noexcept;

// 0x446810 (controller vtable+0x40): "is there combat input". NOTE retail
// differences from build_input_word: no loco gating, no direction bits, and
// axes 3/4 add 0x80000/0x100000 when their y < -1e-4 (axis meaning UNKNOWN).
[[nodiscard]] bool has_combat_input(const InputFrame& frame, float axis3_y, float axis4_y) noexcept;

// ---------------------------------------------------------------------------
// Scoring (all VERIFIED, addresses on the definitions).
// ---------------------------------------------------------------------------

inline constexpr int kRejected = -100;

struct TargetInfo {
    bool present = false;      // handle resolves (0x6016C0)
    bool has_ai = true;        // target vtable+0x48 non-null; false -> target score 0
    std::int32_t character_size = 1;  // param "character_size", retail default 1
    std::int32_t power_level = 0;     // param "power_level", retail default 0
    Vec3 position{};
};

[[nodiscard]] int trigger_score(const ComboMove& move, std::uint32_t input_word) noexcept;
[[nodiscard]] int target_score(const ComboMove& move, const TargetInfo& target,
                               bool has_alt_target) noexcept;
[[nodiscard]] bool links_allow(const ComboMove& move, std::uint32_t current_category,
                               float time_to_signal) noexcept;
[[nodiscard]] bool range_allows(const ComboMove& move, const Vec3& delta) noexcept;

// The time argument of choose_move (built in 0x467140 from the ALS inode's
// "known combat signal", set by get_eta_of_combat_signal 0x689C20 to
// level_time + eta of the ATTACK, else ANIM_ACTION, signal):
//   known_category == current_category ? known_time - level_time : -100.
[[nodiscard]] float time_to_signal(std::uint32_t current_category, std::uint32_t known_category,
                                   float known_time, float level_time) noexcept;

struct MoveContext {
    TargetInfo target;
    bool has_alt_target = false;
    Vec3 delta{};                       // target.position - actor, or the stick when no target
    std::uint32_t input_word = 0;
    std::uint32_t current_category = 0;
    float time_to_signal = -100.0f;
    std::int32_t combat_level = 0;      // spidey: (int)gv_combat_level; base combat_inode: 0
    bool buffer_melee = false;          // player only: a short press just before contact
};

// 0x471BE0: links, range and combat level gate (-100); then
// target_score(weight 10) + trigger_score(weight 5).
[[nodiscard]] int score_move(const ComboMove& move, const MoveContext& context) noexcept;

// msvcr71 rand() (imported, IAT 0x86F2E8). The retail seed state is shared
// with the whole game, so exact sequences cannot be reproduced; injectable.
class RetailRand {
public:
    explicit RetailRand(std::uint32_t seed = 1) noexcept : state_(seed) {}
    [[nodiscard]] int next() noexcept;

private:
    std::uint32_t state_;
};

struct ChooseResult {
    bool selected = false;
    std::size_t move_index = 0;
    int best_score = 0;
    std::vector<std::size_t> candidates;  // ties at best_score, in move order
    std::uint32_t target_id = 0;          // primary or alt target stored with the move
    bool class13_probe_used = false;      // a class-13 move reached the probe this pass
};

struct ChooseContext {
    MoveContext move;
    std::uint32_t target_id = 0;      // handle id of move.target (0 = none)
    std::uint32_t alt_target_id = 0;  // targeting vtable+0x64 handle
    // combat_inode vtable+0x8C/+0x98 probe for move_class 13 (spidey: a world
    // query storing +0xD0). The caller evaluates it; retail evaluates it once
    // per pass, only when a class-13 move reaches the comparison.
    bool class13_probe_passes = false;
};

// ---------------------------------------------------------------------------
// combat_inode move bookkeeping.
// ---------------------------------------------------------------------------

class ComboState {
public:
    // 0x476B60 choose_move.
    ChooseResult choose(const ComboTable& table, const ChooseContext& context, RetailRand& rand);

    struct FrameContext {
        InputFrame input;
        float axis3_y = 0.0f, axis4_y = 0.0f;
        std::uint32_t current_category = 0;
        std::uint32_t known_signal_category = 0;
        float known_signal_time = 0.0f;
        float level_time = 0.0f;
        bool controller_present = true;
        bool cpu_controller = false;            // true: input word comes from cpu_input_word (0x446A00)
        std::uint32_t cpu_input_word = 0;
        bool als_layer0_ready = true;           // ALS layer 0 vtable+0x14 (0x467165); UNKNOWN meaning
        bool flag_80 = false;                   // combat_inode +0x80; UNKNOWN meaning
        bool targeting_flag_6c = false;         // targeting vtable+0x6C
        bool actor_is_main_hero = true;         // world +0x230 == actor
        bool actor_flag_4c = true;              // actor vtable+0x4C (INFERENCE: is player)
        std::uint32_t targeting_target_id = 0;  // targeting vtable+0x38
        TargetInfo targeting_target;
        std::uint32_t alt_target_id = 0;        // targeting vtable+0x64
        TargetInfo alt_target;
        TargetInfo current_move_target;         // info for current_target_id()
        Vec3 actor_position{};
        std::int32_t combat_level = 0;
        bool class13_probe_passes = false;
    };

    // 0x484020 (combat part) + 0x467140 check_for_new_move. Returns the
    // selection when a new move became pending this frame.
    std::optional<ChooseResult> frame(const ComboTable& table, const FrameContext& context,
                                      RetailRand& rand);

    // 0x467373: after a successful player choose(), before start_next_move().
    // frame() already performs this step.
    void record_player_selection(const ComboTable& table) noexcept;

    // 0x444F90: pending -> current, bumps the global attack serial.
    void start_next_move() noexcept;
    void clear_next_move() noexcept;     // 0x454490
    // The row a probe asks for by its index, with no input weighed.
    void set_next_move(std::size_t index, std::uint32_t target) noexcept { next_ = index; next_target_ = target; }
    // The caller's handle for the current target changed; the target did not.
    void rename_current_target(std::uint32_t id) noexcept { current_target_ = id; }
    // 0x454430; the variety reset is gated by actor vtable+0x4C and no pending move.
    void clear_current_move(bool actor_flag_4c = true) noexcept;

    void left_air() noexcept { air_attack_count_ = 0; }          // 0x43FC90
    void count_air_attack() noexcept { ++air_attack_count_; }    // 0x43FC80 (caller UNKNOWN)
    [[nodiscard]] std::int32_t air_attack_count() const noexcept { return air_attack_count_; }

    [[nodiscard]] std::optional<std::size_t> current_move() const noexcept { return current_; }
    [[nodiscard]] std::optional<std::size_t> next_move() const noexcept { return next_; }
    [[nodiscard]] std::uint32_t current_target_id() const noexcept { return current_target_; }
    [[nodiscard]] std::uint32_t next_target_id() const noexcept { return next_target_; }
    [[nodiscard]] float variety() const noexcept { return variety_; }  // +0x54
    [[nodiscard]] std::uint32_t attack_serial() const noexcept { return attack_serial_; }
    void set_selection_locked(bool locked) noexcept { locked_ = locked; }  // +0xB4, writer UNKNOWN
    // Whether the current move's category is still the ALS category (0x444F60).
    [[nodiscard]] bool current_move_playing(const ComboTable& table,
                                            std::uint32_t current_category) const noexcept;
    [[nodiscard]] bool class15_dropped_current() const noexcept { return class15_drop_; }

private:
    std::optional<std::size_t> current_;
    std::optional<std::size_t> next_;
    std::uint32_t current_target_ = 0;  // +0x1C
    std::uint32_t next_target_ = 0;     // +0x20
    std::int32_t air_attack_count_ = 0; // +0x68
    float variety_ = 0.0f;              // +0x54
    bool locked_ = false;               // +0xB4
    bool class15_drop_ = false;
    std::uint32_t attack_serial_ = 0;   // +0x48 from global 0x958024
};

}  // namespace openusm::world::combo

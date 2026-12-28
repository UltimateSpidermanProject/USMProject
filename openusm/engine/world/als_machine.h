#pragma once

// ALS (animation logic system): the PC ".ALS" resource and the retail state
// machine that picks which animation an actor plays.
//
// FORMAT -- VERIFIED, PCPACK_DIRECTORY + structural walk.
//   Resource: generic directory rows with key_type 3 (".ALS", "als_file").
//   The payload is a mashed als::animation_logic_system_shared image, unmashed
//   in place by PC 0x4ABAF0 through mash_info_struct::read_from_buffer
//   (0x4208F0). A pointer field is only a presence token: a non-zero value
//   means "the object follows in the stream". Virtual objects carry a class id
//   in their first word (PC 0x41F820 maps it to a vtable through the table at
//   0x957040, filled by 0x432B60). parse_als() replays that unmash order and
//   requires the cursor to end exactly on the payload size. Population:
//   618 packs, 245 ALS rows, 245 walk to the exact end (98 without and 147
//   with a meta-anim table); 340 machines, all with categories sorted
//   unsigned, as PC 0x4935B0's binary search requires.
//
// RUNTIME -- each function below cites the retail routine it reproduces. Tags:
//   VERIFIED  the control flow was read from the disassembly of USM.exe.
//   INFERENCE a reading of a callee that was not followed to the bottom.
//   UNKNOWN   not ported; exposed as data or as a caller-supplied input.
//
// What is NOT ported here (do not approximate around it):
//   * the animation controller (PC 0x49B9A0 / 0x49BA90 -> 0x4A6220): the
//     machine reports WHAT to play and WHEN a clip (re)starts. Its clip list
//     and weights are ClipStack in als_mocomp.h, the mocomps are there too.
//   * internal parameters 91..129 other than 104. They read actor/physics
//     state (PC 0x49CFD0 switch at 0x49DEBC); the caller supplies them.
//   * layer transition rules (layer_transition_rule, PC 0x49FF50 / 0x4A7180)
//     and post-action rules (PC 0x4A6CC0): parsed and exposed. No shipped ALS
//     has one (PCPACK_DIRECTORY: 245 ALS rows with 25 layers and 36 layer
//     states carry 0 layer rules and 0 post-action sets), so the post_request
//     and on_layer_trans stages that run them (PC 0x49F1A0, 0x49F220) have
//     nothing to do. post_logic 0x49CC90 is enters_biped_physics
//     (als_mocomp.h).
//   * rand(): rule_action::get_dest (PC 0x499730) draws msvcrt rand(); the
//     caller supplies the 0..32767 draw.

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "core/result.h"

namespace openusm::world::als {

// ---------------------------------------------------------------------------
// Format
// ---------------------------------------------------------------------------

inline constexpr std::uint32_t kAlsKeyType = 3;

// PC class ids, VERIFIED by the registration writes in 0x432B60 and each
// vtable's get_mash_sizeof slot.
enum ClassId : std::uint32_t {
    kLayerStateMachineShared = 0x1E3,  // vtbl 0x87E3A4, 0x48 bytes
    kStateMachineShared = 0x1E4,       // vtbl 0x87B8F8, 0x40
    kBaseLayerScriptedState = 0x212,   // vtbl 0x87E214, 0x58
    kScriptedCategory = 0x213,         // vtbl 0x87E250, 0x7C
    kScriptedState = 0x214,            // vtbl 0x87E1D8, 0x54
    kScriptedTransGroup = 0x215,       // vtbl 0x87E1B8, 0x40
};

// filter_data (0xC): passes when min <= get_param(id) <= max (PC 0x49FEE0).
struct Filter {
    std::uint32_t param_id = 0;
    float min = 0.0f;
    float max = 0.0f;
};

struct DestWeight {
    std::uint32_t state = 0;
    float weight = 0.0f;
};

// basic_rule_data::rule_action (0xC). action: 0 TRANSITION, 1
// TRANSITION_CATEGORY, 2 stop, 3 fall through, 4 no fall through (0x4997D0).
struct RuleAction {
    std::uint32_t action = 0;
    std::uint32_t dest = 0;
    bool has_destinations = false;
    std::vector<DestWeight> destinations;
};

// alter_conditions (0xC). In the category force table (PC 0x499880) a
// non-zero first byte matches the current STATE id, zero matches its CATEGORY.
struct AlterCondition {
    std::uint32_t word0 = 0;  // raw; only the low byte is read
    std::uint32_t match = 0;
    std::uint32_t dest = 0;
};

struct PostKillRule {
    std::uint32_t word0 = 0, word4 = 0;
};

struct PostLayerAlter {
    std::uint32_t word0 = 0;
    std::vector<AlterCondition> conditions;
    std::uint32_t hash = 0;
};

struct PostActionRuleSet {
    std::vector<PostKillRule> kills;
    std::vector<PostLayerAlter> alters;
};

// implicit (0x24), explicit (0x28, +signal) and incoming (0x2C, +source)
// rules share basic_rule_data.
struct Rule {
    std::vector<Filter> filters;
    RuleAction action;
    std::optional<PostActionRuleSet> post;
    std::uint32_t signal = 0;            // explicit: requested hash to match
    std::uint32_t source = 0;            // incoming: 0 = any current state
    std::uint8_t source_is_category = 0; // incoming: +0x28 byte (0x4A0000)
};

// layer_transition_rule (0x18). Parsed, not executed (UNKNOWN).
struct LayerRule {
    std::uint32_t word0 = 0, word4 = 0;
    RuleAction action;
    std::uint32_t word14 = 0;
};

// ai::param (0xC) of a param_block; tails per PC 0x6CC070.
struct Param {
    std::uint32_t name = 0;
    std::uint32_t type = 0;
    std::uint32_t value_bits = 0;
    std::vector<std::uint8_t> tail;  // types 3/4/5: 0x20/0xC/0x8 bytes
};

struct State {
    std::size_t offset = 0;  // payload-relative
    std::uint32_t class_id = 0;
    std::uint32_t id = 0;
    std::uint32_t category = 0;
    std::uint16_t flags = 0;  // bit0 non-interruptable, bit1 locks other
                              // machines, bit3 no category fall-through,
                              // bit10 explicit re-entry (0x49F66A)
    std::optional<std::vector<Param>> params;
    std::uint32_t anim = 0;  // nal anim name hash (vtbl+0x34)
    std::vector<std::int32_t> trans_groups;
    std::vector<Rule> implicit_rules, explicit_rules;
    std::optional<std::vector<LayerRule>> layer_rules;
    std::uint32_t base_layer_field_54 = 0;  // 0x212 only; mocomp class id
};

struct Category {
    std::size_t offset = 0;
    std::uint32_t id = 0;
    std::uint16_t flags = 0;  // bit1: forced category (PC 0x4A6C26)
    std::optional<std::vector<Param>> params;
    std::uint32_t default_state = 0;  // +0x10, used by explicit when inactive
    std::uint32_t force_default = 0;  // force_transitions +0x14
    std::vector<AlterCondition> force_conditions;
    std::vector<std::int32_t> trans_groups;
    std::vector<Rule> implicit_rules, explicit_rules, incoming_rules;
    std::optional<std::vector<LayerRule>> layer_rules;
};

struct TransGroup {
    std::size_t offset = 0;
    std::vector<std::int32_t> trans_groups;
    std::vector<Rule> implicit_rules, explicit_rules;
    std::optional<std::vector<LayerRule>> layer_rules;
};

struct StateMachineData {
    std::size_t offset = 0;
    std::vector<State> states;          // serialized order (find_state is linear)
    std::vector<Category> categories;   // sorted by id (binary search)
    std::vector<TransGroup> trans_groups;
    // layer_state_machine_shared only.
    std::int32_t layer_field_40 = 0;
    std::int32_t layer_id = 0;  // +0x44, get_layer_id
};

// als_meta_anim_base family (0x28 base). Classes seen: 0x95 interact (0x30),
// 0x96 strength test (0x38), 0x1E5 (0x60), 0x1E6 (0x48), 0x1E7 base (0x30),
// 0x1E8 swing (0x70) and 0x1E9 linear blend (0x40); the last two carry a
// vector of 0x10-byte items.
struct MetaAnim {
    std::size_t offset = 0;
    std::uint32_t class_id = 0;
    std::uint32_t name_hash = 0;
    std::string name;  // fixed string at +0xC
    std::vector<std::uint8_t> extra;  // bytes after the 0x28 base, verbatim
    std::vector<std::array<std::uint32_t, 4>> items;
};

struct AlsResource {
    std::size_t payload_size = 0;
    std::vector<StateMachineData> layers;
    std::optional<StateMachineData> base;
    bool has_meta_table = false;
    std::vector<MetaAnim> meta_anims;
};

// Input: one PC key_type-3 payload with its exact directory size. The mash
// cursor base is the payload start (every PC row walks to the exact end with
// this base). Fails on an unknown class id, an out-of-bounds read or a
// cursor that does not land on `size`. Reader limit, not a format fact:
// 1,000,000 elements per vector.
[[nodiscard]] Result<AlsResource> parse_als(const std::uint8_t* data,
                                            std::size_t size) noexcept;

// ---------------------------------------------------------------------------
// Runtime
// ---------------------------------------------------------------------------

// External parameter ids are < 91 (PC 0x49FB2E); 91.. are internal.
inline constexpr std::uint32_t kFirstInternalParam = 91;
// Internal 104: frames left in the playing clip (PC 0x49DDF5), VERIFIED
// formula (1 - progress) * duration * 30.
inline constexpr std::uint32_t kParamClipFramesLeft = 104;

class AnimationLogicSystem;

// als::request_data, 0x14 bytes (PC 0x4ADF40 copies it).
struct RequestData {
    bool occurred = false;     // +0 did_transition_occur
    bool stop = false;         // +1
    bool to_category = false;  // +2 destination is a category
    bool fall_through = false; // +3 let the category try
    bool flag4 = false;        // +4
    std::uint32_t dest = 0;    // +8
};

// What the machine asks the animation player to do. `started` is set on the
// frame a clip (re)starts, by PC 0x4A6400's rule.
struct ClipRequest {
    bool valid = false;
    bool started = false;
    std::uint32_t anim = 0;     // state nal anim hash
    std::uint16_t flags = 0;    // state flags passed to the controller
    float start_time = 0.0f;    // base: anim_start_frame / 30 (PC 0x4A6506)
    float time = 0.0f;          // clip clock kept by AnimationLogicSystem
    // Controller playback speed: the clock advances by dt * speed. Set by the
    // mocomp's set_anim_playback_speed (vt+0x40, 0x4A0FC0); 1 by default.
    float playback_speed = 1.0f;
};

// One als::state_machine (base or layer). Offsets are retail.
class StateMachine {
public:
    StateMachine(const StateMachineData* data, int index) noexcept;

    // --- game-facing virtuals (vtable 0x8813D8) ---
    void set_desired_param(std::uint32_t id, float value);        // +0x08 0x4A6A60: append, last write wins
    void request_category_transition(std::uint32_t category);    // +0x10 0x4934B0
    void force_als_state(std::uint32_t state);                    // +0x24 0x493520
    void request_deactivate();                                    // +0x28 0x493540
    [[nodiscard]] bool is_interruptable() const;                  // +0x14 0x4934D0
    [[nodiscard]] bool did_transition_succeed() const { return trans_succeed_; }
    [[nodiscard]] bool is_request_satisfied() const { return !request_not_satisfied_; }
    [[nodiscard]] bool is_active() const { return active_; }

    const State* find_state(std::uint32_t id) const;        // 0x4994C0
    const Category* find_category(std::uint32_t id) const;  // 0x499520 / 0x4935B0
    const State* current_state() const { return curr_state_; }
    const State* previous_state() const { return prev_state_; }
    std::uint32_t previous_category() const { return prev_category_; }
    const RequestData& request_data() const { return req_; }
    const StateMachineData* data() const { return data_; }
    int index() const { return index_; }  // -1 base, else layer ordinal
    const ClipRequest& clip() const { return clip_; }
    void set_playback_speed(float speed) { clip_.playback_speed = speed; }

    float get_param(AnimationLogicSystem& als, std::uint32_t id);  // 0x49FB00
    // get_optional_pb_int (0x4A6860): type-1 param of the current state, else
    // of the current category.
    std::int32_t get_optional_pb_int(std::uint32_t name, std::int32_t fallback,
                                     bool* found = nullptr) const;
    // The float twin (type-0 param, same state-then-category order), as the
    // mocomps read "turn_rate" / "movement_speed" (get_optional_pb_float).
    [[nodiscard]] std::optional<float> get_optional_pb_float(std::uint32_t name) const;
    // 0x493660, the presence test the mocomps make before get_param: an
    // external param (< 91) set in the desired list (while interruptable)
    // or latched in the pending list.
    [[nodiscard]] bool has_external_param(std::uint32_t id, float& out) const {
        return find_external_param(id, out);
    }

    // pending (latched) external parameters, in list order.
    const std::vector<std::pair<std::uint32_t, float>>& pending() const { return pending_; }

private:
    friend class AnimationLogicSystem;
    void set_active(AnimationLogicSystem& als, std::uint32_t state);  // 0x49F9B0
    void change_state(const State* s);                                // 0x493850
    void clear_pending();
    void process_requests(AnimationLogicSystem& als);                  // 0x4A6BA0
    void do_implicit_trans(AnimationLogicSystem& als);                 // 0x49CD30
    void do_explicit_trans(AnimationLogicSystem& als);                 // 0x49F5A0
    void do_force_state_trans();                                       // 0x49F910
    void do_cat_force_trans();                                         // 0x49F850
    void update_pending_params(AnimationLogicSystem& als);             // 0x49FA70
    bool find_external_param(std::uint32_t id, float& out) const;      // 0x493660

    const StateMachineData* data_ = nullptr;
    int index_ = -1;
    // +0x08 request block
    bool req_deactivate_ = false, req_pending_ = false, req_force_state_ = false;
    std::uint32_t req_hash_ = 0;
    std::vector<std::pair<std::uint32_t, float>> desired_;  // +0x10 list
    // +0x14 status block
    bool trans_succeed_ = false, request_not_satisfied_ = false;
    bool curr_interruptable_ = false, active_ = false;
    std::uint32_t prev_category_ = 0;  // +0x18
    RequestData req_;                  // +0x1C
    const State* curr_state_ = nullptr;  // +0x30
    std::vector<std::pair<std::uint32_t, float>> pending_;  // +0x34
    const State* prev_state_ = nullptr;  // +0x3C
    std::array<std::pair<std::uint32_t, float>, 15> cache_{};  // +0x40
    int cache_count_ = 0;
    ClipRequest clip_;
};

class AnimationLogicSystem {
public:
    // `resource` must outlive the system. Layer machines follow the base.
    explicit AnimationLogicSystem(const AlsResource* resource);

    StateMachine& base() { return base_; }
    StateMachine& layer(std::size_t i) { return layers_[i]; }
    std::size_t layer_count() const { return layers_.size(); }
    // get_als_layer by layer_types (PC 0x49F300 role); nullptr if absent.
    StateMachine* layer_by_id(std::int32_t layer_id);

    // Caller inputs for what is not ported. Each may be empty.
    std::function<std::optional<float>(std::uint32_t id)> internal_param;
    std::function<std::optional<float>(std::uint32_t anim)> clip_duration;  // seconds
    std::function<int()> rand;  // msvcrt rand(), 0..32767; empty -> 0

    // set_active on the base machine (PC 0x49F9B0).
    void set_active(std::uint32_t state) { base_.set_active(*this, state); }
    void set_layer_active(std::size_t i, std::uint32_t state) { layers_[i].set_active(*this, state); }

    // One pre-controller pass in the retail order (PC 0x49ED90 -> vtbl 0x881460):
    // main_als_advance (0x4A90B0), play_new_animations (0x4A6400),
    // update_pending_params (0x4A65C0), then the clip clocks advance by dt
    // (INFERENCE: the controller runs after the pre-controller pass).
    void frame_advance(float dt);
    // frame_advance_main_als_advance's +0x7E flag.
    bool any_transition() const { return any_transition_; }
    // +0x7D: forces every active machine to replay its clip next pass.
    void request_replay() { replay_ = true; }
    // The controller dropped a clip (its handle went invalid): the base
    // machine restarts it next pass (PC 0x4A64BE). INFERENCE for vfunc+0x2C.
    void invalidate_clip(StateMachine& m) { m.clip_.valid = false; }

    // sub_49F2A0: false when any active machine's state has flag bit1.
    bool no_state_locks() const;
    // rule_action::get_dest (PC 0x499730).
    std::uint32_t get_dest(const RuleAction& action);
    float internal(StateMachine& m, std::uint32_t id);

private:
    void main_als_advance();
    void play_new_animations();
    void update_pending_params();

    const AlsResource* resource_ = nullptr;
    StateMachine base_;
    std::vector<StateMachine> layers_;
    bool any_transition_ = false;
    bool replay_ = false;
};

// basic_rule_data::can_transition (PC 0x49FEE0), VERIFIED.
bool can_transition(const Rule& rule, AnimationLogicSystem& als, StateMachine& m);

}  // namespace openusm::world::als

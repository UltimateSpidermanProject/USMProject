// ---------------------------------------------------------------------------
// openusm - interaction runtime (interactable_interface, the interaction
// inode/state phase machine and the strength test)
//
// Every value below is VERIFIED in the retail PC executable (USM.exe, base
// 0x400000) unless tagged INFERENCE.
//
// Interfaces and interactions
//   create (0x4DAF20): a 0x54 interaction {name string_hash +0x2C, data +0x50}
//   added to an actor's interactable_interface (actor +0x80).
//   find by name 0x4CF2A0 (compares +0x2C). Setters on a named interaction:
//   0x4CF450 activation button +0x3C (set_activation_button 0x66FA80),
//   0x4CF410 one_shot +0x45, 0x4CF430 nondirectional +0x46 (0x66FB30),
//   0x4CF470 +0x40 (the approach read by get_approach 0x4BF3F0);
//   disable / enable 0x4CF3F0 / 0x4CF3D0 (+0x44). Defaults (0x4D5D10): mode
//   +0x28 = the create argument, button 0, approach 0, enabled, not one-shot,
//   directional, rest +0x38 = 0.
//
// Activation (N01, from 0x479900 / 0x475CF0 / 0x46E220 / 0x4DFEE0 /
// 0x4CAB30 / 0x4E0120)
//   add_point_trigger (0x66FBE0 -> 0x4D3D60): a 0x18 trigger (vtable
//   0x875518) {radius^2 +4, offset +8, owner-relative +0x14} pushed on the
//   interaction's list (+4). Its test 0x4E0120: the offset (through the
//   owner's matrix when relative, 0x5BD230) is within radius of the point.
//   The hero (0x479900) asks, in order, for buttons 0 (controller slot 1,
//   +0x4C, pressed), 6 (slot 1, down), 2 (slot 3, +0xB4, pressed), 1 (slot 2,
//   +0x80), 3 (slot 4, +0xE8) and 5 (every frame, no key: "on entering the
//   trigger"); bit 0x20 of slot 1's +0x32 blocks buttons 0 and 6. Button 4 is
//   the scripted start. For each, 0x475CF0 tries the modes 0, 1, 3, 2 that
//   the hero's mask (+0x40 against 0x91F4C0.. = 1, 2, 4, 8) allows.
//   0x46E220 -> 0x4DFEE0: the nearest owner (squared distance from the
//   hero's position, matrix +0x30) whose interface has an interaction with
//   that mode (+0x28) and button (+0x3C), enabled (+0x44), rest (+0x38) <= 0
//   and a trigger holding the hero (0x4CAB30 -> 0x4CAC10); unless the
//   interaction is nondirectional the owner must also be ahead of the hero:
//   dot(normalized owner - hero, hero forward +0x20) >= cos(pi/2)
//   (0x87EEF0). When an interaction ends 0x4BF480(1.0) closes it for 1 s.
//   Wolverine's brain init (0x719793 -> 0x6F8190) creates "wolverine_grapple"
//   from WolverineGVenom with +0x3C 4, one_shot 1, +0x46 1, +0x40 3.
//   force_activate_interaction 7.65 (0x67DFF0 -> 0x4CF490): +0x40 = 3, then
//   the interactor's interaction inode takes set_scripted_start 0x46E380.
//
// Phase machine (interaction_state, vtable 0x876868)
//   phase +0x34, time +0x38, entered +0x3C; set_phase 0x462EA0 raises on the
//   target: 0 PRE_ANIMS, 1 PRE_INTERACT, 2 INTERACT, 3 POST_INTERACT,
//   4 POST_FAIL_INTERACT. FORCE_INTERACTION_SUCCESS / _FAILURE on the target
//   end a waiting phase (0x462FB0).
//   phase 0 (0x484CA0): with approach 3 it goes straight to phase 1; any
//     other approach walks to the interact point (not ported, INFERENCE: the
//     walk ends at ANIM_DEST_REACHED or after 0.5 s in the state).
//     data+0x30 set: strength_test inode setup 0x451700.
//   phase 1 (0x4750A0): key-1 record -> both actors animate, target done
//     (0x4C0DB0) or forced -> phase 2. No key-1 record -> phase 2 at once.
//   phase 2 (0x4823B0): set_curr_anim(2). Strength test (data+0x30):
//     0x47F410 starts it; when its state is 4 (or forced, 0x464070) the
//     outcome value (+0x24 when adv, else +0x20) < 0.1 -> phase 4, else 3.
//     Without the strength test the target plays its key-2 record and
//     0x46D850 decides (UNKNOWN, not ported).
//   phase 3 (0x484FE0): key-4 record animates; target done or forced or no
//     record -> clear_interaction(1): one_shot disables, INTERACTION_SUCCESS.
//   phase 4 (0x485340): key-5 record; same, INTERACTION_FAILURE.
//
// Strength test (player class vtable 0x87CE40, frame 0x483140)
//   setup 0x451700: active, adv = (data+0x98 != 0), zero everything.
//   start 0x47F410: state 1.
//   state 1: time += dt; hero = time/data+0x3C * data+0x38, ai = time/data+0x3C
//     * test[0].w5; at time >= data+0x3C -> state 2 (3 when adv).
//   state 2: hero meter (0x47F6D0); at 0 or 1 -> state 4.
//   state 3: hero meter, then ai meter (0x4640E0); ai at 0 or 1 -> state 4;
//     test.w6 != -1 and ai >= w6 -> next test (0x464190).
//   hero meter 0x47F6D0: += dt * data+0x34 * -0.1 + input; clamp [0,1].
//   input 0x46E590 (buttons from 0x464200: 1 = game button 0x10 alone,
//     2 = 0x11 alone, 3 = both): 3 -> +0.1; 1/2 -> +0.1 when it differs from
//     the last one, -0.1 when it repeats it.
//   ai meter 0x4640E0 (K = 0.5): |hero - w0| <= w1*K -> += dt/w3;
//     |hero - w0| > (w1+w2)*K -> -= dt/w4; clamp [0,1].
// ---------------------------------------------------------------------------
#pragma once

#include <array>
#include <cstdint>
#include <deque>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "format/ai_interaction.h"

namespace openusm::format { struct PcanimRigidTrack; }

namespace openusm::world::interaction {

enum class Phase : int { PreAnims = 0, PreInteract = 1, Interact = 2, PostInteract = 3, PostFailInteract = 4 };

// The script signal set_phase raises for a phase.
[[nodiscard]] const char* phase_signal(Phase phase) noexcept;
inline constexpr const char* kSuccessSignal = "entity::INTERACTION_SUCCESS";
inline constexpr const char* kFailureSignal = "entity::INTERACTION_FAILURE";

// The enum_anim_key each phase plays (set_curr_anim): 1, 2, 4, 5; 0 for
// phase 0, which plays none.
[[nodiscard]] std::uint32_t anim_key_for_phase(Phase phase) noexcept;

// Strength-controlled rigid objects use a relative grab, lift, then win
// or lose track. The 0x92 record stores the owner's clip separately.
[[nodiscard]] std::uint32_t lift_target_anim(const format::AiInteractionData& data) noexcept;
void chain_lift_clip(format::PcanimRigidTrack& next, const format::PcanimRigidTrack& previous, Phase phase) noexcept;

using Vec3 = std::array<float, 3>;

// An owner's world matrix rows (entity +0x14): right +0x00, up +0x10,
// forward +0x20, position +0x30.
struct Pose {
    Vec3 right{1, 0, 0}, up{0, 1, 0}, forward{0, 0, 1}, position{};
};

// 0x4D3D60, vtable 0x875518.
struct PointTrigger {
    float radius_sq = 0;      // +0x04
    Vec3 offset{};            // +0x08
    bool relative = false;    // +0x14: through the owner's matrix
    [[nodiscard]] Vec3 center(const Pose& owner) const noexcept;
    [[nodiscard]] bool contains(const Pose& owner, const Vec3& point) const noexcept;  // 0x4E0120
};

struct Interaction {
    std::uint32_t name_hash = 0;   // +0x2C
    std::uint32_t mode = 0;        // +0x28, the 0x4DAF20 argument
    std::uint32_t button = 0;      // +0x3C activation button
    std::uint32_t approach = 0;    // +0x40
    bool one_shot = false;         // +0x45
    bool nondirectional = false;   // +0x46
    bool enabled = true;           // +0x44
    std::uint32_t exclusive = 0;   // add_exclusive_interactor: only that entity uses it
    float rest = 0;                // +0x38: closed while > 0
    std::vector<PointTrigger> triggers;  // +0x04
    std::shared_ptr<const format::AiInteractionData> data;
    // 0x4BF480: rest = max(rest, seconds).
    void close_for(float seconds) noexcept { if (!(rest >= seconds)) rest = seconds; }
    // The trigger list's test, 0x4CAC10: any trigger holds the point.
    [[nodiscard]] bool holds(const Pose& owner, const Vec3& point) const noexcept;
};

// An actor's interactable_interface (actor +0x80).
struct Interface {
    // A deque: a running Session keeps a reference across later creates.
    std::deque<Interaction> interactions;
    Interaction* find(std::uint32_t name_hash) noexcept;  // 0x4CF2A0
    // 0x4CAB30: the first interaction of `mode` and `button`, enabled, at
    // rest, with a trigger holding `point`.
    Interaction* find_for(std::uint32_t mode, std::uint32_t button, const Pose& owner, const Vec3& point,
                          std::uint32_t interactor = 0) noexcept;
    // INFERENCE: rest counts down with the frame (the decrement is not located).
    void tick(float dt) noexcept;
    Interaction& create(std::uint32_t name_hash, std::uint32_t mode,
                        std::shared_ptr<const format::AiInteractionData> data);  // 0x4DAF20
};

// One interactable owner for the search: its pose and interface.
struct Owner {
    std::uint32_t entity = 0;
    Pose pose;
    Interface* ifc = nullptr;
};
struct Found {
    Interaction* interaction = nullptr;
    std::uint32_t entity = 0;
    float distance_sq = 0;
};
inline constexpr float kFacingCos = 6.123234e-17f;  // cos(pi/2), 0x87EEF0 as float
// 0x46E220 -> 0x4DFEE0. `facing`: false skips the facing test (FLT_MAX).
[[nodiscard]] std::optional<Found> find_nearest(const std::vector<Owner>& owners, std::uint32_t mode,
                                                std::uint32_t button, const Pose& hero, bool facing = true,
                                                std::uint32_t interactor = 0);
// 0x475CF0: the modes 0, 1, 3, 2 allowed by `mode_mask` (bits 1, 2, 4, 8 for
// modes 0..3); button 4 (scripted) ignores the mask.
[[nodiscard]] std::optional<Found> find_for_button(const std::vector<Owner>& owners, std::uint32_t button,
                                                   const Pose& hero, std::uint32_t mode_mask = 0xF, std::uint32_t interactor = 0);
// The hero's controller as 0x479900 reads it.
struct ActivationInput {
    bool slot1_pressed = false;   // +0x4C (the zip button) pressed: button 0
    bool slot1_down = false;      // +0x4C down: button 6
    bool slot1_blocked = false;   // +0x32 bit 0x20 of slot 1
    bool slot3_pressed = false;   // +0xB4 pressed: button 2
    bool slot2 = false;           // +0x80 (0x48B290): button 1
    bool slot4 = false;           // +0xE8 (0x48B290): button 3
};
// 0x479900: buttons 0, 6, 2, 1, 3 when held, then 5. Returns the button used.
struct Activation { Found found; std::uint32_t button = 0; };
[[nodiscard]] std::optional<Activation> find_activation(const std::vector<Owner>& owners, const ActivationInput& in,
                                                        const Pose& hero, std::uint32_t mode_mask = 0xF);

// Where the interactor of `data` stands beside its target, and which way he
// looks: 0x47E7F0, the offset +0x00 and the quaternion +0x0C (w last) through
// the target's matrix. The turn of approach 1 (0x47E978) is not ported.
struct Place {
    Vec3 position{}, forward{0, 0, 1}, up{0, 1, 0};
};
// Two cars and RhinoAttach hold the tool's 0xCD filler instead of a place.
[[nodiscard]] bool has_place(const format::AiInteractionData& data) noexcept;
[[nodiscard]] Place interact_place(const format::AiInteractionData& data, const Pose& target) noexcept;
// Approach 1, nondirectional (0x47E978): the same distance, on the side of the
// target where `actor` is, turned to it.
[[nodiscard]] Place place_from_his_side(Place place, const Pose& target, const Vec3& actor) noexcept;
// How long he has to get there before he is put there (phase 0, 0x91F7B4).
inline constexpr float kApproachSeconds = 0.5f;

// Wolverine's brain init, 0x6F8190.
void add_wolverine_grapple(Interface& ifc, std::shared_ptr<const format::AiInteractionData> data);

struct StrengthTest {
    bool active = false;     // +0x1C
    bool adv = false;        // +0x1D
    float hero = 0;          // +0x20
    float ai = 0;            // +0x24
    float time = 0;          // +0x28
    std::uint16_t index = 0; // +0x30
    int last_button = 0;     // +0x48
    int state = 0;           // +0x4C

    void setup(const format::AiInteractionData& data);  // 0x451700
    void start();                                       // 0x47F410
    // One frame of 0x483140. `buttons` is 0x464200's answer. Returns true on
    // the frame the test finishes (state 4).
    // NPC vtable 0x87CE80 uses a shared clock instead of controller edges.
    bool step(const format::AiInteractionData& data, float dt, int buttons, float* npc_clock = nullptr);
    [[nodiscard]] float outcome() const noexcept { return adv ? ai : hero; }  // 0x48276B
};

// IGOFrontEnd+0x14, fe_track_and_field (ctor 0x60E1F0, vtable 0x893F28): the
// strength test's meter, panel "fieldandtrack" (init 0x6440C0). VERIFIED:
//   * 13 bar quads FT_bar_slow_06..01, FT_bar_center, FT_bar_fast_01..06 (in
//     that order, +0x08..+0x38) plus FT_frame_back (+0x3C), FT_arrow_black /
//     FT_arrow_white (+0x40 / +0x44) and FT_axis_placeholder, whose position
//     (+0x54 / +0x58) is the arrows' pivot.
//   * The three zone colours are the panel's own colours of FT_bar_center
//     (+0x68), FT_bar_slow_02 (+0x6C) and FT_bar_slow_06 (+0x70).
//   * Recolour 0x60E2C0: bar i sits at x = 0.0384615 + i * 0.0769231
//     (0x3D1D89D9, [0x893F34]); |x - centre| <= inner -> +0x68, <= outer ->
//     +0x6C, else +0x70.
//   * Show 0x4642B0 (strength vtable +0x34): with the advanced flag the zones
//     come from the current test record (centre w0, inner w1 * 0.5, outer
//     (w1 + w2) * 0.5); without it 1.0 / 0.3 / 0.6. Then 0x61B4C0(1, 0.53333):
//     hides the minimap (0x619800), recolours, and +0x48 = 0.53333 s, a delay
//     (update 0x630150 counts it down; draw 0x60E260 waits for 0).
//   * Next test 0x464190 sets the zones from the new record and recolours.
//   * Value 0x4517D0 (vtable +0x38, every frame from 0x483151): the hero
//     meter +0x20, clamped to [0, 1] (0x60E340).
//   * Update 0x630150: both arrows get quad vfunc +0x60(axis x, axis y,
//     value * pi/2 [0x87EB28], 1): they turn about the axis by value * 90 deg.
//   * Draw 0x60E260: the 14 quads +0x08..+0x3C, then the arrows; on screen the
//     frame lies behind the bars by its depth.
//   * Hide 0x4517F0 (vtable +0x3C): 0x61B4C0(0, 0), the minimap comes back.
// INFERENCE: show is called when the test starts and hide when it ends (the
// callers reach those slots through the vtable).
struct TrackFieldMeter {
    static constexpr std::size_t kBars = 13;
    static constexpr float kShowDelay = 0.53333336f;  // 0x3F088889
    bool shown = false;
    float delay = 0;
    float center = 1.0f, inner = 0.3f, outer = 0.7f;  // ctor 0x60E23E..0x60E24C
    float value = 0;
    void show(const StrengthTest& test, const format::AiInteractionData& data);
    void next_test(const StrengthTest& test, const format::AiInteractionData& data);
    void show_track_field() noexcept;  // 0x68DC50: 1.0 / 0.3 / 0.6, the same delay
    void set_value(float hero) noexcept { value = hero < 0 ? 0 : hero > 1 ? 1 : hero; }
    void update(float dt) noexcept;
    void hide() noexcept { shown = false; delay = 0; }
    [[nodiscard]] bool visible() const noexcept { return shown && !(delay > 0); }
    // 0 = inner (FT_bar_center's colour), 1 = middle (slow_02), 2 = outer (slow_06).
    [[nodiscard]] int zone(std::size_t bar) const noexcept;
    [[nodiscard]] float arrow_angle() const noexcept { return value * 1.5707964f; }
};

// The "track_field" inode (id 0x1A4, vtable 0x87DD68): breaking free of a hold.
// VERIFIED:
//   * Start 0x68DBA0(rate): value 0, no last button, the meter shown (0x68DC50).
//     The rate is the holder's AI parameter "feed_test_difficulty", 1.0 without
//     it (0x6AFA47); venom_s01 carries 1.5 and S08's Venom 2.0.
//   * Frame 0x695C00: value -= rate * 0.1 * dt; then the buttons (0x6AC150: 1 =
//     game button 0x10, 2 = 0x11, 3 = both, pressed this frame). Another one
//     than the last adds 0.1 and the same one again takes 0.1; both add 0.1 and
//     leave the last as it was. Clamped to [0, 1].
//   * Free over 0.9 (0x6A4376).
struct TrackField {
    static constexpr float kPress = 0.1f;   // 0x8A4370
    static constexpr float kDecay = 0.1f;   // 0x87E98C, negative there
    static constexpr float kFree = 0.9f;    // 0x87EB6C
    bool active = false;  // +0x1C
    float value = 0;      // +0x20
    float rate = 1;       // +0x24
    int last_button = 0;  // +0x34
    void start(float difficulty) noexcept;
    void stop() noexcept { active = false; }
    void step(float dt, int buttons) noexcept;
    [[nodiscard]] bool free() const noexcept { return active && value > kFree; }
};

// What a session asks the host to do this frame.
struct Events {
    std::vector<const char*> target_signals;  // raised on the target, in order
    // Animations to start: (anim hash, on_target). The target plays the
    // record's target hash (0x68DDF0 with a3 = 0); the interactor plays
    // field_8.
    std::vector<std::pair<std::uint32_t, bool>> anims;
    bool finished = false;
    bool success = false;
};

// One interactor running one interaction against a target (the interaction
// inode + interaction_state pair).
class Session {
public:
    Session(Interaction& interaction, std::uint32_t target);  // set_scripted_start
    [[nodiscard]] Phase phase() const noexcept { return phase_; }
    [[nodiscard]] float phase_time() const noexcept { return time_; }
    [[nodiscard]] const Interaction& interaction() const noexcept { return *interaction_; }
    [[nodiscard]] std::uint32_t target() const noexcept { return target_; }
    [[nodiscard]] bool finished() const noexcept { return finished_; }
    [[nodiscard]] const StrengthTest& strength() const noexcept { return strength_; }
    [[nodiscard]] const TrackFieldMeter& meter() const noexcept { return meter_; }
    [[nodiscard]] bool has_strength_test() const noexcept;
    // One frame. `target_anim_done`: the target's current animation finished
    // (0x4C0DB0). `forced`: FORCE_INTERACTION_SUCCESS (true) or _FAILURE
    // (false) was raised on the target this frame.
    Events step(float dt, bool target_anim_done, std::optional<bool> forced, int buttons, float* npc_clock = nullptr);

private:
    void enter(Phase phase, Events& out);
    void finish(bool success, Events& out);
    const format::AiAnimRecord* record(Phase phase) const noexcept;

    Interaction* interaction_ = nullptr;
    std::uint32_t target_ = 0;
    Phase phase_ = Phase::PreAnims;
    bool started_ = false;
    bool finished_ = false;
    float time_ = 0;
    StrengthTest strength_;
    TrackFieldMeter meter_;
};

// N11: somebody in his arms. An interaction of mode 1 is a pick_up_state
// (0x4639E0; put_down_state while he carries, inode +0x24 == 2): the usual
// phases, then begin_carry 0x46D8A0 -> 0x463C50 asks the ALS for CARRY_INTERACT
// and raises PICKED_UP. The same button again: put_down_state (0x4795E0) raises
// PRE_ANIMS, PRE_INTERACT, BEGIN_PUT_DOWN (0x463DA0, PUT_DOWN_INTERACT) and
// INTERACT at once, POST_INTERACT when the target's animation is over, and
// PUT_DOWN when it lets go (0x46E4B0). VERIFIED in the resources (pkupg*): the
// records with key 6 are the carry and with key 7 the put-down, both people's.
inline constexpr std::uint32_t kPickUpMode = 1;
class Carry {
public:
    struct Out {
        std::vector<const char*> target_signals;
        std::vector<std::pair<std::uint32_t, bool>> anims;  // (anim hash, on_target)
        bool released = false;
    };
    // Right after the pick-up's own session succeeded.
    Out begin(std::shared_ptr<const format::AiInteractionData> data, std::uint32_t target);
    // One frame. `button`: the activation button was pressed and he can stoop.
    Out step(bool target_anim_done, bool button);
    [[nodiscard]] std::uint32_t target() const noexcept { return target_; }  // 0: nobody
    [[nodiscard]] bool putting_down() const noexcept { return putting_; }
    void drop() noexcept { *this = {}; }

private:
    void play(std::uint32_t key, Out& out) const;
    std::shared_ptr<const format::AiInteractionData> data_;
    std::uint32_t target_ = 0;
    bool putting_ = false;
};

}  // namespace openusm::world::interaction

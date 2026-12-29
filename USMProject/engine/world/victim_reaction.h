#pragma once

// openusm - what a hit victim does: the retail ai states hit_react, subdued
// and unconscious, run on the victim's own ALS.
//
// All addresses are PC USM.exe (image base 0x400000), read in the
// disassembly. Tags: VERIFIED (control flow and constants read), INFERENCE,
// UNKNOWN.
//
// The code never picks a clip. It requests the ALS category the attacker's
// move names (results.field_8) and writes ALS param 54; the victim's data does
// the rest: hit clip, knockdown clip, recovery, lying and getting up.
//
// ---------------------------------------------------------------------------
// hit_react (vtable 0x87A308)
// ---------------------------------------------------------------------------
// activate 0x6AF3C0, VERIFIED:
//   * copies the attacker's move results (mode field_28, kind field_2c,
//     stand-off field_30) and the pending direction;
//   * requests the category on layer 0 with force = 1 (0x689D80) when the
//     layer is interruptable; otherwise the state starts already "entered"
//     with an empty category;
//   * writes params 55..57 = direction (0x6AF55C) and 83..85 = direction
//     (0x6906CF); for move kind 8 with a live attacker also 33..35, the
//     victim's place at the stand-off distance in front of the attacker
//     (0x6AF573..0x6AF6AC);
//   * ai_state time (+0x1C) starts at 0.
// frame 0x6AFAD0, VERIFIED: param 54 every frame (0x6AFC9D):
//     hit points <= 0                       -> 2 (knockdown / stay down)
//     subdue reaction (mode 1), subdual > 0 -> 3 (4 with a ragdoll)
//     subdue reaction, subdual gone         -> 0
//     other reactions, state time < 4.5 s   -> 3 (4 with a ragdoll)
//     after that                            -> 0
//   A new hit while the layer is interruptable restarts the reaction with the
//   new category and direction and resets the state time (0x6AFF33..0x6B00A5).
// done 0x6A3F90, VERIFIED: once the layer has been in the requested category,
//   the reaction ends when it is in any category other than that one,
//   Reaction_Recover, Knock_Down_Blow and Web_Recover. If the category is
//   never entered it ends after 0.25 s.
//   In those three categories 0x6A4044 never ends it at 0 hit points or on a
//   subdual defeat, so a knockdown state without an exit rule holds the
//   reaction for good: Wolverine's (PK_V02_WOLVERINE) have none, and 0x697AC0
//   skips the base states meanwhile. Sable's wounded categories (SABLE_S10)
//   have none at 0 hit points either. The mission scripts end those fights by
//   polling HIT_POINTS (world::campaign_boss_defeat).
// next state 0x6B00F0, VERIFIED: subdual > 1e-4 with hit points < 1e-4
//   (0x4C8B90) -> subdued; hit points <= 0 -> unconscious; else none.
//
// ---------------------------------------------------------------------------
// hit_avoid (activate 0x6A44E0, frame 0x6A4660), VERIFIED
// ---------------------------------------------------------------------------
//   Requests the pending special category (vt+0xF8; results.field_c, "Dodge"
//   for every punch and kick) on layer 0 when it is interruptable. It writes
//   no param 54. INFERENCE: it ends when the layer leaves the category, as
//   hit_react does; the done test was not read.
//
// ---------------------------------------------------------------------------
// subdued (activate 0x6B03B0, frame 0x6A4D50), VERIFIED
// ---------------------------------------------------------------------------
//   Raises the SUBDUED event, requests "Subdued" once the layer is
//   interruptable and puts the subdual back to its value on entry every frame:
//   it is final. "Arrested_Idle" is requested instead for an actor being
//   arrested (VictimAi::arrested).
//
// ---------------------------------------------------------------------------
// unconscious (activate 0x6B0230, frame 0x6A49A0), VERIFIED
// ---------------------------------------------------------------------------
//   Requests "Unconscious" once interruptable. When the layer is there and the
//   state time passes unconscious_time (BASE_AI param, default 8.0; negative =
//   never) it requests Idle_Walk_Run: the actor gets up, and hit points <= 0
//   are refilled to the maximum. While a policeman arrests him (his
//   AI_ARRESTED_INODE names one, 0x6A4A93) he does not wake: after the longer
//   of 8 s and four times unconscious_time he takes 15 subdual (0x6A4B15).
//   Its transition test 0x6A4BC0 goes to subdued as soon as subdual_defeat
//   holds: subdual added to a downed actor (a web tie asks for 10) keeps him
//   down for good. This is what the thug_health web icon asks for: it blinks
//   at 0 hit points while there is no subdual (hud thug_health_draw).
//   PCPACK_DIRECTORY: ELECTRO_NOSUIT -1, gmu_lab_fem 9999, nobody else sets it.
//
// ---------------------------------------------------------------------------
// Vitals (damage_interface), VERIFIED
// ---------------------------------------------------------------------------
//   frame 0x4EC4A0: hit points += dt * rate (+0x208), armor += dt * rate
//   (+0x218) and, only while hit points > 1e-4, subdual (+0x21C) += dt * rate
//   (+0x228), each clamped to its maximum and then its minimum. un_mash
//   0x4D9E20 leaves these fields as the entity image carries them.
//   PCPACK_DIRECTORY: gang members hold subdual 0, min 0, max 2..7 and rate -1
//   (a web tie of 10 fills the pool and lasts "max" seconds); heroes hold 1
//   with rate 0, bosses 0.5 or 1 with rate 0; police and civilians carry
//   uninitialised 0xCDCDCDCD words.
//   Only the node sweep adds 0.1 subdual (0x4567B0); a directed hit does not.
//   So a gang member (subdual 0) knocked out by punches is unconscious and
//   gets up after 8 s unless he is webbed, while heroes and bosses, whose pool
//   is never empty, end in subdued.

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "core/retail_string_hash.h"
#include "world/als_machine.h"
#include "world/als_mocomp.h"

namespace openusm::world::victim {

using Vec3 = std::array<float, 3>;  // x, y (up), z

inline constexpr std::uint32_t kReactionRecover = retail_hash("Reaction_Recover");  // 0x96C0F0
inline constexpr std::uint32_t kKnockDownBlow = retail_hash("Knock_Down_Blow");     // 0x96C42C
inline constexpr std::uint32_t kWebRecover = retail_hash("Web_Recover");            // 0x96C1C8
inline constexpr std::uint32_t kSubdued = retail_hash("Subdued");                   // 0x96C0B0
inline constexpr std::uint32_t kArrestedIdle = retail_hash("Arrested_Idle");         // 0x96C0BC
inline constexpr std::uint32_t kUnconscious = retail_hash("Unconscious");           // 0x96C340
inline constexpr std::uint32_t kIdleWalkRun = retail_hash("Idle_Walk_Run");         // 0x96C494

inline constexpr float kReactionHoldSeconds = 4.5f;      // 0x8A4A88
inline constexpr float kNeverEnteredSeconds = 0.25f;     // 0x87E6F0
inline constexpr float kDefaultUnconsciousTime = 8.0f;   // 0x6B02D3
inline constexpr float kVitalsEpsilon = 1.0e-4f;         // 0x8711FC
inline constexpr std::int32_t kSubdueMode = 1;           // results.field_28
inline constexpr std::int32_t kStandOffMoveKind = 8;     // results.field_2c
inline constexpr std::uint32_t kParamReaction = 54;
inline constexpr std::uint32_t kParamCombatDir = 55;     // 55..57
inline constexpr std::uint32_t kParamTarget = 33;        // 33..35
inline constexpr std::uint32_t kParamForceDir = 83;      // 83..85

// The damage_interface pools the victim states read and write.
struct Vitals {
    float hit_points = 0.0f, max_hit_points = 0.0f, hit_point_rate = 0.0f;  // +0x1FC, +0x204, +0x208
    float subdual = 0.0f, min_subdual = 0.0f, max_subdual = 0.0f;           // +0x21C, +0x220, +0x224
    float subdual_rate = 0.0f;                                              // +0x228
    bool has_ragdoll = false;  // physical_interface+0x120
};

// The pools of one type-4 entity payload, next to the hit points that
// combat::find_entity_hit_points locates (same block, same conjunction).
[[nodiscard]] std::optional<Vitals> find_entity_vitals(const std::uint8_t* data, std::size_t size) noexcept;

// 0x4EC4A0 (hit points and subdual; armor stays with combat_rules).
void regenerate(Vitals& v, float dt) noexcept;
// 0x4C8AF0: add, then clamp to the maximum and the minimum.
void add_subdual(Vitals& v, float amount) noexcept;
// 0x4C8B90.
[[nodiscard]] bool subdual_defeat(const Vitals& v) noexcept;
// Whether who runs out of hit points is only unconscious and gets up: a gang
// member's pool runs empty by itself, and the police's is unset (0xCDCDCDCD,
// far below zero), so 0x4C8B90 never finds it filled.
[[nodiscard]] bool rises_again(const Vitals& v) noexcept;

// What hit_react copies from the pending reaction and the attacker's move.
struct Hit {
    std::uint32_t category = 0;   // results.field_8 (the victim's ALS category)
    std::int32_t mode = 0;        // results.field_28
    std::int32_t move_kind = 0;   // results.field_2c
    float stand_off = 0.0f;       // results.field_30
    Vec3 direction{};             // pending direction: attacker -> victim, unit
    std::optional<Vec3> attacker_position;
    Vec3 victim_position{};
};

// 0x6AF573 / 0x6AFF8F: V + normalize(A - V) * (|A - V| - stand_off).
[[nodiscard]] Vec3 stand_off_target(const Vec3& attacker, const Vec3& victim, float stand_off) noexcept;

enum class AiState : std::uint8_t { None, HitReact, Avoid, Subdued, Unconscious };

// What happened in one frame.
struct FrameEvents {
    bool reaction_ended = false;  // hit_react reported done
    bool subdued = false;         // entered subdued (the SUBDUED event)
    bool unconscious = false;     // entered unconscious
    bool got_up = false;          // left unconscious
};

struct ReactionStall {
    float seconds=0;
    bool update(bool eligible, bool advanced, float dt) noexcept {
        if (!eligible || advanced) seconds=0;
        else if (dt>0) seconds+=dt;
        return seconds>=0.5f;
    }
};

class VictimAi {
public:
    float unconscious_time = kDefaultUnconsciousTime;
    bool arrested = false;  // a policeman is on him

    // Zero means no reaction, even during a previous hit. A nonzero category
    // his ALS does not have is asked for all the same: activate
    // does not look (0x6AF53C) and the layer drops the request, so he spends 0.25 s
    // in hit_react with the animation he had (0x6A3FE6, 0x87E6F0). Returns false
    // when nothing was requested: the actor is already subdued or unconscious
    // (INFERENCE: hits there were not traced), or the reaction in progress cannot
    // be interrupted (0x6AFF2B).
    bool hit(als::StateMachine& layer0, const Hit& h);
    // hit_avoid: the blocked or dodged hit. False when the category is missing
    // or the layer cannot be taken.
    bool avoid(als::StateMachine& layer0, std::uint32_t category);
    // Hit points gone with no reaction to end (the category is missing, or
    // the damage was not a hit): 0x6B00F0's choice at once. INFERENCE.
    void collapse(const Vitals& v) noexcept;
    // One ai frame, before the ALS pass of the same frame.
    FrameEvents frame(als::StateMachine& layer0, Vitals& v, float dt);
    void reset() noexcept { *this = VictimAi(unconscious_time); }

    VictimAi() = default;
    explicit VictimAi(float unconscious) noexcept : unconscious_time(unconscious) {}

    [[nodiscard]] AiState state() const noexcept { return state_; }
    [[nodiscard]] bool active() const noexcept { return state_ != AiState::None; }
    [[nodiscard]] bool down() const noexcept {
        return state_ == AiState::Subdued || state_ == AiState::Unconscious;
    }
    [[nodiscard]] float state_time() const noexcept { return time_; }
    [[nodiscard]] std::uint32_t category() const noexcept { return hit_.category; }
    // Param 54 written by the last frame.
    [[nodiscard]] float param54() const noexcept { return param54_; }

private:
    void write_hit_params(als::StateMachine& layer0) const;
    [[nodiscard]] bool reaction_done(const als::StateMachine& layer0);
    void enter(AiState next, const Vitals& v) noexcept;

    AiState state_ = AiState::None;
    Hit hit_;
    bool entered_ = false;    // +0x30
    bool requested_ = false;  // subdued +0x30, unconscious +0x34 phase 1
    bool getting_up_ = false; // unconscious phase 2
    float time_ = 0.0f;       // +0x1C
    float param54_ = 0.0f;
    float held_subdual_ = 0.0f;  // subdued +0x40
};

// ---------------------------------------------------------------------------
// Movement: the mocomp of the victim's current base state.
// ---------------------------------------------------------------------------
// The mocomps are those of als_mocomp.h. Added here, from the reaction's data
// flow (VERIFIED):
//   * begin_biped_physics (0x1ED, 0x4A48C0) sets the velocity of all ten
//     bodies of the biped ragdoll and then gives body 0, the pelvis, the
//     impulse force / (rigid body +0x130), where +0x130 is the INVERSE mass
//     (0x4ADEF0, 0x4CA73E, 0x7A5737): the pelvis gains exactly the force
//     vector (params 83..85 * force_scale, y = force_y) in m/s;
//   * the pelvis weighs 300 and each of the other nine bodies 50 (0x590B10,
//     stored at +0x74 by 0x5909F0, read at 0x5A10A2), so the actor as a whole
//     gains 300 / 750 of it. INFERENCE: momentum shared through the joints;
//     the viewer moves the actor, not ten bodies;
//   * afterwards the ragdoll is ballistic: the solver's gravity is 9.8
//     (0x8C0444) times each body's +0x134 (0x7ADC82), which the biped sets to
//     3.0 on all ten bodies every frame (0x59A7A9);
//   * no linear velocity limit: +0x138 bounds only the angular one (0x7ADB6D).
//     Joint and contact friction are not modelled (UNKNOWN effect on range).
//   A victim in the air without the ragdoll falls at g_gravity 9.8 (0x921E3C),
//   multiplier 1 (INFERENCE).
inline constexpr float kPelvisMass = 300.0f;                 // 0x590B3B
inline constexpr float kRagdollMass = 300.0f + 9 * 50.0f;    // 0x590B10
inline constexpr float kRagdollGravity = 9.8f * 3.0f;        // 0x8C0444, 0x59A7A9

// Whether a blow makes a hero react, by the locomotion he is in. VERIFIED: the
// jump's exits (0x6A6E70, read at 0x6A6F93) and the swing's (0x45C850, read at
// 0x45C8F1) open hit_react only with the AI parameter
// loco_allow_aerial_hit_react, 0 in the BASE_AI of the three heroes and 1 while
// S04, S05, S06, S07, S08, S11, S13 and V02 ask for it; the web zip's answer no
// (0x44CBAD); running, crawling and a hero already hitting or hit let it in
// (0x488680). The damage is taken all the same.
enum class HeroPlace { Other, Jump, Swing, Zip };
[[nodiscard]] constexpr bool hero_reacts(HeroPlace at, bool allow_aerial) noexcept {
    return at == HeroPlace::Other || (at != HeroPlace::Zip && allow_aerial);
}

struct MotionResult {
    als::Pose pose;                  // pose after the step (facing included)
    Vec3 delta{};                    // displacement by root motion / move-to-target
    std::optional<Vec3> launch;      // entered 0x1ED: the new velocity
    bool physics = false;            // physics owns the position this frame
    bool moved = false;              // the mocomp moved or turned the actor
    std::optional<bool> visible;     // 0x1FC: inside whoever holds him, or out again
};

class VictimMotion {
public:
    // After the ALS pass. `root` is this frame's clip root delta and
    // `velocity` the actor's current velocity. The two etas are the seconds
    // to the clip's own ATTACK and ANIM_ACTION signals, -1 without one: a
    // move-to-target reaction arrives with the first of them (0x496C40).
    MotionResult step(als::AnimationLogicSystem& als, const als::Pose& pose, const als::RootDelta& root,
                      const Vec3& velocity, float clip_time_left, float dt, std::optional<als::Pose> holder = {},
                      float attack_eta = -1.0f, float anim_action_eta = -1.0f);
    void reset() noexcept { *this = VictimMotion(); }

private:
    als::MocompState mocomp_;
    std::uint32_t class_ = 0;
};

}  // namespace openusm::world::victim

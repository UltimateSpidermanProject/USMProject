#pragma once

// Hero hit points over time: regeneration, Venom's hunger and the hero death
// sequence, ported from the retail PC executable (USM.exe, image base
// 0x400000) and the hero CHUCK scripts. Evidence labels: VERIFIED = read
// from the disassembly or the bytecode at the cited address; INFERENCE =
// argued, with the argument stated; UNKNOWN = not recovered and not defaulted.
//
// ---------------------------------------------------------------------------
// 1. Regeneration (damage_interface, HIT_POINTS)
// ---------------------------------------------------------------------------
// VERIFIED, PC_EXE. The hit-point meter is {value +0x1FC, min +0x200, max
// +0x204, rate +0x208} on the damage interface. Its frame advance 0x4EC4A0
// adds dt * rate (0x4EC4D4..DA) and clamps to [min, max]. The constructor
// 0x4DE8A0 stores rate = 0 (0x4DEB06). The un_mash 0x4D9E80.. reads max and
// value but not the rate, and no other instruction in .text writes +0x208 of
// that object (a scan of every `[reg+0x208]` store and every `+0xC` store
// through a `+0x1FC` base: the ctor is the only hit, the positive control).
// So there is NO passive regeneration for any hero. The hero scripts agree:
// ULTIMATE_SPIDERMAN and VENOM have no HP-raising loop (set_spiderman_health
// only refills to MAX_HIT_POINTS).
//
// The only timed regeneration is the script native regenerate(num,num)
// (entity class slot 176, operator() 0x66B6D0), which passes |amount| and
// seconds to 0x4C9130; seconds > 1e-4 spreads it through 0x4C9010 and the
// pool drained by 0x4C9220 every frame. No retail script calls slot 176: a
// scan of every type-15 executable in the PC packs found 0 call sites while
// the same scan found 733 calls of set_ifc_num (slot 205), the control.
// ScriptRegen below is that pool, exact, for a host that binds the native.

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace openusm::world::vitals {

inline constexpr float kNativeHitPointRegenPerSecond = 0.0f;  // 0x4DEB06
inline constexpr float kMeterEpsilon = 1.0e-4f;               // 0x8711FC
// handle_health_increase(num) (CITY_ARENA @8545): gv_current_max_hitpoints
// (game variable +4104) = 133 / 166 / 200 for health levels 1 / 2 / 3,
// then HIT_POINTS = MAX. VERIFIED (bytecode). Level 0 has 100 (INIT_GV @00F1;
// progression::spiderman_max_hit_points).
inline constexpr std::array<float, 3> kSpiderManMaxHitPointsByLevel{133.0f, 166.0f, 200.0f};

struct HitPoints {
    float value = 0, minimum = 0, maximum = 0;
};

// 0x4EC4D4..0x4EC51E: value += dt * rate, then clamp to [min, max].
[[nodiscard]] float meter_frame_advance(HitPoints hp, float seconds,
                                        float rate = kNativeHitPointRegenPerSecond) noexcept;

class ScriptRegen {
public:
    // regenerate(amount, seconds): 0x66B6D0 takes fabs(amount). Returns the
    // new value. seconds <= 1e-4 applies it at once (0x4C914A..0x4C91E6,
    // clamp to [0, max] then [min, max]); otherwise the value is unchanged
    // and the pool starts with rate = amount / seconds (0x4C91F8 -> 0x4C9010).
    float start(HitPoints hp, float amount, float seconds) noexcept;
    // 0x4C9220, once per frame from 0x4EC624. Returns the new value.
    float advance(HitPoints hp, float seconds) noexcept;
    [[nodiscard]] bool active() const noexcept;
    [[nodiscard]] float remaining() const noexcept { return remaining_; }

private:
    float total_ = 0, remaining_ = 0, rate_start_ = 0, rate_end_ = 0;  // +0x1E4 +0x1E8 +0x1EC +0x1F0
};

// ---------------------------------------------------------------------------
// 2. Venom's hunger (VENOM.PCPACK script "VENOM", ENX_MASTER_OBJECT)
// ---------------------------------------------------------------------------
// VERIFIED, PCPACK bytecode. ENX_MASTER_OBJECT(entity) (word 1229) spawns
// drain_management() and binds VENOM_HAS_FED -> started_feed,
// VENOM_STOPPED_FEEDING -> stopped_feed, VENOM_RECENTLY_FED -> feed_pulse.
// drain_management (word 1483) caches MAX_HIT_POINTS once, then loops while
// the hero is valid (entity slot 136, is_valid()):
//   hp = HIT_POINTS
//   if !feeding && !is_cut_scene_playing():
//     if hp > 0.2*max: HIT_POINTS = hp - 1
//     if hp < 0.33*max && hint_ready: hint_ready = 0; ++hints;
//        spawn venom_feed_hint(); spawn venom_feed_hint_reset(15 + 3*hints)
//     if hp < 0.5*max && vo_ready: vo_ready = 0;
//        spawn venom_hungry_vo(); spawn venom_hungry_vo_reset(10)
//   if hp > 0.75*max: delay(1)
//   elif hp > 0.5*max: hints = 0; delay(2)
//   else: delay(3)
// The drain never takes Venom below 20 % of max: the script cannot starve
// him. venom_starved() (word 1729, text 254 "THE VENOM SUIT HAS STARVED!")
// has no caller: no SFR/BST/ECB in the VENOM (or VENOM_SPIDER) executable
// names it, its hash (0xDF0CA08E for "venom_starved()") occurs only in its
// own definition in those two packs and in no other pack, and neither the
// hash nor the name is in USM.exe. VERIFIED unreachable, so it is not wired.
inline constexpr float kHungerDrainFloor = 0.2f;     // @0067
inline constexpr float kHungerDrainAmount = 1.0f;    // @0085
inline constexpr float kHungerHintBelow = 0.33f;     // @0096
inline constexpr float kHungerVoiceBelow = 0.5f;     // @0153
inline constexpr float kHungerFastAbove = 0.75f;     // @0193
inline constexpr float kHungerSlowAbove = 0.5f;      // @0212
inline constexpr float kHungerFastDelay = 1.0f;      // @0202
inline constexpr float kHungerMediumDelay = 2.0f;    // @0226
inline constexpr float kHungerSlowDelay = 3.0f;      // @0234
inline constexpr float kHintResetBase = 15.0f;       // @0134
inline constexpr float kHintResetPerHint = 3.0f;     // @0139
inline constexpr float kVoiceReset = 10.0f;          // @0183
inline constexpr float kFeedWatchSeconds = 1.0f;     // watch_feed @0000
// venom_feed_hint (word 1932): set_mission_text_box_flavor(1),
// set_mission_text(37) "PRESS AND HOLD ~l2 TO FEED ON PEOPLE!", then
// kill_mission_text(5). Skipped when game variable +40 is 23, 18 or 4
// (the variable's name is UNKNOWN).
inline constexpr std::uint32_t kFeedHintText = 37;
inline constexpr float kFeedHintSeconds = 5.0f;
inline constexpr std::array<float, 3> kFeedHintSuppressingGv40{23.0f, 18.0f, 4.0f};
// venom_hungry_vo (word 2007): ai_say_sound_group("hungry", 2, 1) (entity
// slot 12): one of the five lines of the group in VENOM's own sound table,
// VEN_Feed_1..2 and VEN_Hunger_1..3. VERIFIED.
inline constexpr const char* kHungryGroup = "hungry";

[[nodiscard]] bool feed_hint_allowed(float game_variable_40) noexcept;

class VenomHunger {
public:
    struct Step {
        float hit_points = 0;
        unsigned drains = 0;   // set_ifc_num writes this step
        bool feed_hint = false, hungry_voice = false;
    };
    // The thread starts with the instance; its first iteration runs at once.
    explicit VenomHunger(float max_hit_points) noexcept : max_(max_hit_points) {}
    // Runs every script wake-up due in `seconds` (delay() is game time).
    // `hp` is the current HIT_POINTS; the returned value is the new one.
    Step advance(float seconds, float hp, bool cut_scene_playing) noexcept;
    void started_feed() noexcept;  // VENOM_HAS_FED
    void stopped_feed() noexcept;  // VENOM_STOPPED_FEEDING
    void feed_pulse() noexcept;    // VENOM_RECENTLY_FED
    [[nodiscard]] bool feeding() const noexcept { return feeding_; }
    [[nodiscard]] float max_hit_points() const noexcept { return max_; }
    [[nodiscard]] unsigned hints() const noexcept { return hints_; }

private:
    float max_;
    bool feeding_ = false, recently_fed_ = false;  // instance +24, +36
    bool hint_ready_ = true, voice_ready_ = true;  // instance +28, +32
    unsigned hints_ = 0;                           // drain_management local
    float wake_ = 0;                               // next drain iteration
    std::optional<float> hint_reset_, voice_reset_;
    std::array<float, 4> watchers_{};              // watch_feed threads (s left)
    std::size_t watcher_count_ = 0;
};

// ---------------------------------------------------------------------------
// 3. Hero death (hero_death(), identical in ULTIMATE_SPIDERMAN and VENOM)
// ---------------------------------------------------------------------------
// VERIFIED, PCPACK bytecode: ENX_MASTER_OBJECT binds entity::SUBDUED on the
// hero to hero_death() (spidey word 1460 @032, venom word 1229 @093). With
// game variables +484 and +532 clear (the ordinary case) it runs:
//   ai_shut_up(); spawn cancel_vibrations() (stop_vibration after 1.5 s)
//   delay(3); turn_off_mission_text(); set_dialog_box_flavor(3)
//   mission (is_mission_active() and shared var +436 != 1):
//     bring_up_dialog_box_title(252|253, 0, 31, 3), wait for the answer;
//     first button -> spawn handle_respawn(1), delay(1), raise DEATH_RETRY_YES
//     otherwise    -> raise MISSION_END_FAIL, DEATH_RETRY_NO, handle_respawn(0)
//   free roam:
//     bring_up_dialog_box_title(267|268, 1, 31, 3), wait; handle_respawn(0)
// handle_respawn(arg) (spidey word 652): blackscreen_on(1); delay(1);
//   spiderman_camera_clear_fixedstatic(); reset_ai(); HIT_POINTS = MAX;
//   arg == 0: go_to_my_neighborhood(abs position); blackscreen_off(1); delay(1)
// Text ids (globaltext): 31 "FAILURE!", 252/253 "SPIDER-MAN/VENOM WAS
// DEFEATED! RETRY MISSION?", 267/268 "SPIDER-MAN/VENOM WAS DEFEATED!".
// bring_up_dialog_box_title(body, b, title, flavor) is 0x673240 (vtable
// 0x89BC30): body and title are text ids, and it stores (b == 0.0) in the
// dialog's byte +0x99 (0x67337E..0x6733A3, setter 0x60DBB0); it returns the
// answer from 0x60DC20. +0x99 shows the two buttons +0x84 (left) and +0x88
// instead of the one at +0x8C (0x60D7D8); the box opens on the left one
// (+0x9A = 1, 0x61ABD7), which answers 0, the right one 1, and the only button
// of the other box 2. VERIFIED.
// The death pose is the hero ALS category SUBDUED (fall_subdued ->
// lie_subdued, clips usmfallground / usmlieground; VERIFIED in the ALS
// dump); entity::SUBDUED is raised when HIT_POINTS reaches 0 (0x4FE0CD ->
// 0x4FD5B0, INFERENCE for the signal raise inside 0x4FACA0).
inline constexpr float kDeathDialogDelay = 3.0f;      // hero_death @073 / @260
inline constexpr float kBlackscreenFade = 1.0f;       // blackscreen_on/off(1)
inline constexpr float kRespawnHold = 1.0f;           // handle_respawn delay(1)
inline constexpr float kRetryYesDelay = 1.0f;         // hero_death @374
inline constexpr float kVibrationStopDelay = 1.5f;    // cancel_vibrations
inline constexpr std::uint32_t kDeathTitleText = 31;  // "FAILURE!"

// The story branch (ULTIMATE_SPIDERMAN hero_death @009..@258, VENOM the same):
// shared var +484 is 1 while a story mission runs (CITY_ARENA story_request,
// setup_autoplay_mission; mission_finished clears it). With shared var +132
// == 7 (the S01 constructor stores 7, VERIFIED; INFERENCE for the other
// story missions) it sets +132 = 3 and runs:
//   delay(3); turn_off_mission_text(); set_dialog_box_flavor(3)
//   bring_up_dialog_box_title(252|253, b, 31, 3) with b = 1 when
//     gv_num_current_story (game var +40) is 1 or 2 (S01, S02), else 0
//   blackscreen_on(1); delay(1); reset_ai(); spiderman_camera_clear_fixedstatic();
//   end_cut_scenes();
//   answer 0 or 2 -> unload_script()        (the mission's own retry)
//   otherwise    -> shared +400 = 0; raise MISSION_END_FAIL
//   HIT_POINTS = MAX_HIT_POINTS
// With +132 != 7 it only refills HIT_POINTS (not modelled). No
// handle_respawn and no blackscreen_off: the mission reload owns the screen.
// Story-mission check: the anybody_sinks water path (CITY_ARENA) calls
// mission_fail_spidey / mission_fail_venom instead; it is not this sequence.
[[nodiscard]] bool story_death_single_button(float gv_num_current_story) noexcept;

[[nodiscard]] std::uint32_t death_dialog_text(bool venom, bool mission) noexcept;

enum class DeathFlow {
    FreeRoam,  // is_mission_active() false: dialog 267/268, handle_respawn(0)
    Mission,   // non-story mission: dialog 252/253 yes/no, handle_respawn
    Story,     // shared +484: dialog 252/253, unload_script / MISSION_END_FAIL
    Pursuit,   // shared +532 (g_enable_hot_pursuit): no dialog, handle_respawn(0),
               // which unloads the script; the pursuit shows its score itself
};

class HeroDeath {
public:
    enum class Phase { Dying, Dialog, FadeOut, FadeIn, Done };
    enum class Outcome { None, Respawned, RetryMission, MissionFailed };
    struct Events {
        bool show_dialog = false;   // dialog comes up this step
        bool refill = false;        // HIT_POINTS = MAX_HIT_POINTS
        bool teleport = false;      // go_to_my_neighborhood
        bool retry = false;         // DEATH_RETRY_YES
        bool fail = false;          // MISSION_END_FAIL + DEATH_RETRY_NO
        bool finished = false;      // the script returned
    };
    HeroDeath(bool venom, bool mission) noexcept
        : HeroDeath(venom, mission ? DeathFlow::Mission : DeathFlow::FreeRoam) {}
    // `single_button` is the story branch's b (story_death_single_button).
    HeroDeath(bool venom, DeathFlow flow, bool single_button = false) noexcept
        : venom_(venom), mission_(flow == DeathFlow::Mission || flow == DeathFlow::Story), flow_(flow),
          single_(flow == DeathFlow::FreeRoam || (flow == DeathFlow::Story && single_button)) {}
    Events advance(float seconds) noexcept;
    // The dialog's answer: true = first button. A single-button box answers 2:
    // the story takes it as 0 and the free roam does not ask.
    void answer(bool first_button) noexcept;
    [[nodiscard]] Phase phase() const noexcept { return phase_; }
    [[nodiscard]] Outcome outcome() const noexcept { return outcome_; }
    [[nodiscard]] DeathFlow flow() const noexcept { return flow_; }
    [[nodiscard]] std::uint32_t dialog_text() const noexcept { return death_dialog_text(venom_, mission_); }
    [[nodiscard]] bool single_button() const noexcept { return single_; }
    // Screen black level 0..1 (blackscreen_on/off(1), linear over 1 s).
    [[nodiscard]] float black() const noexcept { return black_; }
    [[nodiscard]] float time() const noexcept { return time_; }
    [[nodiscard]] bool vibration_stopped() const noexcept { return time_ >= kVibrationStopDelay; }

private:
    bool venom_, mission_;
    DeathFlow flow_;
    bool single_;
    Phase phase_ = Phase::Dying;
    Outcome outcome_ = Outcome::None;
    float time_ = 0, phase_time_ = 0, black_ = 0;
    std::optional<bool> answer_;
    bool dialog_shown_ = false, teleport_after_fade_ = true;
};

// ---------------------------------------------------------------------------
// 4. go_to_my_neighborhood (spidey word 0 / venom word 20)
// ---------------------------------------------------------------------------
// VERIFIED. Venom: malor(shared var +1380). Spider-Man: the neighborhood of
// find_district_for_point(hero position) picks shared var +1344 / +1368 /
// +1356 / +1356 for 0 / 1 / 2 / 3, +1344 otherwise. CITY_ARENA
// mission_handler (@0125..@0190) stores those vectors (vector3d slot 8 =
// constructor). get_neighborhood() (district slot 5, 0x678B30) reads the
// region id at region+0xC0 (the SIN district id) and maps it through the
// 116-row table 0x936C70; an id not in the table gives 4 (0x5E102A).
// Names 0x937010: 0 Queens, 1 Uptown, 2 Midtown, 3 Downtown.
struct Vec3 {
    float x = 0, y = 0, z = 0;
};
[[nodiscard]] int neighborhood_of_district(std::uint32_t district_id) noexcept;
[[nodiscard]] Vec3 respawn_point(bool venom, int neighborhood) noexcept;
// CITY_ARENA get_hero_start_point(story) @1720: where handle_load_game()
// (@37B6) puts Spider-Man when a saved game loads, by gv_num_current_story.
// VERIFIED: one of the three points above.
[[nodiscard]] Vec3 hero_start_point(int story) noexcept;

}  // namespace openusm::world::vitals

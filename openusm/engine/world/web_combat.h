#pragma once

// Spider-Man's web combat moves and what they do to the victim, recovered
// from the PC executable (USM.exe, image base 0x400000) and the retail data.
// Evidence labels: VERIFIED = read from code or measured on the retail
// corpus; INFERENCE = argued, not read; UNKNOWN = not recovered and never
// defaulted here.
//
// 1. The moves (PCANIM-free, BASE_AI data, VERIFIED on the hero combo table
//    "ultimate_spiderman" / Parker: the same ten rows, moves 26..35):
//
//    move  ALS category   button (data)       direction  links (category, window)
//    26    Fd_Web_Tie     web tap   0x004     any        Idle_Walk_Run, Punch1..5,
//                                                        Kick1..5, JUMP_LAND (any time)
//    27    Fd_Web_Tie     web held  0x100     any        Idle_Walk_Run (any time)
//    28    Air_Web        web tap   0x004     any        Jump_Double/In_Air/Launch
//    29    Fd_Web_Punch   punch     0x001     any        Fd_Web_Tie, -1.33..0.12 s
//    30    Fd_Web_Kick    kick      0x002     any        Fd_Web_Tie, -1.33..0.12 s
//    31    Fd_Web_Grab    grab      0x010     any        Fd_Web_Tie, -1.33..0.12 s
//    32    Web_To_Pole    jump      0x020     any        Fd_Web_Tie, -1.33..0.12 s
//    33-35 Fd_Web_Yank    web held  0x100     away / left / right (mild)
//                                                        Fd_Web_Tie, -1.33..0.12 s
//
//    Ranges (horizontal x vertical, m): ties 0..20 x 0..5, Air_Web 0..20 x
//    0..15, follow-ups 0..20 x 0..3. Ties and Web_To_Pole have target_type 6,
//    which target_score (0x446FB0) rejects without a target: no web tie fires
//    at nothing. The window is seconds relative to the Fd_Web_Tie clip's
//    ATTACK / ANIM_ACTION signal (links_allow, 0x468110). All of this is
//    consumed by world/combo_system (choose_move 0x476B60) unchanged; this
//    header only names the result.
//
//    Base amounts (results.field_20): mode 1 requests subdual for ties
//    (10) and Air_Web (1); mode 0 deals damage for punch/kick/grab (7)
//    and yank (5). Pole has base 0. Kinds
//    (results.field_2c, 0x4476E0): ties 3, punch/kick/yank 8 (face the target
//    only, no homing), grab 4, pole 7. Stand-off field_30: 1.3 m, yank 2.1 m.
//
// 2. The hero's ALS (ultimate_spiderman_vwr, VERIFIED): Fd_Web_Tie plays
//    usmwebsubdueloop2 then IDLE; Air_Web usmwebsplatfly then Jump_In_Air;
//    Fd_Web_Punch usmwebpch, Fd_Web_Kick usmwebkck, Fd_Web_Grab usmwebgrb,
//    Fd_Web_Yank usmwebpull (each then IDLE); Web_To_Pole usmwebsubduepole
//    then Jump_In_Air.
//
// 3. The victim (VERIFIED on the GANG_SKIN_BASE ALS, CITY_SKINHEAD_THUG pack,
//    clip durations from its own PCANIM bank):
//
//    Fd_Web_Tie_By_Spider  -> FdWebTieBySpiderStart  gss_webtrap2   0.567 s
//                             (mocomp 0x204 orientated_react), at clip end
//                          -> FdWebTieBySpiderLoop   gss_webtrap    2.833 s, loops
//                             category Web_Recover; leaves when
//                               param 54 in [1.9, 2.1]            -> fall_unconscious
//                               param 54 in [-0.1, 0.1] and
//                               unwrapped phase (param 93) >= 1   -> FdWebTieBySpiderEnd
//                          -> FdWebTieBySpiderEnd    gss_webtrapbreak 1.067 s -> idle
//    Web_Punch_By_Spider   -> gss_webpchusm 1.333 s (mocomp 0x1F0)
//    Web_Kick_By_Spider    -> gss_webkckusm 2.200 s (0x1F0)
//    Web_Grab_By_Spider    -> gss_webgrbusm 2.300 s
//    Web_Yank_By_Spider    -> gss_webpull   2.267 s (0x1F0)
//       each at clip end back to FdWebTieBySpiderLoop (the phase restarts:
//       the victim stays tied), or lie_unconscious once param 54 is in
//       [1.9, 2.1] and the phase reaches 0.95 (kick 0.92).
//    The tie is not cumulative: an incoming Fd_Web_Tie_By_Spider restarts
//    from FdWebTieBySpiderStart (incoming rule of the category).
//
//    VENOM's ALS has no Fd_Web_Tie_By_Spider category (VERIFIED: VENOM type-3
//    resource), only Web_Punch/Kick/Grab_By_Spider, all playing VenHitFd.
//    What the reaction request does for a category the victim's machine lacks
//    is UNKNOWN; INFERENCE: nothing, so Venom is never tied.
//
//    Param 54: VERIFIED writer, the hit-react state's frame_advance
//    (0x6AFAD0, write at 0x6AFC9D, param id 0x36), see reaction_param54()
//    below: 2 = hit points <= 0, 3 / 4 = still subdued (4 with the ragdoll
//    object), 0 = recover. combat_hits' {0x36, 2.0f} is the same value.
//
// 4. VERIFIED, PC_EXE: 0x4689E0 previews (victim vt+0xD8) then delivers
//    (vt+0xDC) the targeted move. The common receiver dispatches mode 1
//    to SUBDUED_POINTS (0x4714AD) without HP damage. Victim-specific
//    bounds are the pool's own maximum and drain rate (victim_reaction.h):
//    a gang member's 7 at 1 per second. Separately, WEB_START
//    (0x4475C0) and WEB_END (0x447600) signals drive Spider-Man's two web
//    strand objects (spidey_combat_inode +0x348/+0x34C, size 0xFC, ctor
//    0x6B71F0) which run from a hand node to the target's position or, with
//    no target, 10 m ahead (0x6976C9, 0x871D34 = 10.0).
//
// 5. The web splat (U03). It is a web BLIND to the face, not a pin to the
//    floor, and the PC retail has no way for the hero to perform it.
//
//    Hero side, VERIFIED absent (PCPACK_DIRECTORY + PC_EXE):
//      - ULTIMATE_SPIDERMAN's ALS (and every costume / Peter pack) holds one
//        trans-group explicit rule, group 7: signal Fd_Web_Splat (0xD2B0FBEA)
//        -> state FdWebSplat (0x3B1FB6AC). No state with that id exists in
//        the machine (299 states; the six sibling rules of group 7 all
//        resolve, e.g. Fd_Web_Tie -> 0x8147BB38 usmwebsubdueloop2). The rule
//        is dangling.
//      - No combo move of any of the 163 BASE_AI combo tables in the 618
//        PCPACKs has category Fd_Web_Splat or victim Fd_Web_Splat_By_Spider
//        (positive control in the same scan: 24 rows with victim
//        Fd_Web_Tie_By_Spider).
//      - USM.exe contains no "Fd_Web_Splat" string and no 0xD2B0FBEA
//        immediate. loco_allow_web_splat (0x958488, read at 0x445D4C) only
//        masks the web tap bit of the combo input word (combo_system.cpp).
//    So no retail trigger produces Fd_Web_Splat on PC: cut content.
//
//    Victim side, VERIFIED (PCPACK_DIRECTORY, every gang/merc/SHIELD/
//    Shocker/Boomerang machine; CITY_SKINHEAD_THUG / GANG_SKIN_BASE values):
//      category Fd_Web_Splat_By_Spider (0x2314F36A), incoming rule ->
//        FdWebSplatBySpiderStart  gss_webblindhit   0.5 s, mocomp 0x20D;
//                                 clip end (104 <= 0) ->
//        FdWebSplatBySpiderLoop   gss_webblindloop; leaves when the
//                                 unwrapped phase (param 93) >= 0.5 ->
//        FdWebSplatBySpiderEnd    gss_webblindbreak 1.667 s; clip end -> idle.
//      The category's explicit rule sends Fd_Web_Tie_By_Spider to
//      FdWebTieBySpiderStart; trans groups 0 and 2 accept
//      Fd_Web_Splat_By_Spider from any state that uses them. No param 54
//      rule: a blinded victim is never knocked out by the splat states.
//      UNKNOWN: gss_webblindloop in the GANG_SKIN packs has no pose samples
//      (frame count 0xFFFFFFFF), so its length, and therefore when the 0.5
//      phase is reached, is not recoverable; other machines use a real loop
//      (gbs_webblindloop 1.667 s, gftbb_webblindloop 0.733 s).
//    The hit-react state's activate (0x6AF3C0) picks the victim's bark:
//    THUG_WBEY when the reaction category is Fd_Web_Splat_By_Spider
//    (0x6AF75E), THUG_TDMG otherwise, through the universal_soldier inode
//    (0x6AD2E0): spoken only when its cooldown +0x74 is <= 0, which it then
//    sets to 5.0 (0x6AD332). VERIFIED; the countdown of +0x74 is UNKNOWN.
//
//    Effects (VERIFIED, not U03 combat): FX_SPIDEY_WEBSPLAT
//    (fx_spidey_websplat.ent) is referenced only by PK_S02_WORKOUT /
//    S02_IGC5_PACK (the S02 cutscene), never by the hero. The web marks
//    "spdywebsplatter" / "websplat_crnr" are world fx caches
//    (activate_web_splats 0x54ABE0 / 0x54AC80: 15.0, 0.33, 0.5, 5 slots)
//    spawned 0.1 m off a surface by 0x44C3B0 / 0x44C430, called only from
//    the web-zip anchor code (0x46BB84, 0x46BCE8, 0x46BD04).
//
// 6. What ends a hit reaction, VERIFIED (0x6B00F0, hit-react frame_advance,
//    once the state reports done through vt+0x40): subdual_defeat
//    (0x4C8B90: subdual > 1e-4 and hit points < 1e-4) -> AI state
//    "subdued" (0x6B0130); else hit points <= 0 (0x48C960 false) -> AI
//    state "unconscious" (0x6B0157); else none. The victim ALS turns the
//    category SUBDUED into fall_subdued -> lie_subdued (gss_lieground), and
//    lie_subdued -> lie_subdued_ragdoll on param 54 in [3.9, 4.1]; that
//    lying, subdued thug is the closest retail match to "pinned".

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "world/combo_system.h"

namespace openusm::world::web {

// retail_hash (0x501BE0) of the names above; asserted in the tests.
inline constexpr std::uint32_t kFdWebTie = 0x844EB108u;
inline constexpr std::uint32_t kAirWeb = 0x2803B839u;
inline constexpr std::uint32_t kFdWebPunch = 0xD27D7904u;
inline constexpr std::uint32_t kFdWebKick = 0x0E1FE2C8u;
inline constexpr std::uint32_t kFdWebGrab = 0x0E1DD742u;
inline constexpr std::uint32_t kWebToPole = 0xC59B532Fu;
inline constexpr std::uint32_t kFdWebYank = 0x0E276F79u;

inline constexpr std::uint32_t kFdWebTieBySpider = 0x69F62608u;
inline constexpr std::uint32_t kWebPunchBySpider = 0x058A4C7Bu;
inline constexpr std::uint32_t kWebKickBySpider = 0x45BAA85Fu;
inline constexpr std::uint32_t kWebGrabBySpider = 0x10E7FD59u;
inline constexpr std::uint32_t kWebPoleBySpider = 0xE2980A6Du;
inline constexpr std::uint32_t kWebYankBySpider = 0x22BA8650u;

// Section 5 (web splat). The hero category and its dangling destination
// state, the victim category, its three states and the barks.
inline constexpr std::uint32_t kFdWebSplat = 0xD2B0FBEAu;
inline constexpr std::uint32_t kFdWebSplatHeroState = 0x3B1FB6ACu;  // "FdWebSplat"
inline constexpr std::uint32_t kFdWebSplatBySpider = 0x2314F36Au;
inline constexpr std::uint32_t kFdWebSplatBySpiderStart = 0x4215B9DCu;
inline constexpr std::uint32_t kFdWebSplatBySpiderLoop = 0x400C4248u;
inline constexpr std::uint32_t kFdWebSplatBySpiderEnd = 0xBC1F48E5u;
inline constexpr std::uint32_t kThugWebbedBark = 0xE8BCD42Eu;   // "THUG_WBEY", string 0x8A4A64
inline constexpr std::uint32_t kThugDamageBark = 0xE8BB3883u;   // "THUG_TDMG", string 0x8A4A58
// FdWebSplatBySpiderLoop's only rule: param 93 (unwrapped phase) in [0.5, 100].
inline constexpr float kSplatLoopExitPhase = 0.5f;

// Combo input slot the web button occupies (0x4463F0 slot 4) and the hold
// time that sets its "held" bit (0x871BD4). VERIFIED (combo_system.h).
inline constexpr std::size_t kWebButtonSlot = 4;
inline constexpr float kHeldSeconds = 0.2f;

enum class WebMove : std::uint8_t { None, Tie, AirWeb, Punch, Kick, Grab, Pole, Yank };

// The web move an ALS category belongs to (None for any other category).
[[nodiscard]] WebMove web_move_for_category(std::uint32_t category) noexcept;
// The victim category the retail data sends for a web move (0 for None).
[[nodiscard]] std::uint32_t victim_category(WebMove move) noexcept;
[[nodiscard]] const char* web_move_name(WebMove move) noexcept;

// The web button as the controller samples it: a press is "triggered" on its
// first frame; while down it is "held" once hold_time >= 0.2 s.
[[nodiscard]] combo::ButtonSample web_button(bool pressed_this_frame, bool down, float hold_time) noexcept;

// ---------------------------------------------------------------------------
// The web between his hand and his target (class 0x6B71F0, update 0x6B69C0).
// WEB_START (0x4474B0 -> 0x697550) puts a new one on the named hand, WEB_END
// (0x4475C0 -> 0x68FA60) lets it go; two slots at +0x348/+0x34C are keyed by
// node (0x697555..0x6978CC) and the measured clips name only the hands.
// It is a straight line that grows from the hand to the target in 0.133 s.
// Let go, its near end runs to the target in the same time and it is gone. The
// far end is on the target's BIP01 SPINE1, or 10 m in front of him without one.
// VERIFIED.
inline constexpr float kStrandSeconds = 0.133f;  // 0x937D7C
inline constexpr float kStrandReach = 10.0f;     // 0x6976C9

// The PC levels have no line anchors marked as poles. Use the high tip
// of a visible street lamp's arm or a power pole's crossbar instead.
// Viewer approximation: leave room for the character below the web and
// pull him up over the remaining animation, while his ALS owns recovery.
using Point = std::array<float, 3>;
struct PoleTether {
    Point tip{}, feet{};
    float remaining = 0;
    [[nodiscard]] Point pull(const Point& from, float dt) noexcept;
};
[[nodiscard]] std::optional<PoleTether> pole_tether(const Point& from, const Point& tip, float seconds) noexcept;

struct WebStrand {
    bool live = false, released = false;
    float seconds = 0;           // since WEB_START, then since WEB_END
    std::array<float, 3> end{};  // the last place of the target (0x6B69C0)
    explicit operator bool() const noexcept { return live; }
    // The two ends in the world, for a hand at `hand`.
    [[nodiscard]] std::array<std::array<float, 3>, 2> line(const std::array<float, 3>& hand) const noexcept;
};
struct HandStrands {
    WebStrand left, right;
    // `ahead`: where a strand without a target ends, fixed when it starts.
    void signal(std::uint32_t event, std::uint32_t node, const std::array<float, 3>& ahead = {}) noexcept;
    // One frame. `target`: the bone they end on, if he has a target. Out of a
    // move every strand is let go (0x6972E0).
    void step(float dt, bool in_move, const std::array<float, 3>* target) noexcept;
    [[nodiscard]] bool active() const noexcept { return left.live || right.live; }
};

// Victim side.
// ---------------------------------------------------------------------------

// Clip lengths of the victim's web states, seconds.
struct WebVictimClips {
    float tie_start = 0.0f;   // gss_webtrap2
    float trap_loop = 0.0f;   // gss_webtrap (looping)
    float trap_break = 0.0f;  // gss_webtrapbreak
    float punch = 0.0f, kick = 0.0f, grab = 0.0f, yank = 0.0f;
    // Fd_Web_Splat_By_Spider (section 5). A length <= 0 is UNKNOWN (a clip
    // with no pose samples): the loop then never reaches its exit phase.
    float splat_start = 0.0f;  // gss_webblindhit
    float splat_loop = 0.0f;   // gss_webblindloop
    float splat_break = 0.0f;  // gss_webblindbreak
};
// GANG_SKIN_BASE's clips (CITY_SKINHEAD_THUG bank), VERIFIED PCANIM_REAL_CORPUS.
[[nodiscard]] WebVictimClips gang_skin_clips() noexcept;

// Which of the web reaction categories the victim's ALS machine defines.
struct WebVictimCategories {
    bool tie = false, punch = false, kick = false, grab = false, yank = false, pole = false;
    bool splat = false;  // Fd_Web_Splat_By_Spider
    [[nodiscard]] bool has(std::uint32_t category) const noexcept;
};
[[nodiscard]] WebVictimCategories categories_from(const std::vector<std::uint32_t>& als_categories) noexcept;

enum class WebVictimState : std::uint8_t {
    Free,        // not in a web state
    TieStart,    // FdWebTieBySpiderStart
    Trapped,     // FdWebTieBySpiderLoop (Web_Recover)
    Breaking,    // FdWebTieBySpiderEnd (Web_Recover)
    Punched,     // WebPunchBySpider
    Kicked,      // WebKickBySpider
    Grabbed,     // WebGrabBySpider
    Yanked,      // WebYankBySpider
    Unconscious, // fall_unconscious / lie_unconscious (left to the caller)
    SplatStart,  // FdWebSplatBySpiderStart (blinded)
    SplatLoop,   // FdWebSplatBySpiderLoop
    SplatBreak,  // FdWebSplatBySpiderEnd
};

class WebbedVictim {
public:
    WebbedVictim() = default;
    WebbedVictim(const WebVictimCategories& categories, const WebVictimClips& clips) noexcept
        : categories_(categories), clips_(clips) {}

    // A reaction request (the move's results.field_8). Returns false, and
    // changes nothing, when the victim's machine lacks the category or the
    // category is not a web reaction. A machine with no tie category accepts
    // the strike categories without entering a web state (VENOM: VenHitFd).
    bool request(std::uint32_t category) noexcept;
    // One frame. `param54` is the victim's ALS param 54.
    void step(float dt, float param54) noexcept;
    void clear() noexcept { state_ = WebVictimState::Free; time_ = phase_ = 0.0f; }

    [[nodiscard]] WebVictimState state() const noexcept { return state_; }
    // In any web state (the victim's own behaviour is suspended).
    [[nodiscard]] bool webbed() const noexcept {
        return state_ != WebVictimState::Free && state_ != WebVictimState::Unconscious;
    }
    [[nodiscard]] float time_in_state() const noexcept { return time_; }
    // Unwrapped clip phase of the current state (param 93): time / clip length.
    [[nodiscard]] float phase() const noexcept { return phase_; }
    [[nodiscard]] float state_length() const noexcept;
    [[nodiscard]] const WebVictimCategories& categories() const noexcept { return categories_; }

private:
    void enter(WebVictimState state) noexcept { state_ = state; time_ = phase_ = 0.0f; }

    WebVictimCategories categories_{};
    WebVictimClips clips_{};
    WebVictimState state_ = WebVictimState::Free;
    float time_ = 0.0f;
    float phase_ = 0.0f;
};

// Seconds a victim with no other input stays tied after a tie request:
// start + one full loop + break.
[[nodiscard]] float tie_hold_seconds(const WebVictimClips& clips) noexcept;

// Seconds a victim stays blinded by a splat: start + half a loop + break, or
// nullopt when the loop length is UNKNOWN (section 5).
[[nodiscard]] std::optional<float> splat_hold_seconds(const WebVictimClips& clips) noexcept;

// ---------------------------------------------------------------------------
// The hit-react state (activate 0x6AF3C0, frame_advance 0x6AFAD0), VERIFIED.
// ---------------------------------------------------------------------------

// Inputs of the param 54 write. Field names give the retail offsets.
struct ReactionParam54Input {
    bool has_damage_interface = true;  // actor vt+0x114
    float hit_points = 0.0f;           // damage interface +0x1FC
    float subdual = 0.0f;              // damage interface +0x21C
    // State +0x48, set by activate (0x6AF6DC) when the reaction was found in
    // the combat inode (vt+0xEC index >= 0) and state +0x78 is 1. +0x78 lies
    // in the record copied to +0x50 (0x48CB00). INFERENCE: a subdue-mode
    // reaction such as the web tie; the field's meaning is UNKNOWN.
    bool subdue_reaction = false;
    // State +0x1C, compared with 4.5 (double 0x8A4A88) when the reaction is
    // not a subdue reaction. Meaning UNKNOWN.
    float state_1c = 0.0f;
    // vt+0x124 is true and the vt+0x128 object's +0x120 is non-zero.
    // INFERENCE: a ragdoll is ready (the victim ALS enters
    // lie_subdued_ragdoll on 54 = 4).
    bool ragdoll_ready = false;
};
// The value written to ALS param 54 (0x6AFC9D), or nullopt when nothing is
// written (no damage interface): 2 when hit points <= 0; otherwise 3 or 4
// (ragdoll) for a subdue reaction with subdual > 0, or for any other
// reaction while state_1c < 4.5; else 0.
[[nodiscard]] std::optional<float> reaction_param54(const ReactionParam54Input& in) noexcept;

// The AI state the hit reaction hands over to once it is done (0x6B00F0).
enum class ReactionEnd : std::uint8_t { None, Subdued, Unconscious };
[[nodiscard]] ReactionEnd reaction_end_state(bool has_damage_interface, float hit_points, float subdual) noexcept;

// The victim's bark for a reaction category (0x6AF71A..0x6AF839) and the
// universal_soldier cooldown gate (0x6AD2E0): returns the bark hash and
// sets `cooldown` to 5.0, or 0 when the cooldown is still > 0 (or NaN).
// The inode's own readiness test (0x6CFCF0) is the caller's.
[[nodiscard]] std::uint32_t reaction_bark(std::uint32_t reaction_category, float& cooldown) noexcept;
inline constexpr float kBarkCooldownSeconds = 5.0f;  // 0x6AD332 0x40A00000

}  // namespace openusm::world::web

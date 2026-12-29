#pragma once

// Comic-book on-screen effects: the combo words HUD, the melee impact burst,
// and the onomatopoeia ("BLAM", "BOOM", "RATATAT", "SPING", ...) carried by
// effect entities. Ported from the PC executable (USM.exe, image base
// 0x400000) and from the shipped packs. Evidence labels:
// VERIFIED = read from the disassembly or measured in the corpus;
// INFERENCE = argued from names or usage; UNKNOWN = not recovered and never
// defaulted here.
//
// ---------------------------------------------------------------------------
// 1. Combo words (HUD panel COMBO_WORDS, PANEL resource in every hero pack)
// ---------------------------------------------------------------------------
// VERIFIED, PC_EXE:
//   Init 0x647A40: UnmashPanelFile("combo_words", layer 6) (0x89A18C); the
//     seven FEText "combo_word_01".."combo_word_07" (0x89A17C..0x89A11C) get
//     global text ids 408..414 (push 0x198..0x19E), SetNoFlash(200,200,200,
//     255) and SetShown(false); then the slot in +0x24 (if 0..6) is hidden.
//   Show 0x628070(i): word[i]->SetShown(true), then restarts the panel's
//     PanelAnimFile (+0x4: +0x18 = +0x1C = +0x28 = +0x24 = 0, +0x20 = +0x14,
//     +0x2C = 0, +0x2D = 1; every child vt+0x20(1)).
//   Hide 0x615B30: word[+0x24]->SetShown(false) when +0x24 is 0..6.
//   Update 0x633630(dt), called every frame from the in-game frontend update
//     (0x641803, igofrontend +0x48):
//       a. nothing at all while the panel is not loaded (+0x0 == 0);
//       b. the panel updates (0x62E4D0);
//       c. timer +0x28 -= dt only while timer > 0.0 (0x871780); no clamp;
//       d. hero = world +0x230 (0x95C770); none -> stop here;
//       e. v = hero ai core -> inode "combat_inode" (0x9583F8, 0x6A3390)
//          vt+0x68 = 0x43FC70 = combat_inode +0x54, the player's VARIETY
//          (world/combo_system.h ComboState::variety(): +3 target change,
//          +2 button change, reset to 0 when the combo ends);
//       f. i = -1 - ftol(v * -0.36363637)   (0x8959CC; 0x822160 truncates
//          toward zero), i.e. i = trunc(v * 4/11) - 1; i > 6 -> 6;
//       g. i >= 0 and i != shown: hide shown, show i, shown = i,
//          timer = 1.5 (0x6336EF, 0x3FC00000);
//          i == -1, shown != -1 and timer <= 0: hide shown, shown = -1;
//          otherwise nothing (a word is held while v keeps its tier).
//   So a word appears at variety 2.75 / 5.5 / 8.25 / 11 / 13.75 / 16.5 /
//   19.25 (word 1..7), and stays up at least 1.5 s after it was shown.
//
// ---------------------------------------------------------------------------
// 2. Melee impact (combat_state, vtable 0x87AFC0)
// ---------------------------------------------------------------------------
// VERIFIED, PC_EXE: combat_state activate (0x4721E0) registers, besides the
// hit-window callbacks of world/combat_hits.h, the animation signals
//   FX_SMALL (string_hash global 0x95A940) -> 0x447430
//   FX_BIG   (0x95A974)                    -> 0x447470
// The two callbacks are byte-for-byte the same body: set +0xFC = 1 ("impact
// pending") and, when the signal's string_hash parameter names a child node
// of the actor (0x55E840 -> 0x4CCC90), store that node in +0xC0 (an
// unresolved name leaves +0xC0 unchanged). The ATTACK / ANIM_ACTION callback
// (0x456390) does the same at its end when +0xF9 == 0. There is NO small/big
// distinction in the combat_state: FX_SMALL and FX_BIG are indistinguishable
// after the callback.
// Consumers of the pending impact:
//   0x456B3A (combat_state frame 0x456AD0): when +0xF8 is set and the current
//     move's results_field_28 (move+0x2C) is 0..3 or 13, it sends
//     0x4476B0(owner, target entity, node world position): 0x4F0C90 builds
//     an impact message {owner, target, type 1, scale 1.0, position} and
//     hands it to the OWNER entity's handler ([entity+0x38]+0x28, vt+0x34,
//     code 5); with no handler it goes to the global effect 0x95A5E8
//     (0x4F0C30 -> 0x4E9DA0). Then +0xF8 = 0.
//   0x468CB9 (combat_state, check_for_hits family): +0xFC set and a target
//     -> +0xFC = 0 and 0x4F0D50(owner, target, node position, 1.0, 0): the
//     same message with type 2; then +0xFA = 1.
//   0x456C63: +0xFC (and move +0x94 != 4) feeds 1.0 to 0x64E6A0 (+0xFA gives
//     -1.0): a number pushed on the script thread being built at 0x96BB54.
//     It is not the controller rumble (world/rumble.h). +0xFC = 0.
// Which particle system the owner's handler spawns for the impact message:
//   the handler object is the entity's sound_and_pfx_interface (entity+0x38);
//   the body that maps code 5 to a system is UNKNOWN. What IS measured (VERIFIED, corpus) is that
//   every fighter entity embeds exactly one generic hit system, listed in
//   kMeleeImpactBySource below (Spider-Man: effects/aeps/fx_genhit_med,
//   thugs and bosses: effects/aeps/fx_genhit_sm, Venom also fx_vnm_hit_med,
//   Rhino fx_rhino_hit). venom_s01 (S01_GAMEPLAY_PACK) embeds none, so in S01
//   only Peter's blows have a system (VERIFIED, corpus). INFERENCE: the attacker's embedded system is the one
//   played at the impact node, because the message goes to the owner.
// The emitters of fx_genhit_med / fx_genhit_sm are, in order (VERIFIED,
// material table of the entity): fx_hit_02, fx_sm_sense, fx_halo_09,
// fx_hit_05, fx_hit_05. FX_HIT_02 and FX_HIT_05 are therefore NOT "light" and
// "heavy" variants: both are drawn by every impact (the viewer's
// light/heavy split is not retail).
// Emitter size, lifetime, fade, colour, count and camera facing: UNKNOWN.
// They live in the AEPS emitter records (0x6F0-byte records inside the
// entity; sampled tables at record +0x290 (24 x RGBA float4), +0x440 (8 x
// float4, picked per particle by the AEPS LCG 0x93AD40 * 0x41C64E6D, top 3
// bits, read by the renderer at 0x75CC7B), +0x4C0 (16 x float4)), whose
// format and the AEPS update are not decoded. Nothing here invents them.
//
// ---------------------------------------------------------------------------
// 3. Onomatopoeia in effect entities (gunfire and bullet hits)
// ---------------------------------------------------------------------------
// VERIFIED, corpus: the comic words are emitter MATERIALS of effect entities
// (resource_key type 4), never referenced by the exe. See kComicEffects.
// The weapon entity (e.g. cop_pistol in CITY_FAT_COP) carries an effect
// table keyed by the events FIRE / RICOCHET / BODYHIT (VERIFIED, data); the
// effect entities FX_MUZ* / FX_BULLETHIT / FX_BULLETHIT_CHARACTER ship in the
// same packs. The binding is per weapon and has two forms (VERIFIED,
// world/enemy_weapon): a cached_special_effect record of the item names the
// effect entity itself (FX name at record +0x08: merc_pistol PISTOLMUZFX,
// shotguns FX_MUZSHOTGUN), or the script it names (weapon_script, type 15)
// answers the event: its muzzle_effect / ricochet_effect / body_effect show
// the entities its constructor created (cop_pistol fx_muzrevolver /
// fx_bullethit / fx_bullethit_character) and ricochet_effect also calls
// create_decal (fx_bullet_hole 20 s, fx_scorch_decal 10 s, or a pool of 10).
// Which weapon shows which, PCPACK_DIRECTORY over every item:
//   script: cop_pistol fx_muzrevolver; fou_SMG, merc_24mmAR, rich_fullauto
//     fx_muzpistol; all four fx_bullethit on a wall and fx_bullethit_character
//     on a body. SABLE_MERCENERGYRIFLE, shield_energyrifle and
//     sable_mercstunrifle fx_nrg_muzrifle, fx_nrghit and, on
//     Venom, fx_vnm_nrghit;
//   record: SABLE_MERCSHOTGUN, skins_combatshotgun, skins_soshotgun
//     fx_muzshotgun / fx_bullethit_character; SABLE_DARTGUN fx_muztranq /
//     fx_genhit_sm; sable_energyblaster_st fx_muzpistol / fx_bullethit;
//     merc_pistol PISTOLMUZFX / PISTOLHITBODY; rich_pistol PISTOLMUZFX /
//     fx_bullethit_character; the merc_ and rich_ energy
//     weapons fx_nrg_muzrifle / fx_nrghit. No item names an effect for a
//     ricochet: a gun without a script leaves no mark on a wall.
//
// ---------------------------------------------------------------------------
// 4. Cutscene words
// ---------------------------------------------------------------------------
// VERIFIED, corpus: BLAM, WHAM, WHAMFRAG, KABOOM, BLAMRED, VENOM_BLAM,
// BOOM_TEXT, SPLAT, BOOM_GRADIANT, AAGGHH_TEXT, FUMP_TEXT, FWWPT_TEXT,
// M_BOOM, O_BOOM, B_BOOM, FX_SNIKT, FX_SNAP are textures of IGC / scene packs
// only (kCutsceneWords). Where a referencing resource was located it is a
// SCENE_ANIM (key type 26): S03_RHRM_TAM5, S11_DfSb_IGC3, S05_SKCS_IGC2_02,
// V01_FDTM_IGC1_01, VEN_SPIDEY_TRANS. They are played by the cutscene, not
// by gameplay (every word with its cut: world/comic_page.h). BADABOOM (GAME.PCPACK) is an NGL font (key type 17), not an
// effect.

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace openusm::world::comic_fx {

enum class Evidence : std::uint8_t { Verified, Inference, Unknown };

// ---------------------------------------------------------------------------
// Combo words
// ---------------------------------------------------------------------------
inline constexpr std::int32_t kComboWordCount = 7;              // 0x647B5A loop of 7
inline constexpr std::uint32_t kComboWordFirstTextId = 408;     // 0x198, ids 408..414
inline constexpr float kComboWordVarietyScale = -0.36363637f;   // 0x8959CC
inline constexpr float kComboWordHoldSeconds = 1.5f;            // 0x6336EF 0x3FC00000
inline constexpr std::array<std::uint8_t, 4> kComboWordNoFlashRgba{200, 200, 200, 255};  // 0x647B43

// 0x6336B7..0x6336CC: -1 - ftol(variety * -0.36363637), clamped above to 6.
// -1 means "no word"; values below -1 cannot occur for variety >= 0 and are
// returned unchanged (retail then does nothing).
[[nodiscard]] std::int32_t combo_word_index(float variety) noexcept;

// Global text id of word i (0..6).
[[nodiscard]] constexpr std::uint32_t combo_word_text_id(std::int32_t i) noexcept {
    return kComboWordFirstTextId + static_cast<std::uint32_t>(i);
}

struct ComboWordsState {
    std::int32_t shown = -1;  // +0x24
    float timer = 0.0f;       // +0x28
};

// What the HUD must do this frame. hide/show are word indices 0..6 or -1.
// When show >= 0 the panel animation is restarted (0x628070).
struct ComboWordsAction {
    std::int32_t hide = -1;
    std::int32_t show = -1;
};

struct ComboWordsInput {
    float dt = 0.0f;
    bool panel_loaded = true;  // +0x0 != 0
    bool hero_present = true;  // world +0x230 != 0
    float variety = 0.0f;      // the hero's combat_inode +0x54
};

// 0x633630, once per frame.
[[nodiscard]] ComboWordsAction update_combo_words(ComboWordsState& state, const ComboWordsInput& input) noexcept;

// Seconds since the word on screen was shown: the clock of its panel animation
// (restarted by 0x628070 when the word changes; the hold timer starts with it).
[[nodiscard]] inline float combo_word_seconds(const ComboWordsState& state) noexcept {
    return state.shown < 0 ? 0.0f : kComboWordHoldSeconds-state.timer;
}

// ---------------------------------------------------------------------------
// Melee impact marker (combat_state +0xFC / +0xC0)
// ---------------------------------------------------------------------------
// Animation signal names (string_hash globals 0x95A940 / 0x95A974).
inline constexpr std::string_view kSignalFxSmall = "FX_SMALL";
inline constexpr std::string_view kSignalFxBig = "FX_BIG";

struct ImpactMarker {
    bool pending = false;                 // +0xFC
    std::optional<std::uint32_t> node;    // +0xC0, the named child (as its name hash)
};

// 0x447430 (FX_SMALL) == 0x447470 (FX_BIG): pending = true; the node is
// replaced only when the signal's parameter resolves to a child of the actor.
void on_fx_signal(ImpactMarker& marker, std::optional<std::uint32_t> resolved_node) noexcept;

// Impact message types sent to the owner's effect handler.
enum class ImpactMessage : std::uint8_t {
    ComboFrame = 1,   // 0x4476B0 -> 0x4F0C90 from the combat frame 0x456B3A
    HitCheck = 2,     // 0x4F0D50 from 0x468CB9
};

// 0x456B44..0x456B53: the combat-frame impact fires only for these
// results_field_28 values of the current move (move +0x2C).
[[nodiscard]] constexpr bool combo_frame_impact_move(std::int32_t results_field_28) noexcept {
    return (results_field_28 >= 0 && results_field_28 <= 3) || results_field_28 == 13;
}

// ---------------------------------------------------------------------------
// Catalogue (corpus, VERIFIED unless the field says otherwise)
// ---------------------------------------------------------------------------
inline constexpr std::size_t kMaxEmitters = 8;

enum class Trigger : std::uint8_t {
    MeleeImpact,      // impact message of a melee hit (binding INFERENCE)
    Block,            // fx_genblock_sm (event name "block" in the entity; binding UNKNOWN)
    GunFire,          // weapon event FIRE (binding INFERENCE)
    BulletRicochet,   // weapon event RICOCHET (binding INFERENCE)
    BulletBodyHit,    // weapon event BODYHIT (binding INFERENCE)
    ScriptedOrUnknown,
};

struct EffectSpec {
    std::string_view name;                       // particle system / effect entity
    Trigger trigger;
    Evidence trigger_evidence;
    std::array<std::string_view, kMaxEmitters> materials;  // emitter materials, entity order
    std::size_t material_count;
    std::string_view word;                       // onomatopoeia texture, empty if none
    std::string_view example_pack;               // a pack that carries it (corpus test)
};

// Effect entities / embedded systems with a comic burst or word.
extern const std::array<EffectSpec, 14> kComicEffects;

// Which embedded melee hit system each fighter entity carries (VERIFIED: the
// entity contains the string "effects/aeps/<system>").
struct MeleeSource {
    std::string_view entity;   // the character entity (resource_key type 4)
    std::string_view pack;
    std::string_view system;   // e.g. "fx_genhit_med"
    std::string_view second;   // a second hit system if any (Venom), else empty
};
extern const std::array<MeleeSource, 9> kMeleeImpactBySource;

[[nodiscard]] const EffectSpec* find_effect(std::string_view name) noexcept;
// The hit system embedded in the attacker's entity (case-insensitive name),
// or nullptr when the entity is not catalogued.
[[nodiscard]] const MeleeSource* melee_source(std::string_view entity) noexcept;

struct CutsceneWord {
    std::string_view texture;
    std::string_view pack;
};
extern const std::array<CutsceneWord, 17> kCutsceneWords;

}  // namespace openusm::world::comic_fx

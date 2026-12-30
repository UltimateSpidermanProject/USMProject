#pragma once

// Retail unlockables: the unlock flags, the CHUCK rules that set them, and
// the tables the pause-menu unlockables screens read. Evidence tags follow
// Evidence (VERIFIED = read from USM.exe / the retail bytecode; INFERENCE;
// UNKNOWN). Addresses are PC USM.exe (image base 0x400000). Script word
// offsets are CHUCK code words of the CITY_ARENA executable (CITY_ARENA.PCPACK,
// key type 15); the same bodies are in the combat-tour, race and city-event
// executables (scanned, identical writers).
//
// ---------------------------------------------------------------------------
// Where the state lives (VERIFIED, script_gv "master", GAME.PCPACK type 42)
// ---------------------------------------------------------------------------
// The unlock flags are six float arrays of the game-variable block, so they are
// saved with the rest of the game variables. A flag is "unlocked" when it is
// exactly 1.0 (0x625780 / 0x614AC0: `cmp [arr+i*4],0x3F800000`).
//   gv_unlockable_chars     +0x4BC  40   (character viewer)
//   gv_unlockable_concept   +0x55C  19   (concept art packs M01..M19)
//   gv_unlockable_landmark  +0x5A8  15   (landmarks)
//   gv_unlockable_covers    +0x5E4  79   (comic covers)
//   gv_unlockable_costumes  +0x720   6   (alternate costumes)
//   gv_unlockable_platinum  +0x738   7   (limited-edition audio)
// The shared variable g_unlockables_entered (+0x358 of script_sv master) is
// 1 while the pause menu shows the unlockables (clear_missions_for_unlockables).
//
// UnlockState is the module the save code serialises: it is a plain copy of
// those six arrays, in game-variable order, with their byte offsets exposed.

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace openusm::world::unlock {

struct GvArray {
    const char* name;
    std::uint32_t offset;  // byte offset in script_gv master
    std::size_t count;
};

inline constexpr std::size_t kCharacterCount = 40;
inline constexpr std::size_t kConceptCount = 19;
inline constexpr std::size_t kLandmarkCount = 15;
inline constexpr std::size_t kCoverCount = 79;
inline constexpr std::size_t kCostumeCount = 6;
inline constexpr std::size_t kPlatinumCount = 7;

inline constexpr GvArray kGvChars{"gv_unlockable_chars", 0x4BC, kCharacterCount};
inline constexpr GvArray kGvConcept{"gv_unlockable_concept", 0x55C, kConceptCount};
inline constexpr GvArray kGvLandmark{"gv_unlockable_landmark", 0x5A8, kLandmarkCount};
inline constexpr GvArray kGvCovers{"gv_unlockable_covers", 0x5E4, kCoverCount};
inline constexpr GvArray kGvCostumes{"gv_unlockable_costumes", 0x720, kCostumeCount};
inline constexpr GvArray kGvPlatinum{"gv_unlockable_platinum", 0x738, kPlatinumCount};
inline constexpr std::array<GvArray, 6> kGvArrays{kGvChars, kGvConcept, kGvLandmark, kGvCovers, kGvCostumes,
                                                  kGvPlatinum};
inline constexpr std::uint32_t kSvUnlockablesEntered = 0x358;  // g_unlockables_entered, script_sv master

struct UnlockState {
    std::array<float, kCharacterCount> chars{};
    std::array<float, kConceptCount> concept_art{};
    std::array<float, kLandmarkCount> landmark{};
    std::array<float, kCoverCount> covers{};
    std::array<float, kCostumeCount> costumes{};
    std::array<float, kPlatinumCount> platinum{};

    // Exactly 1.0, as the retail readers compare.
    [[nodiscard]] static bool on(float v) noexcept { return v == 1.0f; }
    [[nodiscard]] bool costume(std::size_t i) const noexcept { return i < costumes.size() && on(costumes[i]); }
    [[nodiscard]] bool cover(std::size_t i) const noexcept { return i < covers.size() && on(covers[i]); }
    [[nodiscard]] bool landmark_on(std::size_t i) const noexcept { return i < landmark.size() && on(landmark[i]); }
    [[nodiscard]] bool concept_on(std::size_t i) const noexcept { return i < concept_art.size() && on(concept_art[i]); }

    // Save hooks: the floats of one game-variable array (kGvArrays order).
    [[nodiscard]] float* array(std::size_t gv) noexcept;
    [[nodiscard]] const float* array(std::size_t gv) const noexcept;
    // Copy to / from a full script_gv block image (little-endian floats at the
    // retail offsets). Returns false when the block is too small.
    bool write_to_gv_block(std::vector<std::uint8_t>& block) const;
    bool read_from_gv_block(const std::vector<std::uint8_t>& block);
    [[nodiscard]] std::size_t unlocked(std::size_t gv) const noexcept;
};

// Overrides that 0x625780 (character unlocked?) checks before the flag:
// bytes 0x960E18 and 0x960E1C and developer flag 0x95. Their names are
// UNKNOWN (no string references them); they are cheat/debug switches.
struct CharacterOverrides {
    bool byte_960e18 = false;
    bool byte_960e1c = false;
    bool developer_flag_95 = false;
};
[[nodiscard]] bool character_unlocked(const UnlockState& state, std::size_t index,
                                      const CharacterOverrides& overrides = {}) noexcept;

// ---------------------------------------------------------------------------
// The CHUCK writers (VERIFIED; see unlockables.cpp for the word offsets).
// handle_unlocking(story, notify) (CITY_ARENA words 0x27B0..0x27DF) calls, in
// order: handle_race_unlocking, set_up_tokens, handle_tour_unlocking,
// handle_combo_unlocking, unlock_chars, unlock_concept, handle_costume_unlocking.
// The first four belong to other systems (combat_rules.h ports the combo one).
// ---------------------------------------------------------------------------

// The game variables the unlockables rules read.
struct ProgressInputs {
    float story = 0;                        // handle_unlocking arg 1 (gv_num_current_story)
    float shen_difficulty = 0;              // gv_shen_difficulty            +0x7BC
    float tour_diff_unlocked = 0;           // gv_tour_diff_ulocked          +0x1568
    float story_finished = 0;               // gv_story_finished             +0x03C
    float shens_successfully_completed = 0; // gv_shens_successfully_completed +0x7B8
    std::array<float, 4> token_tally{};     // gv_token_tally[0..3]          +0x1068
    float easy_trick_races = 0;             // gv_easy_trick_races_completed   +0x770
    float medium_trick_races = 0;           // gv_medium_trick_races_completed +0x774
    float hard_trick_races = 0;             // gv_hard_trick_races_completed   +0x778
    float insane_trick_races = 0;           // gv_insane_trick_races_completed +0x77C
    float combat_tours_completed = 0;       // gv_combat_tours_completed     +0x156C
    float torch_race_03_done = 0;           // gv_torch_race_03_done         +0x1064
};

// The ProgressInputs as stored in a script_gv block (story = gv_num_current_story
// +0x28, the value mission_handler passes to handle_unlocking @3786). Missing
// bytes read as 0.
[[nodiscard]] ProgressInputs progress_from_gv_block(const std::vector<std::uint8_t>& block) noexcept;

// The script and the gallery read the same checklist. Counters keep their
// actual totals even past the target. Story and TorchRace are boolean flags.
enum class CostumeGoal { Story, Events, Tokens, TorchRace, CombatTours, Races };
struct CostumeRequirement {
    CostumeGoal kind;
    float value, target;
    [[nodiscard]] bool met() const noexcept { return value >= target; }
};

class CostumeRequirements {
public:
    [[nodiscard]] std::size_t size() const noexcept { return count_; }
    [[nodiscard]] bool empty() const noexcept { return count_ == 0; }
    [[nodiscard]] const CostumeRequirement* begin() const noexcept { return goals_.data(); }
    [[nodiscard]] const CostumeRequirement* end() const noexcept { return begin() + count_; }
    [[nodiscard]] const CostumeRequirement& operator[](std::size_t i) const noexcept { return goals_[i]; }

private:
    friend CostumeRequirements costume_requirements(std::size_t, const ProgressInputs&) noexcept;
    std::array<CostumeRequirement, 6> goals_{};  // one possible row per kind
    std::size_t count_ = 0;
};

// Slots outside the six story costumes have no script requirements.
[[nodiscard]] CostumeRequirements costume_requirements(std::size_t index, const ProgressInputs& in) noexcept;

// unlock_chars(num,num): sets gv_unlockable_chars from the story step and the
// city-event / tour difficulty. Never clears a flag.
void unlock_chars(UnlockState& state, const ProgressInputs& in) noexcept;
// unlock_concept(num,num): sets gv_unlockable_concept from the story step.
void unlock_concept(UnlockState& state, const ProgressInputs& in) noexcept;

// handle_costume_unlocking(num,num). Returns true when the retail script calls
// bring_up_dialog_box_title(22, 1, 175) (lib c0 f31, 0x673240; @279B pushes
// 22, 1, 175 and the argument count 3): body script text 22 "NEW COSTUME
// UNLOCKED!", b = 1 (a statement, no yes/no pair), title script text 175
// "CONGRATULATIONS!". It does so only when `notify` (handle_unlocking arg 2)
// is non-zero and a costume other than costume 3 was newly set this call.
inline constexpr unsigned kScriptTextNewCostumeBody = 22;
inline constexpr unsigned kScriptTextNewCostumeTitle = 175;
bool handle_costume_unlocking(UnlockState& state, const ProgressInputs& in, float notify) noexcept;

// The unlockables part of handle_unlocking, in retail order.
bool handle_unlockables(UnlockState& state, const ProgressInputs& in, float notify) noexcept;

// _init_gv(num) (INIT_GV, GAME.PCPACK words 0x00A4..0x00EE): all seven
// limited-edition entries are set to 1 for every new game.
void init_new_game(UnlockState& state) noexcept;

// NATIVE: every flag the unlockables screens read, set.
void unlock_everything(UnlockState& state) noexcept;

// on_token_pickup(entity,num,num,num,str) (CITY_ARENA words 0x0A5A..0x0DB7):
// the landmark and cover branches. `token` is the picked-up token's name
// (e.g. "MV_TOKEN_07", "CV_TOKEN_54"). Returns the indices set (empty when the
// name is not a landmark/cover token).
std::vector<std::size_t> landmark_token_pickup(UnlockState& state, std::string_view token) noexcept;
std::vector<std::size_t> cover_token_pickup(UnlockState& state, std::string_view token) noexcept;

// ---------------------------------------------------------------------------
// Tables of the unlockables screens (VERIFIED, USM.exe .data).
// ---------------------------------------------------------------------------

// character_viewer: pack suffix per entry, 0x937948 (40 char*). The viewer
// pushes the mission pack "ch_vwr_" + name (0x63FC90) -> CH_VWR_<NAME>.PCPACK.
extern const std::array<const char*, kCharacterCount> kCharacterFiles;
// Panel icon texture per entry (unlock_chars panel quads u_char_icon_NN_0,
// UNLOCKABLES_CHARS_COSTUMES.PCPACK; NN = index + 1).
extern const std::array<const char*, kCharacterCount> kCharacterIcons;
// alternate_costumes: viewer pack suffix per costume, 0x937798 (6 char*).
extern const std::array<const char*, kCostumeCount> kCostumeViewerFiles;
// Hero pack set_hero_costume(str) receives, 0x9377B0 (6 char*), read by the
// costume OnCross 0x625FB0 (+0x114 = selection).
extern const std::array<const char*, kCostumeCount> kCostumeHeroPacks;
// u_cost_icon_NN textures (unlock_costumes panel).
extern const std::array<const char*, kCostumeCount> kCostumeIcons;
// landmarks: 0x9377C8 (15 char*).
extern const std::array<const char*, kLandmarkCount> kLandmarkFiles;
// covers: 0x937808 (79 char*), read 1-based through [i*4+0x937804] (0x64C917).
extern const std::array<const char*, kCoverCount> kCoverFiles;
// limited edition audio streams: 0x93777C (7 char*), read 1-based through
// [i*4+0x93777C] (0x62DDC2). Data/Sound/pc/STREAMS/<NAME>_EN.WBK.
extern const std::array<const char*, kPlatinumCount> kLimitedEditionStreams;

// Global text ids (GLOBALTEXT_<LANG>.PCPACK, globaltext_<LANG>_PS2).
inline constexpr unsigned kTextUnlockables = 309;      // u_mm_unlockables_text (0x645C20)
inline constexpr unsigned kTextFirstItem = 310;        // 0x62D8B7: 0x136 + selection (selection < 5)
inline constexpr unsigned kTextXmenTrailer = 251;      // 0x62D8FD: selection 5
inline constexpr unsigned kTextLimitedEdition = 315;   // 0x62D93D: selection 6
inline constexpr unsigned kTextLocked = 324;           // 0x614333 / 0x614BE0
inline constexpr unsigned kTextFirstCharacter = 325;   // 0x6142E7: 0x145 + index
inline constexpr unsigned kTextFirstCostume = 366;     // 0x614B94: 0x16E + index
inline constexpr unsigned kTextCostumes = 313;         // 0x6469BC (push 0x139)
inline constexpr unsigned kTextLandmarks = 373;        // 0x646E61 (push 0x175)
// 374 + index names the landmark (landmark set_info, push 0x176 + index at
// 0x614EAD; VERIFIED). INFERENCE: 317 + index names the limited-edition entry.
inline constexpr unsigned kTextFirstLandmark = 374;
inline constexpr unsigned kTextCovers = 311;           // u_cov_title_text (covers Init 0x6470E0, push 0x137 at 0x6472D9)
inline constexpr unsigned kTextConceptArt = 312;       // u_conartA_title_text (concept Init 0x647490, push 0x138 at 0x6476A3)
// Concept art set_info 0x615550 (0x6155B0) and the image viewer loader 0x627460:
// 0x185 + index names the mission whose concept art it is.
inline constexpr unsigned kTextFirstMission = 389;
inline constexpr std::size_t kConceptImageLimit = 40;  // 0x627460 cmp 0x28
inline constexpr unsigned kTextFirstLimitedEdition = 317;

// ---------------------------------------------------------------------------
// The unlockables root menu (unlockables_menu, 0x614020; pause menu index 8).
// ---------------------------------------------------------------------------
enum class UnlockScreen : std::uint8_t {
    Root,             // pause menu 8,  0x614020, panel "unlock_menu" (UNLOCKABLES.PCPACK)
    Characters,       // pause menu 10, 0x625670, panel "unlock_chars"
    Costumes,         // pause menu 11, 0x625D70, panel "unlock_costumes"
    ConceptArt,       // pause menu 12, 0x615420
    Covers,           // pause menu 14, 0x6268B0, panel "unlock_covers"
    Landmarks,        // pause menu 15, 0x6260F0, panel "unlock_landmarks"
    ConceptImages,    // concept OnCross 0x62DE00 -> vt 0x894E98, panel "unlock_conartb"
    XmenTrailer,      // selection 5: movie "x_men_trailer" (0x6299E0)
    LimitedEdition,   // pause menu 16, 0x614570, panel "unlock_specialedition"
};

// OnCross 0x62DB20 (jump table 0x62DC38): selection -> screen.
//   0 -> MakeActive(10) characters, 1 -> 14 covers, 2 -> 12 concept art,
//   3 -> 11 costumes, 4 -> 15 landmarks, 5 -> x_men_trailer, 6 -> 16.
[[nodiscard]] std::optional<UnlockScreen> root_selection_target(std::size_t selection) noexcept;
// 0x62D8B1..0x62D942: the title text of the root's selection.
[[nodiscard]] unsigned root_selection_text(std::size_t selection) noexcept;
// 0x645C20 / 0x62D510: 8 slots on a limited-edition disc, else 6; one fewer
// entry is selectable (7 / 5). Limited edition = developer flag 0x48
// (LIMITED_EDITION_DISC) or the disc serial class 2 / 5 (0x5C24C0).
[[nodiscard]] std::size_t root_entry_count(bool limited_edition) noexcept;

// Menu sounds (string pushes): Up/Down "FE_PS_UDScroll" (0x62D9BF / 0x62DAA2),
// root OnCross "FE_PS_Accept" (0x62DB50), OnTriangle "FE_UL_BACK" (0x625437).
inline constexpr const char* kSoundScroll = "FE_PS_UDScroll";
inline constexpr const char* kSoundAccept = "FE_PS_Accept";
inline constexpr const char* kSoundBack = "FE_UL_BACK";

// The carousel: retail moves the icon quads by a fixed row stride and
// re-wraps the one that leaves the column (0x62D6D0 / 0x640070). The panel
// rows are 54 units apart (u_mm_icon_01 y 118, u_mm_icon_02 y 172).
inline constexpr float kCarouselRowStride = 54.0f;

// Character viewer / costume carousel state (the selection only; drawing is
// the viewer's). Up decrements with wrap (0x640180 sets 39 below 0).
struct Carousel {
    std::size_t count = 0;
    std::size_t selected = 0;
    void up() noexcept { if (count) selected = selected ? selected - 1 : count - 1; }
    void down() noexcept { if (count) selected = (selected + 1) % count; }
};

}  // namespace openusm::world::unlock

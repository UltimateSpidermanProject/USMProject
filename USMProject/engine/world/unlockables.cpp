// Retail unlockables. See unlockables.h for the evidence chain. Script word
// offsets are CHUCK code words of CITY_ARENA (CITY_ARENA.PCPACK type 15).

#include "world/unlockables.h"

#include <algorithm>
#include <cstring>
#include <string>

#include "world/combat_rules.h"

namespace openusm::world::unlock {

namespace {

using combat::convert_to_progression_step;

// LNT (CHUCK logical not) on a float cell: true only for 0.0 (and -0.0).
bool lnt(float v) noexcept { return v == 0.0f; }
// BF pops and branches when the cell is 0.0; any other value (NaN included) is true.
bool truth(float v) noexcept { return v != 0.0f; }

float step_of(float story) noexcept { return convert_to_progression_step(story); }

template <std::size_t N>
void set_all(std::array<float, kCharacterCount>& a, const std::array<std::size_t, N>& indices) noexcept {
    for (const auto i : indices) a[i] = 1.0f;
}

}  // namespace

const std::array<const char*, kCharacterCount> kCharacterFiles{
    "alex_ohirn", "beetle_viewer", "boomerang", "carnage", "GMU_cop_fat", "Gang_Mercs_base", "Gang_Mercs_boss",
    "Gang_Mercs_LT", "eddie_brock", "eddie_brock_sr", "electro_nosuit", "electro_suit", "Gang_FTB_base",
    "Gang_FTB_boss", "Gang_FTB_LT", "nick_fury", "green_goblin", "johnny_storm", "kong", "liz_allen", "mary_jane",
    "peter_parker_viewer", "richard_parker", "rhino", "Gang_SRK_base", "Gang_SRK_boss", "Gang_SRK_LT", "sable",
    "GMU_sable_merc", "sharon_carter", "shield_agent", "shocker", "Gang_Skin_base", "Gang_Skin_boss",
    "Gang_Skin_LT", "ultimate_spiderman_vwr", "Toomes", "bolivar_trask_old", "venom_viewer", "wolverine"};

const std::array<const char*, kCharacterCount> kCharacterIcons{
    "u_i_big_alexohirn", "u_i_big_beetle", "u_i_big_bommerang", "u_i_big_carnage", "u_i_big_cop",
    "u_i_big_cyborg_base", "u_i_big_cyborg_boss", "u_i_big_cyborg_lt", "u_i_big_eddiebrock", "u_i_big_eddiedad",
    "u_i_big_elec_nosuit", "u_i_big_elec_suit", "u_i_big_ftb_base", "u_i_big_ftb_boss", "u_i_big_ftb_lt",
    "u_i_big_fury", "u_i_big_greengoblin", "u_i_big_humantorch", "u_i_big_kong", "u_i_big_lizallen",
    "u_i_big_maryjane", "u_i_big_peterparker", "u_i_big_ppdad", "u_i_big_rhino", "u_i_big_rich_base",
    "u_i_big_rich_boss", "u_i_big_rich_lt", "u_i_big_sable", "u_i_big_sable_merc", "u_i_big_sharoncarter",
    "u_i_big_shieldagents", "u_i_big_shocker", "u_i_big_skins_base", "u_i_big_skins_boss", "u_i_big_skins_lt",
    "u_i_big_spidey", "u_i_big_toomes", "u_i_big_trask", "u_i_big_venom", "u_i_big_wolverine"};

const std::array<const char*, kCostumeCount> kCostumeViewerFiles{
    "arachno_man", "peter_parker_viewer", "peter_hooded_viewer", "Ultimate_Spiderman_vwr", "usm_blacksuit",
    "usm_wrestling"};

const std::array<const char*, kCostumeCount> kCostumeHeroPacks{
    "arachno_man_costume", "peter_parker_costume", "peter_hooded_costume", "ultimate_spiderman",
    "usm_blacksuit_costume", "usm_wrestling_costume"};

const std::array<const char*, kCostumeCount> kCostumeIcons{
    "u_i_big_arachnoman", "u_i_big_peterparker", "u_i_big_pphoodie", "u_i_big_spidey", "u_i_big_spideyblack",
    "u_i_big_spideywres2"};

const std::array<const char*, kLandmarkCount> kLandmarkFiles{
    "baxterbldg", "dailybugle", "docstrange", "easttunell", "esam", "esu", "latverian", "midtwnhigh",
    "parkcastle", "parkrhouse", "quenbridge", "reedrich", "stuliberty", "thespot", "trasktower"};

const std::array<const char*, kCoverCount> kCoverFiles{
    "u_cov_01a_cov", "u_cov_01b_cov", "u_cov_01c_cov", "u_cov_02a_cov", "u_cov_02b_cov", "u_cov_03_cov",
    "u_cov_04_cov",  "u_cov_05_cov",  "u_cov_06_cov",  "u_cov_07_cov",  "u_cov_08_cov",  "u_cov_09_cov",
    "u_cov_10_cov",  "u_cov_11_cov",  "u_cov_12_cov",  "u_cov_13_cov",  "u_cov_14_cov",  "u_cov_15_cov",
    "u_cov_16_cov",  "u_cov_17_cov",  "u_cov_18_cov",  "u_cov_19_cov",  "u_cov_20_cov",  "u_cov_21_cov",
    "u_cov_22_cov",  "u_cov_23_cov",  "u_cov_24_cov",  "u_cov_25_cov",  "u_cov_26_cov",  "u_cov_27_cov",
    "u_cov_28_cov",  "u_cov_29_cov",  "u_cov_30_cov",  "u_cov_31_cov",  "u_cov_32_cov",  "u_cov_33_cov",
    "u_cov_34_cov",  "u_cov_35_cov",  "u_cov_36_cov",  "u_cov_37_cov",  "u_cov_38_cov",  "u_cov_39_cov",
    "u_cov_40_cov",  "u_cov_41_cov",  "u_cov_42_cov",  "u_cov_43_cov",  "u_cov_44_cov",  "u_cov_45_cov",
    "u_cov_46_cov",  "u_cov_47_cov",  "u_cov_48_cov",  "u_cov_49_cov",  "u_cov_50_cov",  "u_cov_51_cov",
    "u_cov_52_cov",  "u_cov_53_cov",  "u_cov_54a_cov", "u_cov_54b_cov", "u_cov_55_cov",  "u_cov_56_cov",
    "u_cov_57_cov",  "u_cov_58_cov",  "u_cov_59_cov",  "u_cov_60_cov",  "u_cov_61_cov",  "u_cov_62_cov",
    "u_cov_63_cov",  "u_cov_64_cov",  "u_cov_65_cov",  "u_cov_66_cov",  "u_cov_67_cov",  "u_cov_68_cov",
    "u_cov_69_cov",  "u_cov_70_cov",  "u_cov_71_cov",  "u_cov_72_cov",  "u_cov_73_cov",  "u_cov_74_cov",
    "u_cov_75_cov"};

const std::array<const char*, kPlatinumCount> kLimitedEditionStreams{
    "STANLEE", "SPIDEY_BIO", "VENOM_BIO", "USM_CARNAGE_BIO_V2", "USM_BEETLE_BIO_V2", "TIPSTRICKS", "G4"};

// ---------------------------------------------------------------------------
float* UnlockState::array(std::size_t gv) noexcept {
    return const_cast<float*>(static_cast<const UnlockState*>(this)->array(gv));
}

const float* UnlockState::array(std::size_t gv) const noexcept {
    switch (gv) {
    case 0: return chars.data();
    case 1: return concept_art.data();
    case 2: return landmark.data();
    case 3: return covers.data();
    case 4: return costumes.data();
    case 5: return platinum.data();
    default: return nullptr;
    }
}

bool UnlockState::write_to_gv_block(std::vector<std::uint8_t>& block) const {
    for (std::size_t g = 0; g < kGvArrays.size(); ++g) {
        const auto& gv = kGvArrays[g];
        if (block.size() < gv.offset + gv.count * 4) return false;
        std::memcpy(block.data() + gv.offset, array(g), gv.count * 4);
    }
    return true;
}

bool UnlockState::read_from_gv_block(const std::vector<std::uint8_t>& block) {
    for (const auto& gv : kGvArrays)
        if (block.size() < gv.offset + gv.count * 4) return false;
    for (std::size_t g = 0; g < kGvArrays.size(); ++g)
        std::memcpy(array(g), block.data() + kGvArrays[g].offset, kGvArrays[g].count * 4);
    return true;
}

std::size_t UnlockState::unlocked(std::size_t gv) const noexcept {
    const auto* a = array(gv);
    if (!a) return 0;
    std::size_t n = 0;
    for (std::size_t i = 0; i < kGvArrays[gv].count; ++i) n += on(a[i]) ? 1u : 0u;
    return n;
}

bool character_unlocked(const UnlockState& state, std::size_t index, const CharacterOverrides& o) noexcept {
    // 0x625780: the overrides short-circuit to true before the flag is read.
    if (o.byte_960e18 || o.byte_960e1c || o.developer_flag_95) return true;
    return index < state.chars.size() && UnlockState::on(state.chars[index]);
}

ProgressInputs progress_from_gv_block(const std::vector<std::uint8_t>& block) noexcept {
    const auto at = [&](std::uint32_t offset) {
        float v = 0;
        if (block.size() >= offset + 4) std::memcpy(&v, block.data() + offset, 4);
        return v;
    };
    ProgressInputs in;
    in.story = at(0x28);
    in.shen_difficulty = at(0x7BC);
    in.tour_diff_unlocked = at(0x1568);
    in.story_finished = at(0x3C);
    in.shens_successfully_completed = at(0x7B8);
    for (std::uint32_t i = 0; i < 4; ++i) in.token_tally[i] = at(0x1068 + 4 * i);
    in.easy_trick_races = at(0x770);
    in.medium_trick_races = at(0x774);
    in.hard_trick_races = at(0x778);
    in.insane_trick_races = at(0x77C);
    in.combat_tours_completed = at(0x156C);
    in.torch_race_03_done = at(0x1064);
    return in;
}

// ---------------------------------------------------------------------------
void unlock_chars(UnlockState& state, const ProgressInputs& in) noexcept {
    // CITY_ARENA words 0x1BC9..0x1E34. Each block is
    //   PSH arg1; BSR step; PSH K; BSR step; GT; BF skip; {PSH 1; PSH i;
    //   IDX_STORE; POP gv_unlockable_chars}...
    auto& c = state.chars;
    const float step = step_of(in.story);
    if (step > step_of(2)) set_all(c, std::array<std::size_t, 15>{38, 21, 20, 35, 9, 8, 18, 19, 22, 4, 31, 5, 12, 24, 32});
    if (step > step_of(35)) set_all(c, std::array<std::size_t, 1>{17});            // @1C7C
    if (step > step_of(4)) set_all(c, std::array<std::size_t, 2>{39, 36});         // @1C95
    if (step > step_of(6)) set_all(c, std::array<std::size_t, 2>{23, 0});          // @1CB9
    if (step > step_of(7)) set_all(c, std::array<std::size_t, 2>{27, 28});         // @1CDD
    if (step > step_of(16)) set_all(c, std::array<std::size_t, 5>{11, 10, 15, 30, 37});  // @1D01
    if (step > step_of(9)) set_all(c, std::array<std::size_t, 1>{1});              // @1D46
    if (step > step_of(10)) set_all(c, std::array<std::size_t, 2>{16, 29});        // @1D5F
    if (step > step_of(41)) set_all(c, std::array<std::size_t, 1>{3});             // @1D83
    // @1D9C: PSH gv_shen_difficulty; PSH 1; GE; BF.
    if (in.shen_difficulty >= 1.0f) set_all(c, std::array<std::size_t, 1>{2});
    // @1DB0: shen >= 1 OR tour >= 2 (BF_KEEP / BRA / POP chain).
    if (in.shen_difficulty >= 1.0f || in.tour_diff_unlocked >= 2.0f)
        set_all(c, std::array<std::size_t, 4>{26, 7, 14, 34});
    // @1DF1: shen > 1 OR tour >= 3.
    if (in.shen_difficulty > 1.0f || in.tour_diff_unlocked >= 3.0f)
        set_all(c, std::array<std::size_t, 4>{25, 6, 13, 33});
}

void unlock_concept(UnlockState& state, const ProgressInputs& in) noexcept {
    // CITY_ARENA words 0x1E36..0x2013: step(story) GT/GE step(K) -> concept[i].
    struct Rule { float k; bool ge; std::size_t index; };
    static constexpr std::array<Rule, kConceptCount> kRules{{
        {1, false, 0}, {2, false, 1}, {3, false, 2}, {4, false, 3}, {5, false, 4}, {6, false, 5},
        {7, false, 7}, {8, true, 10}, {9, false, 11}, {10, false, 13}, {11, false, 6}, {15, false, 8},
        {16, false, 9}, {17, false, 12}, {18, false, 14}, {19, true, 15}, {20, false, 16}, {41, false, 18},
        {23, false, 17}}};
    const float step = step_of(in.story);
    for (const auto& r : kRules) {
        const float k = step_of(r.k);
        if (r.ge ? step >= k : step > k) state.concept_art[r.index] = 1.0f;
    }
}

CostumeRequirements costume_requirements(std::size_t index, const ProgressInputs& in) noexcept {
    // CITY_ARENA words 0x2621..0x27AE. All six slots require a finished story
    // (@262A). A zero threshold denotes a test absent from that slot's script.
    struct Rule { float events, tokens, tours, races; bool torch; };
    static constexpr std::array<Rule, kCostumeCount> rules{{
        {90, 90, 8 + 12, 0, false},  // @2756
        {50, 50, 0, 0, true},        // @2698
        {75, 75, 8, 0, false},       // @26CC
        {0, 0, 0, 0, false},         // @262F
        {100, 190, 36, 55, false},   // @2715
        {30, 30, 0, 0, false},       // @266A
    }};
    CostumeRequirements result;
    if (index >= rules.size()) return result;
    const auto& rule = rules[index];
    const auto add = [&](CostumeGoal kind, float value, float target) {
        if (target > 0) result.goals_[result.count_++] = {kind, value, target};
    };
    add(CostumeGoal::Story, truth(in.story_finished) ? 1.0f : 0.0f, 1);
    add(CostumeGoal::Events, in.shens_successfully_completed, rule.events);
    // @2645: ((t0 + t1) + t2) + t3 -> L1.
    const float tokens = ((in.token_tally[0] + in.token_tally[1]) + in.token_tally[2]) + in.token_tally[3];
    add(CostumeGoal::Tokens, tokens, rule.tokens);
    if (rule.torch) add(CostumeGoal::TorchRace, truth(in.torch_race_03_done) ? 1.0f : 0.0f, 1);
    add(CostumeGoal::CombatTours, in.combat_tours_completed, rule.tours);
    // @2704: ((insane + hard) + medium) + easy -> L2.
    const float races = ((in.insane_trick_races + in.hard_trick_races) + in.medium_trick_races) + in.easy_trick_races;
    add(CostumeGoal::Races, races, rule.races);
    return result;
}

bool handle_costume_unlocking(UnlockState& state, const ProgressInputs& in, float notify) noexcept {
    if (!truth(in.story_finished)) return false;  // @262A: BF to the epilogue
    bool newly = false;
    for (const auto index : std::array<std::size_t, kCostumeCount>{3, 5, 1, 2, 4, 0}) {
        if (!lnt(state.costumes[index])) continue;
        const auto goals = costume_requirements(index, in);
        if (!std::all_of(goals.begin(), goals.end(), [](const auto& goal) { return goal.met(); })) continue;
        state.costumes[index] = 1.0f;
        if (index != 3) newly = true;  // @262F: no L0 write for costume 3
    }
    // @2792: L0 AND arg2 -> bring_up_dialog_box_title(22, 1, 175).
    return newly && truth(notify);
}

bool handle_unlockables(UnlockState& state, const ProgressInputs& in, float notify) noexcept {
    // handle_unlocking @27CC, @27D3, @27DA.
    unlock_chars(state, in);
    unlock_concept(state, in);
    return handle_costume_unlocking(state, in, notify);
}

void unlock_everything(UnlockState& state) noexcept {
    state.chars.fill(1);
    state.concept_art.fill(1);
    state.landmark.fill(1);
    state.covers.fill(1);
    state.costumes.fill(1);
    state.platinum.fill(1);
}

void init_new_game(UnlockState& state) noexcept {
    for (auto& v : state.platinum) v = 1.0f;  // INIT_GV @00A4..@00EE
}


std::vector<std::size_t> landmark_token_pickup(UnlockState& state, std::string_view token) noexcept {
    // @0AFE..@0C37: STR_EQ against "MV_TOKEN_01".."MV_TOKEN_15", one IDX_STORE
    // into gv_unlockable_landmark per name (the chain stops at the first match).
    static constexpr std::array<std::size_t, kLandmarkCount> kIndexOfToken{
        5, 13, 4, 0, 6, 1, 2, 7, 9, 10, 11, 8, 14, 3, 12};
    static constexpr std::array<const char*, kLandmarkCount> kNames{
        "MV_TOKEN_01", "MV_TOKEN_02", "MV_TOKEN_03", "MV_TOKEN_04", "MV_TOKEN_05",
        "MV_TOKEN_06", "MV_TOKEN_07", "MV_TOKEN_08", "MV_TOKEN_09", "MV_TOKEN_10",
        "MV_TOKEN_11", "MV_TOKEN_12", "MV_TOKEN_13", "MV_TOKEN_14", "MV_TOKEN_15"};
    for (std::size_t i = 0; i < kNames.size(); ++i) {
        if (token != kNames[i]) continue;
        state.landmark[kIndexOfToken[i]] = 1.0f;
        return {kIndexOfToken[i]};
    }
    return {};
}

std::vector<std::size_t> cover_token_pickup(UnlockState& state, std::string_view token) noexcept {
    // @0C64..@0D98: for (i = 1; i <= 79; ++i) compare the token with
    //   i < 10 ? "CV_TOKEN_0" + i : "CV_TOKEN_" + i (NUM_TO_STR of a whole
    //   float prints no decimals); on a match write and set i = 79 (stop):
    //   i == 1 -> 0,1,2   i == 2 -> 3,4   i < 54 -> i+2   i == 54 -> 56,57
    //   else -> i+3.
    // The loop compares the exact retail string, so "CV_TOKEN_5" or
    // "CV_TOKEN_010" never match.
    std::optional<int> number;
    for (int candidate = 1; candidate <= 79 && !number; ++candidate) {
        const std::string name = (candidate < 10 ? "CV_TOKEN_0" : "CV_TOKEN_") + std::to_string(candidate);
        if (token == name) number = candidate;
    }
    if (!number) return {};
    const int i = *number;
    std::vector<std::size_t> written;
    if (i == 1) written = {0, 1, 2};
    else if (i == 2) written = {3, 4};
    else if (i < 54) written = {static_cast<std::size_t>(i + 2)};
    else if (i == 54) written = {56, 57};
    else written = {static_cast<std::size_t>(i + 3)};
    for (const auto index : written) {
        // Retail IDX_STORE has no bound: indices 79..82 (tokens 76..79, which
        // no retail token carries) would land in gv_unlockable_costumes, the
        // next game variable (0x5E4 + 79*4 == 0x720).
        if (index < kCoverCount) state.covers[index] = 1.0f;
        else if (index - kCoverCount < kCostumeCount) state.costumes[index - kCoverCount] = 1.0f;
    }
    return written;
}

// ---------------------------------------------------------------------------
std::optional<UnlockScreen> root_selection_target(std::size_t selection) noexcept {
    switch (selection) {
    case 0: return UnlockScreen::Characters;     // 0x62DBB6 MakeActive(10)
    case 1: return UnlockScreen::Covers;         // 0x62DBE4 push 0xE
    case 2: return UnlockScreen::ConceptArt;     // 0x62DBE8 push 0xC
    case 3: return UnlockScreen::Costumes;       // 0x62DBDC push 0xB
    case 4: return UnlockScreen::Landmarks;      // 0x62DBE0 push 0xF
    case 5: return UnlockScreen::XmenTrailer;    // 0x62DBEC 0x6299E0("x_men_trailer")
    case 6: return UnlockScreen::LimitedEdition; // 0x62DC13 push 0x10
    default: return std::nullopt;                // ja 0x62DC25: nothing
    }
}

unsigned root_selection_text(std::size_t selection) noexcept {
    if (selection < 5) return kTextFirstItem + static_cast<unsigned>(selection);
    return selection == 5 ? kTextXmenTrailer : kTextLimitedEdition;
}

std::size_t root_entry_count(bool limited_edition) noexcept {
    // span_n = limited ? 8 : 6; the cursor registers span_n - 1 rows.
    return (limited_edition ? 8u : 6u) - 1u;
}

}  // namespace openusm::world::unlock

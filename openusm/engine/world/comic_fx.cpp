#include "world/comic_fx.h"

#include <cstddef>

namespace openusm::world::comic_fx {

std::int32_t combo_word_index(float variety) noexcept {
    // 0x6336B4..0x6336CC. The product of two floats is exact in double, and
    // 0x822160 (_ftol) truncates toward zero, as a C++ cast does.
    const double product = static_cast<double>(variety) * static_cast<double>(kComboWordVarietyScale);
    std::int32_t index = -1 - static_cast<std::int32_t>(product);
    if (index > kComboWordCount - 1) index = kComboWordCount - 1;  // 0x6336C7 cmp esi,6
    return index;
}

ComboWordsAction update_combo_words(ComboWordsState& state, const ComboWordsInput& input) noexcept {
    ComboWordsAction action;
    if (!input.panel_loaded) return action;          // 0x63364B
    if (state.timer > 0.0f) state.timer -= input.dt;  // 0x63365D..0x633674
    if (!input.hero_present) return action;          // 0x633685
    const auto index = combo_word_index(input.variety);
    const auto valid = [](std::int32_t i) { return i > -1 && i < kComboWordCount; };  // 0x615B30
    if (index > -1) {
        if (index != state.shown) {                  // 0x6336D8
            if (valid(state.shown)) action.hide = state.shown;
            action.show = index;                     // 0x628070
            state.shown = index;
            state.timer = kComboWordHoldSeconds;     // 0x6336EF
        }
    } else if (index == -1 && state.shown != -1 && state.timer <= 0.0f) {  // 0x63370C..0x633722
        if (valid(state.shown)) action.hide = state.shown;
        state.shown = -1;                            // 0x63372B
    }
    return action;
}

void on_fx_signal(ImpactMarker& marker, std::optional<std::uint32_t> resolved_node) noexcept {
    marker.pending = true;                    // 0x44743A / 0x44747A: +0xFC = 1
    if (resolved_node) marker.node = resolved_node;  // 0x447464 / 0x4474A4: +0xC0
}

namespace {
constexpr Evidence I = Evidence::Inference;
constexpr Evidence U = Evidence::Unknown;
}  // namespace

// Material order is the entity's own material table (VERIFIED, corpus scan of
// every type-4 resource of the 618 packs).
const std::array<EffectSpec, 14> kComicEffects{{
    {"fx_genhit_med", Trigger::MeleeImpact, I,
     {"fx_hit_02", "fx_sm_sense", "fx_halo_09", "fx_hit_05", "fx_hit_05"}, 5, "", "S03_FX_PACK"},
    {"fx_genhit_sm", Trigger::MeleeImpact, I,
     {"fx_hit_02", "fx_sm_sense", "fx_halo_09", "fx_hit_05", "fx_hit_05"}, 5, "", "S10_P3"},
    {"fx_genhit_lg", Trigger::ScriptedOrUnknown, U,
     {"fx_hit_02", "fx_sm_sense", "fx_hit_05", "fx_hit_01"}, 4, "", "S03_FX_PACK"},
    {"fx_genhit_tiny", Trigger::ScriptedOrUnknown, U,
     {"fx_hit_02", "fx_sm_sense", "fx_hit_01", "fx_hit_01"}, 4, "", "S10_P3"},
    {"fx_vnm_hit_med", Trigger::MeleeImpact, I,
     {"fx_hit_02", "fx_sm_sense", "fx_hit_04", "fx_hit_04", "fx_waterdrops"}, 5, "", "S08_IGC2_PACK"},
    {"fx_rhino_hit", Trigger::MeleeImpact, I,
     {"fx_hit_03", "fx_hit_02", "fx_hit_03", "fx_spark_05"}, 4, "", "S03_RHINO_PACK"},
    {"fx_genblock_sm", Trigger::Block, U,
     {"fx_halfring", "fx_halo_09"}, 2, "", "ULTIMATE_SPIDERMAN"},
    {"fx_muzpistol", Trigger::GunFire, I,
     {"fx_bulletshell", "fx_smoke_01", "fx_muzflash_02", "fx_muzflash", "fx_muzflash", "fx_blam", "fx_spark_08"}, 7,
     "FX_BLAM", "CITY_FTB_GANG"},
    {"fx_muzrevolver", Trigger::GunFire, I,
     {"fx_smoke_01", "fx_muzflash_02", "fx_muzflash", "fx_muzflash", "fx_blam", "fx_spark_08"}, 6,
     "FX_BLAM", "CITY_FAT_COP"},
    {"fx_muzshotgun", Trigger::GunFire, I,
     {"fx_smoke_01", "fx_muzflash_02", "fx_muzflash", "fx_muzflash", "fx_boom", "fx_spark_08"}, 6,
     "FX_BOOM", "CITY_MERC_GANG"},
    {"fx_ratatat", Trigger::GunFire, I, {"fx_ratatat", "fx_ratatat"}, 2, "FX_RATATAT", "CITY_SHIELD_AGENT"},
    {"fx_muztranq", Trigger::GunFire, I,
     {"fx_steam", "fx_hit_03", "fx_nrghit", "fx_nrghit", "fx_tranqtext"}, 5, "FX_TRANQTEXT", "CH_VWR_SABLE"},
    {"fx_bullethit", Trigger::BulletRicochet, I,
     {"fx_hit_01", "fx_bullethit", "fx_bullethit", "fx_spark_08", "fx_sping"}, 5, "FX_SPING", "CITY_FAT_COP"},
    {"fx_bullethit_character", Trigger::BulletBodyHit, I,
     {"fx_hit_01", "fx_bullethit", "fx_bullethit", "fx_spark_08"}, 4, "", "CITY_FAT_COP"},
}};

const std::array<MeleeSource, 9> kMeleeImpactBySource{{
    {"PETER_HOODED", "PETER_HOODED", "fx_genhit_med", ""},
    {"ULTIMATE_SPIDERMAN", "ULTIMATE_SPIDERMAN", "fx_genhit_med", ""},
    {"peter_parker", "PETER_PARKER", "fx_genhit_med", ""},
    {"VENOM", "VENOM", "fx_genhit_med", "fx_vnm_hit_med"},
    {"GANG_SKIN_BASE", "CITY_SKINHEAD_GANG", "fx_genhit_sm", ""},
    {"GANG_MERCS_BASE", "CITY_MERC_GANG", "fx_genhit_sm", ""},
    {"SHOCKER", "CITY_SHOCKER", "fx_genhit_sm", ""},
    {"CARNAGE", "CH_VWR_CARNAGE", "fx_genhit_sm", ""},
    {"RHINO", "S03_RHINO_PACK", "fx_rhino_hit", ""},
}};

const std::array<CutsceneWord, 17> kCutsceneWords{{
    {"BLAM", "S08_IGC2_PACK"},          {"WHAM", "V10_INTRO_CUT"},
    {"WHAMFRAG", "V10_INTRO_CUT"},      {"KABOOM", "V12_IGC"},
    {"BLAMRED", "S11_P4"},              {"VENOM_BLAM", "V01_IGC1_1_PACK"},
    {"BOOM_TEXT", "S05_CUT2_PACK"},     {"SPLAT", "S05_CUT2_PACK"},
    {"BOOM_GRADIANT", "S05_CUT2_PACK"}, {"AAGGHH_TEXT", "PK_V03_THROW_DOWN"},
    {"FUMP_TEXT", "S10_P3"},            {"FWWPT_TEXT", "S10_P3"},
    {"M_BOOM", "S03_TAM5_PACK"},        {"O_BOOM", "S03_TAM5_PACK"},
    {"B_BOOM", "S03_TAM5_PACK"},        {"FX_SNIKT", "V02_CUTSCENE1_PACK"},
    {"FX_SNAP", "V02_CUTSCENE3_PACK"},
}};

namespace {

bool iequal(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        auto x = a[i], y = b[i];
        if (x >= 'A' && x <= 'Z') x = static_cast<char>(x - 'A' + 'a');
        if (y >= 'A' && y <= 'Z') y = static_cast<char>(y - 'A' + 'a');
        if (x != y) return false;
    }
    return true;
}

}  // namespace

const EffectSpec* find_effect(std::string_view name) noexcept {
    for (const auto& e : kComicEffects)
        if (iequal(e.name, name)) return &e;
    return nullptr;
}

const MeleeSource* melee_source(std::string_view entity) noexcept {
    for (const auto& s : kMeleeImpactBySource)
        if (iequal(s.entity, entity)) return &s;
    return nullptr;
}

}  // namespace openusm::world::comic_fx

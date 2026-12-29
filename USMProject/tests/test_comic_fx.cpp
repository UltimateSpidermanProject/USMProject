// Tests for world/comic_fx. The synthetic cases test the software, never the
// format (reference 13). The corpus cases (OPENUSM_CORPUS) check the catalogue
// against the shipped packs and print their own denominators first (reference 48).

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "test_harness.h"
#include "world/comic_fx.h"

using namespace openusm::world::comic_fx;

// ---------------------------------------------------------------------------
// Combo words
// ---------------------------------------------------------------------------

OPENUSM_TEST(ComicFx, combo_word_index_tiers_follow_trunc_of_variety_times_4_over_11) {
    // i = trunc(v * 0.36363637) - 1, capped at 6 (0x6336B4..0x6336CC).
    CHECK_EQ(combo_word_index(0.0f), -1);
    CHECK_EQ(combo_word_index(2.0f), -1);
    CHECK_EQ(combo_word_index(2.7f), -1);
    CHECK_EQ(combo_word_index(2.75f), 0);   // 1.0000000 -> 1
    CHECK_EQ(combo_word_index(3.0f), 0);
    CHECK_EQ(combo_word_index(5.0f), 0);
    CHECK_EQ(combo_word_index(5.5f), 1);
    CHECK_EQ(combo_word_index(8.0f), 1);
    CHECK_EQ(combo_word_index(9.0f), 2);
    CHECK_EQ(combo_word_index(11.0f), 3);   // 4.00000007 -> 4
    CHECK_EQ(combo_word_index(13.0f), 3);
    CHECK_EQ(combo_word_index(14.0f), 4);
    CHECK_EQ(combo_word_index(17.0f), 5);
    CHECK_EQ(combo_word_index(19.0f), 5);   // 6.909 -> 6 -> word 5
    CHECK_EQ(combo_word_index(20.0f), 6);
    CHECK_EQ(combo_word_index(1000.0f), 6);  // cmp esi,6 cap
}

OPENUSM_TEST(ComicFx, combo_word_text_ids_are_408_to_414) {
    CHECK_EQ(combo_word_text_id(0), std::uint32_t{408});
    CHECK_EQ(combo_word_text_id(6), std::uint32_t{414});
    CHECK_EQ(kComboWordCount, 7);
}

OPENUSM_TEST(ComicFx, combo_words_show_hold_switch_and_expire) {
    ComboWordsState s;
    ComboWordsInput in;
    in.dt = 0.5f;
    in.variety = 0.0f;
    auto a = update_combo_words(s, in);
    CHECK_EQ(a.show, -1);
    CHECK_EQ(a.hide, -1);

    in.variety = 3.0f;  // word 0
    a = update_combo_words(s, in);
    CHECK_EQ(a.show, 0);
    CHECK_EQ(a.hide, -1);
    CHECK_EQ(s.shown, 0);
    CHECK_EQ(s.timer, 1.5f);

    in.variety = 5.0f;  // same tier: nothing, timer keeps running
    a = update_combo_words(s, in);
    CHECK_EQ(a.show, -1);
    CHECK_EQ(s.timer, 1.0f);

    in.variety = 6.0f;  // next tier: hide 0, show 1, timer reset
    a = update_combo_words(s, in);
    CHECK_EQ(a.hide, 0);
    CHECK_EQ(a.show, 1);
    CHECK_EQ(s.timer, 1.5f);
    CHECK_EQ(combo_word_seconds(s), 0.0f);  // its panel animation starts here

    in.variety = 0.0f;  // combo ended: held until the timer runs out
    a = update_combo_words(s, in);  // 1.0
    CHECK_EQ(a.hide, -1);
    CHECK_EQ(combo_word_seconds(s), 0.5f);
    a = update_combo_words(s, in);  // 0.5
    CHECK_EQ(a.hide, -1);
    a = update_combo_words(s, in);  // 0.0 -> timer <= 0 hides
    CHECK_EQ(a.hide, 1);
    CHECK_EQ(s.shown, -1);
    a = update_combo_words(s, in);
    CHECK_EQ(a.hide, -1);
    CHECK_EQ(s.timer, 0.0f);  // decremented only while > 0
}

OPENUSM_TEST(ComicFx, combo_words_word_can_drop_a_tier_without_reset_only_by_variety_rule) {
    // A lower non-negative tier is a different index: retail swaps at once.
    ComboWordsState s{3, 1.2f};
    ComboWordsInput in;
    in.dt = 0.1f;
    in.variety = 3.0f;
    const auto a = update_combo_words(s, in);
    CHECK_EQ(a.hide, 3);
    CHECK_EQ(a.show, 0);
}

OPENUSM_TEST(ComicFx, combo_words_need_the_panel_and_the_hero) {
    ComboWordsState s{2, 1.0f};
    ComboWordsInput in;
    in.dt = 0.25f;
    in.variety = 20.0f;
    in.panel_loaded = false;
    auto a = update_combo_words(s, in);
    CHECK_EQ(a.show, -1);
    CHECK_EQ(s.timer, 1.0f);  // nothing at all without the panel

    in.panel_loaded = true;
    in.hero_present = false;
    a = update_combo_words(s, in);
    CHECK_EQ(a.show, -1);
    CHECK_EQ(s.shown, 2);
    CHECK_EQ(s.timer, 0.75f);  // the timer still runs before the hero check
}

OPENUSM_TEST(ComicFx, timer_may_go_negative_once) {
    ComboWordsState s{-1, 0.1f};
    ComboWordsInput in;
    in.dt = 0.25f;
    (void)update_combo_words(s, in);
    CHECK_MSG(s.timer < 0.0f, "no clamp at 0x633674");
    const float after = s.timer;
    (void)update_combo_words(s, in);
    CHECK_EQ(s.timer, after);
}

// ---------------------------------------------------------------------------
// Impact marker
// ---------------------------------------------------------------------------

OPENUSM_TEST(ComicFx, fx_small_and_fx_big_mark_the_same_pending_impact) {
    ImpactMarker m;
    on_fx_signal(m, 0x11u);
    CHECK_TRUE(m.pending);
    CHECK_TRUE(m.node.has_value());
    CHECK_EQ(*m.node, 0x11u);
    on_fx_signal(m, std::nullopt);  // unresolved node keeps the previous one
    CHECK_EQ(*m.node, 0x11u);
    ImpactMarker fresh;
    on_fx_signal(fresh, std::nullopt);
    CHECK_TRUE(fresh.pending);
    CHECK_FALSE(fresh.node.has_value());
    CHECK_EQ(openusm::retail_hash(kSignalFxSmall.data()), openusm::retail_hash("fx_small"));
}

OPENUSM_TEST(ComicFx, combo_frame_impact_move_classes) {
    CHECK_TRUE(combo_frame_impact_move(0));
    CHECK_TRUE(combo_frame_impact_move(3));
    CHECK_FALSE(combo_frame_impact_move(4));
    CHECK_FALSE(combo_frame_impact_move(12));
    CHECK_TRUE(combo_frame_impact_move(13));
    CHECK_FALSE(combo_frame_impact_move(-1));
}

// ---------------------------------------------------------------------------
// Catalogue (software)
// ---------------------------------------------------------------------------

OPENUSM_TEST(ComicFx, catalogue_is_consistent) {
    for (const auto& e : kComicEffects) {
        CHECK_MSG(e.material_count > 0 && e.material_count <= kMaxEmitters, std::string(e.name));
        if (!e.word.empty()) {
            bool found = false;
            for (std::size_t i = 0; i < e.material_count; ++i) {
                std::string lower(e.word);
                for (auto& c : lower)
                    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
                found = found || e.materials[i] == lower;
            }
            CHECK_MSG(found, std::string(e.name) + " word is one of its emitters");
        }
    }
    for (const auto& s : kMeleeImpactBySource) {
        CHECK_MSG(find_effect(s.system) != nullptr, std::string(s.system));
        if (!s.second.empty()) CHECK_MSG(find_effect(s.second) != nullptr, std::string(s.second));
    }
    CHECK_TRUE(melee_source("peter_hooded") != nullptr);
    CHECK_EQ(melee_source("PETER_HOODED")->system, std::string_view("fx_genhit_med"));
    CHECK_TRUE(melee_source("nobody") == nullptr);
    CHECK_EQ(find_effect("FX_MUZSHOTGUN")->word, std::string_view("FX_BOOM"));
}

// ---------------------------------------------------------------------------
// Corpus
// ---------------------------------------------------------------------------
namespace {

constexpr std::uint32_t kKeyEntity = 4;    // resource_key_type ENTITY
constexpr std::uint32_t kKeyTexture = 6;   // resource_key_type TEXTURE
constexpr std::uint32_t kKeyPanel = 18;    // resource_key_type PANEL

struct Pack {
    std::vector<std::uint8_t> bytes;
    openusm::format::PcPackDirectory dir;
    bool ok = false;
};

Pack open_pack(const char* root, std::string_view name) {
    Pack p;
    auto bytes = openusm::fs::read_file(std::string(root) + "/" + std::string(name) + ".PCPACK");
    if (!bytes) return p;
    p.bytes = std::move(*bytes);
    auto dir = openusm::format::parse_pcpack_directory(p.bytes.data(), p.bytes.size());
    if (!dir) return p;
    p.dir = std::move(*dir);
    p.ok = true;
    return p;
}

bool has(const Pack& p, std::string_view name, std::uint32_t type) {
    const auto h = openusm::retail_hash(std::string(name));
    for (const auto& r : p.dir.generic_entries)
        if (r.name_hash == h && r.key_type == type) return true;
    return false;
}

std::string_view payload(const Pack& p, const openusm::format::GenericDirectoryEntry& r) {
    const auto v = openusm::format::pcpack_payload_view(p.bytes.data(), p.bytes.size(), r);
    if (!v) return {};
    return {reinterpret_cast<const char*>(v->data), v->size};
}

std::string_view entity(const Pack& p, std::string_view name) {
    const auto h = openusm::retail_hash(std::string(name));
    for (const auto& r : p.dir.generic_entries)
        if (r.name_hash == h && r.key_type == kKeyEntity && r.payload_size) return payload(p, r);
    return {};
}

std::string aeps_path(std::string_view system) {
    std::string s = "effects/aeps/";
    s += system;
    s.push_back('\0');
    return s;
}

}  // namespace

OPENUSM_TEST(ComicFxCorpus, effect_materials_and_word_textures_exist) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (root == nullptr || *root == '\0') SKIP_AT("set OPENUSM_CORPUS for comic fx evidence");
    std::size_t packs = 0, owners = 0, sequences = 0, words = 0, bursts = 0;
    for (const auto& e : kComicEffects) {
        const auto p = open_pack(root, e.example_pack);
        CHECK_MSG(p.ok, std::string(e.example_pack));
        if (!p.ok) continue;
        ++packs;
        std::string upper(e.name);
        for (auto& c : upper)
            if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
        auto owner = entity(p, upper);  // standalone effect entity
        if (owner.empty()) {           // or embedded in a character entity
            const auto path = aeps_path(e.name);
            for (const auto& r : p.dir.generic_entries) {
                if (r.key_type != kKeyEntity || !r.payload_size) continue;
                const auto v = payload(p, r);
                if (v.find(path) != std::string_view::npos) {
                    owner = v;
                    break;
                }
            }
        }
        CHECK_MSG(!owner.empty(), std::string(e.name) + " owner");
        if (owner.empty()) continue;
        ++owners;
        std::string seq;
        for (std::size_t i = 0; i < e.material_count; ++i) {
            seq += e.materials[i];
            seq.push_back('\0');
            if (e.materials[i].substr(0, 7) == "fx_hit_") {
                CHECK_MSG(has(p, e.materials[i], kKeyTexture), std::string(e.materials[i]));
                ++bursts;
            }
        }
        const bool seq_ok = owner.find(seq) != std::string_view::npos;
        CHECK_MSG(seq_ok, std::string(e.name) + " material order");
        sequences += seq_ok ? 1u : 0u;
        if (!e.word.empty()) {
            CHECK_MSG(has(p, e.word, kKeyTexture), std::string(e.word));
            ++words;
        }
    }
    std::printf("COMIC_FX corpus: effects=%zu packs=%zu owners=%zu sequences=%zu words=%zu bursts=%zu\n",
                kComicEffects.size(), packs, owners, sequences, words, bursts);
    CHECK_EQ(owners, kComicEffects.size());
    CHECK_EQ(sequences, kComicEffects.size());
    std::size_t declared_words = 0;
    for (const auto& e : kComicEffects) declared_words += e.word.empty() ? 0u : 1u;
    CHECK_EQ(declared_words, std::size_t{6});  // BLAM x2, BOOM, RATATAT, TRANQTEXT, SPING
    CHECK_EQ(words, declared_words);
}

OPENUSM_TEST(ComicFxCorpus, fighters_embed_their_hit_system) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (root == nullptr || *root == '\0') SKIP_AT("set OPENUSM_CORPUS for comic fx evidence");
    std::size_t found = 0;
    for (const auto& s : kMeleeImpactBySource) {
        const auto p = open_pack(root, s.pack);
        CHECK_MSG(p.ok, std::string(s.pack));
        if (!p.ok) continue;
        const auto e = entity(p, s.entity);
        CHECK_MSG(!e.empty(), std::string(s.entity));
        if (e.empty()) continue;
        const bool first = e.find(aeps_path(s.system)) != std::string_view::npos;
        const bool second = s.second.empty() || e.find(aeps_path(s.second)) != std::string_view::npos;
        CHECK_MSG(first && second, std::string(s.entity));
        CHECK_MSG(has(p, "FX_HIT_02", kKeyTexture), std::string(s.pack) + " FX_HIT_02");
        if (first && second) ++found;
    }
    std::printf("COMIC_FX fighters: %zu of %zu\n", found, kMeleeImpactBySource.size());
    CHECK_EQ(found, kMeleeImpactBySource.size());
}

OPENUSM_TEST(ComicFxCorpus, cutscene_words_and_combo_panel_exist) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (root == nullptr || *root == '\0') SKIP_AT("set OPENUSM_CORPUS for comic fx evidence");
    std::size_t found = 0;
    for (const auto& w : kCutsceneWords) {
        const auto p = open_pack(root, w.pack);
        CHECK_MSG(p.ok, std::string(w.pack));
        const bool ok = p.ok && has(p, w.texture, kKeyTexture);
        CHECK_MSG(ok, std::string(w.texture));
        if (ok) ++found;
    }
    const auto hero = open_pack(root, "PETER_HOODED");
    CHECK_TRUE(hero.ok && has(hero, "COMBO_WORDS", kKeyPanel));
    CHECK_TRUE(hero.ok && has(hero, "FX_HIT_02", kKeyTexture) && has(hero, "FX_HIT_05", kKeyTexture));
    std::printf("COMIC_FX cutscene words: %zu of %zu\n", found, kCutsceneWords.size());
    CHECK_EQ(found, kCutsceneWords.size());
}

// Which S01 effects carry a word. No pack loaded during S01's play has a word
// texture: a punch, a tentacle or the thrown car never shows SMACK or CRASH.
// The words of S01 are the HUD combo words and the patrol's BLAM in IGC3.
OPENUSM_TEST(ComicFxCorpus, s01_words_are_the_combo_words_and_the_patrols_blam) {
    using namespace openusm::world::comic_fx;
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (root == nullptr || *root == '\0') SKIP_AT("set OPENUSM_CORPUS for comic fx evidence");
    constexpr std::array words{"FX_BLAM","FX_BOOM","FX_RATATAT","FX_TRANQTEXT","FX_SPING","BLAMRED"};
    const auto lettered = [&](const char* name) {
        const auto pack = open_pack(root, name);
        CHECK_MSG(pack.ok, std::string(name));
        std::size_t count = 0;
        for (const auto* word : words) count += pack.ok && has(pack, word, kKeyTexture);
        return count;
    };
    for (const auto* name : {"PETER_HOODED","S01_GAMEPLAY_PACK","PK_S01_FATHERS_PRIDE","S01_EFFECTS_PACK",
                             "S01_REDCAR_PACK","S01_IGC2_PACK"})
        CHECK_MSG(lettered(name) == 0, std::string(name));
    // Positive controls: FX_MUZPISTOL's word, and the one of S11's FX_VENOM_SMACK.
    CHECK_EQ(lettered("S01_IGC3_PACK"), std::size_t{1});
    CHECK_TRUE(lettered("S11_P4") > 0);
}

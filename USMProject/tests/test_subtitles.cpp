// Tests for engine/world/subtitles (retail subtitles.cpp, 0x5BC680..0x5C7360).
// Synthetic: the state machine, the native's argument conversion, the render
// gate and the GLOBALTEXT reader. Corpus: the five PC GLOBALTEXT packs and the
// subtitle() calls of every PK_* mission script, with a positive control
// (S01 opening_movie: subtitle(320,1,4,0,0,0) -> "CHAPTER 1: POWERLESS").

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/pc_script.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "test_harness.h"
#include "world/subtitles.h"

using namespace openusm::world;

namespace {

SubtitleCue cue(std::int32_t id, float show, float hide, std::int32_t next = 0, float nshow = 0, float nhide = 0) {
    return SubtitleCue{id, show, hide, next, nshow, nhide};
}

// Steps of `dt` until `seconds` of game time have run; returns the times at
// which the drawn state changed (state 2 entered / left).
std::vector<std::pair<float, std::int32_t>> run(Subtitles& s, float seconds, float dt) {
    std::vector<std::pair<float, std::int32_t>> changes;
    bool was = false;
    std::int32_t id = 0;
    for (float t = dt; t <= seconds + dt * 0.5f; t += dt) {
        s.advance(dt);
        const bool now = s.state() == Subtitles::State::Showing;
        if (now != was || (now && s.text_id() != id)) changes.push_back({t, now ? s.text_id() : 0});
        was = now;
        id = s.text_id();
    }
    return changes;
}

// A synthetic globaltext payload: header (table, count, base, script_count),
// the offset table, then the strings at base + offset.
std::vector<std::uint8_t> globaltext(const std::vector<std::string>& texts, std::uint32_t script_count) {
    const std::uint32_t table = 16, count = static_cast<std::uint32_t>(texts.size());
    const std::uint32_t base = table + 4 * count;
    std::vector<std::uint8_t> out(base, 0);
    std::string pool(1, '\0');  // offset 0 = missing
    std::vector<std::uint32_t> offsets;
    for (const auto& t : texts) {
        if (t.empty()) { offsets.push_back(0); continue; }
        offsets.push_back(static_cast<std::uint32_t>(pool.size()));
        pool += t;
        pool += '\0';
    }
    const auto put = [&](std::size_t at, std::uint32_t v) { std::memcpy(out.data() + at, &v, 4); };
    put(0, table); put(4, count); put(8, base); put(12, script_count);
    for (std::size_t i = 0; i < offsets.size(); ++i) put(table + 4 * i, offsets[i]);
    out.insert(out.end(), pool.begin(), pool.end());
    return out;
}

}  // namespace

OPENUSM_TEST(Subtitles, native_arguments_truncate_the_ids_and_keep_the_times) {
    const auto c = subtitle_cue_from_script({320.9f, 1.0f, 4.0f, -0.5f, 0.25f, 2.5f});
    CHECK_EQ(c.text_id, 320);        // _ftol truncates
    CHECK_EQ(c.next_text_id, 0);     // -0.5 -> 0
    CHECK_TRUE(c.show_at == 1.0f && c.hide_at == 4.0f);
    CHECK_TRUE(c.next_show_at == 0.25f && c.next_hide_at == 2.5f);
}

OPENUSM_TEST(Subtitles, show_needs_enable_and_enable_resets_the_state) {
    Subtitles s;
    CHECK_TRUE(s.initialized());
    CHECK_FALSE(s.enabled());
    s.show(cue(320, 1, 4));  // 0x5BC8CD: ignored while disabled
    CHECK_TRUE(s.state() == Subtitles::State::Idle);
    CHECK_EQ(s.text_id(), 0);
    s.enable();
    s.show(cue(320, 1, 4));
    CHECK_TRUE(s.state() == Subtitles::State::Waiting);
    CHECK_EQ(s.text_id(), 320);
    s.enable();  // 0x5BC987: state = 0 again
    CHECK_TRUE(s.state() == Subtitles::State::Idle);
}

OPENUSM_TEST(Subtitles, timing_of_a_single_cue) {
    Subtitles s;
    s.enable();
    s.show(cue(320, 1, 4));
    const auto changes = run(s, 6, 0.25f);
    // Shown on the step where timer >= 1 (t = 1.0), hidden on timer >= 4.
    CHECK_EQ(changes.size(), std::size_t{2});
    CHECK_TRUE(changes[0].first == 1.0f && changes[0].second == 320);
    CHECK_TRUE(changes[1].first == 4.0f && changes[1].second == 0);
    CHECK_TRUE(s.state() == Subtitles::State::Idle);
}

OPENUSM_TEST(Subtitles, the_waiting_to_showing_step_returns_before_the_hide_test) {
    // A cue whose hide time already passed when it is shown stays up for the
    // one frame of the 1 -> 2 transition (0x5C73A9 returns).
    Subtitles s;
    s.enable();
    s.show(cue(5, 0, 0));
    s.advance(0.1f);
    CHECK_TRUE(s.state() == Subtitles::State::Showing);
    s.advance(0.1f);
    CHECK_TRUE(s.state() == Subtitles::State::Idle);
}

OPENUSM_TEST(Subtitles, chained_cue_restarts_the_timer_like_s13_ending) {
    // s13_ending_igc: subtitle(326, 24.5, 30.67, 327, 37.5, 40.43).
    Subtitles s;
    s.enable();
    s.show(cue(326, 24.5f, 30.67f, 327, 37.5f, 40.43f));
    const auto changes = run(s, 80, 0.125f);
    CHECK_EQ(changes.size(), std::size_t{4});
    CHECK_TRUE(changes[0].second == 326 && std::fabs(changes[0].first - 24.5f) < 0.13f);
    CHECK_TRUE(changes[1].second == 0 && std::fabs(changes[1].first - 30.75f) < 0.13f);
    // The chained show() zeroes the timer: 327 appears 37.5 s after that.
    CHECK_TRUE(changes[2].second == 327 && std::fabs(changes[2].first - (30.75f + 37.5f)) < 0.13f);
    CHECK_TRUE(changes[3].second == 0 && std::fabs(changes[3].first - (30.75f + 40.5f)) < 0.13f);
    CHECK_EQ(s.cue().next_text_id, 0);  // the chained cue has no further link
}

OPENUSM_TEST(Subtitles, timer_runs_while_disabled_but_states_freeze) {
    Subtitles s;
    s.enable();
    s.show(cue(1, 1, 2));
    s.disable();
    s.advance(1.5f);
    CHECK_TRUE(s.state() == Subtitles::State::Waiting);
    CHECK_TRUE(s.timer() == 1.5f);
    s.kill();
    s.advance(0.5f);
    CHECK_FALSE(s.initialized());
    CHECK_TRUE(s.timer() == 2.0f);
}

OPENUSM_TEST(Subtitles, render_gate_hides_english) {
    Subtitles s;
    s.enable();
    s.show(cue(320, 0, 10));
    s.advance(0.1f);
    CHECK_FALSE(s.drawn(GameLanguage::English));  // 0x5BC879: language 0
    CHECK_TRUE(s.visible()); // USMProject exposes this cue in English as well.
    CHECK_TRUE(s.drawn(GameLanguage::Spanish));
    CHECK_TRUE(s.drawn(GameLanguage::French));
    s.disable();
    CHECK_FALSE(s.drawn(GameLanguage::Spanish));
    s.enable();  // back to state 0
    CHECK_FALSE(s.drawn(GameLanguage::Spanish));
}

OPENUSM_TEST(Subtitles, language_names) {
    CHECK_TRUE(std::string_view(game_language_name(GameLanguage::Spanish)) == "SPANISH");
    CHECK_TRUE(parse_game_language("spanish") == GameLanguage::Spanish);
    CHECK_TRUE(parse_game_language("ITALIAN") == GameLanguage::Italian);
    CHECK_TRUE(parse_game_language("pt-BR") == GameLanguage::PortugueseBrazil);
    CHECK_TRUE(std::string_view(game_pack_name(GameLanguage::PortugueseBrazil)) == "ENGLISH");
    CHECK_TRUE(std::string_view(game_pack_name(GameLanguage::Italian)) == "ITALIAN");
    CHECK_FALSE(parse_game_language("klingon").has_value());
}

OPENUSM_TEST(Subtitles, subrip_timing_and_multiline_text) {
    const auto track = parse_srt("\xEF\xBB\xBF"
        "5\r\n00:00:03,000 --> 00:00:05,000\r\nSecond\r\n\r\n"
        "1\n00:00:00,500 --> 00:00:04,000\nLine one\nLine two\n\n"
        "2\n00:61:00,000 --> 00:00:11,000\nInvalid\n");
    CHECK_EQ(track.size(),std::size_t{2});
    CHECK_TRUE(caption_at(track,0.499).empty());
    CHECK_TRUE(caption_at(track,0.500) == "Line one\nLine two");
    CHECK_TRUE(caption_at(track,3.0) == "Second");
    CHECK_TRUE(caption_at(track,5.0).empty());
}

OPENUSM_TEST(Subtitles, globaltext_reader_and_script_base) {
    std::vector<std::string> texts(kSubtitleTextBase + 3, "x");
    texts[kSubtitleTextBase + 1] = "CHAPTER";
    texts[kSubtitleTextBase + 2] = "";
    const auto payload = globaltext(texts, 3);
    CHECK_TRUE(subtitle_text(payload.data(), payload.size(), 1) == std::string("CHAPTER"));
    CHECK_FALSE(subtitle_text(payload.data(), payload.size(), 2).has_value());   // null slot
    CHECK_FALSE(subtitle_text(payload.data(), payload.size(), 3).has_value());   // past count
    CHECK_FALSE(subtitle_text(payload.data(), payload.size(), -1).has_value());
    CHECK_FALSE(globaltext_entry(payload.data(), 12, 0).has_value());             // short header
    auto bad = payload;
    bad[13] = 0xFF;  // script_count (0xFF03) > count (481)
    CHECK_FALSE(globaltext_entry(bad.data(), bad.size(), 0).has_value());
}

OPENUSM_TEST(Subtitles, brazilian_portuguese_uses_pc_indexes_and_latin1) {
    std::vector<std::string> texts(812, "original");
    texts[346] = "PETER PARKER";
    texts[40].clear();
    const auto table = globaltext(texts, 334);
    const auto pt = [&](std::uint32_t id) {
        return globaltext_entry(table.data(), table.size(), id, GameLanguage::PortugueseBrazil);
    };
    CHECK_TRUE(pt(38) == std::string("N\303O"));
    CHECK_FALSE(pt(40).has_value());
    CHECK_TRUE(pt(346) == std::string("PETER PARKER"));
    CHECK_TRUE(pt(468) == std::string("TEM CERTEZA DE QUE DESEJA SUBSTITUIR ESTE JOGO SALVO?"));
    CHECK_TRUE(pt(kSubtitleTextBase + 102) == std::string("LEVANTE O CARRO!"));
    CHECK_TRUE(pt(kSubtitleTextBase + 320) == std::string("CAP\315TULO 1: SEM PODERES"));
    CHECK_TRUE(pt(811) == std::string("MAIS TARDE..."));
    CHECK_FALSE(pt(812).has_value());
    CHECK_TRUE(globaltext_entry(table.data(),table.size(),38) == std::string("original"));
    const auto other = globaltext(texts, 333);
    CHECK_TRUE(globaltext_entry(other.data(),other.size(),38,GameLanguage::PortugueseBrazil) == std::string("original"));
}

OPENUSM_TEST(Subtitles, path_leaf) {
    CHECK_TRUE(script_path_leaf("cutscenes\\s02_workout\\igc\\s02_wk_igc1\\s02_wk_igc1") == "s02_wk_igc1");
    CHECK_TRUE(script_path_leaf("S02_Wk_IGC1") == "s02_wk_igc1");
}

namespace {

std::vector<std::uint8_t> generic_payload(const std::filesystem::path& path, std::uint32_t hash, std::uint32_t type) {
    const auto bytes = openusm::fs::read_file(path.string());
    if (!bytes) return {};
    const auto dir = openusm::format::parse_pcpack_directory(bytes->data(), bytes->size());
    if (!dir) return {};
    for (const auto& row : dir->generic_entries) {
        if (row.name_hash != hash || row.key_type != type || !row.payload_size) continue;
        const auto view = openusm::format::pcpack_payload_view(bytes->data(), bytes->size(), row);
        if (!view) return {};
        return {view->data, view->data + view->size};
    }
    return {};
}

std::uint32_t u32(const std::vector<std::uint8_t>& b, std::size_t at) {
    std::uint32_t v = 0;
    std::memcpy(&v, b.data() + at, 4);
    return v;
}

}  // namespace

OPENUSM_TEST(SubtitlesCorpus, globaltext_script_section_starts_at_478_in_every_language) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the GLOBALTEXT packs");
    const std::filesystem::path dir(root);
    std::size_t languages = 0;
    for (const auto language : {GameLanguage::English, GameLanguage::French, GameLanguage::German,
                                GameLanguage::Spanish, GameLanguage::Italian, GameLanguage::PortugueseBrazil}) {
        const std::string name = game_language_name(language);
        const std::string pack = game_pack_name(language);
        const auto payload = generic_payload(dir / ("GLOBALTEXT_" + pack + ".PCPACK"),
                                             openusm::retail_hash("globaltext_" + pack + "_PS2"), 48);
        CHECK_MSG(!payload.empty(), "globaltext_" + name + "_PS2");
        if (payload.empty()) continue;
        ++languages;
        // 0x60BDD0's hard-coded 0x778 equals count - script_count.
        CHECK_EQ(u32(payload, 4) - u32(payload, 12), kSubtitleTextBase);
        // Every id a mission script passes to subtitle() resolves to one line.
        for (std::int32_t id = 320; id <= 333; ++id) {
            const auto text = subtitle_text(payload.data(), payload.size(), id, language);
            CHECK_MSG(text && !text->empty() && text->find('\n') == std::string::npos, name + " " + std::to_string(id));
        }
        if (language == GameLanguage::English) {
            // Positive control: S01's chapter card and the last id.
            CHECK_TRUE(subtitle_text(payload.data(), payload.size(), 320) == std::string("CHAPTER 1: POWERLESS"));
            CHECK_TRUE(subtitle_text(payload.data(), payload.size(), 321) == std::string("THREE MONTHS LATER"));
            CHECK_TRUE(subtitle_text(payload.data(), payload.size(), 333) == std::string("LATER..."));
        }
        if (language == GameLanguage::Spanish)
            CHECK_TRUE(subtitle_text(payload.data(), payload.size(), 320) == std::string("CAP\xCDTULO 1: IMPOTENTE"));
    }
    CHECK_EQ(languages, std::size_t{6});
}

OPENUSM_TEST(SubtitlesCorpus, every_mission_subtitle_call) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the mission scripts");
    // script -> calls; the script of PK_<NAME> is the generic type-15 <name>.
    std::map<std::string, std::vector<ScriptSubtitleCall>> found;
    std::size_t scripts = 0;
    for (const auto& entry : std::filesystem::directory_iterator(root)) {
        const auto file = entry.path().filename().string();
        if (file.rfind("PK_", 0) != 0 || entry.path().extension() != ".PCPACK") continue;
        std::string name = file.substr(3, file.size() - 3 - 7);
        for (auto& c : name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        const auto bytes = generic_payload(entry.path(), openusm::retail_hash(name), 15);
        if (bytes.empty()) continue;
        const auto script = openusm::format::parse_pc_script(bytes.data(), bytes.size());
        if (!script) continue;
        ++scripts;
        auto calls = find_script_subtitle_calls(*script);
        if (!calls.empty()) found[name] = std::move(calls);
    }
    CHECK_TRUE(scripts > 50);  // the scan ran over the mission scripts
    std::size_t total = 0;
    for (const auto& [name, calls] : found) total += calls.size();
    CHECK_EQ(total, std::size_t{12});
    const auto one = [&](const char* script) -> const ScriptSubtitleCall* {
        const auto it = found.find(script);
        return it != found.end() && it->second.size() == 1 ? &it->second.front() : nullptr;
    };
    // Positive control: S01 opening_movie, then play_prerender("S01_FaPr_IGC1").
    const auto* s01 = one("s01_fathers_pride");
    CHECK_TRUE(s01 && s01->cue.text_id == 320 && s01->cue.show_at == 1.0f && s01->cue.hide_at == 4.0f &&
               s01->cue.next_text_id == 0 && s01->movie == "S01_FaPr_IGC1");
    // The S01 port's constant is that call.
    CHECK_TRUE(s01 && s01->cue.text_id == kS01OpeningSubtitle.text_id && s01->cue.show_at == kS01OpeningSubtitle.show_at &&
               s01->cue.hide_at == kS01OpeningSubtitle.hide_at && kS01OpeningSubtitle.next_text_id == 0);
    // The `igc` regression's cut: s02_workout's create_cut_scene path.
    const auto* s02 = one("s02_workout");
    CHECK_TRUE(s02 && s02->cue.text_id == 321 && s02->cue.show_at == 1.33f && s02->cue.hide_at == 3.0f &&
               s02->movie.empty() && script_path_leaf(s02->preceding_string) == "s02_wk_igc1");
    const auto* s13 = one("s13_ending_igc");
    CHECK_TRUE(s13 && s13->cue.text_id == 326 && s13->cue.next_text_id == 327 && s13->cue.next_show_at == 37.5f &&
               s13->movie == "S13_FnBT_IGC2");
    const auto* v03 = one("v03_opening_igc");
    CHECK_TRUE(v03 && v03->cue.text_id == 328 && v03->cue.next_text_id == 329);
    const auto s03 = found.find("s03_rhino_rampage_enc");
    CHECK_TRUE(s03 != found.end() && s03->second.size() == 2);
    // Every id is a script text id in the 320..333 block.
    for (const auto& [name, calls] : found)
        for (const auto& c : calls) CHECK_MSG(c.cue.text_id >= 320 && c.cue.text_id <= 333, name);
}

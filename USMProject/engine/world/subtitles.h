#pragma once

// Subtitles (retail subtitles.cpp, PC USM.exe 2005): the one caption line the
// mission scripts put on screen over a cut scene or a pre-rendered movie
// ("CHAPTER 1: POWERLESS", "THREE MONTHS LATER", ...).
//
// Provenance (every rule read in the USM.exe disassembly, PC_EXE):
//   0x5BC680 subtitles_init   0x5BC830 subtitles_kill
//   0x5BC980 enable_subtitles 0x5BC9A0 disable_subtitles
//   0x5BC8B0 show             0x5C7360 frame update     0x5BC870 render
//   0x673900 script native subtitle(num,num,num,num,num,num)
//   0x6640A0 / 0x6640B0 script natives enable_subtitles() / disable_subtitles()
// Globals: 0x9680B0 text widget, 0x9680C8 box widget, 0x9680BC initialized,
// 0x9680C4 enabled, 0x9680B8 state, 0x9680D8 timer, 0x9680D0 show-at,
// 0x9680B4 hide-at, 0x9680D4 / 0x9680C0 / 0x9680CC the chained cue.
//
// There is NO subtitle track in the Bink movies (Data/movies/pc/*.dat are
// plain BIKi files and nothing in the movie player reads text from them).
// The text comes from the GLOBALTEXT script table and the timing from the
// script's subtitle() call; the movie player 0x6299E0 only calls the frame
// update (0x629DBE, with its own elapsed timer) and the render (0x629DC3)
// every movie frame, and game::frame_advance calls the update with the frame
// time (0x55D8E3).
//
// Render gate (0x5BC870): enabled && language != 0 && widget && state == 2.
// Language is the registry value Settings\Language read by 0x62EF10 into
// 0x96B430 (0 ENGLISH, 1 FRENCH, 2 GERMAN, 3 SPANISH, 4 ITALIAN; the same
// index picks globaltext_<LANGUAGE>). So the English game never draws a
// subtitle: the captions exist for the localized builds.

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace openusm::format {
struct PcScriptExecutable;
}

namespace openusm::world {

// 0x96B430 values (jump table 0x62F08C over the registry value 0..4).
enum class GameLanguage : std::int32_t { English = 0, French = 1, German = 2, Spanish = 3, Italian = 4, PortugueseBrazil = 5 };
// globaltext_<NAME> (string table 0x937768 indexed by the language).
[[nodiscard]] const char* game_language_name(GameLanguage language) noexcept;
// PT-BR uses the unmodified English resources plus a built-in translation.
[[nodiscard]] const char* game_pack_name(GameLanguage language) noexcept;
[[nodiscard]] std::optional<GameLanguage> parse_game_language(std::string_view name) noexcept;

// One subtitle() call: text id, show/hide times, then an optional chained cue
// (id 0 = none) that 0x5C7360 starts when the first one is hidden.
struct SubtitleCue {
    std::int32_t text_id = 0;
    float show_at = 0, hide_at = 0;
    std::int32_t next_text_id = 0;
    float next_show_at = 0, next_hide_at = 0;
};

// 0x673900: the six num cells (lowest first) are passed to 0x5BC8B0 as
// (ftol(a0), a1, a2, ftol(a3), a4, a5): the two ids go through _ftol
// (0x822160, truncation), the four times stay floats.
[[nodiscard]] SubtitleCue subtitle_cue_from_script(const std::array<float, 6>& args) noexcept;

class Subtitles {
public:
    enum class State : std::int32_t { Idle = 0, Waiting = 1, Showing = 2 };

    // 0x5BC680 (game init): initialized = 1, enabled = 0, state = 0. The
    // timer is not touched. A default-constructed object is the initialized
    // state, as the game has it before any mission runs.
    void init() noexcept;
    // 0x5BC830: initialized = 0 (the widgets are destroyed).
    void kill() noexcept { initialized_ = false; }
    // 0x5BC980: enabled = 1, state = 0.
    void enable() noexcept;
    // 0x5BC9A0: enabled = 0 (state, timer and cue are kept).
    void disable() noexcept { enabled_ = false; }
    // 0x5BC8B0: only while enabled. Stores the cue, timer = 0, state = 1. The
    // text id is resolved into the text widget right here.
    void show(const SubtitleCue& cue) noexcept;
    // 0x5C7360(dt): timer += dt ALWAYS; then, while initialized and enabled,
    // state 1 -> 2 once timer >= show_at (and returns), state 2 -> hide once
    // timer >= hide_at: a chained id starts show(next, 0, 0, 0) else state 0.
    void advance(float seconds) noexcept;
    // 0x5BC870's gate.
    [[nodiscard]] bool drawn(GameLanguage language) const noexcept;
    // Accessibility playback uses the selected text pack, including English.
    [[nodiscard]] bool visible() const noexcept;

    [[nodiscard]] bool initialized() const noexcept { return initialized_; }
    [[nodiscard]] bool enabled() const noexcept { return enabled_; }
    [[nodiscard]] State state() const noexcept { return state_; }
    [[nodiscard]] float timer() const noexcept { return timer_; }
    [[nodiscard]] std::int32_t text_id() const noexcept { return text_id_; }
    [[nodiscard]] const SubtitleCue& cue() const noexcept { return cue_; }

private:
    bool initialized_ = true, enabled_ = false;
    State state_ = State::Idle;
    float timer_ = 0;
    std::int32_t text_id_ = 0;  // the text widget's current text (0x5BC8E2)
    SubtitleCue cue_{};
};

// s01_fathers_pride opening_movie() @3aa1 (PK_S01_FATHERS_PRIDE, VERIFIED by
// the corpus test): subtitle(320, 1, 4, 0, 0, 0) right before
// play_prerender("S01_FaPr_IGC1").
inline constexpr SubtitleCue kS01OpeningSubtitle{320, 1.0f, 4.0f, 0, 0.0f, 0.0f};

// ---- text ------------------------------------------------------------------
// 0x5BC8E2 -> 0x60BDD0(id): [ [game+0x7C] ] + 0x778 + id*4, i.e. entry 478+id
// of the relocated GLOBALTEXT pointer table: the SCRIPT section of
// globaltext_<LANGUAGE>_PS2 (type 48; header table, count, base, script_count;
// the script section starts at count - script_count, 478 in every PC pack).
inline constexpr std::uint32_t kSubtitleTextBase = 0x778 / 4;
// Entry `index` of a globaltext payload; nullopt for a bad header, an index
// out of range, a null slot or an unterminated string.
[[nodiscard]] std::optional<std::string> globaltext_entry(const std::uint8_t* data, std::size_t size,
                                                          std::uint32_t index,
                                                          GameLanguage language = GameLanguage::English);
// The text 0x60BDD0 returns for a subtitle id (entry kSubtitleTextBase + id).
[[nodiscard]] std::optional<std::string> subtitle_text(const std::uint8_t* data, std::size_t size,
                                                       std::int32_t text_id,
                                                       GameLanguage language = GameLanguage::English);

struct TimedCaption {
    std::uint32_t start_ms = 0, end_ms = 0;
    std::string text;
};

// SubRip caption files use a media-relative clock and may contain multiple lines.
[[nodiscard]] std::vector<TimedCaption> parse_srt(std::string_view file);
[[nodiscard]] std::string_view caption_at(const std::vector<TimedCaption>& track, double seconds) noexcept;

// ---- drawing (0x5BC680, 640x480 layout units) -------------------------------
// Box 0x637E80 / vtbl+0x54 (0x62E340 -> 0x615FB0): four corners and four
// vertex colours {0,0,0,0xFF} (byte 3 is the alpha, 0x615FD4): an opaque black
// bar 120..520 x 400..430.
inline constexpr std::array<std::array<float, 2>, 4> kSubtitleBoxCorners{{{120, 400}, {520, 400}, {120, 430}, {520, 430}}};
inline constexpr std::uint32_t kSubtitleBoxArgb = 0xFF000000u;
// Text 0x617500(font 1, text 0, x 320, y 415, 0, 0, scale 1, 0, 0, colour 0):
// font slot 1 of 0x937B00 is "i_upupandaway" (name table 0x937750); flags
// +0x64 = 4 so 0x617860 centres both axes (x -= w*0.5, y -= h*0.5, 0x870D44);
// colour 0 leaves flag bit 1 clear, so 0x617640 draws white with alpha 0xFF.
inline constexpr float kSubtitleTextX = 320, kSubtitleTextY = 415, kSubtitleTextScale = 1;
inline constexpr std::size_t kSubtitleFontSlot = 1;
inline constexpr std::uint32_t kSubtitleTextArgb = 0xFFFFFFFFu;

// ---- static script scan -------------------------------------------------------
// Every subtitle() call of a mission script, in bytecode order, with the six
// num literals pushed for it, the last string literal pushed before it in the
// same function (the create_cut_scene path when one precedes it) and the
// play_prerender movie that follows it before the next disable_subtitles().
// Nothing is executed: a call whose six arguments are not all immediate num
// literals is left out.
struct ScriptSubtitleCall {
    std::size_t word = 0;
    SubtitleCue cue;
    std::string preceding_string;  // empty when none
    std::string movie;             // play_prerender argument, empty when none
};
[[nodiscard]] std::vector<ScriptSubtitleCall> find_script_subtitle_calls(const format::PcScriptExecutable& script);
// The last path component of a create_cut_scene path, lower case
// ("cutscenes\\s02_workout\\igc\\s02_wk_igc1\\s02_wk_igc1" -> "s02_wk_igc1").
[[nodiscard]] std::string script_path_leaf(std::string_view path);

}  // namespace openusm::world

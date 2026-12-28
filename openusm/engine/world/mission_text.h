#pragma once

// N04: the retail mission-text and dialog-box natives, as pure functions.
//
// Evidence labels; addresses are USM.exe (PC 2005), provenance
// only. The box widgets and their gradients are world/mission_hints.h (N21).
//
// set_mission_text(num,...) 0x672C00 (VERIFIED):
//   the last cell is the argument count; it pops ftol(count * 4.0f)
//   ([0x871BDC]) bytes. The first of those cells is a script text id
//   (0x60BDD0: localized script text, GLOBALTEXT table +0x778); the
//   remaining cells are the format arguments. The text is scanned for '%'
//   ([0x893C5C]); each '%' and the character after it are replaced (jump
//   table 0x672F30 / 0x672F48):
//     %%  -> "%"                                  no argument
//     %d  -> sprintf("%d", ftol(arg))  0x55DAD0 -> 0x420FD0 ([0x87AE44])
//     %f  -> sprintf("%0.3f", arg)     0x55DAB0 -> 0x421090 ([0x87AE4C])
//     %s  -> script text ftol(arg)     0x60BDD0
//     %z  -> the C string the cell points at (0x41FC00)
//     any other character (or the end of the text): both characters are
//     dropped and no argument is consumed (default 0x672DD6).
//   The search resumes two characters past the '%'. Then 0x60A3E0 turns
//   every two-character "\n" ([0x893C68]) into " " + newline, but only when
//   the first one is not at index 0 (`test eax,eax; jle`). Finally SetText
//   0x60D440 on IGOFrontEnd [0x937B18]+0x20 (text_box_small) and show
//   0x61AA00(1). turn_off_mission_text() 0x673060 -> 0x61AA00(0).
//   set_mission_text_box_flavor(num) 0x673640 stores ftol(num) at +0xB0.
//
// bring_up_dialog_box_title(num,num,num,...) 0x673240 (VERIFIED):
//   cells: body text id, b, title text id, then format arguments, then the
//   count. The body is formatted by 0x64DF30 with the cells from the fourth
//   one on (offset 0xC; INFERENCE: the same specifiers as 0x672C00, its
//   scan loop has the same shape); title = script text 0xAF (175, "CONGRATULATIONS!")
//   when the body id is 23 (`body + 0x1DE == 0x1F5`), else script text
//   ftol(title). 0x60BE90(0,1) opens the big box (text_box_big,
//   [0x937B1C]+4), 0x60D960 sets the body, 0x60DB30 the title (the header
//   text tb_header_text_MISSIONCOMPLETED, +0x78: the only header text the
//   widget loads, 0x643DE1), 0x60DBB0 stores (b == 0.0) at +0x99: a yes/no
//   pair (tb_text_link_left/right_BLANK, game texts 148 / 149) instead of
//   the single centre link (game text 150). With b == 1.0 and dialog
//   flavor 1 it also records the hint (0x620250(title, body)).
//   The recall polls 0x60C160 and then pushes float(0x60DC20()): with +0x99
//   set, 0 when the left link is selected (+0x9A) and 1 otherwise; else 2.
//   Then it resets the dialog flavor to 0 (0x60DBC0(0)).
//
// CITY_ARENA failure_dialog(num) (VERIFIED, PCPACK bytecode, word 682):
//   shut_up_all_ai_voice_boxes(); blackscreen_off(0); wait_frame();
//   game var +40 is 1 or 2 -> answer 0 without a dialog; else
//   answer = bring_up_dialog_box_title(num == -1 ? 30 : num, 0, 31, 3)
//   (30 "RETRY MISSION?", 31 "FAILURE!"). blackscreen_on(0); HIT_POINTS =
//   MAX_HIT_POINTS; answer 0 -> end_cut_scenes(), clear_all_scripts() (the
//   mission restarts); otherwise shared var +400 = 0, end_cut_scenes(),
//   raise MISSION_END_FAIL (progression_mission_failed: back to the open
//   city), clear_all_scripts().
// mission_fail_spidey / mission_fail_venom (words 567 / 609): +132 = 3,
//   stop_vibration, stop_all_sounds, set_dialog_box_flavor(3), reset_ai,
//   spawn the lose panel cut (cutscenes\in_game\spidey_failpanel /
//   venom_failpanel), delay(4.63 / 3.23), failure_dialog(-1).

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace openusm::world::mission_text {

// Reads a localized script text (0x60BDD0). Empty when absent.
using ScriptText = std::function<std::string(std::int32_t id)>;
// Reads the C string a %z cell points at. nullopt when it cannot.
using CellString = std::function<std::optional<std::string>(std::uint32_t cell)>;

// 0x672C00's '%' substitution over `text`. `args` are the format cells, in
// script order. A specifier past the last argument reads 0 (retail reads
// past the argument block; NATIVE).
[[nodiscard]] std::string format(std::string_view text, const std::vector<std::uint32_t>& args,
                                 const ScriptText& script_text, const CellString& cell_string = {});
// 0x60A3E0.
[[nodiscard]] std::string expand_newlines(std::string text);
// set_mission_text: cells = [text id, args...] (the count already popped).
[[nodiscard]] std::string mission_text(const std::vector<std::uint32_t>& cells, const ScriptText& script_text,
                                       const CellString& cell_string = {});

inline constexpr std::int32_t kRetryMissionText = 30;    // "RETRY MISSION?"
inline constexpr std::int32_t kFailureTitleText = 31;    // "FAILURE!"
inline constexpr int kFailureDialogFlavor = 3;           // tb_big_gradient_m_failed
inline constexpr std::int32_t kCongratulationsText = 175;  // title of body 23
inline constexpr std::uint32_t kLeftLinkText = 148, kRightLinkText = 149, kCenterLinkText = 150;  // game texts
inline constexpr float kSpideyFailPanelSeconds = 4.63f, kVenomFailPanelSeconds = 3.23f;
inline constexpr std::string_view kHeaderText = "tb_header_text_MISSIONCOMPLETED";

struct DialogRequest {
    std::int32_t body = 0, title = 0;
    bool yes_no = false;            // +0x99 = (b == 0.0)
    bool records_hint = false;      // b == 1.0 and dialog flavor 1 (0x620250)
    std::vector<std::uint32_t> format_args;  // cells from the fourth on
};
// cells = [body, b, title, args...] (the count already popped).
[[nodiscard]] DialogRequest dialog_request(const std::vector<std::uint32_t>& cells, int dialog_flavor);
// 0x60DC20.
[[nodiscard]] int dialog_answer(bool yes_no, bool left_selected) noexcept;

// failure_dialog(num): the dialog body for `num`, or nullopt when game var
// +40 is 1 or 2 (no dialog, answer 0).
[[nodiscard]] std::optional<std::int32_t> failure_dialog_body(float num, float game_var_40) noexcept;
// failure_dialog's branch: answer 0 retries the mission, anything else
// raises MISSION_END_FAIL.
enum class FailureChoice : std::uint8_t { Retry, QuitToCity };
[[nodiscard]] FailureChoice failure_choice(int answer) noexcept;

}  // namespace openusm::world::mission_text

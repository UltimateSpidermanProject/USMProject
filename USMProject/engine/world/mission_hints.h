#pragma once

// N21: the retail hint system.
//
// There is no hint manager in USM.exe. Every "hint" named in the string
// dictionary (turn_on_hint_message(num), show_mission_hint, hint_spidey_death,
// venom_feed_hint, city_goals_hint, targeting_hint_dialog, ...) is a CHUCK
// script function of a mission script, and every one of them shows its text
// through the two retail text boxes (VERIFIED, PCPACK bytecode read with
// USMProject/tools/script_report; natives VERIFIED, PC_EXE):
//
//  * the MISSION TEXT box (text_box_small, widget [0x937B18]+0x20):
//    set_mission_text_box_flavor(num) 0x673640 -> 0x60D560 stores the flavor
//    at +0xB0; set_mission_text(num,...) shows the text; turn_off_mission_text()
//    0x673060 hides it; the scripts' own kill_mission_text(n) is delay(n) then
//    turn_off_mission_text(). The flavor only picks the gradient quad
//    (0x60D1BB, quads loaded by 0x643A80): 1 -> tb_small_gradient_hints
//    (+0xA0), 2 -> tb_small_gradient_reward (+0xA4), anything else ->
//    tb_small_gradient_text (+0x9C).
//  * the DIALOG box (text_box_big, widget [0x937B1C]+4):
//    set_dialog_box_flavor(num) 0x673600 -> 0x60DBC0 stores +0x9C; the draw
//    0x60D769 switch (jump table 0x60D8FC): 1 -> tb_big_gradient_hints
//    (+0x48), 2 -> tb_big_gradient_m_completed (+0x3C), 3 ->
//    tb_big_gradient_m_failed (+0x40), 4 -> tb_big_gradient_reward (+0x44),
//    anything else -> tb_big_gradient_generic_text (+0x4C);
//    bring_up_dialog_box_title(body, n, title, type) shows it.
//
// So which box a hint uses is decided by the NATIVE the script calls:
// mission text -> always the small box; dialog -> always the big box. A
// mission text longer than the small box's 2 lines is not moved to the big
// box by retail (the viewer's U28 fallback that does so is NATIVE).

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

namespace openusm::world::hints {

// 0x60D1BB.
[[nodiscard]] std::string_view mission_text_gradient(int flavor) noexcept;
// 0x60D769.
[[nodiscard]] std::string_view dialog_gradient(int flavor) noexcept;
// The S01 script sets flavor 1 at mission start (@1317) and never changes it
// before its tutorial texts, so the S01 mission texts use the hints gradient.
inline constexpr int kHintFlavor = 1;

enum class Box : std::uint8_t { MissionText, Dialog };

// One retail hint function, as its bytecode runs it. seconds < 0: the text
// stays until a later turn_off_mission_text(). delay_before: a delay() the
// function runs before showing the text.
struct Hint {
    std::string_view script, function;
    Box box;
    int flavor;
    std::uint32_t text;          // localized script text id
    std::uint32_t title = 0;     // dialog title text id (Dialog only)
    std::uint32_t dialog_type = 0;  // bring_up_dialog_box_title's last argument
    float seconds = -1;
    float delay_before = 0;
};

// Every hint function in the retail scripts (VERIFIED from the bytecode of
// the named mission packs; word addresses in the .cpp).
[[nodiscard]] const std::array<Hint, 16>& catalog() noexcept;
[[nodiscard]] std::optional<Hint> find(std::string_view script, std::string_view function) noexcept;

// s10_spidey_vs_sable turn_on_hint_message(num): num 1 -> text 32, 2 -> 34,
// 3 -> 32, 4 -> 32 (flavor 1, until turn_off_hint_message(num)).
[[nodiscard]] std::optional<std::uint32_t> s10_hint_message_text(int number) noexcept;

}  // namespace openusm::world::hints

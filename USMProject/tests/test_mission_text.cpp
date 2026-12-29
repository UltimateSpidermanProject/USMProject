// N04: set_mission_text 0x672C00 / 0x60A3E0 and bring_up_dialog_box_title
// 0x673240 / 0x60DC20 as pure functions (world/mission_text).

#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "test_harness.h"
#include "world/mission_text.h"

namespace {

using namespace openusm::world::mission_text;

std::uint32_t cell(float f) {
    std::uint32_t b = 0;
    std::memcpy(&b, &f, sizeof b);
    return b;
}

std::string text_of(std::int32_t id) {
    static const std::map<std::int32_t, std::string> texts{
        {30, "RETRY MISSION?"}, {31, "FAILURE!"}, {37, "PRESS AND HOLD ~l2 TO FEED ON PEOPLE!"},
        {500, "%d OF %d"}, {501, "LINE ONE\\nLINE TWO"}, {502, "TIME %f %s"}};
    const auto it = texts.find(id);
    return it == texts.end() ? std::string{} : it->second;
}

}  // namespace

OPENUSM_TEST(MissionText, format_specifiers) {
    const ScriptText lookup = text_of;
    CHECK_EQ(format("%d WEBS", {cell(3.7f)}, lookup), std::string("3 WEBS"));      // ftol truncates
    CHECK_EQ(format("%d", {cell(-2.9f)}, lookup), std::string("-2"));
    CHECK_EQ(format("%f", {cell(1.5f)}, lookup), std::string("1.500"));           // "%0.3f"
    CHECK_EQ(format("100%%", {}, lookup), std::string("100%"));                  // no argument consumed
    CHECK_EQ(format("%s!", {cell(31.0f)}, lookup), std::string("FAILURE!!"));
    // An unknown specifier drops both characters and consumes nothing.
    CHECK_EQ(format("A%qB%d", {cell(5.0f)}, lookup), std::string("AB5"));
    // A trailing '%' is dropped (its specifier is the terminator).
    CHECK_EQ(format("AB%", {}, lookup), std::string("AB"));
    CHECK_EQ(format("%d%d", {cell(1.0f), cell(2.0f)}, lookup), std::string("12"));
    CHECK_EQ(format("NO SPECIFIER", {}, lookup), std::string("NO SPECIFIER"));
    // %z reads the C string the cell points at.
    const CellString strings = [](std::uint32_t c) -> std::optional<std::string> {
        if (c == 0x1234) return std::string("PIER 54");
        return std::nullopt;
    };
    CHECK_EQ(format("AT %z.", {0x1234}, lookup, strings), std::string("AT PIER 54."));
    // NATIVE: a missing argument reads 0.
    CHECK_EQ(format("%d", {}, lookup), std::string("0"));
}

OPENUSM_TEST(MissionText, newline_expansion_skips_a_leading_one) {
    CHECK_EQ(expand_newlines("A\\nB"), std::string("A \nB"));
    CHECK_EQ(expand_newlines("A\\nB\\nC"), std::string("A \nB \nC"));
    // 0x60A3E0 `test eax,eax; jle`: a "\n" at index 0 stops the replacement.
    CHECK_EQ(expand_newlines("\\nA\\nB"), std::string("\\nA\\nB"));
    CHECK_EQ(expand_newlines("NONE"), std::string("NONE"));
}

OPENUSM_TEST(MissionText, set_mission_text_cells) {
    const ScriptText lookup = text_of;
    CHECK_EQ(mission_text({cell(37.0f)}, lookup), std::string("PRESS AND HOLD ~l2 TO FEED ON PEOPLE!"));
    CHECK_EQ(mission_text({cell(500.0f), cell(2.0f), cell(5.0f)}, lookup), std::string("2 OF 5"));
    CHECK_EQ(mission_text({cell(501.0f)}, lookup), std::string("LINE ONE \nLINE TWO"));
    CHECK_EQ(mission_text({cell(502.0f), cell(12.25f), cell(30.0f)}, lookup), std::string("TIME 12.250 RETRY MISSION?"));
    CHECK_EQ(mission_text({}, lookup), std::string());
}

OPENUSM_TEST(MissionText, dialog_request_and_answer) {
    // CITY_ARENA failure_dialog(-1): bring_up_dialog_box_title(30, 0, 31, 3).
    const auto failure = dialog_request({cell(30.0f), cell(0.0f), cell(31.0f)}, kFailureDialogFlavor);
    CHECK_EQ(failure.body, 30);
    CHECK_EQ(failure.title, 31);
    CHECK_TRUE(failure.yes_no);
    CHECK_FALSE(failure.records_hint);
    CHECK_TRUE(failure.format_args.empty());
    // Body 23 always takes title 175 (0x6732F0).
    CHECK_EQ(dialog_request({cell(23.0f), cell(1.0f), cell(81.0f)}, 0).title, kCongratulationsText);
    // V01: set_dialog_box_flavor(1); bring_up_dialog_box_title(82, 1, 81, 3).
    const auto hint = dialog_request({cell(82.0f), cell(1.0f), cell(81.0f)}, 1);
    CHECK_FALSE(hint.yes_no);
    CHECK_TRUE(hint.records_hint);
    CHECK_EQ(dialog_request({cell(82.0f), cell(1.0f), cell(81.0f), cell(4.0f)}, 1).format_args.size(), std::size_t{1});
    // 0x60DC20: yes/no -> 0 for the left link, 1 for the right; else 2.
    CHECK_EQ(dialog_answer(true, true), 0);
    CHECK_EQ(dialog_answer(true, false), 1);
    CHECK_EQ(dialog_answer(false, true), 2);
    CHECK_EQ(dialog_answer(false, false), 2);
}

OPENUSM_TEST(MissionText, failure_dialog_flow) {
    CHECK_EQ(*failure_dialog_body(-1.0f, 0.0f), kRetryMissionText);
    CHECK_EQ(*failure_dialog_body(252.0f, 7.0f), 252);
    CHECK_FALSE(failure_dialog_body(-1.0f, 1.0f).has_value());  // game var +40 == 1 or 2: no dialog
    CHECK_FALSE(failure_dialog_body(-1.0f, 2.0f).has_value());
    CHECK_TRUE(failure_choice(dialog_answer(true, true)) == FailureChoice::Retry);
    CHECK_TRUE(failure_choice(dialog_answer(true, false)) == FailureChoice::QuitToCity);
    CHECK_TRUE(failure_choice(2) == FailureChoice::QuitToCity);
}

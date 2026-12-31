// Tests for world/control_texts: the pad controls the retail texts spell out.
#include <cstdlib>
#include <filesystem>
#include <string>

#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "test_harness.h"
#include "world/control_texts.h"
#include "world/subtitles.h"

using namespace openusm::world;

OPENUSM_TEST(ControlTexts, sticks_and_buttons_become_tokens) {
    CHECK_EQ(control_texts("ESQUIVA CON EL JOYSTICK ANAL\323GICO IZQUIERDO."), std::string("ESQUIVA CON LAS TECLAS ~move."));
    CHECK_EQ(control_texts("AS VENOM IS LIFTING THE CAR, YOU CAN AIM WITH THE RIGHT STICK!"),
             std::string("AS VENOM IS LIFTING THE CAR, YOU CAN AIM WITH THE MOUSE!"));
    CHECK_EQ(control_texts("WEICHE MIT DEM LINKEN ANALOG-STICK AUS!"), std::string("WEICHE MIT DEN TASTEN ~move AUS!"));
    CHECK_EQ(control_texts("PULSANDO EL BOT\323N R3!"), std::string("PULSANDO EL BOT\323N ~r3!"));
    // The tokens the game already had, and other words, stay.
    CHECK_EQ(control_texts("PULSA ~circle PARA SELECCIONAR"), std::string("PULSA ~circle PARA SELECCIONAR"));
}

OPENUSM_TEST(ControlTexts, a_gamepad_keeps_its_sticks) {
    const ControlTextOptions pad{true, false};
    CHECK_EQ(control_texts("USE THE LEFT ANALOG STICK", pad), std::string("USE THE LEFT ANALOG STICK"));
    CHECK_EQ(control_texts("PRESSING THE SELECT BUTTON", pad), std::string("PRESSING THE ~select BUTTON"));
}

OPENUSM_TEST(ControlTexts, the_map_text_follows_the_map) {
    const std::string text = "IN THE LOWER RIGHT CORNER OF THE SCREEN IS THE MINI-MAP!";
    CHECK_EQ(control_texts(text), text);
    CHECK_EQ(control_texts("CANTO INFERIOR DIREITO", {true, true}), std::string("CANTO INFERIOR ESQUERDO"));
    CHECK_EQ(control_texts(text, {false, true}), std::string("IN THE LOWER LEFT CORNER OF THE SCREEN IS THE MINI-MAP!"));
}

// No text of the missions, in any language, still names a control of the pad.
OPENUSM_TEST(ControlTextsCorpus, no_pad_control_is_left) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the GLOBALTEXT packs");
    for (const auto language : {GameLanguage::English, GameLanguage::French, GameLanguage::German, GameLanguage::Spanish,
                                GameLanguage::Italian}) {
        const std::string name = game_language_name(language);
        const auto bytes = openusm::fs::read_file((std::filesystem::path(root) / ("GLOBALTEXT_" + name + ".PCPACK")).string());
        CHECK_TRUE(bool(bytes));
        const auto directory = openusm::format::parse_pcpack_directory(bytes->data(), bytes->size());
        CHECK_TRUE(bool(directory));
        std::size_t changed = 0, maps = 0;
        for (const auto& row : directory->generic_entries) {
            if (row.key_type != 48 || row.name_hash != openusm::retail_hash("globaltext_" + name + "_PS2")) continue;
            const auto view = openusm::format::pcpack_payload_view(bytes->data(), bytes->size(), row);
            CHECK_TRUE(bool(view));
            for (std::int32_t id = 0; id < 400; ++id) {
                const auto text = subtitle_text(view->data, view->size, id);
                if (!text) continue;
                const auto now = control_texts(*text, {false, true});
                changed += control_texts(*text) != *text;
                maps += now != control_texts(*text);
                for (const char* word : {"STICK", "LEVETTA", "R3", " SELECT ", "SELECT-", "ANALOG"})
                    CHECK_MSG(now.find(word) == std::string::npos, name + " " + std::to_string(id) + ": " + now);
            }
        }
        std::printf("    %s changed=%zu map=%zu\n", name.c_str(), changed, maps);
        CHECK_TRUE(changed >= 8);  // the control: the phrases were there
        CHECK_EQ(maps, std::size_t{1});
    }
}

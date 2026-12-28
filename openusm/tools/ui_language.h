#pragma once

// NATIVE: the viewer's own menus are written in Spanish; this table gives the
// same sentences in the other four languages of the game (GLOBALTEXT_*). The
// texts of the game itself never come through here: they are read from the pack
// of the chosen language.

#include "world/subtitles.h"

#include <string>
#include <string_view>

namespace openusm::ui {

void set_language(world::GameLanguage language) noexcept;
[[nodiscard]] world::GameLanguage language() noexcept;

// A whole sentence of the remastered interface. What the table does not know
// comes back as it is.
[[nodiscard]] std::wstring tr(const std::wstring& spanish);
// A row, a help line or a notice of the retail-style menus: Latin-1 capitals,
// "NAME   VALUE" translated in two halves.
[[nodiscard]] std::string tr_menu(const std::string& spanish);

}  // namespace openusm::ui

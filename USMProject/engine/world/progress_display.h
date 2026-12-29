#pragma once

// U24: the city goals of the pause menu. CITY_ARENA's
// set_progression_display_vars() (PCPACK bytecode, word 0x298F..) counts the
// tokens, medals, tours and city events of the game variables and stores them
// by name with set_game_info_num. It runs at every progression step; here it
// runs on a copy of the script for the profile the menu shows.

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "world/script_effects.h"

namespace openusm::world {

// `source` is the CITY_ARENA script with its library and variable blocks,
// `game_vars` the bytes of the profile's game variables. Empty when the script
// does not load or does not finish.
[[nodiscard]] std::map<std::string, float> progression_display_values(const EffectScript::Source& source,
                                                                      const std::vector<std::uint8_t>& game_vars);

}  // namespace openusm::world

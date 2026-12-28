#include "world/progress_display.h"

#include <algorithm>

namespace openusm::world {

std::map<std::string, float> progression_display_values(const EffectScript::Source& source,
                                                        const std::vector<std::uint8_t>& game_vars) {
    std::map<std::string, float> values;
    auto loaded = EffectScript::load(source);
    if (!loaded) return values;
    auto& script = **loaded;
    auto& vm = script.vm();
    if (const auto block = vm.variable_block(true); block && block->second == game_vars.size())
        if (auto* bytes = vm.memory().bytes(block->first, block->second))
            std::copy(game_vars.begin(), game_vars.end(), bytes);
    vm.bind_native(0, 303, [&values](chuck::NativeContext& n) {  // set_game_info_num(str,num) 0x663B90
        const float value = n.pop_num().value_or(0.0f);
        if (const auto name = n.pop_string()) values[*name] = value;
        return true;
    });
    if (!script.start("set_progression_display_vars()")) return {};
    for (int i = 0; i < 8; ++i) script.step(EffectScript::kFrame);
    return values;
}

}  // namespace openusm::world

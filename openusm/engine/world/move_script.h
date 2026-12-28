#pragma once

#include <array>
#include <string_view>

namespace openusm::world {

// The script class a move names (results.field_10 mString, 0x456FC0) lives in
// the actor's own program: green_goblin, beetle, rhino and
// ultimate_spiderman. This is what their constructors and activate() raise for
// the missions to hear; the rest of those programs (auras, charges, shields)
// is not here, nor the classes no move names (laser_fired, shock_waved and
// gg_fireball_recover are in no pack's moves). PCPACK_DIRECTORY: the programs
// GREEN_GOBLIN, BEETLE, RHINO and ULTIMATE_SPIDERMAN.
struct MoveSignal {
    std::string_view script;
    const char* signal;
    bool from_actor;  // raised on him, not on nobody
};

inline constexpr std::array<MoveSignal, 10> kMoveSignals{{
    {"gg_fireball_1_fire", "FIREBALL_FIRED", false},
    {"gg_fireball_2_fire_r", "FIREBALL_FIRED", false},
    {"gg_fireball_2_charge", "_green_goblin::GOBLIN_CHARGING", true},
    {"gg_super_fire_jump_pound", "_green_goblin::GOBLIN_TIRED", true},
    {"gg_fire_jump_pound", "_green_goblin::GOBLIN_JUMPING", true},
    {"threw_grenade", "GRENADE_THROWN", false},
    {"rhino_pound_cement", "RHINO_GETTING_STUCK", false},
    {"rhino_unpound_cement", "RHINO_GETTING_UNSTUCK", false},
    {"web_tie", "SPIDEY_SHOT_WEB", false},
    // Show_Blade's activate() leaves -0.01 s on a clock; the program raises this
    // as it switches the blades on (activate_charge_attack).
    {"Show_Blade", "_beetle::STARTING_BLADE_CHARGE", true},
}};

[[nodiscard]] constexpr const MoveSignal* move_signal(std::string_view script) noexcept {
    for (const auto& entry : kMoveSignals)
        if (entry.script == script) return &entry;
    return nullptr;
}

// Program_Wall_Script (BEETLE) writes a parameter of his own instead: 1 from
// activate() to deactivate(). v10_beetle_battle's damage_watcher_p3 reads it
// (0x66A320) to close the bombing phase; without it only its 240 s clock does.
inline constexpr std::string_view kProgramWallScript = "Program_Wall_Script";
inline constexpr const char* kSettingWallParam = "beetle/setting_wall";

}  // namespace openusm::world

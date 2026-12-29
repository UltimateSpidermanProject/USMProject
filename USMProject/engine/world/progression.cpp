#include "world/progression.h"

#include <cstring>

#include "world/combat_rules.h"

namespace openusm::world::progression {

float GameVars::get(std::uint32_t offset) const noexcept {
    float value = 0;
    if (std::size_t{offset} + 4 <= bytes_.size()) std::memcpy(&value, bytes_.data() + offset, 4);
    return value;
}

bool GameVars::set(std::uint32_t offset, float value) noexcept {
    if (std::size_t{offset} + 4 > bytes_.size()) return false;
    std::memcpy(bytes_.data() + offset, &value, 4);
    return true;
}

std::optional<SwingUpgrade> handle_race_unlocking(const GameVars& gv, std::int32_t swing_speed) noexcept {
    // CHUCK compares floats; the level is the float the script pushed.
    const auto v = static_cast<float>(swing_speed);
    if (gv.get(kGvTorchRace01Done) != 0.0f && v < 3.0f) return SwingUpgrade{3, kSwingUpgradeBody[2]};  // @2029
    if (gv.get(kGvTorchRace00Done) != 0.0f && v < 2.0f) return SwingUpgrade{2, kSwingUpgradeBody[1]};  // @2059
    if (gv.get(kGvTorchRace000Done) != 0.0f && v < 1.0f) return SwingUpgrade{1, kSwingUpgradeBody[0]}; // @2089
    return std::nullopt;
}

std::int32_t city_swing_speed(const GameVars& gv) noexcept {
    const auto upgrade = handle_race_unlocking(gv, kCityStartSwingSpeed);
    return upgrade ? upgrade->level : kCityStartSwingSpeed;
}

std::optional<SwingDragRows> swing_drag_rows(std::int32_t level) {
    if (level < 0 || level > 3) return std::nullopt;  // 0x694C0E: cmp edi,3 / ja
    const auto n = std::to_string(level);
    return SwingDragRows{"physics_swing_drag_" + n, "physics_swing_drag_min_speed_" + n};
}

void restore_torch_race_requirements(GameVars& gv) noexcept {
    // CITY_ARENA set_torch_token @2A2B..2B07 checks one new tier per
    // invocation. Four zero requirements grant a race at each unrelated
    // mission end, repeatedly announcing Johnny at the Baxter Building.
    for (const auto offset : kGvTorchRaceRequirements)
        if (gv.get(offset) != 0.0f) return;
    for (const auto offset : kGvTorchRaceRequirements)
        gv.set(offset, 5.0f);  // GAME INIT_GV @047B..0490, easy through insane
}

GameVars new_game_vars(std::vector<std::uint8_t> master_block) {
    GameVars gv(std::move(master_block));
    gv.set(kGvNumCurrentStory, kNewGameStory);                 // INIT_GV @01E7
    gv.set(kGvCombatLevel, combat::kNewGameCombatLevel);       // INIT_GV @020B
    for (const auto offset : {kGvTorchRace000Done, kGvTorchRace00Done, kGvTorchRace01Done})
        gv.set(offset, 0.0f);                                  // INIT_GV @01C9..@01D8
    gv.set(kGvCurrentMaxHitPoints, 100.0f);                    // INIT_GV @00F1
    restore_torch_race_requirements(gv);
    return gv;
}

int health_level(const GameVars& gv) noexcept {
    const float level = gv.get(kGvHealthUnlocked);
    return level >= 3 ? 3 : level >= 2 ? 2 : level >= 1 ? 1 : 0;
}

float spiderman_max_hit_points(const GameVars& gv) noexcept {
    static constexpr float by_level[]{100.0f, 133.0f, 166.0f, 200.0f};
    const float kept = gv.get(kGvCurrentMaxHitPoints);
    return kept >= 1.0f ? kept : by_level[health_level(gv)];
}

}  // namespace openusm::world::progression

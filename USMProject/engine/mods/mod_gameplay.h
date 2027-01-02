#pragma once

#include "world/input_bindings.h"

#include <array>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace openusm::mods {

inline constexpr unsigned kGameplayApiVersion = 1;
inline constexpr unsigned kGameplayFileLimit = 64 * 1024;
inline constexpr int kJumpHeightDefault = 100;
inline constexpr int kJumpHeightMin = 25;
inline constexpr int kJumpHeightMax = 400;

enum class GameplayAction {
    AddHealth, RestoreHealth, ToggleInvincibility, SwitchCharacter,
    ToggleDebug, SetTime, ReturnToBugle, ResetTools, BrowseCharacters, SetJumpHeight, AdjustJumpHeight,
    SetHealth, AdjustHealth, BrowseInteriors, TeleportInterior
};

struct GameplayLabel {
    std::map<std::string,std::string,std::less<>> translations;
    const std::string& get(std::string_view locale) const;
};

struct GameplayModel {
    std::string pack, actor, entity;
    bool operator==(const GameplayModel& other) const {
        return pack == other.pack && actor == other.actor && entity == other.entity;
    }
};
std::optional<GameplayModel> gameplay_model(std::string_view value);

struct GameplayItem {
    GameplayLabel label;
    GameplayAction action;
    // Action parameter. Jump height uses a percent or a signed change in percentage points.
    int value = 0;
    std::optional<GameplayModel> model{};
    bool native_moves = true;
    std::string destination{};
};

struct GameplayMenu {
    GameplayLabel title;
    std::vector<GameplayItem> items;
};

enum class GameplayInput { Punch, Kick, Special, Swing, Feed, Count };
using GameplayAttacks = std::array<std::optional<std::string>,static_cast<std::size_t>(GameplayInput::Count)>;

inline constexpr std::size_t kGameplayAttackBindLimit = 16;
struct GameplayAttackBind {
    std::string id, owner, clip;
    GameplayLabel label;
    std::array<world::input::Binding,world::input::kSlotCount> defaults{};
    std::optional<unsigned> damage, reach;
};
bool gameplay_attack_binding_allowed(world::input::Binding binding) noexcept;

struct GameplayPlayer {
    std::optional<GameplayModel> model;
    std::optional<unsigned> max_health, damage;
    std::optional<bool> invincible;
    std::optional<int> jump_height, move_speed;
    std::optional<bool> can_swing, can_super_jump, can_wall_crawl, can_feed, hunger;
    GameplayAttacks attacks;
    std::vector<GameplayAttackBind> attack_binds;
    bool native_moves = false;
    void overlay(const GameplayPlayer& later);
};
using GameplayPlayers = std::array<GameplayPlayer,2>; // Spider-Man, Venom

struct GameplayConfig {
    std::optional<GameplayMenu> menu;
    GameplayPlayers players;
};

GameplayConfig parse_gameplay_config(std::string_view data, const std::string& file);

// Only declarative labels and registered actions. Parsing never executes an action.
GameplayMenu parse_gameplay_menu(std::string_view data, const std::string& file);

} // namespace openusm::mods

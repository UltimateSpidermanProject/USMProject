#pragma once

// N18: what raises the two progression levels the hero's physics and combat
// read, ported from the retail CHUCK script CITY_ARENA (CITY_ARENA.PCPACK,
// type 15) and USM.exe. Script provenance is the word address inside the
// executable ("@2015"), decoded with format::decode_pc_script_function.
//
// 1. Swing speed level (game_data_meat +0x68, game info "SWING_SPEED")
//    - mission_handler() @375D: set_game_info_num("SWING_SPEED", 0) every
//      time the city mission handler starts, before handle_load_game() /
//      handle_unlocking(gv_num_current_story, 0) (@3771 / @3786). So the
//      saved meat value is always rebuilt from the game variables.
//    - handle_race_unlocking(num) @2015, called first by handle_unlocking:
//        v = get_game_info_num("SWING_SPEED")
//        if (gv_torch_race_01_done && v < 3)  set 3; dialog(title 291, body 294)
//        elif (gv_torch_race_00_done && v < 2) set 2; dialog(291, 293)
//        elif (gv_torch_race_000_done && v < 1) set 1; dialog(291, 292)
//        set_race_tokens()
//      (BFKEEP @201E / @204E / @207E short-circuits the flag; LT @2026.)
//      Dialog texts are SCRIPT text ids: 291 "MEJORA LA VELOCIDAD DE
//      BALANCEO", 292/293/294 "nivel dos/tres/cuatro" (SPANISH).
//    - setup_for_swing 0x694AF0 reads the level (0x694B86) and, for 0..3,
//      loads physics_swing_drag_<n> / physics_swing_drag_min_speed_<n>
//      (jump table 0x694D64). Any other level keeps the values read before
//      the switch (UNKNOWN which rows those are; not modelled).
//    - game_data_meat::init 0x579420 stores 2 (0x5794EA), but the city
//      script overwrites it with 0 before the hero can swing.
//
// 2. Combat level (gv_combat_level): world/combat_rules.h. handle_unlocking
//    also calls handle_combo_unlocking(story, f) (@27C5).
//
// Not ported (no host for them yet, recorded for the plan): set_up_tokens,
// handle_tour_unlocking (the open city runs it from its own bytecode), unlock_chars,
// unlock_concept, handle_costume_unlocking.

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace openusm::world::progression {

// Byte offsets in the script_gv "master" game-variable block (GAME.PCPACK,
// type 42). VERIFIED against the block's symbol table (corpus test).
inline constexpr std::uint32_t kGvNumCurrentStory = 0x28;
inline constexpr std::uint32_t kGvCombatLevel = 0x48;
inline constexpr std::uint32_t kGvCurrentMaxHitPoints = 0x1008;  // 4104, gv_current_max_hitpoints
inline constexpr std::uint32_t kGvHealthUnlocked = 0x1564;       // 5476, gv_health_ulocked: 0..3
inline constexpr std::uint32_t kGvCurrentCityTod = 6060;       // Spider-Man's hour of the open city
inline constexpr std::uint32_t kGvCurrentVenomCityTod = 6064;
inline constexpr std::uint32_t kGvTorchRace000Done = 0x1054;  // 4180
inline constexpr std::uint32_t kGvTorchRace00Done = 0x1058;   // 4184
inline constexpr std::uint32_t kGvTorchRace01Done = 0x105C;   // 4188
inline constexpr std::array<std::uint32_t,4> kGvTorchRaceRequirements{6028,6032,6036,6040};

inline constexpr float kNewGameStory = 1.0f;  // INIT_GV @01E7: PSH 1.0 / POP gv 40
inline constexpr std::int32_t kMeatInitSwingSpeed = 2;  // 0x5794EA (overwritten by the script)
inline constexpr std::int32_t kCityStartSwingSpeed = 0;  // mission_handler @375D

inline constexpr unsigned kSwingUpgradeTitle = 291;  // script text ids
inline constexpr unsigned kSwingUpgradeBody[3] = {292, 293, 294};

// A view over a copy of the game-variable block (floats at byte offsets).
class GameVars {
public:
    GameVars() = default;
    explicit GameVars(std::vector<std::uint8_t> bytes) : bytes_(std::move(bytes)) {}
    [[nodiscard]] float get(std::uint32_t offset) const noexcept;
    bool set(std::uint32_t offset, float value) noexcept;  // false when out of range
    [[nodiscard]] const std::vector<std::uint8_t>& bytes() const noexcept { return bytes_; }
    [[nodiscard]] bool empty() const noexcept { return bytes_.empty(); }

private:
    std::vector<std::uint8_t> bytes_;
};

struct SwingUpgrade {
    std::int32_t level = 0;
    unsigned body_text = 0;  // script text id
};

// handle_race_unlocking(num): the new SWING_SPEED and its dialog, or nothing.
[[nodiscard]] std::optional<SwingUpgrade> handle_race_unlocking(const GameVars& gv, std::int32_t swing_speed) noexcept;

// The level the city script leaves after mission_handler: 0, then
// handle_race_unlocking (one step: the elif chain picks the highest flag).
[[nodiscard]] std::int32_t city_swing_speed(const GameVars& gv) noexcept;

// setup_for_swing 0x694AF0 rows for a level, or nothing outside 0..3.
struct SwingDragRows {
    std::string drag, min_speed;
};
[[nodiscard]] std::optional<SwingDragRows> swing_drag_rows(std::int32_t level);

// The new-game game variables: the master block's stored values with the
// INIT_GV writes this port reads (story 1, combat level 1, torch races 0).
// UNKNOWN: INIT_GV's other ~100 writes (indexed stores included) are not
// executed here; those variables keep their block values.
[[nodiscard]] GameVars new_game_vars(std::vector<std::uint8_t> master_block);

// Older frontend saves omitted all four INIT_GV thresholds. Preserve any
// configured requirements, including a zero in a custom progression.
void restore_torch_race_requirements(GameVars& gv) noexcept;

// Spider-Man's life. A new game gives him 100 (INIT_GV @00F1) and
// handle_tour_unlocking raises it: 133 after the first combat tour, 166 after
// 8, 200 after 20 (CITY_ARENA @2184..@21A6, @25A6..@25F8). VERIFIED.
[[nodiscard]] int health_level(const GameVars& gv) noexcept;       // 0..3
// gv_current_max_hitpoints; a save of this port from before it was kept has 0
// there and takes its level's.
[[nodiscard]] float spiderman_max_hit_points(const GameVars& gv) noexcept;

}  // namespace openusm::world::progression

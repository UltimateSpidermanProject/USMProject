#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/result.h"

namespace openusm::format {

enum class MissionHero : std::uint32_t { SpiderMan = 0x8000, Venom = 0x4000, Other = 0x10000 };
enum class MissionVariableStorage { Game, Shared };

struct MissionVariable {
    MissionVariableStorage storage;
    std::uint32_t byte_offset;
};

struct PcMissionStateTest {
    MissionVariable left;
    std::optional<MissionVariable> right;
    float constant = 0;
    std::uint32_t flags = 0;

    // Normal mission dispatch in PC retail. Forced/debug dispatch can modify
    // the variables before comparing and uses a separate path.
    [[nodiscard]] bool compare(float left_value, float right_value) const noexcept;
};

struct PcMissionSlice {
    std::size_t first = 0, count = 0;
};

struct PcMissionInstance {
    std::optional<std::array<float, 16>> transform;
    std::array<float, 3> position{};
    std::string key, script_data;
    PcMissionSlice markers, camera_markers, transform_markers, camera_transform_markers;
    PcMissionSlice numbers, strings, positions;
    std::vector<PcMissionStateTest> tests;
    std::uint32_t flags = 0, patrol = 0;
};

struct PcMissionCondition {
    std::string script, tag, field_2c, field_30;
    std::array<float, 2> ranges{};
    std::vector<PcMissionInstance> instances;
    std::vector<PcMissionStateTest> tests;
    std::uint32_t flags = 0;
    std::uint8_t field_20 = 0;

    [[nodiscard]] bool applies_to(MissionHero hero) const noexcept {
        return (flags & static_cast<std::uint32_t>(hero)) != 0;
    }
};

struct PcMissionTable {
    std::vector<std::array<float, 3>> markers, positions;
    std::vector<std::array<float, 6>> camera_markers;
    std::vector<std::array<float, 12>> transform_markers, camera_transform_markers;
    std::vector<float> numbers;
    std::vector<std::string> strings;
    std::vector<PcMissionCondition> conditions;
};

struct PcMissionVariables {
    struct Symbol {
        std::string name;
        std::uint32_t byte_offset;
    };
    std::vector<std::uint8_t> initial_data;
    std::vector<Symbol> symbols;

    [[nodiscard]] std::optional<float> get(std::uint32_t byte_offset) const noexcept;
    bool set(std::string_view name, float value) noexcept;
};

// MASTER script variable containers, generic types 42 (game) and 43 (shared).
[[nodiscard]] Result<PcMissionVariables> parse_pc_mission_variables(
    const std::uint8_t* data, std::size_t size) noexcept;

// Read-only state gates for normal dispatch. Spatial, time-of-day and
// instance-selection rules are handled separately by the mission manager.
[[nodiscard]] bool matches_pc_mission_state(const std::vector<PcMissionStateTest>& tests,
    const PcMissionVariables& game, const PcMissionVariables& shared) noexcept;

// Read a generic type-27 resource. The table owns its data after parsing.
[[nodiscard]] Result<PcMissionTable> parse_pc_mission_table(
    const std::uint8_t* data, std::size_t size) noexcept;

}  // namespace openusm::format

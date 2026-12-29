#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "core/result.h"

namespace openusm::format {

struct PcScriptFunction {
    std::uint32_t owner = 0, full_name = 0, name = 0, argument_bytes = 0, flags = 0;
    std::size_t first_word = 0, word_count = 0;
};

struct PcScriptExecutable {
    struct ObjectFunctions {
        std::size_t first = 0, count = 0;
    };

    std::string name;
    std::vector<std::uint16_t> code;
    std::vector<std::uint32_t> objects;
    std::vector<PcScriptFunction> functions;
    // Indexed by the serialized object-name order used by CHUCK operands.
    std::vector<ObjectFunctions> functions_by_object_name;
    std::vector<std::string> strings;
    std::size_t link_records = 0;
};

struct PcScriptInstruction {
    std::size_t word = 0;
    std::uint8_t opcode = 0, argument_type = 0;
    std::uint16_t data_bytes = 4;
    std::array<std::uint16_t,2> arguments{};
};

struct PcScriptInstance {
    struct Vector { std::uint16_t field; std::array<float, 3> value; };
    struct Pose {
        std::uint16_t field;
        std::array<float, 3> position;
        float yaw;
        bool relative_to_mission;
    };
    std::string name;
    std::vector<Vector> vectors;
    std::vector<Pose> poses;
    // Child instance references keyed by the parent object's byte offset.
    struct Child { std::uint16_t field; std::size_t instance; };
    std::vector<Child> children;
};

[[nodiscard]] Result<std::vector<PcScriptInstance>> parse_pc_script_instances(
    const std::uint8_t* data, std::size_t size) noexcept;

// Bounded, owning view of a pristine PC generic type-15 script executable.
// Function offsets index the stored bytecode. Linking and execution are separate.
[[nodiscard]] Result<PcScriptExecutable> parse_pc_script(
    const std::uint8_t* data, std::size_t size) noexcept;
[[nodiscard]] Result<std::vector<PcScriptInstruction>> decode_pc_script_function(
    const PcScriptExecutable& script, const PcScriptFunction& function) noexcept;
// Resolve an unlinked SFR operand to an index into functions. The same
// reference form is used by calls, thread spawns and signal callbacks.
[[nodiscard]] Result<std::size_t> resolve_pc_script_function(
    const PcScriptExecutable& script, const PcScriptInstruction& instruction) noexcept;

// Bounded execution for a standalone num -> num function with no host or
// script calls. Unsupported instructions fail when reached.
[[nodiscard]] Result<float> run_pc_script_numeric(
    const PcScriptExecutable& script, const PcScriptFunction& function, float argument) noexcept;

}  // namespace openusm::format

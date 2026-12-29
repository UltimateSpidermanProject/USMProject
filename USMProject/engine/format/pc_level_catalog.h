#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "core/result.h"

namespace openusm::format {

struct PcLevelDescriptor {
    std::string name;
    std::string field_20;
    std::string field_60;
    std::uint32_t memory_map_index = 0;
    std::array<std::uint32_t, 7> remaining_words{};
};

// Reads the unique generic DESCRIPTOR named "level" from the supplied
// startup PCPACK. Entries stay in serialized order, with owned strings.
// The caller chooses the pack. This does not mount a level or apply a map.
[[nodiscard]] Result<std::vector<PcLevelDescriptor>> read_pc_level_catalog(
    const std::uint8_t* pack, std::size_t size) noexcept;

}  // namespace openusm::format

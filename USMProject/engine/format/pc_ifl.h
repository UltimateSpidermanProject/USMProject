#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

#include "core/result.h"

namespace openusm::format {

// Expanded frame hashes in playback order, including held and repeated frames.
[[nodiscard]] Result<std::vector<std::uint32_t>> parse_pc_ifl(std::string_view text);

}  // namespace openusm::format

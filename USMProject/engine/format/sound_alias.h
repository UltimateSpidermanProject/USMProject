#pragma once

#include "core/result.h"
#include "core/retail_string_hash.h"
#include <cstddef>
#include <cstdint>
#include <vector>

namespace openusm::format {

struct SoundAlias {
    RetailStringHash key, wave;
    float volume, pitch;
    float near_distance, far_distance;
};

// GLOBAL, generic resource 60. The caller keeps WBK residency separate.
class SoundAliases {
public:
    static Result<SoundAliases> parse(const std::uint8_t* data, std::size_t size);
    static Result<SoundAliases> from_pack(const std::uint8_t* data, std::size_t size);
    // PC 0x5204AE..0x5204FD: a direct wave wins. Never chain aliases.
    [[nodiscard]] const SoundAlias* lookup(RetailStringHash key, bool direct_wave) const noexcept;
    [[nodiscard]] const std::vector<SoundAlias>& rows() const noexcept { return rows_; }
private:
    std::vector<SoundAlias> rows_;
};

}  // namespace openusm::format

#pragma once

#include <cstddef>
#include <cstdint>

#include "core/result.h"

namespace openusm::mash {

inline constexpr std::size_t kGenericMashHeaderSize = 16;
inline constexpr std::uint32_t kFlagInUse = 0x80000000u;
inline constexpr std::uint32_t _MASH_FLAG_IN_USE = kFlagInUse;
inline constexpr std::uint32_t kFlagClassed = 0x40000000u;
inline constexpr std::uint16_t kSkeletonIfcFlag = 0x40;

// The byte image can start at an unaligned address on a little-endian host.
#pragma pack(push, 1)
struct GenericMashHeader {
    std::uint32_t safety_key;
    std::uint32_t field_4;
    std::int32_t field_8;
    std::uint16_t class_id;
    std::uint16_t field_E;

    [[nodiscard]] constexpr bool is_flagged(std::uint32_t mask) const noexcept {
        return (field_4 & mask) != 0;
    }

    [[nodiscard]] constexpr std::uint16_t get_class_id() const noexcept {
        return class_id;
    }

    [[nodiscard]] constexpr std::uint32_t generate_safety_key() const noexcept {
        // Reducing the final sum to 28 bits also removes the flag bits.
        const auto extent = static_cast<std::uint32_t>(field_8);
        const auto sum = 0x0BADBA5Du + extent + class_id + field_E - field_4;
        return 0x70000000u | (sum & 0x0FFFFFFFu);
    }

    [[nodiscard]] Result<std::size_t> payload_size() const noexcept;
    [[nodiscard]] std::uint8_t* get_mash_data() noexcept;
    [[nodiscard]] const std::uint8_t* get_mash_data() const noexcept;
};
#pragma pack(pop)

using generic_mash_header = GenericMashHeader;
static_assert(sizeof(GenericMashHeader) == kGenericMashHeaderSize);
static_assert(alignof(GenericMashHeader) == 1);

[[nodiscard]] Result<GenericMashHeader> parse_generic_mash_header(
    const std::uint8_t* image, std::size_t image_size, std::size_t offset) noexcept;

}  // namespace openusm::mash

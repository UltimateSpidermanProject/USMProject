#pragma once

// CITY_ARENA.PCPACK "city_arena" (resource type 44): token_def_list, the
// positions of the city's tokens (world +0x188; read by 0x6367B7 for the
// zoomed-out map and by 0x550A9E for the pickups).
//
// Layout (VERIFIED on the shipped list, which it covers to the last byte):
//   +0x04 u32 count, +0x14 u32 count per type 0..8, then `count` pointer
//   slots, then the token_defs: 0x30 bytes each (+0x04 name length,
//   +0x08 0x15BADBAD, +0x10 position, +0x1C type, +0x20 number, +0x24 i16 id)
//   followed by the name with its NUL, padded to 4, when it has one.

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace openusm::format {

inline constexpr std::uint32_t kTokenDefResource = 44;

// enable_tokens_of_type's index (0x50D550). The arena script enables 4 for
// Spider-Man and 5 for Venom (set_up_tokens @1B6A..1B9A).
enum class TokenType : std::int32_t {
    // 0..2 are the pickups "MV_TOKEN_01", "CV_TOKEN_01" and "ST_TOKEN_01".
    RaceSpiderMan = 4, RaceVenom = 5, CombatTour = 6, StormRace = 8,
};

struct TokenDef {
    std::array<float, 3> position{};
    std::int32_t type = -1, number = -1;
    std::int16_t id = -1;
    std::string name;
};

// Empty when the list does not match the layout.
[[nodiscard]] std::vector<TokenDef> parse_token_defs(const std::uint8_t* data, std::size_t size);

}  // namespace openusm::format

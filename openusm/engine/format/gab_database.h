// The gab database: which voice lines each speaker owns for each expression.
//
// GAME.PCPACK, name GAB_DATABASE, generic resource type 59. USM.exe keeps it at
// 0x968510 (set by 0x5BA850) after gab_database::un_mash 0x5DF4A0 -> 0x5E9E90
// (speakers) -> 0x5E7000 (expressions). VERIFIED against the shipped image:
// the walk below consumes every byte of it.
//
//   vector  {u32 0, u32 count, u32 ptr, u32 capacity, u32 flags}   20 bytes
//   count pointer slots, then `count` speakers:
//     speaker    {char id[3], pad, vector}                         24 bytes
//     count pointer slots, then `count` expressions:
//       expression {u32 name, f32 cooldown, u32 0, u32 count, u32 ptr, u32 capacity}
//       count lines {u32 line, u32 sound}
//
// `line` names the sentence without its speaker (TERR08TERROR) and is what the
// "said recently" list compares; `sound` is the speaker's recording
// (CIT_TERR08_MW1_Terror), a sound alias or a wave.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "core/result.h"
#include "core/retail_string_hash.h"

namespace openusm::format {

inline constexpr std::uint32_t kGabDatabaseKeyType = 59;

struct GabLine {
    RetailStringHash line = 0, sound = 0;
};

struct GabExpression {
    RetailStringHash name = 0;
    float cooldown = 0;  // seconds a spoken line stays in the "said recently" list
    std::vector<GabLine> lines;
};

struct GabSpeaker {
    std::string id;  // three characters, e.g. "MW1"
    std::vector<GabExpression> expressions;
};

class GabDatabase {
public:
    static Result<GabDatabase> parse(const std::uint8_t* data, std::size_t size);
    static Result<GabDatabase> from_pack(const std::uint8_t* data, std::size_t size);

    // 0x5C5580: binary search of the speaker (0x5BA7E0: _strnicmp of three
    // characters), then of the expression hash (0x5BA810). Null when absent;
    // retail then logs "Could not find gab expression %s for %s." and is silent.
    [[nodiscard]] const GabExpression* find(std::string_view speaker, RetailStringHash expression) const noexcept;
    [[nodiscard]] const std::vector<GabSpeaker>& speakers() const noexcept { return speakers_; }

private:
    std::vector<GabSpeaker> speakers_;
};

}  // namespace openusm::format

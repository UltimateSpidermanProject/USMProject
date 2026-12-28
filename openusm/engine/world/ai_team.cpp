#include "world/ai_team.h"

#include <array>
#include <cstring>

#include "core/retail_string_hash.h"
#include "format/pcpack_payload.h"

namespace openusm::world::ai_team {
namespace {

constexpr std::array<const char*, kTeamCount> kNames{
    "SPIDERMAN", "VENOM", "BOSS", "NONATTACK_BOSS", "SHIELD", "POLICE", "GANG_SKULLS", "GANG_HELLIONS",
    "GANG_FTB", "GANG_SKINHEAD", "GANG_MERC", "GANG_SRK", "TRASK", "CIVILIAN", "PEDESTRIAN"};

// 0x96C8B0 after 0x6C4D80: {hostile, friendly} per team, bit i = team i.
constexpr std::array<std::array<std::uint32_t, 2>, kTeamCount> kMasks{{
    {0x1FC6, 0x0031},  // SPIDERMAN
    {0x7FFD, 0x0000},  // VENOM
    {0x0013, 0x1FCC},  // BOSS
    {0x0013, 0x1FCC},  // NONATTACK_BOSS
    {0x1FCE, 0x0031},  // SHIELD
    {0x1FCE, 0x0031},  // POLICE
    {0x00B3, 0x1F4C},  // GANG_SKULLS
    {0x0073, 0x1F8C},  // GANG_HELLIONS
    {0x0E33, 0x11CC},  // GANG_FTB
    {0x0D33, 0x12CC},  // GANG_SKINHEAD
    {0x0B33, 0x14CC},  // GANG_MERC
    {0x0733, 0x18CC},  // GANG_SRK
    {0x0031, 0x1FCE},  // TRASK
    {0x1FCE, 0x6031},  // CIVILIAN
    {0x0000, 0x6031},  // PEDESTRIAN
}};

}  // namespace

const char* team_name(Team team) noexcept { return kNames[static_cast<std::size_t>(team)]; }

std::optional<Team> team_by_hash(std::uint32_t name_hash) noexcept {
    for (std::size_t i = 0; i < kTeamCount; ++i)
        if (retail_hash(kNames[i]) == name_hash) return static_cast<Team>(i);
    return std::nullopt;
}

bool hostile(Team a, Team b) noexcept {
    return (kMasks[static_cast<std::size_t>(a)][0] & (1u << static_cast<unsigned>(b))) != 0;
}

bool friendly(Team a, Team b) noexcept {
    return (kMasks[static_cast<std::size_t>(a)][1] & (1u << static_cast<unsigned>(b))) != 0;
}

std::optional<Team> find_team_param(const std::uint8_t* data, std::size_t size) noexcept {
    if (!data || size < 12) return std::nullopt;
    const auto key = retail_hash("team");
    for (std::size_t at = 0; at + 12 <= size; at += 4) {
        std::uint32_t word[3];
        std::memcpy(word, data + at, sizeof word);
        if (word[2] != key || word[1] != 2) continue;
        if (const auto team = team_by_hash(word[0])) return team;
    }
    return std::nullopt;
}

std::optional<Team> entity_team(const std::uint8_t* pack, std::size_t size,
                                const format::PcPackDirectory& directory, std::uint32_t entity_name) noexcept {
    constexpr std::uint32_t kEntityType = 4, kAiType = 56;
    for (const auto type : {kAiType, kEntityType})
        for (const auto& row : directory.generic_entries) {
            if (row.key_type != type || row.name_hash != entity_name || !row.payload_size) continue;
            const auto view = format::pcpack_payload_view(pack, size, row);
            if (!view) continue;
            if (const auto team = find_team_param(view->data, view->size)) return team;
        }
    // Neither: the AI resource the entity's own (name, type 56) key names.
    for (const auto& row : directory.generic_entries) {
        if (row.key_type != kEntityType || row.name_hash != entity_name || !row.payload_size) continue;
        const auto entity = format::pcpack_payload_view(pack, size, row);
        if (!entity) continue;
        for (std::size_t at = 0; at + 8 <= entity->size; at += 4) {
            std::uint32_t key[2];
            std::memcpy(key, entity->data + at, sizeof key);
            if (key[1] != kAiType) continue;
            for (const auto& ai : directory.generic_entries) {
                if (ai.key_type != kAiType || ai.name_hash != key[0] || !ai.payload_size) continue;
                if (const auto view = format::pcpack_payload_view(pack, size, ai))
                    if (const auto team = find_team_param(view->data, view->size)) return team;
            }
        }
    }
    return std::nullopt;
}

}  // namespace openusm::world::ai_team

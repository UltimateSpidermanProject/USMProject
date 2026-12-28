#pragma once
// AI teams (ai::team). Retail keeps fifteen teams; an entity's team is a
// string_hash parameter "team" in its data, resolved to an index by
// ai::team::manager::get_team_enum_by_hash 0x6BDB80 over the name table at
// 0x96CE64. The relation masks are built once by 0x6C4D80 (bss 0x96C8B0,
// 8 bytes per team: +0 hostile mask, +4 friendly mask; team bit 1 << i at
// 0x96C93C). hostile(a,b) is 0x6BDB10, friendly(a,b) 0x6BDB30. VERIFIED:
// the masks below are the result of interpreting 0x6C4D80 instruction by
// instruction (it only reads and writes those bss words).
#include <cstddef>
#include <cstdint>
#include <optional>

#include "format/pcpack_directory.h"

namespace openusm::world::ai_team {

enum class Team : std::uint8_t {
    Spiderman, Venom, Boss, NonattackBoss, Shield, Police, GangSkulls, GangHellions,
    GangFtb, GangSkinhead, GangMerc, GangSrk, Trask, Civilian, Pedestrian,
};
inline constexpr std::size_t kTeamCount = 15;

// The team names in retail order (0x96CE64).
[[nodiscard]] const char* team_name(Team team) noexcept;
// get_team_enum_by_hash 0x6BDB80: nullopt when the hash names no team
// (retail returns 15, one past the table).
[[nodiscard]] std::optional<Team> team_by_hash(std::uint32_t name_hash) noexcept;
// 0x6BDB10 / 0x6BDB30: does `a` treat `b` as hostile / friendly.
[[nodiscard]] bool hostile(Team a, Team b) noexcept;
[[nodiscard]] bool friendly(Team a, Team b) noexcept;

// The "team" parameter of an entity's data: a (value hash, type 2 =
// string_hash, key hash "team") record. VERIFIED in the corpus (for example
// CH_VWR_SHOCKER BOSS, CH_VWR_GANG_SKIN_BASE GANG_SKINHEAD, CITY_GMU_WOMAN
// CIVILIAN). INFERENCE: the record layout (value, type, key) is read off
// those payloads; the first record whose value names a team is returned.
[[nodiscard]] std::optional<Team> find_team_param(const std::uint8_t* data, std::size_t size) noexcept;

// The team of a character entity: the "team" parameter lives in the AI
// resource (key type 56) that carries the entity's own name, not in the
// entity resource (key type 4). VERIFIED in the corpus: S02_SHOCKER_PACK
// holds AI 0x8CD01143 = shocker_s02 -> BOSS and AI 0x5795EF7C =
// gmu_cop_thin -> POLICE, neither entity resource carries a team record;
// CH_VWR_SHOCKER's AI 0x8F128A2F = shocker -> BOSS. The entity resource is
// still searched as a fallback, then the AI resource the entity's own
// (name, 56) resource key names when that is another one: electro_suit and
// electro_v07 -> electro, sable and sable_v09 -> silver_sable, beetle_s06 ->
// beetle_s05, all BOSS (VERIFIED in those packs). INFERENCE: retail reaches it through the
// entity's AI param list (0x4B5FCD: [vtable+0x48]()+0x50, 0x6CDCE0).
[[nodiscard]] std::optional<Team> entity_team(const std::uint8_t* pack, std::size_t size,
                                              const format::PcPackDirectory& directory,
                                              std::uint32_t entity_name) noexcept;

}  // namespace openusm::world::ai_team

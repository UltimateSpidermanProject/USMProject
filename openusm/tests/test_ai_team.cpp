// Tests for the retail AI team table (engine/world/ai_team).
//
// The relation masks were recovered by interpreting 0x6C4D80; these checks pin
// rows a reader can confirm against that routine, plus the "team" parameter
// locator on a fixture and on corpus packs (positive and negative controls).

#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>

#include "core/retail_string_hash.h"
#include "format/pcpack_payload.h"
#include "test_harness.h"
#include "world/ai_team.h"

namespace {
using openusm::world::ai_team::Team;
namespace at = openusm::world::ai_team;

std::vector<std::uint8_t> words(std::initializer_list<std::uint32_t> list) {
    std::vector<std::uint8_t> out;
    for (const auto w : list)
        for (int i = 0; i < 4; ++i) out.push_back(static_cast<std::uint8_t>(w >> (8 * i)));
    return out;
}
}  // namespace

OPENUSM_TEST(AiTeam, names_resolve_in_retail_order) {
    CHECK_TRUE(at::team_by_hash(openusm::retail_hash("SPIDERMAN")) == Team::Spiderman);
    CHECK_TRUE(at::team_by_hash(openusm::retail_hash("gang_skinhead")) == Team::GangSkinhead);
    CHECK_TRUE(at::team_by_hash(openusm::retail_hash("PEDESTRIAN")) == Team::Pedestrian);
    CHECK_TRUE(!at::team_by_hash(openusm::retail_hash("team")));
    CHECK_TRUE(std::strcmp(at::team_name(Team::NonattackBoss), "NONATTACK_BOSS") == 0);
}

OPENUSM_TEST(AiTeam, relation_rows_from_0x6c4d80) {
    // Spider-Man and his enemies are mutually hostile.
    CHECK_TRUE(at::hostile(Team::Spiderman, Team::Boss));
    CHECK_TRUE(at::hostile(Team::Boss, Team::Spiderman));
    CHECK_TRUE(at::hostile(Team::GangSkinhead, Team::Spiderman));
    CHECK_TRUE(at::hostile(Team::NonattackBoss, Team::Spiderman));
    // Civilians, police and SHIELD are on Spider-Man's side.
    CHECK_TRUE(!at::hostile(Team::Civilian, Team::Spiderman));
    CHECK_TRUE(at::friendly(Team::Civilian, Team::Spiderman));
    CHECK_TRUE(at::friendly(Team::Police, Team::Spiderman));
    CHECK_TRUE(!at::hostile(Team::Spiderman, Team::Police));
    // Venom is hostile to every team but his own; nobody is his friend.
    for (std::size_t i = 0; i < at::kTeamCount; ++i) {
        const auto t = static_cast<Team>(i);
        CHECK_EQ(at::hostile(Team::Venom, t), t != Team::Venom);
        CHECK_TRUE(!at::friendly(Team::Venom, t));
    }
    // The gangs fight one another except their own team and the skulls pair.
    CHECK_TRUE(at::hostile(Team::GangSkinhead, Team::GangFtb));
    CHECK_TRUE(!at::hostile(Team::GangSkinhead, Team::GangSkinhead));
    CHECK_TRUE(at::friendly(Team::GangSkinhead, Team::Boss));
    // Pedestrians are hostile to nobody.
    for (std::size_t i = 0; i < at::kTeamCount; ++i) CHECK_TRUE(!at::hostile(Team::Pedestrian, static_cast<Team>(i)));
}

OPENUSM_TEST(AiTeam, team_param_locator) {
    const auto team = openusm::retail_hash("team");
    const auto boss = openusm::retail_hash("BOSS");
    // value, type 2 (string_hash), key
    auto data = words({0, 7, boss, 2, team, 0x40000000});
    CHECK_TRUE(at::find_team_param(data.data(), data.size()) == Team::Boss);
    // Wrong type tag: not a string_hash parameter.
    data = words({0, boss, 3, team});
    CHECK_TRUE(!at::find_team_param(data.data(), data.size()));
    // A value that names no team is skipped.
    data = words({0x1234, 2, team, openusm::retail_hash("CIVILIAN"), 2, team});
    CHECK_TRUE(at::find_team_param(data.data(), data.size()) == Team::Civilian);
    CHECK_TRUE(!at::find_team_param(nullptr, 0));
}

OPENUSM_TEST(AiTeamCorpus, character_packs_carry_their_team) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the character packs");
    const auto read = [&](const char* name) {
        std::ifstream in(std::filesystem::path(root) / name, std::ios::binary);
        return std::vector<std::uint8_t>(std::istreambuf_iterator<char>(in), {});
    };
    const auto shocker = read("CH_VWR_SHOCKER.PCPACK");
    const auto gang = read("CH_VWR_GANG_SKIN_BASE.PCPACK");
    const auto woman = read("CITY_GMU_WOMAN.PCPACK");
    CHECK_TRUE(!shocker.empty() && !gang.empty() && !woman.empty());
    CHECK_TRUE(at::find_team_param(shocker.data(), shocker.size()) == Team::Boss);
    CHECK_TRUE(at::find_team_param(gang.data(), gang.size()) == Team::GangSkinhead);
    CHECK_TRUE(at::find_team_param(woman.data(), woman.size()) == Team::Civilian);
}

// The entity's team comes from the AI resource of the same name, which the
// entity resource itself does not carry (S02's Shocker and cops).
OPENUSM_TEST(AiTeamCorpus, entity_team_reads_the_ai_resource_of_the_same_name) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the character packs");
    std::ifstream in(std::filesystem::path(root) / "S02_SHOCKER_PACK.PCPACK", std::ios::binary);
    const std::vector<std::uint8_t> pack(std::istreambuf_iterator<char>(in), {});
    CHECK_TRUE(!pack.empty());
    const auto directory = openusm::format::parse_pcpack_directory(pack.data(), pack.size());
    CHECK_TRUE(static_cast<bool>(directory));
    if (!directory) return;
    CHECK_TRUE(at::entity_team(pack.data(), pack.size(), *directory, openusm::retail_hash("shocker_s02")) == Team::Boss);
    CHECK_TRUE(at::entity_team(pack.data(), pack.size(), *directory, openusm::retail_hash("gmu_cop_thin")) == Team::Police);
    // Positive control for the fallback order: the entity resource alone
    // carries no team for the Shocker.
    bool entity_resource_has_team = false;
    for (const auto& row : directory->generic_entries)
        if (row.key_type == 4 && row.name_hash == openusm::retail_hash("shocker_s02"))
            if (const auto view = openusm::format::pcpack_payload_view(pack.data(), pack.size(), row))
                entity_resource_has_team |= at::find_team_param(view->data, view->size).has_value();
    CHECK_FALSE(entity_resource_has_team);
    // An entity whose AI has another name: its own (name, 56) key finds it.
    const std::pair<const char*, const char*> bosses[] = {{"ELECTRO_SUIT_PACK", "electro_suit"}, {"V09_EXTRA_PACK", "sable_v09"},
        {"PK_V07_ELECTRO_CHASE", "electro_v07"}, {"S06_BEETLE", "beetle_s06"}, {"S10_P4", "sable"}};
    for (const auto& [file, name] : bosses) {
        std::ifstream boss_in(std::filesystem::path(root) / (std::string(file) + ".PCPACK"), std::ios::binary);
        const std::vector<std::uint8_t> bytes(std::istreambuf_iterator<char>(boss_in), {});
        const auto rows = openusm::format::parse_pcpack_directory(bytes.data(), bytes.size());
        CHECK_TRUE(static_cast<bool>(rows));
        if (rows) CHECK_TRUE(at::entity_team(bytes.data(), bytes.size(), *rows, openusm::retail_hash(name)) == Team::Boss);
    }
    CHECK_FALSE(at::entity_team(pack.data(), pack.size(), *directory, 0x12345678u).has_value());
}

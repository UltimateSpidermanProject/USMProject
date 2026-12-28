#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <string>

#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/pc_mission_table.h"
#include "format/pc_script.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "test_harness.h"

OPENUSM_TEST(PcMissionTable, retail_state_operator_branches) {
    using namespace openusm::format;
    PcMissionStateTest test{};
    test.flags = 0x241;
    CHECK_TRUE(test.compare(2, 2));
    CHECK_FALSE(test.compare(1, 2));
    test.flags = 2;
    CHECK_TRUE(test.compare(1, 2));
    CHECK_FALSE(test.compare(2, 2));
    test.flags = 4;
    CHECK_TRUE(test.compare(3, 2));
    CHECK_FALSE(test.compare(2, 2));
    test.flags = 8;
    CHECK_TRUE(test.compare(1, 2));
    CHECK_FALSE(test.compare(2, 2));
    test.flags = 0x10;
    CHECK_TRUE(test.compare(2, 2));
    CHECK_FALSE(test.compare(1, 2));
    test.flags = 0x20;
    CHECK_TRUE(test.compare(2, 2));
    CHECK_FALSE(test.compare(3, 2));
}

OPENUSM_TEST(PcMissionTableCorpus, executes_retail_story_progression_function) {
    using namespace openusm;
    using namespace openusm::format;
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for retail CHUCK progression");
    const auto pack = fs::read_file(std::string(root) + "/PK_S01_FATHERS_PRIDE.PCPACK");
    CHECK_OK(pack, "S01 pack");
    const auto directory = parse_pcpack_directory(pack->data(), pack->size());
    CHECK_OK(directory, "S01 pack directory");
    const auto row = std::find_if(directory->generic_entries.begin(), directory->generic_entries.end(), [](const auto& e) {
        return e.key_type == 15 && e.name_hash == retail_hash("S01_FATHERS_PRIDE");
    });
    CHECK_TRUE(row != directory->generic_entries.end());
    const auto payload = pcpack_payload_view(pack->data(), pack->size(), *row);
    CHECK_OK(payload, "S01 script payload");
    const auto script = parse_pc_script(payload->data, payload->size);
    CHECK_OK(script, "S01 script");
    const auto name = retail_hash("convert_to_progression_step(num)");
    const auto function = std::find_if(script->functions.begin(), script->functions.end(),
        [&](const auto& item) { return item.name == name || item.full_name == name; });
    CHECK_TRUE(function != script->functions.end());
    constexpr std::array<float, 42> expected{0,1,4,5,7,8,10,18,19,24,11,31,31,31,14,15,21,26,
        27,28,31,30,29,32,16,31,23,25,31,9,13,20,22,17,2,3,31,12,31,6,31,31};
    for (std::size_t i = 0; i < expected.size(); ++i) {
        const auto step = run_pc_script_numeric(*script, *function, static_cast<float>(i+1));
        CHECK_OK(step, "convert_to_progression_step");
        CHECK_EQ(*step, expected[i]);
    }
    auto broken = *script;
    broken.code[function->first_word] = 0xff00;
    CHECK_ERR(run_pc_script_numeric(broken, *function, 1), Error::UnknownClassId, "unsupported opcode");
}

OPENUSM_TEST(PcScriptCorpus, links_campaign_function_references) {
    using namespace openusm;
    using namespace openusm::format;
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the campaign executables");
    constexpr std::array missions{
        "S01_FATHERS_PRIDE", "S02_WORKOUT", "S03_IGC1", "S03_RHINO_RAMPAGE_ENC",
        "S04_RHINO_BEATDOWN", "S05_OPENING_IGC", "S05_SKY_CHASE", "S06_SKYSCRAPER_BATTLE",
        "S07_ENDING_IGC", "S07_GG_VS_SPIDEY", "S07_OPENING_IGC", "S08_CLASS_TRIP", "S09_IGC1",
        "S10_SPIDEY_VS_SABLE", "S11_DEFEND_SABLE", "S13_ENDING_IGC", "S13_FINAL_BATTLE",
        "V01_FEEDING_TIME", "V01_OPENING_IGC", "V02_WOLVERINE", "V03_OPENING_IGC", "V03_THROW_DOWN",
        "V07_ELECTRO_CHASE", "V07_OPENING_IGC", "V08_ELECTRO_FINALE",
        "V09_ENDING_IGC", "V09_GREAT_ESCAPE", "V09_OPENING_IGC", "V10_BEETLE_BATTLE",
        "V12_VENVSCAR", "CREDITS"
    };
    std::size_t linked = 0;
    bool checked_workout_handoff = false;
    bool checked_workout_swing_exit = false;
    for (const std::string name : missions) {
        const auto pack = fs::read_file(std::string(root) + "/PK_" + name + ".PCPACK");
        CHECK_OK(pack, name);
        const auto directory = parse_pcpack_directory(pack->data(), pack->size());
        CHECK_OK(directory, name);
        const auto row = std::find_if(directory->generic_entries.begin(),directory->generic_entries.end(),
            [&](const auto& item) { return item.key_type == 15 && item.name_hash == retail_hash(name); });
        CHECK_MSG(row != directory->generic_entries.end(), name + " has no script row");
        const auto payload = pcpack_payload_view(pack->data(), pack->size(), *row);
        CHECK_OK(payload, name);
        const auto script = parse_pc_script(payload->data, payload->size);
        CHECK_OK(script, name);
        std::size_t references = 0;
        for (const auto& function : script->functions) {
            const auto instructions = decode_pc_script_function(*script,function);
            CHECK_OK(instructions, name);
            for (const auto& instruction : *instructions) {
                if (instruction.argument_type != 9) continue;
                const auto target = resolve_pc_script_function(*script,instruction);
                CHECK_OK(target, name + " word " + std::to_string(instruction.word));
                ++references;
                if (name == "S02_WORKOUT" && instruction.word == 12629) {
                    checked_workout_handoff = true;
                    CHECK_EQ(function.full_name,retail_hash("stop_fog_07()"));
                    CHECK_EQ(script->functions[*target].full_name,retail_hash("play_igc2()"));
                    auto invalid = instruction;
                    invalid.arguments[1] = 0xffff;
                    CHECK_ERR(resolve_pc_script_function(*script,invalid),Error::OffsetOutOfRange,"invalid slot");
                }
                if (name == "S02_WORKOUT" && instruction.word == 13146) {
                    checked_workout_swing_exit = true;
                    CHECK_EQ(function.full_name,retail_hash("next_swing_point()"));
                    CHECK_EQ(script->functions[*target].full_name,retail_hash("stop_fog_10()"));
                }
            }
        }
        if (name == "S02_WORKOUT") CHECK_EQ(references,std::size_t{316});
        linked += references;
    }
    std::printf("Campaign CHUCK: scripts=%zu function_references=%zu\n",missions.size(),linked);
    CHECK_TRUE(checked_workout_handoff);
    CHECK_TRUE(checked_workout_swing_exit);
    CHECK_EQ(linked,std::size_t{7075});
}

OPENUSM_TEST(PcMissionTableCorpus, decodes_city_and_district_instances) {
    using namespace openusm;
    using namespace openusm::format;
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the PC mission tables");
    const auto startup = fs::read_file(std::string(root) + "/GAME.PCPACK");
    CHECK_OK(startup, "startup pack");
    const auto startup_directory = parse_pcpack_directory(startup->data(), startup->size());
    CHECK_OK(startup_directory, "startup directory");
    const auto load_variables = [&](std::uint32_t type) {
        const auto row = std::find_if(startup_directory->generic_entries.begin(),
            startup_directory->generic_entries.end(), [&](const auto& candidate) {
                return candidate.key_type == type && candidate.name_hash == retail_hash("MASTER");
            });
        CHECK_TRUE(row != startup_directory->generic_entries.end());
        const auto payload = pcpack_payload_view(startup->data(), startup->size(), *row);
        CHECK_OK(payload, "MASTER payload");
        const auto variables = parse_pc_mission_variables(payload->data, payload->size);
        CHECK_OK(variables, "MASTER variables");
        return *variables;
    };
    auto game = load_variables(42);
    auto shared = load_variables(43);
    CHECK_EQ(game.symbols.size(), std::size_t{133});
    CHECK_EQ(shared.symbols.size(), std::size_t{248});
    CHECK_TRUE(shared.set("g_enable_story", 1.0f));
    std::size_t tables = 0, conditions = 0, instances = 0;
    bool checked_city = false;
    for (const auto& entry : std::filesystem::directory_iterator(root)) {
        if (entry.path().extension() != ".PCPACK") continue;
        const auto pack = fs::read_file(entry.path().string());
        CHECK_OK(pack, entry.path().filename().string());
        const auto directory = parse_pcpack_directory(pack->data(), pack->size());
        CHECK_OK(directory, entry.path().filename().string());
        for (const auto& row : directory->generic_entries) {
            if (row.key_type != 27 || !row.payload_size) continue;
            const auto payload = pcpack_payload_view(pack->data(), pack->size(), row);
            CHECK_OK(payload, "mission table payload");
            const auto table = parse_pc_mission_table(payload->data, payload->size);
            CHECK_OK(table, entry.path().filename().string());
            ++tables;
            conditions += table->conditions.size();
            for (const auto& condition : table->conditions) instances += condition.instances.size();
            if (row.name_hash != retail_hash("CITY_ARENA")) continue;
            checked_city = true;
            CHECK_EQ(table->conditions.size(), std::size_t{104});
            CHECK_EQ(table->markers.size(), std::size_t{38});
            CHECK_EQ(table->transform_markers.size(), std::size_t{12});
            const auto find = [&](std::string_view name) {
                return std::find_if(table->conditions.begin(), table->conditions.end(),
                    [&](const auto& condition) { return condition.script == name; });
            };
            const auto s01 = find("s01_fathers_pride");
            const auto s02 = find("s02_workout");
            const auto v01 = find("v01_feeding_time");
            const auto rhino = find("s03_rhino_rampage_enc");
            CHECK_TRUE(s01 != table->conditions.end() && s02 != table->conditions.end() &&
                       v01 != table->conditions.end() && rhino != table->conditions.end());
            CHECK_TRUE(s02->applies_to(MissionHero::SpiderMan));
            CHECK_FALSE(s02->applies_to(MissionHero::Venom));
            CHECK_TRUE(v01->applies_to(MissionHero::Venom));
            CHECK_EQ(s02->instances.size(), std::size_t{1});
            CHECK_EQ(s02->instances.front().script_data, "s02_workout00");
            CHECK_FALSE(s02->instances.front().transform.has_value());
            CHECK_EQ(s02->field_30, "ultimate_spiderman");
            const auto setup_key = retail_hash(s02->instances.front().script_data);
            const auto setup_row = std::find_if(directory->generic_entries.begin(),
                directory->generic_entries.end(), [&](const auto& item) {
                    return item.key_type == 16 && item.name_hash == setup_key;
                });
            CHECK_TRUE(setup_row != directory->generic_entries.end());
            const auto setup = pcpack_payload_view(pack->data(), pack->size(), *setup_row);
            CHECK_OK(setup, "Workout instance data");
            const auto objects = parse_pc_script_instances(setup->data, setup->size);
            CHECK_OK(objects, "Workout instance initializer vectors");
            CHECK_EQ(objects->size(), std::size_t{38});
            CHECK_EQ(objects->front().name, "workout_data");
            CHECK_EQ(objects->front().vectors.front().field, 0u);
            CHECK_TRUE(objects->front().vectors.front().value[0] < -1089);
            for (std::size_t i = 0; i < 11; ++i) {
                const auto& child = objects->front().children[i];
                CHECK_EQ(child.field, 12u+4u*i);
                CHECK_EQ((*objects)[child.instance].name, "finger_of_god");
                CHECK_EQ((*objects)[child.instance].vectors.front().field, 4u);
            }
            constexpr std::array<float,3> arrow_x{-1302.246f,-1079.7869f,-821.32404f};
            for (std::size_t i = 0; i < arrow_x.size(); ++i) {
                const auto& children = objects->front().children;
                const auto child = std::find_if(children.begin(),children.end(),
                    [&](const auto& item) { return item.field == 0x98+4*i; });
                CHECK_TRUE(child != children.end());
                const auto& arrow = (*objects)[child->instance];
                CHECK_EQ(arrow.name,"arrow_of_god");
                CHECK_EQ(arrow.poses.size(),std::size_t{1});
                CHECK_EQ(arrow.poses.front().field,4u);
                CHECK_TRUE(arrow.poses.front().relative_to_mission);
                CHECK_EQ(arrow.poses.front().position[0],arrow_x[i]);
            }
            CHECK_FALSE(parse_pc_script_instances(setup->data, setup->size - 16).has_value());
            for (const auto it : {s01, s02, v01}) {
                CHECK_EQ(it->tests.size(), std::size_t{3});
                CHECK_EQ(it->tests.back().left.byte_offset, 0x28u);
                CHECK_EQ(it->tests.back().flags, 0x241u);
            }
            CHECK_EQ(s01->tests.back().constant, 1.0f);
            CHECK_EQ(s02->tests.back().constant, 2.0f);
            CHECK_EQ(v01->tests.back().constant, 3.0f);
            CHECK_TRUE(game.set("gv_num_current_story", 1.0f));
            CHECK_TRUE(matches_pc_mission_state(s01->tests, game, shared));
            CHECK_FALSE(matches_pc_mission_state(s02->tests, game, shared));
            CHECK_TRUE(game.set("gv_num_current_story", 2.0f));
            CHECK_FALSE(matches_pc_mission_state(s01->tests, game, shared));
            CHECK_TRUE(matches_pc_mission_state(s02->tests, game, shared));
            CHECK_TRUE(shared.set("g_enable_story", 0.0f));
            CHECK_FALSE(matches_pc_mission_state(s02->tests, game, shared));
            CHECK_TRUE(rhino->instances.front().transform.has_value());
            CHECK_EQ(rhino->instances.front().markers.count, std::size_t{38});
            {  // Places of the map, not of the mission: the walls Rhino goes through.
                const auto& slice = rhino->instances.front().markers;
                for (const std::size_t i : {0u, 5u, 10u, 11u, 17u, 28u}) {
                    const auto& at = table->markers.at(slice.first + i);
                    std::printf("    marker %zu: %.1f %.1f %.1f\n", i, static_cast<double>(at[0]), static_cast<double>(at[1]),
                                static_cast<double>(at[2]));
                    CHECK_TRUE(at[0] < -300.0f && at[0] > -1500.0f && at[1] > -5.0f && at[1] < 60.0f);
                }
            }
            CHECK_EQ(rhino->instances.front().transform_markers.count, std::size_t{12});
            CHECK_FALSE(parse_pc_mission_table(payload->data, payload->size - 16).has_value());
        }
    }
    std::printf("PC mission tables: tables=%zu conditions=%zu instances=%zu\n", tables, conditions, instances);
    CHECK_TRUE(checked_city);
    CHECK_EQ(tables, std::size_t{136});
    CHECK_EQ(conditions, std::size_t{2550});
    CHECK_EQ(instances, std::size_t{7840});
}

// N18: the retail save file (game_settings::save 0x57D460) and the
// progression rules that raise the swing speed level (CITY_ARENA
// handle_race_unlocking). Synthetic tests pin the layout; the corpus tests
// re-derive the evidence from the retail packs (OPENUSM_CORPUS).

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <optional>
#include <string>
#include <vector>

#include "core/chuck_vm.h"
#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/pc_script.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "test_harness.h"
#include "world/combat_rules.h"
#include "world/progression.h"
#include "world/save_game.h"

using namespace openusm::world::save;
namespace progression = openusm::world::progression;
using openusm::retail_hash;

namespace {

std::int32_t i32_at(const std::vector<std::uint8_t>& b, std::size_t at) {
    std::int32_t v = 0;
    std::memcpy(&v, b.data() + at, 4);
    return v;
}
float f32_at(const std::vector<std::uint8_t>& b, std::size_t at) {
    float v = 0;
    std::memcpy(&v, b.data() + at, 4);
    return v;
}

std::vector<std::uint8_t> pattern(std::size_t n, std::uint8_t seed) {
    std::vector<std::uint8_t> out(n);
    for (std::size_t i = 0; i < n; ++i) out[i] = static_cast<std::uint8_t>(seed + i * 7);
    return out;
}

std::string month(int m) {
    static const char* const names[] = {"ENE", "FEB", "MAR", "ABR", "MAY", "JUN",
                                        "JUL", "AGO", "SEP", "OCT", "NOV", "DIC"};
    return names[m - 1];
}

}  // namespace

OPENUSM_TEST(SaveGame, slot_names_and_sizes) {
    CHECK_EQ(slot_file_name(0), std::string("Save0"));
    CHECK_EQ(slot_file_name(2), std::string("Save2"));
    CHECK_EQ(kEssentialsSize + kMeatSize, kHeaderSize);  // 0x3C + 0x154 == 0x190
    CHECK_EQ(game_size(0), kMinGameSize);
    CHECK_EQ(game_size(6080), std::size_t{0x4000});          // 2*6080 + 400 = 12560 < 16384
    CHECK_EQ(game_size(9000), std::size_t{2 * 9000 + 400});  // above the floor
}

OPENUSM_TEST(SaveGame, system_date_clamp_keeps_the_retail_day_quirk) {
    const auto ok = clamp_system_date(2026, 12, 20, 13, 5, 9);
    CHECK_EQ(ok.year, 2026);
    CHECK_EQ(ok.month, 12);
    CHECK_EQ(ok.day, 20);
    const auto hi = clamp_system_date(2026, 13, 20, 24, 60, 60);
    CHECK_EQ(hi.month, 12);
    CHECK_EQ(hi.hour, 23);
    CHECK_EQ(hi.minute, 59);
    CHECK_EQ(hi.second, 59);
    // A bad day writes the month field (0x57357D / 0x57358A), the day stays.
    const auto low_day = clamp_system_date(2026, 7, 0, 0, 0, 0);
    CHECK_EQ(low_day.day, 0);
    CHECK_EQ(low_day.month, 1);
    const auto high_day = clamp_system_date(2026, 7, 40, 0, 0, 0);
    CHECK_EQ(high_day.day, 40);
    CHECK_EQ(high_day.month, 31);
}

OPENUSM_TEST(SaveGame, essentials_layout_round_trip) {
    Essentials e;
    e.date = {2026, 12, 20, 13, 5, 9};
    e.play_seconds = 3725;
    e.script_buffer_size = 6080;
    e.save_name = "ABCDEFGHIJKLMNOP";  // strncpy(…, 12): cut, no terminator
    std::vector<std::uint8_t> raw(kEssentialsSize, 0xCC);
    e.write(raw.data());
    std::uint16_t year = 0;
    std::memcpy(&year, raw.data(), 2);
    CHECK_EQ(year, 2026);
    CHECK_EQ(i32_at(raw, 0xC), 3725);
    CHECK_EQ(i32_at(raw, 0x10), 6080);
    CHECK_EQ(std::string(reinterpret_cast<const char*>(raw.data() + 0x14)), std::string("02:29:05"));
    CHECK_EQ(raw[0x2D], 0);  // padding between the two strings
    CHECK_EQ(std::string(reinterpret_cast<const char*>(raw.data() + 0x2E), 12), std::string("ABCDEFGHIJKL"));
    CHECK_EQ(raw[0x3A], 0);
    const auto back = Essentials::read(raw.data());
    CHECK_EQ(back.date.second, 9);
    CHECK_EQ(back.save_name, std::string("ABCDEFGHIJKL"));
    CHECK_EQ(back.time_text, std::string("02:29:05"));
}

OPENUSM_TEST(SaveGame, meat_new_game_matches_init_0x579420) {
    const auto m = Meat::new_game(0, false, "ultimate_spiderman");
    std::vector<std::uint8_t> raw(m.bytes().begin(), m.bytes().end());
    CHECK_EQ(i32_at(raw, 0x1C), 1000);
    CHECK_EQ(i32_at(raw, 0x20), 3000);
    CHECK_EQ(i32_at(raw, 0x24), 7000);
    CHECK_EQ(f32_at(raw, 0x38), 1.0f);
    CHECK_EQ(f32_at(raw, 0x3C), 0.6f);
    CHECK_EQ(f32_at(raw, 0x58), 0.9f);
    CHECK_EQ(f32_at(raw, Meat::kHeroHealth), 200.0f);
    CHECK_EQ(m.i32(Meat::kHeroType), 1);
    CHECK_EQ(m.swing_speed(), progression::kMeatInitSwingSpeed);
    CHECK_EQ(raw[0x47], 0);
    CHECK_EQ(raw[0x48], 1);
    CHECK_EQ(raw[0x49], 0);
    CHECK_EQ(i32_at(raw, 0xD4), 0x29);
    CHECK_EQ(i32_at(raw, 0xD8), 0x2A);
    CHECK_EQ(i32_at(raw, 0xF4), 0);
    CHECK_EQ(i32_at(raw, 0xFC), 0x53);
    CHECK_EQ(i32_at(raw, 0x110), 0x54);
    CHECK_EQ(m.hero_name(), std::string("ultimate_spiderman"));
    CHECK_EQ(m.district_name(), std::string("KG"));
    CHECK_EQ(raw[0x136], 0);
}

OPENUSM_TEST(SaveGame, file_layout_and_round_trip) {
    SaveFile file;
    file.essentials.date = {2026, 12, 20, 13, 5, 9};
    file.essentials.play_seconds = 42;
    file.essentials.save_name = "PETER";
    file.meat = Meat::new_game(1, true, "ultimate_spiderman");
    file.meat.set_swing_speed(3);
    file.game_vars = pattern(6080, 1);
    file.game_vars_soft = pattern(6080, 9);
    file.native_tail = {'O', 'U', 'S', 'M', 1, 2, 3};
    const auto bytes = file.serialize();
    CHECK_EQ(bytes.size(), std::size_t{0x4000});
    CHECK_EQ(i32_at(bytes, 0x10), 6080);  // forced to the buffer size
    CHECK_EQ(i32_at(bytes, 0x3C + Meat::kSwingSpeed), 3);
    CHECK_EQ(bytes[0x190], file.game_vars[0]);
    CHECK_EQ(bytes[0x190 + 6079], file.game_vars[6079]);
    CHECK_EQ(bytes[0x190 + 6080], file.game_vars_soft[0]);
    CHECK_EQ(bytes[0x190 + 2 * 6080], 'O');
    CHECK_EQ(bytes.back(), 0);
    const auto back = SaveFile::parse(bytes.data(), bytes.size(), 6080);
    CHECK_TRUE(back.has_value());
    CHECK_EQ(back->essentials.save_name, std::string("PETER"));
    CHECK_EQ(back->essentials.play_seconds, 42);
    CHECK_EQ(back->meat.swing_speed(), 3);
    CHECK_TRUE(back->game_vars == file.game_vars);
    CHECK_TRUE(back->game_vars_soft == file.game_vars_soft);
    CHECK_TRUE(back->native_tail == file.native_tail);
    CHECK_TRUE(back->serialize() == bytes);
    // The loader needs 2N + 0x190 bytes (0x57F4F5).
    CHECK_FALSE(SaveFile::parse(bytes.data(), 0x190 + 2 * 6080 - 1, 6080).has_value());
    // A caller-supplied block size must be rejected before offset arithmetic.
    CHECK_FALSE(SaveFile::parse(bytes.data(), bytes.size(), std::numeric_limits<std::size_t>::max()).has_value());
}

OPENUSM_TEST(SaveGame, file_round_trip_through_disk) {
    // Writes only to the system temp directory, never into the repository.
    const auto dir = std::filesystem::temp_directory_path() / "usmproject-n18-save-test" / std::string(kContainerName);
    std::error_code error;
    std::filesystem::create_directories(dir, error);
    CHECK_FALSE(static_cast<bool>(error));
    SaveFile file;
    file.essentials.date = {2026, 1, 2, 3, 4, 5};
    file.essentials.save_name = "SLOT TWO";
    file.meat = Meat::new_game(0, false, "venom");
    file.game_vars = pattern(128, 3);
    file.game_vars_soft = pattern(128, 4);
    const auto path = dir / slot_file_name(1);
    {
        const auto bytes = file.serialize();
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    }
    std::ifstream in(path, std::ios::binary);
    const std::vector<std::uint8_t> read((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    CHECK_EQ(read.size(), kMinGameSize);
    const auto back = SaveFile::parse(read.data(), read.size(), 128);
    CHECK_TRUE(back.has_value());
    CHECK_EQ(back->essentials.save_name, std::string("SLOT TWO"));
    CHECK_EQ(back->meat.hero_name(), std::string("venom"));
    CHECK_TRUE(back->game_vars == file.game_vars);
    std::filesystem::remove_all(dir.parent_path(), error);
}

OPENUSM_TEST(SaveGame, pause_menu_slot_rows) {
    CHECK_EQ(zero_padded(5, 2), std::string("05"));
    CHECK_EQ(zero_padded(12, 2), std::string("12"));
    CHECK_EQ(zero_padded(2026, 4), std::string("2026"));
    CHECK_EQ(zero_padded(25, 4), std::string("025"));  // retail: thresholds 0,10,20,30
    CHECK_EQ(date_text(SystemDate{}, 0, month), std::string("00 000 0000 - 00:00:00"));
    CHECK_EQ(date_text(SystemDate{2026, 12, 20, 13, 5, 9}, 3725, month), std::string("20 DIC 2026 - 01:02:05"));
    CHECK_EQ(date_text(SystemDate{2026, 0, 5, 0, 0, 0}, 59, month), std::string("05 ENE 2026 - 00:00:59"));
    CHECK_EQ(date_text(SystemDate{2026, 3, 1, 0, 0, 0}, 100 * 3600, month), std::string("01 MAR 2026 - 99:59:59"));
    Essentials e;
    e.date.year = 2026;
    e.save_name = "PETER";
    CHECK_EQ(slot_left_text(0, &e, "NOMBRE VACIO"), std::string("1. PETER"));
    e.date.year = 0;
    CHECK_EQ(slot_left_text(1, &e, "NOMBRE VACIO"), std::string("2. NOMBRE VACIO"));
    CHECK_EQ(slot_left_text(2, nullptr, "NOMBRE VACIO"), std::string("3. NOMBRE VACIO"));
}

OPENUSM_TEST(SaveGame, most_recent_slot_compares_dates) {
    Essentials a, b, c;
    a.date = {2026, 12, 20, 10, 0, 0};
    b.date = {2026, 12, 20, 10, 0, 1};
    c.date = {1990, 1, 1, 0, 0, 0};  // equal to the start: never picked
    CHECK_EQ(most_recent_slot({&a, &b, &c}), 1);
    CHECK_EQ(most_recent_slot({&a, nullptr, &c}), 0);
    CHECK_EQ(most_recent_slot({nullptr, nullptr, &c}), -1);
    Essentials same = a;
    CHECK_EQ(most_recent_slot({&a, &same, nullptr}), 0);  // strictly later only
    CHECK_FALSE(date_later(a.date, a.date));
    CHECK_TRUE(date_later(b.date, a.date));
}

OPENUSM_TEST(Progression, race_unlocking_raises_swing_speed) {
    progression::GameVars gv(std::vector<std::uint8_t>(0x17C0, 0));
    CHECK_FALSE(progression::handle_race_unlocking(gv, 0).has_value());
    CHECK_EQ(progression::city_swing_speed(gv), 0);
    gv.set(progression::kGvTorchRace000Done, 1);
    auto up = progression::handle_race_unlocking(gv, 0);
    CHECK_TRUE(up.has_value());
    CHECK_EQ(up->level, 1);
    CHECK_EQ(up->body_text, 292u);
    CHECK_FALSE(progression::handle_race_unlocking(gv, 1).has_value());
    gv.set(progression::kGvTorchRace00Done, 1);
    CHECK_EQ(progression::handle_race_unlocking(gv, 1)->level, 2);
    gv.set(progression::kGvTorchRace01Done, 1);
    // elif chain: the highest finished race wins in one call.
    up = progression::handle_race_unlocking(gv, 0);
    CHECK_EQ(up->level, 3);
    CHECK_EQ(up->body_text, 294u);
    CHECK_EQ(progression::city_swing_speed(gv), 3);
    CHECK_FALSE(progression::handle_race_unlocking(gv, 3).has_value());
    // Only the 01 race: still level 3 (the flags are not cumulative).
    progression::GameVars only(std::vector<std::uint8_t>(0x17C0, 0));
    only.set(progression::kGvTorchRace01Done, 1);
    CHECK_EQ(progression::city_swing_speed(only), 3);
}

OPENUSM_TEST(Progression, spiderman_starts_with_100_and_grows_with_the_combat_tours) {
    // INIT_GV @00F1 and CITY_ARENA handle_health_increase @2184..@21A6.
    namespace pg = openusm::world::progression;
    auto vars = pg::new_game_vars(std::vector<std::uint8_t>(6100, 0));
    CHECK_TRUE(pg::spiderman_max_hit_points(vars) == 100.0f);
    CHECK_EQ(pg::health_level(vars), 0);
    vars.set(pg::kGvHealthUnlocked, 2.0f);
    CHECK_EQ(pg::health_level(vars), 2);
    vars.set(pg::kGvCurrentMaxHitPoints, 0.0f);  // a save from before it was kept
    CHECK_TRUE(pg::spiderman_max_hit_points(vars) == 166.0f);
}

OPENUSM_TEST(Progression, swing_drag_rows_and_new_game_vars) {
    CHECK_EQ(progression::swing_drag_rows(0)->drag, std::string("physics_swing_drag_0"));
    CHECK_EQ(progression::swing_drag_rows(3)->min_speed, std::string("physics_swing_drag_min_speed_3"));
    CHECK_FALSE(progression::swing_drag_rows(4).has_value());
    CHECK_FALSE(progression::swing_drag_rows(-1).has_value());
    std::vector<std::uint8_t> block(0x17C0, 0);
    float seven = 7;
    std::memcpy(block.data() + progression::kGvTorchRace01Done, &seven, 4);
    const auto gv = progression::new_game_vars(block);
    CHECK_EQ(gv.get(progression::kGvNumCurrentStory), 1.0f);
    CHECK_EQ(gv.get(progression::kGvCombatLevel), 1.0f);
    CHECK_EQ(gv.get(progression::kGvTorchRace01Done), 0.0f);
    for (const auto offset : progression::kGvTorchRaceRequirements)
        CHECK_EQ(gv.get(offset), 5.0f);
    CHECK_EQ(openusm::world::combat::combat_level_from_gv(gv.get(progression::kGvCombatLevel)), 1);
    progression::GameVars tiny(std::vector<std::uint8_t>(8, 0));
    CHECK_FALSE(tiny.set(progression::kGvCombatLevel, 2));
    CHECK_EQ(tiny.get(progression::kGvCombatLevel), 0.0f);
}

OPENUSM_TEST(Progression, restore_missing_torch_requirements_preserves_progress_and_custom_thresholds) {
    progression::GameVars old(std::vector<std::uint8_t>(6080, 0));
    old.set(progression::kGvTorchRace00Done, 1);
    old.set(6044, 1);  // gv_torch_race_unlocked_2
    progression::restore_torch_race_requirements(old);
    for (const auto offset : progression::kGvTorchRaceRequirements)
        CHECK_EQ(old.get(offset), 5.0f);
    CHECK_EQ(old.get(progression::kGvTorchRace00Done), 1.0f);
    CHECK_EQ(old.get(6044), 1.0f);
    old.set(progression::kGvTorchRaceRequirements[0], 0);
    old.set(progression::kGvTorchRaceRequirements[1], 2);
    const auto custom = old.bytes();
    progression::restore_torch_race_requirements(old);
    CHECK_TRUE(old.bytes() == custom);
}

// ---------------------------------------------------------------------------
// Corpus.
// ---------------------------------------------------------------------------

namespace {

std::optional<std::vector<std::uint8_t>> n18_payload(const std::string& path, std::uint32_t name, std::uint32_t type) {
    const auto pack = openusm::fs::read_file(path);
    if (!pack) return std::nullopt;
    const auto dir = openusm::format::parse_pcpack_directory(pack->data(), pack->size());
    if (!dir) return std::nullopt;
    for (const auto& e : dir->generic_entries) {
        if (e.name_hash != name || e.key_type != type || e.payload_size == 0) continue;
        const auto view = openusm::format::pcpack_payload_view(pack->data(), pack->size(), e);
        if (!view) return std::nullopt;
        return std::vector<std::uint8_t>(view->data, view->data + view->size);
    }
    return std::nullopt;
}

float pushed_number(const openusm::format::PcScriptInstruction& p) {
    const std::uint32_t bits = (std::uint32_t{p.arguments[0]} << 16) | p.arguments[1];
    float v = 0;
    std::memcpy(&v, &bits, 4);
    return v;
}

}  // namespace

OPENUSM_TEST(SaveGameCorpus, master_block_size_and_progression_offsets) {
    const char* root_env = std::getenv("OPENUSM_CORPUS");
    if (!root_env || !*root_env) SKIP_AT("set OPENUSM_CORPUS for the script_gv master block");
    const auto gv = n18_payload(std::string(root_env) + "/GAME.PCPACK", retail_hash("master"), 42u);
    CHECK_TRUE(gv.has_value());
    const auto block = openusm::chuck::parse_global_variable_block(gv->data(), gv->size());
    CHECK_OK(block, "script_gv master");
    // N, the script buffer in the save file (0x58F4C0 copies the whole block).
    CHECK_EQ(block->initial.size(), std::size_t{6080});
    CHECK_EQ(game_size(block->initial.size()), kMinGameSize);
    const std::pair<const char*, std::uint32_t> expected[] = {
        {"gv_num_current_story", progression::kGvNumCurrentStory},
        {"gv_combat_level", progression::kGvCombatLevel},
        {"gv_torch_race_000_done", progression::kGvTorchRace000Done},
        {"gv_torch_race_00_done", progression::kGvTorchRace00Done},
        {"gv_torch_race_01_done", progression::kGvTorchRace01Done},
        {"gv_torch_race_unlock_req_easy", progression::kGvTorchRaceRequirements[0]},
        {"gv_torch_race_unlock_req_med", progression::kGvTorchRaceRequirements[1]},
        {"gv_torch_race_unlock_req_hard", progression::kGvTorchRaceRequirements[2]},
        {"gv_torch_race_unlock_req_insane", progression::kGvTorchRaceRequirements[3]},
        {"real_world_timer", 0u},
    };
    std::size_t found = 0;
    for (const auto& [name, offset] : expected)
        for (const auto& [n, off] : block->names)
            if (n == name) {
                CHECK_MSG(off == offset, std::string(name));
                ++found;
            }
    CHECK_EQ(found, std::size(expected));
}

OPENUSM_TEST(SaveGameCorpus, city_arena_swing_speed_writers) {
    const char* root_env = std::getenv("OPENUSM_CORPUS");
    if (!root_env || !*root_env) SKIP_AT("set OPENUSM_CORPUS for CITY_ARENA");
    const auto city = n18_payload(std::string(root_env) + "/CITY_ARENA.PCPACK", retail_hash("CITY_ARENA"), 15u);
    CHECK_TRUE(city.has_value());
    const auto script = openusm::format::parse_pc_script(city->data(), city->size());
    CHECK_OK(script, "CITY_ARENA");
    const auto function = [&](const char* signature) -> const openusm::format::PcScriptFunction* {
        for (const auto& f : script->functions)
            if (f.full_name == retail_hash(signature)) return &f;
        return nullptr;
    };
    // handle_race_unlocking: three (flag, PSH "SWING_SPEED", PSH level) triples.
    const auto* race = function("handle_race_unlocking(num)");
    CHECK_TRUE(race != nullptr);
    const auto ins = openusm::format::decode_pc_script_function(*script, *race);
    CHECK_OK(ins, "handle_race_unlocking");
    std::vector<std::uint32_t> flags;
    std::vector<float> levels, bodies;
    for (std::size_t i = 0; i + 1 < ins->size(); ++i) {
        const auto& w = (*ins)[i];
        if (w.opcode == 29 && w.argument_type == 17 && w.arguments[1] == 1) flags.push_back(w.arguments[0]);
        if (w.opcode == 29 && w.argument_type == 3 && w.arguments[0] < script->strings.size() &&
            script->strings[w.arguments[0]] == "SWING_SPEED" && (*ins)[i + 1].argument_type == 1)
            levels.push_back(pushed_number((*ins)[i + 1]));
        // bring_up_dialog_box_title(body, 1, title 291, 3)
        if (w.opcode == 29 && w.argument_type == 1 && pushed_number(w) == 291.0f && i >= 2)
            bodies.push_back(pushed_number((*ins)[i - 2]));
    }
    CHECK_EQ(flags.size(), std::size_t{3});
    CHECK_EQ(flags[0], progression::kGvTorchRace01Done);
    CHECK_EQ(flags[1], progression::kGvTorchRace00Done);
    CHECK_EQ(flags[2], progression::kGvTorchRace000Done);
    // The first "SWING_SPEED" is get_game_info_num's argument (no number follows).
    CHECK_EQ(levels.size(), std::size_t{3});
    CHECK_EQ(levels[0], 3.0f);
    CHECK_EQ(levels[1], 2.0f);
    CHECK_EQ(levels[2], 1.0f);
    CHECK_EQ(bodies.size(), std::size_t{3});
    CHECK_EQ(bodies[0], 294.0f);
    CHECK_EQ(bodies[2], 292.0f);
    // mission_handler resets the level to 0 before any unlocking runs.
    const auto* handler = function("mission_handler()");
    CHECK_TRUE(handler != nullptr);
    const auto hins = openusm::format::decode_pc_script_function(*script, *handler);
    CHECK_OK(hins, "mission_handler");
    std::size_t resets = 0;
    for (std::size_t i = 0; i + 1 < hins->size(); ++i) {
        const auto& w = (*hins)[i];
        if (w.opcode == 29 && w.argument_type == 3 && script->strings[w.arguments[0]] == "SWING_SPEED" &&
            (*hins)[i + 1].argument_type == 1 && pushed_number((*hins)[i + 1]) == 0.0f)
            ++resets;
    }
    CHECK_EQ(resets, std::size_t{1});
}

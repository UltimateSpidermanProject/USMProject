// Tests for world/district_locks (N17): the SIN -> region flag mapping of
// setup_world (0x55BDCC), the lock natives (0x514820 / 0x5148A0 / 0x514920 /
// 0x523FB0), find_innermost_region (0x534890) and the script-facing
// district natives. The corpus tests read CITY_ARENA's SIN/DSG and every
// shipped mission script when OPENUSM_CORPUS is set.

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/pc_scene.h"
#include "format/pc_script.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "test_harness.h"
#include "world/district_locks.h"
#include "world/district_streaming.h"
#include "world/mission_natives.h"

namespace {

using namespace openusm;
using namespace openusm::format;
using namespace openusm::world;

std::uint32_t cell(float value) {
    std::uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof bits);
    return bits;
}

float num(std::uint32_t bits) {
    float value = 0;
    std::memcpy(&value, &bits, sizeof value);
    return value;
}

std::vector<DistrictRecord> sample_records() {
    return {{"KG", 120, 0x01}, {"KG_INT_A", 999, 0x03}, {"KI_INT_A", 1014, 0x21}, {"KH", 121, 0x01}};
}

LibraryCall call(std::uint16_t cls, const char* signature, std::vector<std::uint32_t> args,
                 std::vector<std::optional<std::string>> strings = {}) {
    LibraryCall c;
    c.library_class = cls;
    c.signature = signature;
    c.args = std::move(args);
    c.strings = strings.empty() ? std::vector<std::optional<std::string>>(c.args.size()) : std::move(strings);
    return c;
}

PcDistrict box(const char* name, PcWorldPoint center, float half) {
    PcDistrict d;
    d.name = name;
    d.center = center;
    d.half_axes = {PcWorldPoint{half, 0, 0}, PcWorldPoint{0, half, 0}, PcWorldPoint{0, 0, half}};
    return d;
}

}  // namespace

OPENUSM_TEST(DistrictLocks, sin_flags_map_like_setup_world) {
    CHECK_EQ(region_flags_from_sin(0x01), 0x4000u);                // exterior street
    CHECK_EQ(region_flags_from_sin(0x03), 0x4100u);                // interior (SIN 2)
    CHECK_EQ(region_flags_from_sin(0x21), 0x44000u);               // interior (SIN 0x20)
    CHECK_EQ(region_flags_from_sin(0x23), 0x4100u);                // SIN 2 wins over 0x20
    CHECK_EQ(region_flags_from_sin(0x08), 0x4001u);                // boots locked
    CHECK_EQ(region_flags_from_sin(0x10), 0xC000u);
    CHECK_EQ(region_flags_from_sin(0x04), 0x4020u);
    CHECK_TRUE(region_is_interior(0x100));
    CHECK_TRUE(region_is_interior(0x40000));
    CHECK_FALSE(region_is_interior(0x4020));
}

OPENUSM_TEST(DistrictLocks, lock_natives_follow_the_region_flags) {
    DistrictLocks locks(sample_records());
    // Region ctor 0x519800 clears +0x50: nothing in this SIN boots locked.
    for (std::size_t i = 0; i < locks.size(); ++i) {
        CHECK_FALSE(locks.locked(i));
        CHECK_TRUE(locks.center_eligible(i));
    }
    CHECK_FALSE(locks.refresh_pending());
    locks.lock_district(12345);  // no region: not even the refresh
    CHECK_FALSE(locks.refresh_pending());
    // S07 phase3: lock_all_districts(); unlock_district(district_id("KI_INT_A")).
    locks.lock_all();
    locks.unlock_district(1014);
    CHECK_TRUE(locks.take_refresh());
    CHECK_FALSE(locks.refresh_pending());
    const auto eligible = locks.streaming_eligibility();
    CHECK_EQ(eligible, (std::vector<bool>{false, false, true, false}));
    // ~_s07: unlock_all_exterior_districts() with LOCK_INTERIORS (default 1).
    locks.unlock_all_exterior();
    CHECK_FALSE(locks.locked(0));
    CHECK_TRUE(locks.locked(1));   // KG_INT_A stays locked
    CHECK_FALSE(locks.locked(2));  // KI_INT_A was unlocked and is not re-locked
    CHECK_FALSE(locks.locked(3));
    locks.lock_all();
    locks.unlock_all_exterior(false);  // LOCK_INTERIORS = 0 frees interiors too
    for (std::size_t i = 0; i < locks.size(); ++i) CHECK_FALSE(locks.locked(i));
    // purge_district leaves the lock bit alone (0x5571B0).
    locks.lock_district(999);
    (void)locks.take_refresh();
    locks.purge_district(999);
    CHECK_TRUE(locks.locked(1));
    CHECK_TRUE(locks.take_refresh());
    CHECK_EQ(locks.take_purges(), (std::vector<std::size_t>{1}));
    CHECK_TRUE(locks.take_purges().empty());
    // set_variant (0x557480): a district nobody sees only changes its number,
    // a loaded one goes at once, and the same number again does nothing.
    locks.set_variant(0, 2);
    CHECK_EQ(locks.variant(0), 2);
    CHECK_TRUE(locks.take_purges().empty());
    CHECK_FALSE(locks.take_refresh());
    locks.set_loaded(0, true);
    locks.set_variant(0, 2);
    CHECK_TRUE(locks.take_purges().empty());
    std::vector<std::uint32_t> none;
    DistrictNativeEffects swap;
    bool swapped = true;
    CHECK_TRUE(district_library_call(locks, call(native_slot::kDistrict, "set_variant(num)", {retail_hash("KG"), cell(0.0f)}),
                                     none, swap, swapped));
    CHECK_EQ(locks.variant(0), 0);
    CHECK_EQ(locks.take_purges(), (std::vector<std::size_t>{0}));
    CHECK_TRUE(locks.take_refresh());
    locks.set_loaded(0, false);
    // 0x20000 bars a neighbour but not the centre.
    locks.set_streamable(0, false);
    CHECK_FALSE(locks.center_eligible(0));
    locks.set_streamable(0, true);
    CHECK_TRUE(locks.center_eligible(0));
}

OPENUSM_TEST(DistrictLocks, innermost_prefers_an_interior) {
    DistrictLocks locks(sample_records());
    const std::vector<PcDistrict> districts{box("KG", {0, 0, 0}, 100), box("KG_INT_A", {10, 0, 10}, 20),
                                            box("KI_INT_A", {500, 0, 500}, 20), box("KH", {0, 0, 0}, 150)};
    CHECK_EQ(innermost_district(districts, locks, {10, 0, 10}), std::optional<std::size_t>{1});
    CHECK_EQ(innermost_district(districts, locks, {80, 0, 80}), std::optional<std::size_t>{0});
    CHECK_EQ(innermost_district(districts, locks, {120, 0, 0}), std::optional<std::size_t>{3});
    CHECK_FALSE(innermost_district(districts, locks, {900, 0, 900}).has_value());
    // A malor landing: an unlocked interior first, a locked one is skipped.
    CHECK_EQ(landing_district(districts, locks, {10, 0, 10}), std::optional<std::size_t>{1});
    locks.lock_district(999);
    CHECK_EQ(landing_district(districts, locks, {10, 0, 10}), std::optional<std::size_t>{0});
    CHECK_FALSE(landing_district(districts, locks, {900, 0, 900}).has_value());
    // KG_INT_A as shipped: 192 m of a 200 m block, no room to be put in.
    DistrictLocks open(sample_records());
    const std::vector<PcDistrict> block{box("KG", {0, 0, 0}, 100), box("KG_INT_A", {0, 0, 0}, 96),
                                        box("KI_INT_A", {500, 0, 500}, 20), box("KH", {300, 0, 0}, 100)};
    CHECK_EQ(landing_district(block, open, {10, 0, 10}), std::optional<std::size_t>{0});
}

OPENUSM_TEST(DistrictLocks, a_room_beside_goes_before_the_street) {
    // V02 in small: a bar (SIN 0x03) and a dojo (0x21) in one block.
    DistrictLocks locks({{"DG", 1, 0x01}, {"DG_INT_A", 2, 0x03}, {"DG_INT_B", 3, 0x21}});
    const std::vector<PcDistrict> districts{box("DG", {0, 0, 0}, 100), box("DG_INT_A", {-30, 0, 0}, 15),
                                            box("DG_INT_B", {-65, 0, 0}, 20)};
    CHECK_EQ(room_after(districts, locks, 1, {-55, 0, 0}), std::optional<std::size_t>{2});
    CHECK_EQ(room_after(districts, locks, 2, {-30, 0, 0}), std::optional<std::size_t>{1});
    CHECK_FALSE(room_after(districts, locks, 1, {-30, 0, 0}).has_value());  // still in it
    CHECK_FALSE(room_after(districts, locks, 1, {50, 0, 0}).has_value());   // out in the street
    CHECK_FALSE(room_after(districts, locks, 0, {-55, 0, 0}).has_value());  // from the street: a script's malor
    CHECK_FALSE(room_after(districts, locks, 9, {-55, 0, 0}).has_value());
    locks.lock_district(3);
    CHECK_FALSE(room_after(districts, locks, 1, {-55, 0, 0}).has_value());
}

OPENUSM_TEST(DistrictLocks, script_natives_drive_the_table) {
    DistrictLocks locks(sample_records());
    const std::vector<PcDistrict> geometry{box("KG", {0, 0, 0}, 100), box("KG_INT_A", {10, 0, 10}, 20),
                                           box("KI_INT_A", {500, 0, 500}, 20), box("KH", {300, 0, 0}, 50)};
    std::vector<std::uint32_t> out(1, 0);
    DistrictNativeEffects fx;
    bool done = false;
    const auto run = [&](const LibraryCall& c) {
        out.assign(1, 0);
        return district_library_call(locks, c, out, fx, done, kLockInteriorsDefault, &geometry);
    };
    CHECK_TRUE(run(call(0, "district_id(str)", {0}, {std::string("ki_int_a")})));
    CHECK_EQ(num(out[0]), 1014.0f);
    CHECK_TRUE(run(call(0, "district_id(str)", {0}, {std::string("NOWHERE")})));
    CHECK_EQ(num(out[0]), 0.0f);
    CHECK_TRUE(run(call(0, "lock_all_districts()", {})));
    CHECK_TRUE(run(call(0, "unlock_district(num)", {cell(1014.0f)})));
    CHECK_FALSE(locks.locked(2));
    CHECK_TRUE(locks.locked(0));
    CHECK_TRUE(run(call(0, "lock_district(num)", {cell(1014.7f)})));  // ftol truncates
    CHECK_TRUE(locks.locked(2));
    const auto ki = retail_hash("KI_INT_A");
    CHECK_TRUE(run(call(42, "unlock()", {ki})));
    CHECK_FALSE(locks.locked(2));
    CHECK_TRUE(run(call(42, "is_locked()", {ki})));
    CHECK_EQ(num(out[0]), 0.0f);
    CHECK_TRUE(run(call(42, "get_id()", {0})));
    CHECK_EQ(num(out[0]), -1.0f);  // null district (0x678740)
    CHECK_TRUE(run(call(42, "get_id()", {ki})));
    CHECK_EQ(num(out[0]), 1014.0f);
    // wait_for_load yields until the streamer marks the region loaded.
    CHECK_TRUE(run(call(42, "wait_for_load()", {ki})));
    CHECK_FALSE(done);
    locks.set_resident({2});
    CHECK_TRUE(run(call(42, "wait_for_load()", {ki})));
    CHECK_TRUE(done);
    CHECK_TRUE(run(call(42, "wait_for_load()", {0})));
    CHECK_TRUE(done);  // a null district completes
    CHECK_TRUE(run(call(0, "is_district_loaded(num)", {cell(1014.0f)})));
    CHECK_EQ(num(out[0]), 1.0f);
    CHECK_TRUE(run(call(42, "contains_point(vector3d)", {ki, cell(505), cell(0), cell(495)})));
    CHECK_EQ(num(out[0]), 1.0f);
    CHECK_TRUE(run(call(0, "find_innermost_district(vector3d)", {cell(10), cell(0), cell(10)})));
    CHECK_EQ(out[0], retail_hash("KG_INT_A"));
    CHECK_TRUE(run(call(0, "find_district_for_point(vector3d)", {cell(10), cell(0), cell(10)})));
    CHECK_EQ(out[0], retail_hash("KG"));
    CHECK_TRUE(run(call(42, "get_neighborhood()", {retail_hash("KG")})));
    CHECK_EQ(num(out[0]), 0.0f);  // region 120 -> neighborhood 0 (0x936C70)
    // malor: teleport request plus the streamer refresh (0x64D3AB).
    (void)locks.take_refresh();
    CHECK_TRUE(run(call(0, "malor(vector3d,num)", {cell(1), cell(2), cell(3), cell(0.0f)})));
    CHECK_TRUE(fx.malor.has_value());
    CHECK_EQ((*fx.malor)[2], 3.0f);
    CHECK_FALSE(fx.malor_flag);
    CHECK_TRUE(locks.take_refresh());
    CHECK_TRUE(malor_flag_argument(std::numeric_limits<float>::quiet_NaN()));
    CHECK_TRUE(malor_flag_argument(1.0f));
    CHECK_FALSE(malor_flag_argument(-0.0f));
    CHECK_TRUE(run(call(0, "set_max_streaming_distance(num)", {cell(250.0f)})));
    CHECK_EQ(locks.max_streaming_distance(), 250.0f);
    CHECK_FALSE(run(call(0, "delay(num)", {cell(1.0f)})));  // not a district native
}

namespace {

struct CityArena {
    std::vector<PcDistrict> districts;
    std::vector<DistrictRecord> records;  // DSG order
    bool ok = false;
};

CityArena read_city_arena(const std::string& root) {
    CityArena city;
    const auto pack = fs::read_file(root + "/CITY_ARENA.PCPACK");
    if (!pack) return city;
    const auto directory = parse_pcpack_directory(pack->data(), pack->size());
    if (!directory) return city;
    std::vector<PcSinDistrict> sin;
    for (const auto& entry : directory->generic_entries) {
        if (entry.name_hash != retail_hash("CITY_ARENA") || (entry.key_type != 45 && entry.key_type != 41)) continue;
        const auto view = pcpack_payload_view(pack->data(), pack->size(), entry);
        if (!view) return city;
        if (entry.key_type == 45) {
            auto graph = parse_pc_district_graph(view->data, view->size);
            if (!graph) return city;
            city.districts = std::move(*graph);
        } else {
            const auto parsed = parse_pc_sin(view->data, view->size);
            if (!parsed) return city;
            for (const auto& strip : parsed->strips) sin.insert(sin.end(), strip.districts.begin(), strip.districts.end());
        }
    }
    for (const auto& d : city.districts) {
        DistrictRecord r{d.name, 0, 0};
        for (const auto& s : sin)
            if (s.name == d.name) r = {d.name, s.district_id, s.flags};
        city.records.push_back(r);
    }
    city.ok = !city.districts.empty() && city.records.size() == city.districts.size();
    return city;
}

std::size_t index_of(const CityArena& city, const std::string& name) {
    for (std::size_t i = 0; i < city.districts.size(); ++i)
        if (city.districts[i].name == name) return i;
    return city.districts.size();
}

std::string names(const CityArena& city, const std::vector<std::size_t>& list) {
    std::string out;
    for (const auto i : list) out += city.districts[i].name + " ";
    return out;
}

}  // namespace

OPENUSM_TEST(DistrictLocksCorpus, sin_census_and_interior_switches) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for CITY_ARENA");
    const auto city = read_city_arena(root);
    CHECK_TRUE(city.ok);
    CHECK_EQ(city.districts.size(), std::size_t{229});
    std::map<std::uint32_t, std::size_t> census;
    for (const auto& r : city.records) ++census[r.sin_flags];
    // Measured: 195 streets, 6 interiors with SIN 0x02, 28 with SIN 0x20,
    // and no district with 0x08 (none boots locked).
    CHECK_EQ(census[0x01], std::size_t{195});
    CHECK_EQ(census[0x03], std::size_t{6});
    CHECK_EQ(census[0x21], std::size_t{28});
    CHECK_EQ(census.size(), std::size_t{3});
    DistrictLocks locks(city.records);
    std::size_t interiors = 0;
    for (std::size_t i = 0; i < locks.size(); ++i) {
        CHECK_FALSE(locks.locked(i));
        interiors += locks.interior(i);
        // Every interior is an *_INT_* district and no street is one.
        CHECK_EQ(locks.interior(i), city.districts[i].name.find("_INT_") != std::string::npos);
    }
    CHECK_EQ(interiors, std::size_t{34});
    CHECK_EQ(locks.record(index_of(city, "KI_INT_A")).district_id, 1014u);
    CHECK_EQ(locks.record(index_of(city, "FK_INT_A")).district_id, 1002u);
    for (std::size_t i = 0; i < locks.size(); ++i)
        locks.set_streamable(i, fs::read_file(std::string(root) + "/" + city.districts[i].name + ".PCPACK").has_value());

    // Boot: nothing locked, so an interior the DSG links to the centre may
    // take one of the eight slots (measured, printed for the record).
    const auto kg = index_of(city, "KG");
    const auto boot = resident_districts(city.districts, locks.streaming_eligibility(), kg,
                                         {city.districts[kg].center[0], 10, city.districts[kg].center[2]});
    std::printf("KG boot resident (retail locks): %s\n", names(city, boot).c_str());
    CHECK_EQ(boot.size(), kCityDistrictSlots);
    CHECK_EQ(boot.front(), kg);
    // S07 phase3_mission: lock_all_districts(); unlock_district(KI_INT_A);
    // malor into it. The streamer then holds the interior alone.
    const auto ki = index_of(city, "KI_INT_A");
    locks.lock_all();
    locks.unlock_district(1014);
    auto resident = resident_districts(city.districts, locks.streaming_eligibility(), ki,
                                       city.districts[ki].center, kCityDistrictSlots, locks.max_streaming_distance());
    std::printf("S07 interior resident: %s\n", names(city, resident).c_str());
    CHECK_EQ(resident, (std::vector<std::size_t>{ki}));
    // ~_s07: unlock_all_exterior_districts(). KI_INT_A stays unlocked (the
    // script unlocked it), every other interior stays locked.
    locks.unlock_all_exterior();
    std::size_t locked = 0;
    for (std::size_t i = 0; i < locks.size(); ++i) locked += locks.locked(i);
    CHECK_EQ(locked, std::size_t{33});

    // V02 debug path: lock_all + unlock DG, DH, DG_INT_A, DG_INT_B.
    locks.lock_all();
    for (const char* n : {"DG", "DH", "DG_INT_A", "DG_INT_B"})
        locks.unlock_district(static_cast<std::int32_t>(locks.record(index_of(city, n)).district_id));
    const auto dg_int = index_of(city, "DG_INT_A");
    resident = resident_districts(city.districts, locks.streaming_eligibility(), dg_int, city.districts[dg_int].center,
                                  kCityDistrictSlots, locks.max_streaming_distance());
    std::printf("V02 interior resident: %s\n", names(city, resident).c_str());
    CHECK_FALSE(resident.empty());
    CHECK_EQ(resident.front(), dg_int);
    for (const auto i : resident) CHECK_FALSE(locks.locked(i));
    // Through the wall, start_dojo_fight stands them at these two places.
    const auto dojo = std::optional<std::size_t>{index_of(city, "DG_INT_B")};
    CHECK_EQ(room_after(city.districts, locks, dg_int, {-55.0f, 0.2f, -1173.2f}), dojo);
    CHECK_EQ(room_after(city.districts, locks, dg_int, {-71.0f, 0.2f, -1170.2f}), dojo);
}

OPENUSM_TEST(DistrictLocksCorpus, mission_scripts_use_the_lock_natives) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the mission packs");
    struct Native { std::uint16_t cls, slot; const char* name; };
    static constexpr Native kNatives[] = {
        {0, 262, "lock_all_districts"}, {0, 263, "lock_district"}, {0, 441, "unlock_district"},
        {0, 440, "unlock_all_exterior_districts"}, {0, 277, "purge_district"},
        {0, 279, "push_pack_into_district_slot"}, {0, 267, "malor"}, {42, 12, "district::lock"},
        {42, 15, "district::unlock"}, {42, 13, "district::purge"}, {42, 16, "district::wait_for_load"},
        {0, 164, "force_streamer_refresh"}, {0, 307, "set_max_streaming_distance"},
    };
    std::map<std::string, std::size_t> calls;
    std::set<std::string> lock_packs;
    std::size_t scripts = 0, instructions = 0;
    bool s07_ki_sequence = false;
    for (const auto& file : std::filesystem::directory_iterator(root)) {
        if (file.path().extension() != ".PCPACK") continue;
        const auto pack = fs::read_file(file.path().string());
        if (!pack) continue;
        const auto directory = parse_pcpack_directory(pack->data(), pack->size());
        if (!directory) continue;
        const auto pack_name = file.path().stem().string();
        for (const auto& entry : directory->generic_entries) {
            if (entry.key_type != 15) continue;
            const auto view = pcpack_payload_view(pack->data(), pack->size(), entry);
            if (!view) continue;
            const auto script = parse_pc_script(view->data, view->size);
            if (!script) continue;
            ++scripts;
            for (const auto& function : script->functions) {
                const auto code = decode_pc_script_function(*script, function);
                if (!code) continue;
                std::string last_string;
                bool locked_all = false;
                for (const auto& in : *code) {
                    ++instructions;
                    if (in.opcode == 29 && in.argument_type == 3 && in.arguments[0] < script->strings.size())
                        last_string = script->strings[in.arguments[0]];
                    if (in.opcode != 4 || in.argument_type != 10) continue;
                    for (const auto& n : kNatives) {
                        if (in.arguments[0] != n.cls || in.arguments[1] != n.slot) continue;
                        ++calls[n.name];
                        if (n.slot != 267 && n.slot != 16 && n.slot != 279) lock_packs.insert(pack_name);
                        if (n.slot == 262 && n.cls == 0) locked_all = true;
                    }
                    // district_id("KI_INT_A") then unlock_district after lock_all.
                    if (in.arguments[0] == 0 && in.arguments[1] == 441 && locked_all &&
                        pack_name == "PK_S07_GG_VS_SPIDEY")
                        s07_ki_sequence = true;
                    if (!(in.arguments[0] == 0 && in.arguments[1] == 122)) last_string.clear();
                }
            }
        }
    }
    std::printf("district natives over %zu scripts, %zu instructions:\n", scripts, instructions);
    for (const auto& [name, count] : calls) std::printf("  %-32s %zu\n", name.c_str(), count);
    std::string packs;
    for (const auto& p : lock_packs) packs += p + " ";
    std::printf("  lock/unlock/purge packs: %s\n", packs.c_str());
    // Positive control first: the scan reads scripts and finds the natives
    // every mission uses.
    CHECK(scripts > 100);
    CHECK(calls["malor"] > 800);
    CHECK(calls["district::wait_for_load"] > 100);
    // Measured counts.
    CHECK_EQ(calls["lock_all_districts"], std::size_t{5});
    CHECK_EQ(calls["unlock_all_exterior_districts"], std::size_t{4});
    CHECK_EQ(calls["lock_district"], std::size_t{14});
    CHECK_EQ(calls["unlock_district"], std::size_t{8});
    CHECK_EQ(calls["purge_district"], std::size_t{37});
    CHECK_EQ(calls["push_pack_into_district_slot"], std::size_t{7});
    CHECK_EQ(calls["district::unlock"], std::size_t{21});
    CHECK_EQ(calls["district::lock"], std::size_t{6});
    CHECK_EQ(calls["district::purge"], std::size_t{18});
    CHECK_EQ(calls["force_streamer_refresh"], std::size_t{0});
    CHECK_EQ(calls["set_max_streaming_distance"], std::size_t{0});
    CHECK_TRUE(s07_ki_sequence);
    CHECK_EQ(lock_packs.size(), std::size_t{11});
    CHECK_TRUE(lock_packs.count("PK_V12_VENVSCAR") == 1);
    CHECK_TRUE(lock_packs.count("CITY_ARENA") == 0);  // the free-roam script never locks
}

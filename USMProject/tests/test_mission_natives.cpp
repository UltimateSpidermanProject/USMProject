// Tests for the CHUCK mission natives (engine/world/mission_natives).
//
// Synthetic tests run tiny CHUCK programs that call each native through a BSL
// and pin the retail stack effect, yield behaviour and the exact value handed
// to the host. The corpus test runs the campaign mission scripts with the
// natives bound to a recording host and reports which natives each mission
// needs next.

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "core/chuck_vm.h"
#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/generic_mash_header.h"
#include "format/pc_mission_table.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "test_harness.h"
#include "world/mission_natives.h"
#include "world/venom_feed.h"

namespace {

using namespace openusm;
using namespace openusm::chuck;
using namespace openusm::world;
using Code = std::vector<std::uint16_t>;

constexpr std::uint8_t NUL = 0, NUM = 1, STR = 3, SFR = 9, LFR = 10;

std::uint32_t bits(float f) {
    std::uint32_t b;
    std::memcpy(&b, &f, 4);
    return b;
}
float flt(std::uint32_t b) {
    float f;
    std::memcpy(&f, &b, 4);
    return f;
}
std::uint16_t opw(std::uint8_t opcode, std::uint8_t type) {
    return static_cast<std::uint16_t>((std::uint32_t{opcode} << 8) | type);
}
void ins(Code& c, std::uint8_t opcode, std::uint8_t type) { c.push_back(opw(opcode, type)); }
void ins2(Code& c, std::uint8_t opcode, std::uint8_t type, std::uint16_t w0, std::uint16_t w1) {
    c.push_back(opw(opcode, type));
    c.push_back(w0);
    c.push_back(w1);
}
void psh_bits(Code& c, std::uint32_t b) {
    ins2(c, 29, NUM, static_cast<std::uint16_t>(b >> 16), static_cast<std::uint16_t>(b & 0xFFFF));
}
void psh(Code& c, float value) { psh_bits(c, bits(value)); }
void psh_str(Code& c, std::uint16_t index) { ins2(c, 29, STR, index, 0); }
void bsl(Code& c, std::uint16_t cls, std::uint16_t slot) { ins2(c, 4, LFR, cls, slot); }
void ret(Code& c) { ins(c, 30, NUL); }

constexpr std::uint32_t kObjectName0 = 0x100, kObjectName1 = 0x101;

ProgramImage build(const std::vector<std::vector<Code>>& objects, std::vector<std::string> strings) {
    ProgramImage img;
    img.name = "MISSION_TEST";
    img.flags = 2;
    img.script.name = img.name;
    img.script.strings = std::move(strings);
    std::size_t index = 0;
    for (std::size_t o = 0; o < objects.size(); ++o) {
        ObjectImage oi;
        oi.name = kObjectName0 + static_cast<std::uint32_t>(o);
        oi.data_blocksize = 16;
        oi.static_data.assign(16, 0);
        const auto first = index;
        for (const auto& code : objects[o]) {
            format::PcScriptFunction pf;
            pf.owner = oi.name;
            pf.full_name = 0x1000u + static_cast<std::uint32_t>(index);
            pf.name = 0x2000u + static_cast<std::uint32_t>(index);
            pf.flags = 4;
            pf.first_word = img.script.code.size();
            pf.word_count = code.size();
            img.script.code.insert(img.script.code.end(), code.begin(), code.end());
            img.script.functions.push_back(pf);
            oi.functions.push_back(index++);
        }
        img.script.objects.push_back(oi.name);
        img.script.functions_by_object_name.push_back({first, objects[o].size()});
        img.objects.push_back(oi);
        img.by_name.push_back(o);
    }
    return img;
}

// Records every host call. Values returned are fixed so tests can check them.
struct RecordingHost : MissionHost {
    std::vector<std::string> calls;
    std::vector<NativeCaller> callers;
    std::vector<float> nums;
    std::vector<std::uint32_t> words;
    std::vector<std::string> strings;
    EntityHandle hero_handle = 0x00010007;
    bool encounter_ok = true;
    std::uint32_t district_value = 0x00C0FFEE;
    EntityHandle next_entity = 0x00020010;
    std::uint32_t next_list = 0x00300000;

    EntityHandle hero() override {
        calls.push_back("hero");
        return hero_handle;
    }
    bool initialize_encounter_objects(const NativeCaller& c) override {
        calls.push_back("initialize_encounter_objects");
        callers.push_back(c);
        return encounter_ok;
    }
    void encounter_initialization_failed() override { calls.push_back("encounter_initialization_failed"); }
    void timer_widget_set_time(float s) override {
        calls.push_back("timer_widget_set_time");
        nums.push_back(s);
    }
    void blackscreen_on(float s) override {
        calls.push_back("blackscreen_on");
        nums.push_back(s);
    }
    void blackscreen_off(float s) override {
        calls.push_back("blackscreen_off");
        nums.push_back(s);
    }
    std::uint32_t district(std::uint32_t h) override {
        calls.push_back("district");
        words.push_back(h);
        return district_value;
    }
    void set_time_of_day(std::int32_t i) override {
        calls.push_back("set_time_of_day");
        words.push_back(static_cast<std::uint32_t>(i));
    }
    void freeze_hero(bool f) override {
        calls.push_back("freeze_hero");
        words.push_back(f ? 1u : 0u);
    }
    EntityHandle create_entity(const NativeCaller& c, const std::string& type,
                               const std::optional<std::string>& name) override {
        calls.push_back("create_entity");
        callers.push_back(c);
        strings.push_back(type);
        strings.push_back(name ? "name:" + *name : std::string("<none>"));
        return next_entity++;
    }
    std::uint32_t create_entity_list(const NativeCaller& c) override {
        calls.push_back("create_entity_list");
        callers.push_back(c);
        return next_list += 0x10;
    }
    void entity_set_rel_position(const NativeCaller& c, EntityHandle e, const ScriptVector3& p) override {
        calls.push_back("entity_set_rel_position");
        callers.push_back(c);
        words.push_back(e);
        nums.push_back(p.x);
        nums.push_back(p.y);
        nums.push_back(p.z);
    }
    void destroy_entity(const NativeCaller& c, EntityHandle e) override {
        calls.push_back("destroy_entity");
        callers.push_back(c);
        words.push_back(e);
    }
    // Cut scenes: a scene plays for `scene_frames` cut_scene_playing() polls.
    std::uint32_t cut_scene_value = 0x00450000;
    int scene_frames = 0;
    std::uint32_t create_cut_scene(const NativeCaller& c, const std::string& name, std::uint32_t hash) override {
        calls.push_back("create_cut_scene");
        callers.push_back(c);
        strings.push_back(name);
        words.push_back(hash);
        return cut_scene_value;
    }
    void play_cut_scene(std::uint32_t cs, const std::optional<std::uint32_t>& list) override {
        calls.push_back("play_cut_scene");
        words.push_back(cs);
        words.push_back(list ? *list : 0xFFFFFFFFu);
    }
    bool cut_scene_playing() override {
        calls.push_back("cut_scene_playing");
        if (scene_frames > 0) {
            --scene_frames;
            return true;
        }
        return false;
    }
    void end_cut_scenes() override { calls.push_back("end_cut_scenes"); }
    std::int32_t time_of_day_value = 2;
    std::int32_t time_of_day() override {
        calls.push_back("time_of_day");
        return time_of_day_value;
    }
    std::int32_t rand_value = 16384;
    // N03: the MSVC CRT rand (seed*214013+2531011, bits 16..30), as the
    // viewer answers; a constant rand keeps rain_system avoid_spidey from
    // ever finding a puddle spot away from the hero.
    bool msvc_rand = false;
    std::uint32_t rand_seed = 1;
    std::int32_t crt_rand() override {
        calls.push_back("crt_rand");
        if (msvc_rand) {
            rand_seed = rand_seed * 214013u + 2531011u;
            return static_cast<std::int32_t>((rand_seed >> 16) & 0x7FFFu);
        }
        return rand_value;
    }
    void enable_mini_map(bool e) override {
        calls.push_back("enable_mini_map");
        words.push_back(e ? 1u : 0u);
    }
    void play_prerender(const std::string& name) override {
        calls.push_back("play_prerender");
        strings.push_back(name);
    }
    std::optional<ScriptInstanceInfo> info;
    std::size_t info_requests = 0;  // kept out of `calls`, which the older tests count
    std::optional<ScriptInstanceInfo> encounter_instance_info(const NativeCaller&) override {
        ++info_requests;
        return info;
    }
    std::vector<LibraryCall> library;
    bool library_done = true;
    // false: every result is a marker 0xA000 + i (plumbing tests). true: the
    // viewer's answers -- zero results plus resident_world_library_call.
    bool resident_world = false;
    bool library_call(const NativeCaller&, const LibraryCall& call, std::vector<std::uint32_t>& results) override {
        library.push_back(call);
        if (resident_world) {
            resident_world_library_call(call, results);
            // The viewer resolves a script entity's member from its effect
            // nodes (S13 animate_fire_lights: get_member("Omni01")).
            if (std::strcmp(call.signature, "get_member(str)") == 0 && !results.empty() && !call.args.empty() &&
                call.args[0])
                results[0] = call.args[0] ^ 0x00800000u;
            return true;
        }
        for (std::size_t i = 0; i < results.size(); ++i) results[i] = 0xA000u + static_cast<std::uint32_t>(i);
        return library_done;
    }
};

struct Env {
    RecordingHost host;
    Vm vm;
    Executable* exe = nullptr;
    Instance* inst = nullptr;
    Env(std::vector<std::vector<Code>> objects, std::vector<std::string> strings = {}) {
        auto loaded = vm.load(build(objects, std::move(strings)));
        exe = *loaded;
        inst = vm.add_game_init_instance(*exe->objects[0], 7, 0);
        bind_mission_natives(vm, host);
    }
    Thread* thread(std::size_t fn) { return vm.add_thread(*inst, FunctionRef{exe, fn}); }
    std::uint32_t cell(const Thread* t, std::uint32_t from_top) {
        std::uint32_t v = 0;
        vm.memory().read_u32(t->sp - 4 * from_top, v);
        return v;
    }
    std::uint32_t depth(const Thread* t) const { return t->sp - t->stack_base; }
};

// Program: <body> RET, run to completion; returns the thread (dead but intact).
struct Ran {
    Env env;
    Thread* t = nullptr;
    bool done = false;
    Ran(const Code& body, std::vector<std::string> strings = {})
        : env({std::vector<Code>{[&] {
                  Code c = body;
                  ret(c);
                  return c;
              }()}},
              std::move(strings)) {
        t = env.thread(0);
        done = env.vm.run_thread(*t);
    }
};

}  // namespace

// ---------------------------------------------------------------------------
OPENUSM_TEST(MissionNatives, all_declared_slots_are_bound) {
    Vm vm;
    RecordingHost host;
    bind_mission_natives(vm, host);
    using namespace native_slot;
    for (auto slot : {kBlackscreenOff, kBlackscreenOn, kCreateDebugMenuEntry, kCreateEntity, kCreateEntityNamed,
                      kCreateEntityList, kFreezeHero, kHero, kInitializeEncounterObject, kSetTimeOfDay,
                      kTimerWidgetSetTime, kWaitFrame, kCreateCutScene, kDestroyEntity, kEnableMiniMap,
                      kEndCutScenes, kFloatRandom, kGetTimeOfDay, kIsCutScenePlaying, kPlayPrerender})
        CHECK_MSG(vm.is_bound(kGlobal, slot), "global slot " + std::to_string(slot));
    CHECK_TRUE(vm.is_bound(kEntity, kEntitySetRelPosition));
    CHECK_TRUE(vm.is_bound(kVector3d, kVector3dConstructor));
    CHECK_TRUE(vm.is_bound(kCutScene, kCutSceneWaitPlay));
    CHECK_TRUE(vm.is_bound(kCutScene, kCutSceneWaitPlayList));
    CHECK_TRUE(vm.is_bound(kDistrict, kDistrictByName));
    // Slots recovered from the strcmp order of the registration strings.
    CHECK_EQ(kHero, std::uint16_t{231});
    CHECK_EQ(kInitializeEncounterObject, std::uint16_t{235});
    CHECK_EQ(kTimerWidgetSetTime, std::uint16_t{420});
    CHECK_EQ(kWaitFrame, std::uint16_t{453});
}

OPENUSM_TEST(MissionNatives, mission_manager_fade_boundaries_and_reversal) {
    MissionFade screen;
    screen.off(1);
    CHECK_TRUE(screen.state() == MissionFade::State::Clear);
    screen.on(2);
    screen.advance(1);
    CHECK_EQ(screen.opacity(),127u);
    screen.off(1);
    screen.advance(0.25f);
    CHECK_EQ(screen.opacity(),63u);
    screen.on(1);
    screen.advance(0.75f);
    CHECK_TRUE(screen.state() == MissionFade::State::Darkening);
    CHECK_EQ(screen.opacity(),255u);
    screen.advance(0.01f);
    CHECK_TRUE(screen.state() == MissionFade::State::Black);
    screen.on(0);
    CHECK_TRUE(screen.state() == MissionFade::State::Black);
    screen.off(1);
    CHECK_EQ(screen.alpha(),245.0f/255.0f);
    screen.advance(1);
    CHECK_TRUE(screen.state() == MissionFade::State::Clear);
    screen.on(blackscreen_on_argument(0.07f));
    CHECK_EQ(screen.opacity(),255u);
    screen.off(0);
    CHECK_EQ(screen.opacity(),0u);
    screen.advance(0.01f);
    CHECK_TRUE(screen.state() == MissionFade::State::Clear);
}

OPENUSM_TEST(MissionNatives, wait_frame_yields_once) {
    Code c;
    bsl(c, 0, native_slot::kWaitFrame);
    psh(c, 1.0f);
    ret(c);
    Env env({{c}});
    auto* t = env.thread(0);
    CHECK_FALSE(env.vm.run_thread(*t));  // first entry yields
    CHECK_EQ(t->entry, 1u);
    CHECK_EQ(env.depth(t), 0u);
    CHECK_TRUE(env.vm.run_thread(*t));  // recall completes
    CHECK_EQ(env.depth(t), 4u);
    CHECK_TRUE(env.host.calls.empty());
}

OPENUSM_TEST(MissionNatives, hero_pushes_the_vhandle) {
    Code c;
    bsl(c, 0, native_slot::kHero);
    Ran r(c);
    CHECK_TRUE(r.done);
    CHECK_EQ(r.env.depth(r.t), 4u);
    CHECK_EQ(r.env.cell(r.t, 1), 0x00010007u);
    CHECK_EQ(r.env.host.calls.size(), std::size_t{1});
    // No hero: 0 is pushed.
    Code d;
    bsl(d, 0, native_slot::kHero);
    ret(d);
    Env env({{d}});
    env.host.hero_handle = 0;
    auto* t = env.thread(0);
    CHECK_TRUE(env.vm.run_thread(*t));
    CHECK_EQ(env.cell(t, 1), 0u);
}

OPENUSM_TEST(MissionNatives, initialize_encounter_object_success_completes) {
    Code c0, c1;
    psh(c0, 3.0f);
    bsl(c0, 0, native_slot::kInitializeEncounterObject);
    ret(c0);
    bsl(c1, 0, native_slot::kInitializeEncounterObject);
    ret(c1);
    Env env({{c0}, {c1}});
    auto* t = env.thread(0);
    CHECK_TRUE(env.vm.run_thread(*t));
    CHECK_EQ(env.depth(t), 4u);  // no stack effect
    CHECK_EQ(flt(env.cell(t, 1)), 3.0f);
    CHECK_EQ(env.host.callers.size(), std::size_t{1});
    CHECK_EQ(env.host.callers[0].executable, std::string("MISSION_TEST"));
    CHECK_EQ(env.host.callers[0].object_name, kObjectName0);
    // A thread of the second object reports that object as the owner.
    auto* inst1 = env.vm.add_game_init_instance(*env.exe->objects[1], 9, 0);
    auto* t1 = env.vm.add_thread(*inst1, FunctionRef{env.exe, 1});
    t1->tag = 0x1234;
    CHECK_TRUE(env.vm.run_thread(*t1));
    CHECK_EQ(env.host.callers.size(), std::size_t{2});
    CHECK_EQ(env.host.callers[1].object_name, kObjectName1);
    CHECK_EQ(env.host.callers[1].thread_tag, 0x1234u);
}

OPENUSM_TEST(MissionNatives, initialize_encounter_object_failure_parks_the_thread) {
    Code c;
    psh(c, 3.0f);
    bsl(c, 0, native_slot::kInitializeEncounterObject);
    ret(c);
    Env env({{c}});
    env.host.encounter_ok = false;
    auto* t = env.thread(0);
    CHECK_FALSE(env.vm.run_thread(*t));
    const auto parked = *t->pc;
    CHECK_EQ(t->entry, 1u);
    CHECK_EQ(env.host.calls.size(), std::size_t{2});
    CHECK_EQ(env.host.calls[0], std::string("initialize_encounter_objects"));
    CHECK_EQ(env.host.calls[1], std::string("encounter_initialization_failed"));
    // Recalls yield without asking the host again, even if it would succeed.
    env.host.encounter_ok = true;
    for (int i = 0; i < 3; ++i) CHECK_FALSE(env.vm.run_thread(*t));
    CHECK_EQ(*t->pc, parked);
    CHECK_EQ(env.host.calls.size(), std::size_t{2});
    CHECK_EQ(env.depth(t), 4u);
    CHECK_TRUE(t->state == Thread::State::Runnable);
}

OPENUSM_TEST(MissionNatives, num_argument_natives) {
    Code c;
    psh(c, 9.0f);  // survives underneath: every native pops exactly its own cell
    psh(c, 12.5f);
    bsl(c, 0, native_slot::kTimerWidgetSetTime);
    psh(c, 0.05f);
    bsl(c, 0, native_slot::kBlackscreenOn);
    psh(c, 0.5f);
    bsl(c, 0, native_slot::kBlackscreenOn);
    psh(c, 0.07f);
    bsl(c, 0, native_slot::kBlackscreenOn);
    psh(c, 0.0f);
    bsl(c, 0, native_slot::kBlackscreenOff);
    psh(c, 2.0f);
    bsl(c, 0, native_slot::kBlackscreenOff);
    psh(c, 0.0f);
    bsl(c, 0, native_slot::kFreezeHero);
    psh(c, -3.0f);
    bsl(c, 0, native_slot::kFreezeHero);
    psh(c, 2.9f);
    bsl(c, 0, native_slot::kSetTimeOfDay);
    psh(c, -1.5f);
    bsl(c, 0, native_slot::kSetTimeOfDay);
    Ran r(c);
    CHECK_TRUE(r.done);
    CHECK_EQ(r.env.depth(r.t), 4u);
    CHECK_EQ(flt(r.env.cell(r.t, 1)), 9.0f);
    const std::vector<std::string> expected_calls = {"timer_widget_set_time", "blackscreen_on", "blackscreen_on",
                                                     "blackscreen_on",        "blackscreen_off", "blackscreen_off",
                                                     "freeze_hero",           "freeze_hero",     "set_time_of_day",
                                                     "set_time_of_day"};
    CHECK_TRUE(r.env.host.calls == expected_calls);
    const std::vector<float> expected_nums = {12.5f, 0.0f, 0.5f, 0.0f, 0.0f, 2.0f};
    CHECK_TRUE(r.env.host.nums == expected_nums);
    const std::vector<std::uint32_t> expected_words = {0u, 1u, 2u, static_cast<std::uint32_t>(-1)};
    CHECK_TRUE(r.env.host.words == expected_words);
}

OPENUSM_TEST(MissionNatives, argument_rules_match_the_x87_tests) {
    const float nan = std::numeric_limits<float>::quiet_NaN();
    CHECK_EQ(blackscreen_on_argument(0.07f), 0.0f);
    CHECK_EQ(blackscreen_on_argument(0.0700001f), 0.0700001f);
    CHECK_EQ(blackscreen_on_argument(-4.0f), 0.0f);
    CHECK_EQ(blackscreen_on_argument(nan), 0.0f);
    CHECK_FALSE(freeze_hero_argument(0.0f));
    CHECK_FALSE(freeze_hero_argument(-0.0f));
    CHECK_TRUE(freeze_hero_argument(nan));
    CHECK_TRUE(freeze_hero_argument(1e-30f));
    CHECK_EQ(retail_ftol(3.99f), 3);
    CHECK_EQ(retail_ftol(-3.99f), -3);
    CHECK_EQ(retail_ftol(nan), 0);
    CHECK_EQ(retail_ftol(4294967296.0f + 4096.0f), 4096);  // low dword of the 64-bit result
    CHECK_EQ(retail_ftol(1e30f), 0);                        // integer indefinite
    CHECK_EQ(timer_widget_clamp(-1.0f, 60.0f), 0.0f);
    CHECK_EQ(timer_widget_clamp(75.0f, 60.0f), 60.0f);
    CHECK_EQ(timer_widget_clamp(60.0f, 60.0f), 60.0f);
    CHECK_EQ(timer_widget_clamp(12.0f, 60.0f), 12.0f);
    CHECK_TRUE(std::isnan(timer_widget_clamp(nan, 60.0f)));
    CHECK_EQ(script_string_hash(std::nullopt), 0u);
    CHECK_EQ(script_string_hash(std::string()), 0u);
    CHECK_EQ(script_string_hash(std::string("Manhattan")), retail_hash("manhattan"));
}

OPENUSM_TEST(MissionNatives, vhandle_slot_rule) {
    CHECK_FALSE(vhandle_slot(0).has_value());
    CHECK_EQ(vhandle_slot(0x00010007).value_or(99), 7u);
    CHECK_EQ(vhandle_slot(0x000127FF).value_or(99), 0x27FFu);
    CHECK_FALSE(vhandle_slot(0x00012800).has_value());
    CHECK_FALSE(vhandle_slot(0x00013FFF).has_value());
    CHECK_EQ(vhandle_slot(0x00014000).value_or(99), 0u);  // nonzero handle, slot 0
}

OPENUSM_TEST(MissionNatives, string_argument_natives) {
    Code c;
    psh_str(c, 0);
    bsl(c, 0, native_slot::kCreateDebugMenuEntry);
    psh_str(c, 1);
    bsl(c, 0, native_slot::kCreateEntity);
    psh_str(c, 1);
    psh_str(c, 2);
    bsl(c, 0, native_slot::kCreateEntityNamed);
    bsl(c, 0, native_slot::kCreateEntityList);
    psh_str(c, 3);
    bsl(c, native_slot::kDistrict, native_slot::kDistrictByName);
    psh_str(c, 4);
    bsl(c, native_slot::kDistrict, native_slot::kDistrictByName);
    Ran r(c, {"debug entry", "police_car", "car_01", "Queens", ""});
    CHECK_TRUE(r.done);
    CHECK_EQ(r.env.depth(r.t), 24u);
    CHECK_EQ(r.env.cell(r.t, 6), 0u);           // create_debug_menu_entry
    CHECK_EQ(r.env.cell(r.t, 5), 0x00020010u);  // create_entity(str)
    CHECK_EQ(r.env.cell(r.t, 4), 0x00020011u);  // create_entity(str,str)
    CHECK_EQ(r.env.cell(r.t, 3), 0x00300010u);  // create_entity_list
    CHECK_EQ(r.env.cell(r.t, 2), 0x00C0FFEEu);  // district("Queens")
    CHECK_EQ(r.env.cell(r.t, 1), 0x00C0FFEEu);  // district("")
    const std::vector<std::string> expected_calls = {"create_entity", "create_entity", "create_entity_list",
                                                     "district", "district"};
    CHECK_TRUE(r.env.host.calls == expected_calls);
    const std::vector<std::string> expected_strings = {"police_car", "<none>", "police_car", "name:car_01"};
    CHECK_TRUE(r.env.host.strings == expected_strings);
    CHECK_EQ(r.env.host.words.size(), std::size_t{2});
    CHECK_EQ(r.env.host.words[0], retail_hash("queens"));
    CHECK_EQ(r.env.host.words[1], 0u);
    CHECK_EQ(r.env.host.callers.size(), std::size_t{3});
    CHECK_EQ(r.env.host.callers[0].object_name, kObjectName0);
}

OPENUSM_TEST(MissionNatives, vector3d_constructor_leaves_the_value) {
    Code c;
    psh(c, 1.0f);
    psh(c, 2.0f);
    psh(c, 3.0f);
    bsl(c, native_slot::kVector3d, native_slot::kVector3dConstructor);
    Ran r(c);
    CHECK_TRUE(r.done);
    CHECK_EQ(r.env.depth(r.t), 12u);
    CHECK_EQ(flt(r.env.cell(r.t, 3)), 1.0f);
    CHECK_EQ(flt(r.env.cell(r.t, 2)), 2.0f);
    CHECK_EQ(flt(r.env.cell(r.t, 1)), 3.0f);
    CHECK_TRUE(r.env.host.calls.empty());
}

OPENUSM_TEST(MissionNatives, entity_set_rel_position_pops_entity_then_vector) {
    Code c;
    psh(c, 7.0f);
    psh_bits(c, 0x00010007);  // entity (lowest address)
    psh(c, 1.5f);
    psh(c, -2.0f);
    psh(c, 30.0f);
    bsl(c, native_slot::kEntity, native_slot::kEntitySetRelPosition);
    Ran r(c);
    CHECK_TRUE(r.done);
    CHECK_EQ(r.env.depth(r.t), 4u);
    CHECK_EQ(flt(r.env.cell(r.t, 1)), 7.0f);
    CHECK_EQ(r.env.host.words.size(), std::size_t{1});
    CHECK_EQ(r.env.host.words[0], 0x00010007u);
    const std::vector<float> expected = {1.5f, -2.0f, 30.0f};
    CHECK_TRUE(r.env.host.nums == expected);
}

OPENUSM_TEST(MissionNatives, native_caller_uses_the_function_holding_the_pc) {
    Code c0, c1;
    ins2(c0, 5, SFR, 0, 1);  // BSR into object 1's function
    ret(c0);
    bsl(c1, 0, native_slot::kHero);
    ret(c1);
    Env env({{c0}, {c1}});
    auto* t = env.thread(0);
    const auto entry = native_caller(*t);
    CHECK_EQ(entry.object_name, kObjectName0);
    CHECK_EQ(entry.executable, std::string("MISSION_TEST"));
    t->pc = env.exe->image.script.functions[1].first_word;
    CHECK_EQ(native_caller(*t).object_name, kObjectName1);
    t->pc.reset();
    CHECK_EQ(native_caller(*t).object_name, kObjectName0);  // falls back to the entry function
}

OPENUSM_TEST(MissionNatives, play_prerender_pops_the_name_and_completes) {
    Code c;
    psh(c, 5.0f);
    psh_str(c, 0);
    bsl(c, 0, native_slot::kPlayPrerender);
    ret(c);
    Env env({{c}}, {"S08_ClTr_IGC2"});
    auto* t = env.thread(0);
    CHECK_TRUE(env.vm.run_thread(*t));  // no yield
    CHECK_EQ(env.depth(t), 4u);         // only 5.0 is left
    CHECK_EQ(flt(env.cell(t, 1)), 5.0f);
    const std::vector<std::string> expected = {"play_prerender"};
    CHECK_TRUE(env.host.calls == expected);
    CHECK_EQ(env.host.strings[0], std::string("S08_ClTr_IGC2"));
}

OPENUSM_TEST(MissionNatives, cut_scene_create_play_and_wait) {
    Code c;
    psh(c, 5.0f);
    psh_str(c, 0);
    bsl(c, 0, native_slot::kCreateCutScene);  // leaves the cut_scene on the stack
    bsl(c, native_slot::kCutScene, native_slot::kCutSceneWaitPlay);
    bsl(c, 0, native_slot::kIsCutScenePlaying);
    ret(c);
    Env env({{c}}, {"cutscenes\\S01_INTRO.cs"});
    env.host.scene_frames = 2;
    auto* t = env.thread(0);
    CHECK_FALSE(env.vm.run_thread(*t));  // first entry: play, yield
    const auto parked = *t->pc;
    CHECK_EQ(env.depth(t), 8u);          // the cut_scene is popped again on the recall
    CHECK_FALSE(env.vm.run_thread(*t));  // still playing
    CHECK_FALSE(env.vm.run_thread(*t));  // still playing
    CHECK_EQ(*t->pc, parked);
    CHECK_TRUE(env.vm.run_thread(*t));   // finished
    CHECK_EQ(env.depth(t), 8u);          // 5.0 and is_cut_scene_playing's 0.0
    CHECK_EQ(flt(env.cell(t, 2)), 5.0f);
    CHECK_EQ(flt(env.cell(t, 1)), 0.0f);
    const std::vector<std::string> expected = {"create_cut_scene",  "play_cut_scene",    "cut_scene_playing",
                                               "cut_scene_playing", "cut_scene_playing", "cut_scene_playing"};
    CHECK_TRUE(env.host.calls == expected);
    CHECK_EQ(env.host.strings[0], std::string("cutscenes\\S01_INTRO.cs"));
    CHECK_EQ(env.host.words[0], retail_hash("s01_intro"));
    CHECK_EQ(env.host.words[1], 0x00450000u);  // played scene
    CHECK_EQ(env.host.words[2], 0xFFFFFFFFu);  // no entity list
}

OPENUSM_TEST(MissionNatives, cut_scene_wait_play_with_list_and_end) {
    Code c;
    psh_bits(c, 0x00450000);  // cut_scene (lowest)
    psh_bits(c, 0x00300010);  // entity_list
    bsl(c, native_slot::kCutScene, native_slot::kCutSceneWaitPlayList);
    bsl(c, 0, native_slot::kEndCutScenes);
    bsl(c, 0, native_slot::kIsCutScenePlaying);
    ret(c);
    Env env({{c}});
    env.host.scene_frames = 1;
    auto* t = env.thread(0);
    CHECK_FALSE(env.vm.run_thread(*t));
    CHECK_EQ(env.depth(t), 8u);
    CHECK_FALSE(env.vm.run_thread(*t));
    CHECK_TRUE(env.vm.run_thread(*t));
    CHECK_EQ(env.depth(t), 4u);
    CHECK_EQ(flt(env.cell(t, 1)), 0.0f);
    const std::vector<std::uint32_t> words = {0x00450000u, 0x00300010u};
    CHECK_TRUE(env.host.words == words);
    CHECK_TRUE(std::count(env.host.calls.begin(), env.host.calls.end(), std::string("end_cut_scenes")) == 1);
    // is_cut_scene_playing pushes 1.0 while a scene plays.
    Code p;
    bsl(p, 0, native_slot::kIsCutScenePlaying);
    ret(p);
    Env env2({{p}});
    env2.host.scene_frames = 5;
    auto* t2 = env2.thread(0);
    CHECK_TRUE(env2.vm.run_thread(*t2));
    CHECK_EQ(flt(env2.cell(t2, 1)), 1.0f);
}

OPENUSM_TEST(MissionNatives, cut_scene_resource_name_follows_the_filespec) {
    CHECK_EQ(cut_scene_resource_name("a\\b\\intro.cs"), std::string("intro"));
    CHECK_EQ(cut_scene_resource_name("intro"), std::string("intro"));
    CHECK_EQ(cut_scene_resource_name("dir\\intro"), std::string("intro"));
    CHECK_EQ(cut_scene_resource_name("intro.part.cs"), std::string("intro.part"));
    CHECK_EQ(cut_scene_resource_name("intro..cs"), std::string("intro..cs"));  // ".." keeps the tail
    CHECK_EQ(cut_scene_resource_name(".cs"), std::string());
    CHECK_EQ(cut_scene_resource_name(""), std::string());
}

OPENUSM_TEST(MissionNatives, misc_natives) {
    Code c;
    psh_bits(c, 0x00020011);
    bsl(c, 0, native_slot::kDestroyEntity);
    psh(c, 0.0f);
    bsl(c, 0, native_slot::kEnableMiniMap);
    psh(c, 1.0f);
    bsl(c, 0, native_slot::kEnableMiniMap);
    bsl(c, 0, native_slot::kGetTimeOfDay);
    psh(c, 10.0f);
    bsl(c, 0, native_slot::kFloatRandom);
    Ran r(c);
    CHECK_TRUE(r.done);
    CHECK_EQ(r.env.depth(r.t), 8u);
    CHECK_EQ(flt(r.env.cell(r.t, 2)), 2.0f);
    CHECK_EQ(flt(r.env.cell(r.t, 1)), float_random_value(16384, 10.0f));
    const std::vector<std::uint32_t> words = {0x00020011u, 0u, 1u};
    CHECK_TRUE(r.env.host.words == words);
    CHECK_TRUE(std::fabs(float_random_value(32767, 1.0f) - 1.0f) < 1e-6f);
    CHECK_EQ(float_random_value(0, 7.0f), 0.0f);
}

OPENUSM_TEST(MissionNatives, stack_underflow_faults_instead_of_guessing) {
    Code c;
    bsl(c, 0, native_slot::kTimerWidgetSetTime);  // nothing to pop
    Ran r(c);
    CHECK_FALSE(r.done);
    CHECK_TRUE(r.t->state == Thread::State::Faulted);
    CHECK_EQ(r.env.vm.faults().size(), std::size_t{1});
    CHECK_TRUE(r.env.host.calls.empty());
}

// ---------------------------------------------------------------------------
// ---- hooks, initializer and engine natives ---------------------------------
namespace {
void put32(std::vector<std::uint8_t>& b, std::size_t o, std::uint32_t v) { std::memcpy(b.data() + o, &v, 4); }

// A two-row script_instance_info: "enc_root" (0x8003 vector at +4) and its
// child "enc_child" stored at root +0 (str at +0, 0x8004 pose at +4, u32 at
// +20). Layout as 0x599780 reads it: rows, initializer rows, values, strings.
std::vector<std::uint8_t> instance_info_fixture() {
    std::vector<std::uint8_t> b(0x9C, 0);
    put32(b, 0x14, 0x01000002u);
    put32(b, 0x1C, 0x01000004u);
    put32(b, 0x24, 25);
    put32(b, 0x28, 0);
    put32(b, 0x30, 0x0000u | (0xFFu << 16) | (1u << 24));
    put32(b, 0x34, 9);
    put32(b, 0x3C, 0x0000u | (0u << 16) | (3u << 24));
    put32(b, 0x40, 0x80030004u);
    put32(b, 0x48, 0x00020000u);
    put32(b, 0x4C, 19);  // "hello"
    put32(b, 0x50, 0x80040004u);
    put32(b, 0x58, 0x00000014u);
    const float values[] = {1, 2, 3, 1, 0, 0, 0};
    for (std::size_t i = 0; i < 7; ++i) put32(b, 0x60 + 4 * i, bits(values[i]));
    put32(b, 0x7C, 0xDEADBEEFu);
    const char text[] = "enc_root\0enc_child\0hello";
    std::memcpy(b.data() + 0x80, text, sizeof(text));
    mash::GenericMashHeader h{};
    h.field_8 = 0x9C;
    h.safety_key = h.generate_safety_key();
    std::memcpy(b.data(), &h, sizeof(h));
    return b;
}

ScriptInstanceInfo info_fixture() {
    ScriptInstanceInfo info;
    info.bytes = instance_info_fixture();
    info.mission_po[12] = 10;
    info.mission_po[13] = 20;
    info.mission_po[14] = 30;
    return info;
}

void name_objects_for_fixture(Env& env) {
    env.exe->image.objects[0].name = retail_hash("enc_root");
    env.exe->image.objects[1].name = retail_hash("enc_child");
    env.exe->image.objects[1].data_blocksize = 32;
    for (auto& f : env.exe->image.script.functions)
        f.owner = f.owner == kObjectName0 ? retail_hash("enc_root") : retail_hash("enc_child");
}

float mem_f(Env& env, Address a) {
    std::uint32_t v = 0;
    env.vm.memory().read_u32(a, v);
    return flt(v);
}
}  // namespace

OPENUSM_TEST(MissionNatives, signal_hash_is_the_text_after_the_last_colon) {
    CHECK_EQ(retail_signal_hash("hero:spidey:damaged"), script_string_hash(std::string("damaged")));
    CHECK_EQ(retail_signal_hash("damaged"), script_string_hash(std::string("damaged")));
    CHECK_EQ(retail_signal_hash("x:"), 0u);  // empty tail hashes to 0
    Vm vm;
    RecordingHost host;
    bind_mission_natives(vm, host);
    CHECK_TRUE(static_cast<bool>(vm.host().resolve_signal));
    CHECK_EQ(*vm.host().resolve_signal("a:b"), script_string_hash(std::string("b")));
    // Entity CLV: NULL is 0; script_controller resolves the two controllers.
    CHECK_EQ(*vm.host().resolve_class_value(7, "NULL"), 0u);
    CHECK_EQ(*vm.host().resolve_class_value(24, "CONTROLLER_9"), 0u);
    CHECK_FALSE(vm.host().resolve_class_value(22, "anything").has_value());
    CHECK_TRUE(static_cast<bool>(vm.host().create_event_callback));
    CHECK_TRUE(static_cast<bool>(vm.host().raise_event));
    CHECK_TRUE(static_cast<bool>(vm.host().raise_all_event));
    // An embedder's own resolver is kept.
    Host custom;
    custom.resolve_signal = [](const std::string&) -> std::optional<std::uint32_t> { return 77u; };
    Vm vm2(custom);
    bind_mission_natives(vm2, host);
    CHECK_EQ(*vm2.host().resolve_signal("a:b"), 77u);
}

OPENUSM_TEST(MissionNatives, mission_transform_composition) {
    std::array<float, 16> po{{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 10, 20, 30, 1}};
    const auto p = transform_point({1, 2, 3}, po);
    CHECK_EQ(p[0], 11.0f);
    CHECK_EQ(p[1], 22.0f);
    CHECK_EQ(p[2], 33.0f);
    const auto pose = compose_pose_with_po({1, 0, 0, 0.5f}, po);
    CHECK_EQ(pose[0], 11.0f);
    CHECK_TRUE(std::fabs(pose[3] - 0.5f) < 1e-6f);
    // A po rotated by a quarter turn adds to the yaw (0x5BD430 layout).
    const float c = std::cos(1.0f), s = std::sin(1.0f);
    std::array<float, 16> rot{{c, 0, s, 0, 0, 1, 0, 0, -s, 0, c, 0, 0, 0, 0, 1}};
    CHECK_TRUE(std::fabs(compose_pose_with_po({0, 0, 0, 0.25f}, rot)[3] - 1.25f) < 1e-5f);
}

OPENUSM_TEST(MissionNatives, instance_info_initialises_owner_and_children) {
    Code c0, c1;
    ret(c0);
    ret(c1);
    Env env({{c0}, {c1}});
    name_objects_for_fixture(env);
    const auto r = initialize_game_init_instances(env.vm, *env.exe, info_fixture(), retail_hash("enc_root"), env.host);
    CHECK_TRUE(r.parsed);
    CHECK_EQ(r.roots, std::size_t{1});
    CHECK_EQ(r.children, std::size_t{1});
    CHECK_EQ(r.rows_applied, std::size_t{4});
    CHECK_EQ(r.failed_rows, std::size_t{0});
    // 0x8003 at root +4: (1,2,3) * po.
    CHECK_EQ(mem_f(env, env.inst->data + 4), 11.0f);
    CHECK_EQ(mem_f(env, env.inst->data + 12), 33.0f);
    // Root +0 holds the new "_auto_inst_mjd" child instance.
    std::uint32_t child_ptr = 0;
    env.vm.memory().read_u32(env.inst->data, child_ptr);
    Instance* child = env.vm.instance_at(child_ptr);
    CHECK_TRUE(child != nullptr);
    CHECK_TRUE(child->object == env.exe->objects[1].get());
    CHECK_EQ(child->name, retail_hash("_auto_inst_mjd"));
    CHECK_TRUE(child->threads.empty());
    std::uint32_t str = 0;
    env.vm.memory().read_u32(child->data, str);
    CHECK_EQ(*env.vm.memory().read_string(str), std::string("hello"));
    CHECK_EQ(mem_f(env, child->data + 4), 11.0f);
    CHECK_EQ(mem_f(env, child->data + 8), 20.0f);
    std::uint32_t tail = 0;
    env.vm.memory().read_u32(child->data + 20, tail);
    CHECK_EQ(tail, 0xDEADBEEFu);
    // A different owner skips both rows (initialize_single).
    Env other({{c0}, {c1}});
    name_objects_for_fixture(other);
    const auto skipped = initialize_game_init_instances(other.vm, *other.exe, info_fixture(), 0x12345u, other.host);
    CHECK_EQ(skipped.rows_applied, std::size_t{0});
    CHECK_EQ(skipped.children, std::size_t{0});
    // A corrupt resource is not found.
    ScriptInstanceInfo bad = info_fixture();
    bad.bytes.resize(0x30);
    CHECK_FALSE(initialize_game_init_instances(other.vm, *other.exe, bad, 0, other.host).parsed);
}

OPENUSM_TEST(MissionNatives, initialize_encounter_object_uses_the_instance_info) {
    Code c0, c1;
    bsl(c0, 0, native_slot::kInitializeEncounterObject);
    ret(c0);
    ret(c1);
    Env env({{c0}, {c1}});
    name_objects_for_fixture(env);
    env.host.info = info_fixture();
    env.host.encounter_ok = false;  // must not be consulted
    auto* t = env.thread(0);
    CHECK_TRUE(env.vm.run_thread(*t));
    CHECK_EQ(env.host.info_requests, std::size_t{1});
    CHECK_TRUE(std::find(env.host.calls.begin(), env.host.calls.end(), "initialize_encounter_objects") ==
               env.host.calls.end());
    CHECK_EQ(env.exe->objects[1]->instances.size(), std::size_t{1});
}

OPENUSM_TEST(MissionNatives, engine_natives_follow_the_table) {
    std::set<std::pair<std::uint16_t, std::uint16_t>> seen;
    Vm vm;
    RecordingHost host;
    bind_mission_natives(vm, host);
    for (const auto& e : engine_natives()) {
        CHECK_MSG(seen.insert({e.library_class, e.slot}).second, e.signature);
        CHECK_MSG(vm.is_bound(e.library_class, e.slot), e.signature);
    }
    // get_ai_param_int(str): pops this + str, pushes one cell; the str is decoded.
    Code c;
    psh_bits(c, 0x00010007u);
    psh_str(c, 0);
    bsl(c, 7, 72);
    Ran r(c, {"loco_allow_grab"});
    CHECK_TRUE(r.done);
    CHECK_EQ(r.env.depth(r.t), 4u);
    CHECK_EQ(r.env.cell(r.t, 1), 0xA000u);
    CHECK_EQ(r.env.host.library.size(), std::size_t{1});
    CHECK_EQ(r.env.host.library[0].args[0], 0x00010007u);
    CHECK_EQ(*r.env.host.library[0].strings[1], std::string("loco_allow_grab"));
    // A may_yield native (district::wait_for_load) yields while the host says so.
    Code w;
    psh_bits(w, 0x00C0FFEEu);
    bsl(w, 42, 16);
    ret(w);
    Env env({{w}});
    env.host.library_done = false;
    auto* t = env.thread(0);
    CHECK_FALSE(env.vm.run_thread(*t));
    CHECK_EQ(env.depth(t), 4u);  // argument restored for the recall
    env.host.library_done = true;
    CHECK_TRUE(env.vm.run_thread(*t));
    CHECK_TRUE(env.host.library.back().recall);
}

OPENUSM_TEST(MissionNatives, delay_accumulates_time_inc) {
    Code c;
    psh(c, 0.1f);
    bsl(c, 0, 90);
    ret(c);
    Env env({{c}});
    env.thread(0);
    // Frame 1 zeroes the accumulator and yields; then 0.04, 0.08 (< 0.1)
    // yield and 0.12 completes on frame 4.
    int frames = 0;
    while (frames < 10 && !env.inst->threads.empty()) {
        env.vm.run_frame(0.04f);
        ++frames;
    }
    CHECK_EQ(frames, 4);
    CHECK_TRUE(env.vm.faults().empty());
}

OPENUSM_TEST(MissionNatives, vector3d_operators_follow_the_x87_bodies) {
    const auto vec = [](Code& c, float x, float y, float z) {
        psh(c, x);
        psh(c, y);
        psh(c, z);
    };
    {  // 0x671CB0 length(), 0x671E00 xz_norm(), 0x671EB0 y()
        Code c;
        vec(c, 3.0f, 12.0f, 4.0f);
        bsl(c, 35, 0);
        vec(c, 3.0f, 12.0f, 4.0f);
        bsl(c, 35, 11);
        vec(c, 3.0f, 12.0f, 4.0f);
        bsl(c, 35, 12);
        Ran r(c);
        CHECK_TRUE(r.done);
        CHECK_EQ(r.env.depth(r.t), 12u);
        CHECK_EQ(flt(r.env.cell(r.t, 3)), 13.0f);
        CHECK_EQ(flt(r.env.cell(r.t, 2)), 5.0f);
        CHECK_EQ(flt(r.env.cell(r.t, 1)), 12.0f);
    }
    {  // 0x671A10 operator-(vector3d): this - argument
        Code c;
        vec(c, 5.0f, 7.0f, 9.0f);
        vec(c, 1.0f, 2.0f, 3.0f);
        bsl(c, 35, 5);
        Ran r(c);
        CHECK_EQ(r.env.depth(r.t), 12u);
        CHECK_EQ(flt(r.env.cell(r.t, 3)), 4.0f);
        CHECK_EQ(flt(r.env.cell(r.t, 2)), 5.0f);
        CHECK_EQ(flt(r.env.cell(r.t, 1)), 6.0f);
    }
    {  // 0x671B10 operator/(num), 0x671C20 operator!=(vector3d)
        Code c;
        vec(c, 2.0f, 4.0f, 8.0f);
        psh(c, 2.0f);
        bsl(c, 35, 6);
        vec(c, 1.0f, 2.0f, 4.0f);
        bsl(c, 35, 2);
        Ran r(c);
        CHECK_EQ(r.env.depth(r.t), 4u);
        CHECK_EQ(flt(r.env.cell(r.t, 1)), 0.0f);
    }
}

OPENUSM_TEST(MissionNatives, string_hash_class_hashes_its_str_cells) {
    Code c;
    psh_str(c, 0);
    bsl(c, 40, 3);  // string_hash("HIT_POINTS")
    psh_str(c, 0);
    bsl(c, 40, 3);
    psh_str(c, 0);
    bsl(c, 40, 0);  // == "HIT_POINTS"
    psh_str(c, 1);
    bsl(c, 40, 3);  // string_hash("") -> 0
    Ran r(c, {"HIT_POINTS", ""});
    CHECK_TRUE(r.done);
    CHECK_EQ(r.env.depth(r.t), 12u);
    CHECK_EQ(r.env.cell(r.t, 3), static_cast<std::uint32_t>(retail_hash("HIT_POINTS")));
    CHECK_EQ(flt(r.env.cell(r.t, 2)), 1.0f);
    CHECK_EQ(r.env.cell(r.t, 1), 0u);
}

OPENUSM_TEST(MissionNatives, entity_comparison_operators) {
    Code c;
    psh(c, 1.0f);
    psh(c, 1.0f);
    bsl(c, 7, 148);  // operator==(entity)
    psh(c, 1.0f);
    psh(c, 2.0f);
    bsl(c, 7, 147);  // operator!=(entity)
    Ran r(c);
    CHECK_TRUE(r.done);
    CHECK_EQ(r.env.depth(r.t), 8u);
    CHECK_EQ(flt(r.env.cell(r.t, 2)), 1.0f);
    CHECK_EQ(flt(r.env.cell(r.t, 1)), 1.0f);
}

OPENUSM_TEST(MissionNatives, random_truncates_rand_times_range) {
    Code c;
    psh(c, 10.0f);
    bsl(c, 0, 281);
    psh(c, 0.0f);
    bsl(c, 0, 281);
    Ran r(c);
    // rand 16384 -> 16384 * 10 / 32768 = 5; a range of 0 skips rand.
    CHECK_EQ(flt(r.env.cell(r.t, 2)), 5.0f);
    CHECK_EQ(flt(r.env.cell(r.t, 1)), 0.0f);
    CHECK_EQ(std::count(r.env.host.calls.begin(), r.env.host.calls.end(), std::string("crt_rand")), 1);
}

OPENUSM_TEST(MissionNatives, streamer_equilibrium_needs_four_settled_frames) {
    Code c;
    bsl(c, 0, 451);
    ret(c);
    Env env({{c}});
    env.thread(0);
    int frames = 0;
    while (frames < 10 && !env.inst->threads.empty()) {
        env.vm.run_frame(0.04f);
        ++frames;
    }
    CHECK_EQ(frames, 5);  // first entry zeroes, then 1, 2, 3, 4 > 3
    CHECK_TRUE(env.vm.faults().empty());
}

OPENUSM_TEST(MissionNatives, dialog_box_yields_until_closed) {
    Code c;
    psh(c, 3.0f);  // title
    psh(c, 1.0f);
    psh(c, 0.0f);
    psh(c, 3.0f);  // count
    bsl(c, 0, 31);
    Ran r(c);
    CHECK_TRUE(!r.done);  // the first entry always yields
    r.env.host.library_done = false;
    CHECK_TRUE(!r.env.vm.run_thread(*r.t));
    r.env.host.library_done = true;
    CHECK_TRUE(r.env.vm.run_thread(*r.t));
    CHECK_EQ(r.env.depth(r.t), 4u);
    CHECK_EQ(r.env.cell(r.t, 1), 0xA000u);
    CHECK_EQ(r.env.host.library.size(), std::size_t{3});
    CHECK_EQ(r.env.host.library[0].args.size(), std::size_t{3});
}

OPENUSM_TEST(MissionNatives, resident_world_answers_district_queries) {
    LibraryCall call;
    std::vector<std::uint32_t> results(1, 0u);
    call.signature = "district_id(str)";
    call.strings = {std::string("QH")};
    CHECK_TRUE(resident_world_library_call(call, results));
    CHECK_EQ(flt(results[0]), 1.0f);
    call.signature = "is_district_loaded(num)";
    results[0] = 0;
    CHECK_TRUE(resident_world_library_call(call, results));
    CHECK_EQ(flt(results[0]), 1.0f);
    call.signature = "get_platform()";
    results[0] = 7;
    CHECK_TRUE(!resident_world_library_call(call, results));
    CHECK_EQ(results[0], 7u);
}

OPENUSM_TEST(MissionNatives, set_mission_text_pops_its_counted_arguments) {
    Code c;
    psh(c, 7.0f);   // text id
    psh(c, 5.0f);   // one parameter
    psh(c, 2.0f);   // count of cells below
    bsl(c, 0, 310);
    Ran r(c);
    CHECK_TRUE(r.done);
    CHECK_EQ(r.env.depth(r.t), 0u);
    CHECK_EQ(r.env.host.library.size(), std::size_t{1});
    CHECK_EQ(flt(r.env.host.library[0].args[0]), 7.0f);
    CHECK_EQ(flt(r.env.host.library[0].args[1]), 5.0f);
}

namespace {
struct Payload {
    std::vector<std::uint8_t> bytes;
};

std::optional<Payload> generic_payload(const std::string& pack_path, std::uint32_t name_hash,
                                       std::optional<std::uint32_t> type) {
    const auto pack = fs::read_file(pack_path);
    if (!pack) return std::nullopt;
    const auto directory = format::parse_pcpack_directory(pack->data(), pack->size());
    if (!directory) return std::nullopt;
    for (const auto& e : directory->generic_entries) {
        if (e.name_hash != name_hash || (type && e.key_type != *type)) continue;
        const auto view = format::pcpack_payload_view(pack->data(), pack->size(), e);
        if (!view) return std::nullopt;
        return Payload{std::vector<std::uint8_t>(view->data, view->data + view->size)};
    }
    return std::nullopt;
}

}  // namespace

OPENUSM_TEST(VenomFeed, budget_and_last_sample_survive_early_release) {
    combat::VenomFeed heal(40,100);
    CHECK_EQ(heal.finish(40),47.0f);
    const float hp = heal.advance(40,1.0f/30.0f);
    CHECK_TRUE(std::fabs(hp-40.7f) < 0.0001f);
    CHECK_TRUE(std::fabs(heal.finish(hp)-46.3f) < 0.0001f);
    combat::VenomFeed full(100,100);
    CHECK_EQ(full.advance(100,0.25f),100.0f);
    CHECK_EQ(full.finish(100),100.0f);
}

OPENUSM_TEST(MissionNativesCorpus, venom_feed_matches_move_script_frame_by_frame) {
    const char* dir = std::getenv("OPENUSM_CORPUS");
    if (!dir || !*dir) SKIP_AT("set OPENUSM_CORPUS for the playable Venom script");
    const std::string root = dir;
    const auto table = generic_payload(root+"/CITY_ARENA.PCPACK",retail_hash("all_slc_functions_mac"),std::nullopt);
    const auto data = generic_payload(root+"/VENOM.PCPACK",retail_hash("venom"),15u);
    CHECK_TRUE(table && data);
    const auto library = parse_library_table(table->bytes.data(),table->bytes.size());
    auto image = parse_program_image(data->bytes.data(),data->bytes.size());
    CHECK_OK(library,"script library");
    CHECK_OK(image,"Venom script");
    Vm vm;
    vm.set_library(*library);
    vm.host().resolve_signal = [](const std::string& s) { return retail_signal_hash(s); };
    vm.host().raise_event = [](Thread&,std::uint32_t,ArgType,Address) {};
    // Compare the actual setter arguments, independent of HUD rounding.
    float hp = 40;
    unsigned writes = 0;
    // @09D9..0A01 only selects controller vibration after the HP write.
    // Stub the numeric query and consume the two vibration arguments.
    vm.bind_native(0,281,[](NativeContext& n) { return n.pop_num() && n.push_num(0); });
    vm.bind_native(0,443,[](NativeContext& n) { return n.pop_num() && n.pop_num(); });
    vm.bind_native(7,88,[&](NativeContext& n) {
        const auto key = n.pop_string();
        CHECK_TRUE(key && (*key == "HIT_POINTS" || *key == "MAX_HIT_POINTS"));
        CHECK_TRUE(n.pop_u32().has_value());
        return n.push_num(*key == "HIT_POINTS" ? hp : 100.0f);
    });
    vm.bind_native(7,205,[&](NativeContext& n) {
        const auto value = n.pop_num();
        const auto key = n.pop_string();
        CHECK_TRUE(value && key && *key == "HIT_POINTS" && n.pop_u32().has_value());
        hp = *value;
        ++writes;
        return true;
    });
    const auto loaded = vm.load(std::move(*image));
    CHECK_OK(loaded,"Venom executable");
    auto* exe = *loaded;
    vm.link(*exe);
    const auto obj = std::find_if(exe->objects.begin(),exe->objects.end(),[](const auto& object) {
        return object->image->name == retail_hash("feed_loop");
    });
    CHECK_TRUE(obj != exe->objects.end());
    for (const auto frames : {0,1,8,12}) {
        hp = 40;
        auto* instance = vm.add_plain_instance(**obj,retail_hash("__auto_cmbt_move"));
        CHECK_TRUE(instance);
        const float dt = 1.0f/30.0f;
        const auto call = [&](const char* name) {
            const auto& slots = (*obj)->image->functions;
            const auto fn = std::find_if(slots.begin(),slots.end(),[&](std::size_t i) {
                return exe->image.script.functions[i].full_name == retail_hash(name);
            });
            CHECK_TRUE(fn != slots.end());
            auto* thread = vm.add_thread(*instance,{exe,*fn});
            NativeContext args(vm,*thread,NativeEntry::First);
            CHECK_TRUE(args.push_u32(instance->object_address));
            if (std::strcmp(name,"feed_loop(entity)") == 0) CHECK_TRUE(args.push_u32(1));
            if (std::strcmp(name,"frame_advance(num,num)") == 0)
                CHECK_TRUE(args.push_num(dt) && args.push_num(0));
            const bool done = vm.run_thread(*thread);
            CHECK_MSG(done && thread->fault.empty(),std::string(name)+" "+thread->fault);
            vm.delete_thread(*instance,*thread);
        };
        call("feed_loop(entity)");
        call("activate()");
        combat::VenomFeed heal(hp,100);
        float expected = hp;
        for (int i = 0; i < frames; ++i) {
            call("frame_advance(num,num)");
            expected = heal.advance(expected,dt);
            CHECK_EQ(hp,expected);
        }
        call("deactivate()");
        CHECK_EQ(hp,heal.finish(expected));
        vm.remove_instance(*instance);
    }
    CHECK_TRUE(writes >= 19);
}

OPENUSM_TEST(MissionNativesCorpus, campaign_scripts_run_with_mission_natives) {
    const char* root_env = std::getenv("OPENUSM_CORPUS");
    if (!root_env || !*root_env) SKIP_AT("set OPENUSM_CORPUS to run mission scripts with the mission natives");
    const std::string root = root_env;
    const auto table = generic_payload(root + "/CITY_ARENA.PCPACK", retail_hash("all_slc_functions_mac"), std::nullopt);
    CHECK_TRUE(table.has_value());
    const auto library = parse_library_table(table->bytes.data(), table->bytes.size());
    CHECK_OK(library, "all_slc_functions_mac");
    const auto gv = generic_payload(root + "/GAME.PCPACK", retail_hash("master"), 42u);
    const auto sv = generic_payload(root + "/GAME.PCPACK", retail_hash("master"), 43u);
    CHECK_TRUE(gv && sv);
    const auto game = parse_global_variable_block(gv->bytes.data(), gv->bytes.size());
    const auto shared = parse_global_variable_block(sv->bytes.data(), sv->bytes.size());
    CHECK_OK(game, "script_gv master");
    CHECK_OK(shared, "script_sv master");

    const std::vector<std::string> missions = {
        "S01_FATHERS_PRIDE", "S02_WORKOUT", "S03_RHINO_RAMPAGE_ENC", "S04_RHINO_BEATDOWN", "S05_SKY_CHASE",
        "S06_SKYSCRAPER_BATTLE", "S07_GG_VS_SPIDEY", "S08_CLASS_TRIP", "S10_SPIDEY_VS_SABLE", "S11_DEFEND_SABLE",
        "S13_FINAL_BATTLE", "V01_FEEDING_TIME", "V02_WOLVERINE", "V03_THROW_DOWN", "V07_ELECTRO_CHASE",
        "V08_ELECTRO_FINALE", "V09_GREAT_ESCAPE", "V10_BEETLE_BATTLE", "V12_VENVSCAR", "CREDITS"};
    constexpr int kFrames = 120;
    std::map<std::pair<std::uint16_t, std::uint16_t>, std::set<std::string>> next_needed;
    std::size_t total_faults = 0, total_host_calls = 0, missions_past_first = 0;
    for (const auto& mission : missions) {
        const auto payload = generic_payload(root + "/PK_" + mission + ".PCPACK", retail_hash(mission.c_str()), 15u);
        CHECK_MSG(payload.has_value(), mission);
        auto image = parse_program_image(payload->bytes.data(), payload->bytes.size());
        CHECK_OK(image, mission);
        RecordingHost host;
        // The fake host models no script_instance_info resources, so it
        // reports what retail 0x5ABCC0 reports when the resource is absent:
        // false. Answering true without creating the encounter's game-init
        // instances made 4 missions fault with "instance pointer does not
        // name a script_instance" (INFERENCE: the instances the resource
        // would have created are missing).
        host.encounter_ok = false;
        Vm vm;
        vm.set_library(*library);
        vm.set_global_variables(*game);
        vm.set_global_variables(*shared);
        bind_mission_natives(vm, host);
        const auto exe = vm.load(std::move(*image));
        CHECK_OK(exe, mission);
        for (int frame = 0; frame < kFrames; ++frame) vm.run_frame(1.0f / 30.0f);
        std::size_t threads = 0, blocked = 0, live = 0;
        std::map<std::string, std::size_t> reasons;
        for (const auto& object : (*exe)->objects)
            for (const auto& instance : object->instances)
                for (const auto& t : instance->threads) {
                    ++threads;
                    if (t->state == Thread::State::BlockedOnHost) {
                        ++blocked;
                        ++reasons[t->fault];
                    } else if (t->state == Thread::State::Runnable) {
                        ++live;
                    }
                }
        for (const auto& f : vm.faults())
            std::printf("    [natives] %s fault fn=0x%08X word=%zu: %s\n", mission.c_str(), f.function, f.word,
                        f.reason.c_str());
        total_faults += vm.faults().size();
        total_host_calls += host.calls.size();
        std::map<std::string, std::size_t> called;
        for (const auto& c : host.calls) ++called[c];
        std::printf("    [natives] %-24s threads=%zu live=%zu blocked=%zu faults=%zu host_calls=%zu", mission.c_str(),
                    threads, live, blocked, vm.faults().size(), host.calls.size());
        for (const auto& [name, n] : called) std::printf(" %s:%zu", name.c_str(), n);
        std::printf("\n");
        std::set<std::pair<std::uint16_t, std::uint16_t>> mine;
        for (const auto& u : vm.unbound_natives()) {
            next_needed[{u.library_class, u.slot}].insert(mission);
            mine.insert({u.library_class, u.slot});
        }
        std::printf("    [natives]   next unbound:");
        for (const auto& [cls, slot] : mine) std::printf(" %u:%u", cls, slot);
        for (const auto& [why, n] : reasons)
            if (why.rfind("unbound native", 0) != 0) std::printf(" [%s x%zu]", why.c_str(), n);
        std::printf("\n");
        if (!host.calls.empty()) ++missions_past_first;
    }
    CHECK_EQ(total_faults, std::size_t{0});
    CHECK_TRUE(total_host_calls > 0);
    std::vector<std::pair<std::size_t, std::pair<std::uint16_t, std::uint16_t>>> ranked;
    for (const auto& [key, set] : next_needed) ranked.emplace_back(set.size(), key);
    std::sort(ranked.begin(), ranked.end(), [](const auto& a, const auto& b) {
        return a.first != b.first ? a.first > b.first : a.second < b.second;
    });
    std::printf("    [natives] %zu of %zu missions reached the host; %zu distinct unbound natives next:\n",
                missions_past_first, missions.size(), ranked.size());
    for (const auto& [count, key] : ranked)
        std::printf("    [natives]   class %u slot %u : %zu missions\n", key.first, key.second, count);
}

// The same scripts with the MSN script_instance_info resources applied by
// initialize_encounter_object (CITY_ARENA type 16, the condition's first
// instance and its transform), the way the retail engine does.
OPENUSM_TEST(MissionNativesCorpus, campaign_scripts_reach_their_cut_scenes) {
    const char* root_env = std::getenv("OPENUSM_CORPUS");
    if (!root_env || !*root_env) SKIP_AT("set OPENUSM_CORPUS to run mission scripts with instance info");
    const std::string root = root_env;
    const auto table = generic_payload(root + "/CITY_ARENA.PCPACK", retail_hash("all_slc_functions_mac"), std::nullopt);
    const auto msn = generic_payload(root + "/CITY_ARENA.PCPACK", retail_hash("CITY_ARENA"), 27u);
    const auto gv = generic_payload(root + "/GAME.PCPACK", retail_hash("master"), 42u);
    const auto sv = generic_payload(root + "/GAME.PCPACK", retail_hash("master"), 43u);
    CHECK_TRUE(table && msn && gv && sv);
    const auto library = parse_library_table(table->bytes.data(), table->bytes.size());
    const auto missions_table = format::parse_pc_mission_table(msn->bytes.data(), msn->bytes.size());
    CHECK_OK(library, "all_slc_functions_mac");
    CHECK_OK(missions_table, "CITY_ARENA MSN");
    const auto game = parse_global_variable_block(gv->bytes.data(), gv->bytes.size());
    const auto shared = parse_global_variable_block(sv->bytes.data(), sv->bytes.size());
    std::size_t faults = 0, budget_faults = 0, reached = 0, with_info = 0;
    for (const auto& condition : missions_table->conditions) {
        if (condition.instances.empty() || condition.instances.front().script_data.empty()) continue;
        std::string name = condition.script;
        for (auto& ch : name) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
        const auto payload = generic_payload(root + "/PK_" + name + ".PCPACK", retail_hash(name.c_str()), 15u);
        if (!payload) continue;
        const auto& instance = condition.instances.front();
        const auto info = generic_payload(root + "/CITY_ARENA.PCPACK", retail_hash(instance.script_data), 16u);
        CHECK_MSG(info.has_value(), instance.script_data);
        auto image = parse_program_image(payload->bytes.data(), payload->bytes.size());
        CHECK_OK(image, name);
        RecordingHost host;
        host.resident_world = true;  // as the viewer answers engine natives
        host.msvc_rand = true;
        host.info = ScriptInstanceInfo{info->bytes, {}};
        if (instance.transform) host.info->mission_po = *instance.transform;
        Vm vm;
        vm.set_library(*library);
        vm.set_global_variables(*game);
        vm.set_global_variables(*shared);
        bind_mission_natives(vm, host);
        const auto loaded = vm.load(std::move(*image));
        CHECK_OK(loaded, name);
        for (int frame = 0; frame < 600; ++frame) vm.run_frame(1.0f / 30.0f);
        ++with_info;
        // A loop whose exit depends on a world query (col_check hits, a
        // timed effect) spins when the host answers zero: the VM's budget
        // guard names it (retail would hang). Those are host-answer limits,
        // counted and printed; every other fault fails the test.
        std::size_t budget = 0;
        for (const auto& f : vm.faults()) {
            if (f.reason.find("instruction budget exhausted") != std::string::npos) ++budget;
            std::printf("    [cutscenes]   %s fault fn=0x%08X word=%zu: %s\n", name.c_str(), f.function, f.word,
                        f.reason.c_str());
        }
        for (const auto& u : vm.unbound_natives())
            std::printf("    [cutscenes]   %s unbound %u:%u fn=0x%08X word=%zu\n", name.c_str(), u.library_class,
                        u.slot, u.function, u.word);
        budget_faults += budget;
        faults += vm.faults().size() - budget;
        std::vector<std::string> cuts;
        for (const auto& call : host.calls)
            if (call == "create_cut_scene" || call == "play_prerender") cuts.push_back(call);
        if (!cuts.empty()) ++reached;
        // N03: the missions that faulted or never reached a cut must now get
        // there without a fault. V01, V03 and S11 open with no cut in their
        // own script (their cuts are gated by VENOM_HAS_FED, igc2() and
        // venom_defeated(); the openings are the separate *_opening_igc
        // chapters), so they are checked for faults only.
        for (const char* must : {"S05_SKY_CHASE", "S06_SKYSCRAPER_BATTLE", "S13_FINAL_BATTLE", "V10_BEETLE_BATTLE"})
            if (name == must) CHECK_MSG(!cuts.empty(), name + " reached no cut scene");
        std::printf("    [cutscenes] %-24s faults=%zu cut/prerender calls=%zu unbound_next=%zu\n", name.c_str(),
                    vm.faults().size(), cuts.size(), vm.unbound_natives().size());
    }
    std::printf("    [cutscenes] %zu of %zu scripts with instance info reached a cut scene or prerender\n", reached,
                with_info);
    std::printf("    [cutscenes] host-answer loop guards (instruction budget): %zu\n", budget_faults);
    CHECK_EQ(faults, std::size_t{0});
    CHECK_EQ(budget_faults, std::size_t{0});
    CHECK_TRUE(reached > 0);
}

// ---------------------------------------------------------------------------
// N03: containers and distance3d are answered by mission_natives itself, so a
// host that zero-fills engine natives no longer spins the scripts that wait
// on a non-zero size (effects_common animate_trail, rain_system
// ground_splashing, S13 animate_fire_lights).
OPENUSM_TEST(MissionNatives, distance3d_is_computed) {
    Code c;  // 0x672010
    for (float v : {1.0f, 2.0f, 3.0f, 4.0f, 6.0f, 3.0f}) psh(c, v);
    bsl(c, 0, 113);
    Ran r(c);
    CHECK_TRUE(r.done);
    CHECK_EQ(r.env.depth(r.t), 4u);
    CHECK_EQ(flt(r.env.cell(r.t, 1)), 5.0f);
    CHECK_TRUE(r.env.host.library.empty());
}

OPENUSM_TEST(MissionNatives, cross_product_preserves_operand_order_and_stack) {
    Code c;
    psh(c, 12.0f);
    for (float value : {1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f}) psh(c, value);
    bsl(c, 0, 84);
    Ran r(c);
    CHECK_TRUE(r.done);
    CHECK_EQ(r.env.depth(r.t), 16u);
    CHECK_EQ(flt(r.env.cell(r.t, 4)), 12.0f);
    CHECK_EQ(flt(r.env.cell(r.t, 3)), -3.0f);
    CHECK_EQ(flt(r.env.cell(r.t, 2)), 6.0f);
    CHECK_EQ(flt(r.env.cell(r.t, 1)), -3.0f);
    CHECK_TRUE(r.env.host.library.empty());
}

OPENUSM_TEST(MissionNatives, vector_normalization_preserves_the_stack_shape) {
    Code c;
    for (float value : {3.0f, 0.0f, 4.0f}) psh(c, value);
    bsl(c, 0, 268);
    for (int component = 0; component < 3; ++component) psh(c, 0.0f);
    bsl(c, 0, 268);
    Ran r(c);
    CHECK_TRUE(r.done);
    CHECK_EQ(r.env.depth(r.t), 24u);
    CHECK_EQ(flt(r.env.cell(r.t, 6)), 0.6f);
    CHECK_EQ(flt(r.env.cell(r.t, 5)), 0.0f);
    CHECK_EQ(flt(r.env.cell(r.t, 4)), 0.8f);
    CHECK_EQ(flt(r.env.cell(r.t, 3)), 0.0f);
    CHECK_EQ(flt(r.env.cell(r.t, 2)), 0.0f);
    CHECK_EQ(flt(r.env.cell(r.t, 1)), 0.0f);
}

OPENUSM_TEST(MissionNatives, sine_uses_radians) {
    Code code;
    psh(code, -1.5707963268f);
    bsl(code, 0, 342);
    Ran result(code);
    CHECK_TRUE(result.done);
    CHECK_EQ(result.env.depth(result.t), 4u);
    CHECK_EQ(flt(result.env.cell(result.t, 1)), -1.0f);
    CHECK_TRUE(result.env.host.library.empty());
}

OPENUSM_TEST(MissionNatives, collision_queries_keep_the_host_call_contract) {
    Code c;
    for (float value : {1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 3.0f}) psh(c, value);
    bsl(c, 0, 46);
    bsl(c, 0, 177);
    bsl(c, 0, 178);
    Ran r(c);
    CHECK_TRUE(r.done);
    CHECK_EQ(r.env.depth(r.t), 28u);
    CHECK_EQ(r.env.host.library.size(), 3u);
    CHECK_EQ(r.env.host.library[0].args.size(), 7u);
    CHECK_EQ(flt(r.env.host.library[0].args[0]), 1.0f);
    CHECK_EQ(flt(r.env.host.library[0].args[3]), 4.0f);
    CHECK_EQ(flt(r.env.host.library[0].args[6]), 3.0f);
    CHECK_EQ(r.env.host.library[1].slot, 177u);
    CHECK_EQ(r.env.host.library[2].slot, 178u);
}

OPENUSM_TEST(MissionNatives, entity_list_holds_its_entities) {
    constexpr std::uint32_t list = 0x00300010;  // RecordingHost's first list
    Code c;
    bsl(c, 0, native_slot::kCreateEntityList);    // [list]
    psh_bits(c, list); psh_bits(c, 0x00020010); bsl(c, 10, 0);  // add(entity)
    psh_bits(c, list); psh_bits(c, 0x00020011); bsl(c, 10, 0);
    psh_bits(c, list); psh_bits(c, 0); bsl(c, 10, 0);           // a null handle is not added
    psh_bits(c, list); bsl(c, 10, 7);                           // size() -> 2.0
    psh_bits(c, list); psh(c, 1.9f); bsl(c, 10, 3);             // get_index(1.9) -> [1]
    psh_bits(c, list); psh(c, 2.0f); bsl(c, 10, 3);             // count == num -> 0
    psh_bits(c, list); psh(c, -0.5f); bsl(c, 10, 3);            // num < 0 -> 0
    psh_bits(c, 0x0BADBEEF); bsl(c, 10, 7);                     // an unknown list -> 0.0
    Ran r(c);
    CHECK_TRUE(r.done);
    CHECK_EQ(r.env.depth(r.t), 24u);
    CHECK_EQ(r.env.cell(r.t, 6), list);
    CHECK_EQ(flt(r.env.cell(r.t, 5)), 2.0f);
    CHECK_EQ(r.env.cell(r.t, 4), 0x00020011u);
    CHECK_EQ(r.env.cell(r.t, 3), 0u);
    CHECK_EQ(r.env.cell(r.t, 2), 0u);
    CHECK_EQ(flt(r.env.cell(r.t, 1)), 0.0f);
}

OPENUSM_TEST(MissionNatives, vector3d_list_holds_its_vectors) {
    Code c;
    bsl(c, 0, 83);  // create_vector3d_list() -> handle 1
    psh_bits(c, 1); psh(c, 1.0f); psh(c, 2.0f); psh(c, 3.0f); bsl(c, 38, 0);
    psh_bits(c, 1); psh(c, 4.0f); psh(c, 5.0f); psh(c, 6.0f); bsl(c, 38, 0);
    psh_bits(c, 1); bsl(c, 38, 8);               // size() -> 2.0
    psh_bits(c, 1); psh(c, 1.0f); bsl(c, 38, 4);  // get_index(1) -> (4, 5, 6)
    Ran r(c);
    CHECK_TRUE(r.done);
    CHECK_EQ(r.env.depth(r.t), 20u);
    CHECK_EQ(r.env.cell(r.t, 5), 1u);
    CHECK_EQ(flt(r.env.cell(r.t, 4)), 2.0f);
    CHECK_EQ(flt(r.env.cell(r.t, 3)), 4.0f);
    CHECK_EQ(flt(r.env.cell(r.t, 2)), 5.0f);
    CHECK_EQ(flt(r.env.cell(r.t, 1)), 6.0f);
}

OPENUSM_TEST(MissionNatives, polytube_control_points) {
    constexpr std::uint32_t tube = 0x00020010;  // RecordingHost's first entity
    Code c;
    bsl(c, 0, 67);  // create_polytube() -> the host's entity
    psh_bits(c, tube); psh(c, 16.0f); bsl(c, 23, 19);                                    // reserve: count 0
    psh_bits(c, tube); bsl(c, 23, 10);                                                    // 0.0
    psh_bits(c, tube); psh(c, 1.0f); psh(c, 2.0f); psh(c, 3.0f); bsl(c, 23, 0);           // add
    psh_bits(c, tube); psh(c, 4.0f); psh(c, 5.0f); psh(c, 6.0f); bsl(c, 23, 0);
    psh_bits(c, tube); psh(c, 1.0f); psh(c, 7.0f); psh(c, 8.0f); psh(c, 9.0f); bsl(c, 23, 24);  // set [1]
    psh_bits(c, tube); psh(c, 5.0f); psh(c, 1.0f); psh(c, 1.0f); psh(c, 1.0f); bsl(c, 23, 24);  // out of range
    psh_bits(c, tube); bsl(c, 23, 10);                                                    // 2.0
    psh_bits(c, tube); psh(c, 1.0f); bsl(c, 23, 6);                                       // (7, 8, 9)
    psh_bits(c, 0x0BADBEEF); bsl(c, 23, 10);                                              // unresolved: 0.0
    psh_bits(c, tube); psh(c, 16.0f); bsl(c, 23, 19);                                    // reserve again
    psh_bits(c, tube); bsl(c, 23, 10);                                                    // 0.0
    Ran r(c);
    CHECK_TRUE(r.done);
    CHECK_EQ(r.env.depth(r.t), 32u);
    CHECK_EQ(r.env.cell(r.t, 8), tube);
    CHECK_EQ(flt(r.env.cell(r.t, 7)), 0.0f);
    CHECK_EQ(flt(r.env.cell(r.t, 6)), 2.0f);
    CHECK_EQ(flt(r.env.cell(r.t, 5)), 7.0f);
    CHECK_EQ(flt(r.env.cell(r.t, 4)), 8.0f);
    CHECK_EQ(flt(r.env.cell(r.t, 3)), 9.0f);
    CHECK_EQ(flt(r.env.cell(r.t, 2)), 0.0f);
    CHECK_EQ(flt(r.env.cell(r.t, 1)), 0.0f);
    CHECK_EQ(r.env.host.strings.front(), std::string("polytube"));
}

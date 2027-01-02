// Tests for the script-driven mission world (engine/world/mission_world).
//
// Synthetic tests pin the retail event-callback rules (once callbacks are
// removed when they fire, persistent ones are skipped while their thread
// runs, parameters are copied onto the new thread's stack), point triggers,
// the dialog box result and MISSION_END. The corpus test plays the whole
// s02_workout script with nothing but the script driving the mission: a
// scripted player walks to each beam the script shows, steps into each
// trigger it creates, damages the boss it registers and subdues the enemies
// it spawns, and the run must reach the script's own MISSION_END.

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "core/chuck_vm.h"
#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/pc_mission_table.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "test_harness.h"
#include "world/mission_natives.h"
#include "world/mission_world.h"

namespace {

using namespace openusm;
using namespace openusm::chuck;
using namespace openusm::world;
using Code = std::vector<std::uint16_t>;

constexpr std::uint8_t NUL = 0, NUM = 1, SFR = 9, LFR = 10, PSIG = 16;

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
void ins2(Code& c, std::uint8_t opcode, std::uint8_t type, std::uint16_t w0, std::uint16_t w1) {
    c.push_back(opw(opcode, type));
    c.push_back(w0);
    c.push_back(w1);
}
void psh_bits(Code& c, std::uint32_t b) {
    ins2(c, 29, NUM, static_cast<std::uint16_t>(b >> 16), static_cast<std::uint16_t>(b & 0xFFFF));
}
void ret(Code& c) { c.push_back(opw(30, NUL)); }

struct Fn {
    Code code;
    std::uint32_t argument_bytes = 0;
    std::uint32_t full_name = 0;
};

// One object; function 0 registers the callback, function 1 is the callback:
// wait_frame (0:453) then RET, so its thread lives for exactly one frame.
ProgramImage build(const std::vector<Fn>& functions, std::vector<std::string> strings) {
    ProgramImage img;
    img.name = "MISSION_WORLD_TEST";
    img.flags = 2;
    img.script.name = img.name;
    img.script.strings = std::move(strings);
    ObjectImage oi;
    oi.name = 0x100;
    oi.data_blocksize = 16;
    oi.static_data.assign(16, 0);
    for (std::size_t i = 0; i < functions.size(); ++i) {
        format::PcScriptFunction pf;
        pf.owner = oi.name;
        pf.full_name = functions[i].full_name ? functions[i].full_name : 0x1000u + static_cast<std::uint32_t>(i);
        pf.name = 0x2000u + static_cast<std::uint32_t>(i);
        pf.flags = 4 | 1;  // static: no `this` among the argument bytes
        pf.argument_bytes = functions[i].argument_bytes;
        pf.first_word = img.script.code.size();
        pf.word_count = functions[i].code.size();
        img.script.code.insert(img.script.code.end(), functions[i].code.begin(), functions[i].code.end());
        img.script.functions.push_back(pf);
        oi.functions.push_back(i);
    }
    img.script.objects.push_back(oi.name);
    img.script.functions_by_object_name.push_back({0, functions.size()});
    img.objects.push_back(oi);
    img.by_name.push_back(0);
    return img;
}

// Registers `opcode` (44 ESB persistent / 46 SCO once, both static) on
// signal `signal` from entity `source`, with one num parameter `value`.
struct EventEnv {
    MissionWorld world;
    Vm vm;
    Executable* exe = nullptr;
    Instance* inst = nullptr;
    EventEnv(std::uint8_t opcode, EntityHandle source, float value, std::uint32_t callback_name = 0) {
        Code reg;
        psh_bits(reg, source);
        ins2(reg, 29, PSIG, 0, 0);  // pop the source, push the signal of string 0
        psh_bits(reg, bits(value));
        ins2(reg, opcode, SFR, 0, 1);
        ret(reg);
        Code callback;
        ins2(callback, 4, LFR, native_slot::kGlobal, native_slot::kWaitFrame);
        ret(callback);
        exe = *vm.load(build({Fn{reg}, Fn{callback, 4, callback_name}}, {"trigger::ENTER"}));
        inst = vm.add_game_init_instance(*exe->objects[0], 7, 0);
        bind_mission_natives(vm, world);
        bind_mission_world_natives(vm, world);
        world.attach(vm);
        auto* t = vm.add_thread(*inst, FunctionRef{exe, 0});
        vm.run_thread(*t);
    }
    std::vector<Thread*> callback_threads() {
        std::vector<Thread*> out;
        for (auto& t : inst->threads)
            if (t->function.index == 1) out.push_back(t.get());
        return out;
    }
};

LibraryCall call(std::uint16_t cls, const char* signature, std::vector<std::uint32_t> args,
                 std::vector<std::optional<std::string>> strings = {}, bool recall = false) {
    LibraryCall c;
    c.library_class = cls;
    c.signature = signature;
    c.args = std::move(args);
    c.strings = std::move(strings);
    c.strings.resize(c.args.size());
    c.recall = recall;
    return c;
}

}  // namespace

OPENUSM_TEST(MissionWorld, once_callback_fires_once_with_its_parameters) {
    EventEnv env(46, MissionWorld::kHero, 5.0f);
    CHECK_EQ(env.world.callbacks().size(), std::size_t{1});
    CHECK_TRUE(env.world.callbacks().front().once);
    CHECK_EQ(env.world.callbacks().front().source, MissionWorld::kHero);
    CHECK_EQ(env.world.callbacks().front().signal, retail_signal_hash("ENTER"));
    // Another source does not fire it.
    env.world.raise("trigger::ENTER", 0x999);
    CHECK_TRUE(env.callback_threads().empty());
    env.world.raise("trigger::ENTER", MissionWorld::kHero);
    const auto threads = env.callback_threads();
    CHECK_EQ(threads.size(), std::size_t{1});
    // 0x5AAD00: the parameter bytes are copied to the new stack, sp after them.
    std::uint32_t cell = 0;
    env.vm.memory().read_u32(threads.front()->stack_base, cell);
    CHECK_EQ(flt(cell), 5.0f);
    CHECK_EQ(threads.front()->sp - threads.front()->stack_base, 4u);
    // 0x4D40C3: a once callback is removed when it fires.
    CHECK_TRUE(env.world.callbacks().empty());
    env.world.raise("trigger::ENTER", MissionWorld::kHero);
    CHECK_EQ(env.callback_threads().size(), std::size_t{1});
}

OPENUSM_TEST(MissionWorld, animation_signal_hash_reaches_the_script_callback) {
    EventEnv env(46, MissionWorld::kHero, 5.0f);
    const auto signal = openusm::retail_hash("ENTER");
    env.world.raise_signal(signal, 0x999);
    CHECK_TRUE(env.callback_threads().empty());
    env.world.raise_signal(signal, MissionWorld::kHero);
    CHECK_EQ(env.callback_threads().size(), std::size_t{1});
    CHECK_TRUE(env.world.callbacks().empty());
}

OPENUSM_TEST(MissionWorld, persistent_callback_is_skipped_while_its_thread_runs) {
    EventEnv env(44, MissionWorld::kHero, 2.0f);
    CHECK_FALSE(env.world.callbacks().front().once);
    env.world.raise("trigger::ENTER", MissionWorld::kHero);
    env.world.raise("trigger::ENTER", MissionWorld::kHero);
    CHECK_EQ(env.callback_threads().size(), std::size_t{1});  // 0x4C0390: busy (+0xC)
    env.vm.run_frame(1.0f / 30.0f);                            // wait_frame yields
    env.vm.run_frame(1.0f / 30.0f);                            // recall, RET: thread ends
    CHECK_TRUE(env.callback_threads().empty());
    CHECK_EQ(env.world.callbacks().size(), std::size_t{1});
    env.world.raise("trigger::ENTER", MissionWorld::kHero);
    CHECK_EQ(env.callback_threads().size(), std::size_t{1});
}

OPENUSM_TEST(MissionWorld, clear_callback_matches_the_function_full_name) {
    const auto name = script_string_hash(std::string("cb(num)"));
    EventEnv env(44, MissionWorld::kHero, 1.0f, name);
    std::vector<std::uint32_t> out;
    env.world.library_call({}, call(25, "clear_callback(str)", {MissionWorld::kHero, 0}, {std::nullopt, "other()"}), out);
    CHECK_EQ(env.world.callbacks().size(), std::size_t{1});
    env.world.library_call({}, call(25, "clear_callback(str)", {MissionWorld::kHero, 0}, {std::nullopt, "cb(num)"}), out);
    CHECK_TRUE(env.world.callbacks().empty());
    EventEnv env2(46, MissionWorld::kHero, 1.0f);
    env2.world.library_call({}, call(25, "clear_callbacks()", {0x999}), out);
    CHECK_EQ(env2.world.callbacks().size(), std::size_t{1});
    env2.world.library_call({}, call(25, "clear_callbacks()", {MissionWorld::kHero}), out);
    CHECK_TRUE(env2.world.callbacks().empty());
}

// S04: leave_crane() clears the controller's callbacks while the script still
// waits on `sig"RHINO_GETTING_STUCK"`, which has no source.
OPENUSM_TEST(MissionWorld, clearing_the_controller_keeps_the_global_callbacks) {
    std::vector<std::uint32_t> out;
    EventEnv env(46, 0, 1.0f);
    const auto pad = env.world.script_controller(1);
    CHECK_TRUE(pad != 0 && pad != env.world.script_controller(2));
    env.world.library_call({}, call(25, "clear_callbacks()", {pad}), out);
    CHECK_EQ(env.world.callbacks().size(), std::size_t{1});
    EventEnv held(46, pad, 1.0f);
    held.world.library_call({}, call(25, "clear_callbacks()", {pad}), out);
    CHECK_TRUE(held.world.callbacks().empty());
}

OPENUSM_TEST(MissionWorld, point_trigger_enter_and_leave) {
    MissionWorld world;
    std::vector<std::uint32_t> out(1);
    world.library_call({}, call(0, "create_trigger(vector3d,num)", {bits(10), bits(0), bits(0), bits(3)}), out);
    const EntityHandle trigger = out[0];
    CHECK_TRUE(world.entity(trigger) != nullptr);
    world.set_hero_position({0, 0, 0});
    world.step(0.1f);
    CHECK_TRUE(world.raised().empty());
    world.set_hero_position({9, 0, 0});
    world.step(0.1f);
    CHECK_EQ(world.raised().size(), std::size_t{1});
    CHECK_EQ(world.raised().back().first, retail_signal_hash("ENTER"));
    CHECK_EQ(world.raised().back().second, trigger);
    world.step(0.1f);
    CHECK_EQ(world.raised().size(), std::size_t{1});
    world.set_hero_position({20, 0, 0});
    world.step(0.1f);
    CHECK_EQ(world.raised().back().first, retail_signal_hash("LEAVE"));
    // A trigger created on an entity follows it.
    std::vector<std::uint32_t> made(1);
    world.library_call({}, call(0, "create_trigger(entity,num)", {MissionWorld::kHero, bits(2)}), made);
    world.step(0.1f);
    CHECK_EQ(world.raised().back().first, retail_signal_hash("ENTER"));
    CHECK_EQ(world.raised().back().second, made[0]);
}

// S04: a point three metres ahead of Rhino's root, in a zone that starts a
// little over the street he stands on.
OPENUSM_TEST(MissionWorld, zones_and_children_use_the_root_of_a_fighter) {
    MissionWorld world;
    std::vector<std::uint32_t> out(1);
    const auto make = [&](const char* type) {
        return world.create_entity({}, type, "");
    };
    const auto rhino = make("characters\\rhino\\rhino"), ahead = make("items\\entities\\nullo");
    world.library_call({}, call(7, "set_parent(entity)", {ahead, rhino}), out);
    world.entity(rhino)->position = {0, 0, 0};
    world.entity(rhino)->facing = {0, 0, 1};
    world.entity_set_rel_position({}, ahead, {0, 0, 3});
    world.library_call({}, call(0, "create_trigger(vector3d,num)", {bits(0), bits(1), bits(3), bits(0.5f)}), out);
    const EntityHandle zone = out[0];
    world.step(0.1f);
    const auto inside = [&](EntityHandle who) {
        world.library_call({}, call(34, "contains(entity)", {zone, who}), out);
        return flt(out[0]);
    };
    CHECK_EQ(inside(ahead), 0.0f);
    world.entity(rhino)->root_height = 1.0f;
    world.step(0.1f);
    CHECK_EQ(world.entity(ahead)->position.y, 1.0f);
    CHECK_EQ(inside(ahead), 1.0f);
    world.entity(rhino)->position = {0, 0, 3};
    CHECK_EQ(inside(rhino), 1.0f);
}

// 0x56BFA0: a pack takes the entities it brought with it.
OPENUSM_TEST(MissionWorld, a_popped_pack_takes_its_entities) {
    MissionWorld world;
    const auto call = [](const char* signature, std::vector<std::optional<std::string>> strings) {
        LibraryCall c;
        c.library_class = 0;
        c.signature = signature;
        c.args.resize(strings.size());
        c.strings = std::move(strings);
        return c;
    };
    std::vector<std::uint32_t> out(1);
    world.library_call({}, call("push_pack(str)", {std::string("S10_P6")}), out);
    const auto van = world.create_entity({}, "vehicles\\entities\\vcl_tam_suv", ""), taxi = world.create_entity({}, "vehicles\\entities\\vcl_checkercab", "");
    world.entity(van)->from_pack = "s10_p6";
    world.library_call({}, call("pop_pack(str)", {std::string("s10_p6")}), out);
    CHECK_TRUE(world.entity(van) == nullptr);
    CHECK_TRUE(world.entity(taxi) != nullptr);
}

// 0x53C470: with set_use_any_char a trigger tells of the first one in and the
// last one out; with set_multiple_entrance (S04, S06, V07), of each.
OPENUSM_TEST(MissionWorld, triggers_for_anybody_tell_once_or_of_each) {
    for (const bool each : {false, true}) {
        MissionWorld world;
        std::vector<std::uint32_t> out(1);
        world.set_hero_position({50, 0, 0});
        const auto one = world.create_entity({}, "characters\\thug\\one", ""), two = world.create_entity({}, "characters\\thug\\two", "");
        world.entity(one)->position = world.entity(two)->position = {20, 0, 0};
        world.library_call({}, call(0, "create_trigger(vector3d,num)", {bits(0), bits(0), bits(0), bits(3)}), out);
        const EntityHandle zone = out[0];
        world.library_call({}, call(34, "set_use_any_char(num)", {zone, bits(1)}), out);
        if (each) world.library_call({}, call(34, "set_multiple_entrance(num)", {zone, bits(1)}), out);
        const auto told = [&](const char* name) {
            std::size_t n = 0;
            for (const auto& r : world.raised()) n += r.first == retail_signal_hash(name) && r.second == zone ? 1u : 0u;
            return n;
        };
        const auto steps = [&] { for (int i = 0; i < 4; ++i) world.step(0.1f); };
        world.entity(one)->position = {0, 0, 0};
        steps();
        CHECK_EQ(told("ENTER"), std::size_t{1});
        world.entity(two)->position = {1, 0, 0};
        steps();
        CHECK_EQ(told("ENTER"), each ? std::size_t{2} : std::size_t{1});
        world.library_call({}, call(34, "get_triggered_ent()", {zone}), out);
        CHECK_EQ(out[0], each ? two : one);
        world.entity(one)->position = {20, 0, 0};
        steps();
        CHECK_EQ(told("LEAVE"), each ? std::size_t{1} : std::size_t{0});
        world.set_ifc(two, "HIT_POINTS", 0);  // the dead do not count
        steps();
        CHECK_EQ(told("LEAVE"), each ? std::size_t{2} : std::size_t{1});
    }
}

// The damage interface never keeps more than MAX_HIT_POINTS (0x4CE994,
// 0x48D280).
OPENUSM_TEST(MissionWorld, hit_points_never_pass_their_maximum) {
    MissionWorld world;
    const auto hp = [&] { return world.entity(MissionWorld::kHero)->ifc.at(script_string_hash(std::string("HIT_POINTS"))); };
    world.set_hero_hit_points(80, 100);
    world.set_ifc(MissionWorld::kHero, "HIT_POINTS", 180);
    CHECK_TRUE(hp() == 100);
    world.set_ifc(MissionWorld::kHero, "MAX_HIT_POINTS", 133);  // handle_health_increase
    CHECK_TRUE(hp() == 100);
    world.set_ifc(MissionWorld::kHero, "HIT_POINTS", 133);
    CHECK_TRUE(hp() == 133);
    world.set_ifc(MissionWorld::kHero, "MAX_HIT_POINTS", 50);
    CHECK_TRUE(hp() == 50);
    std::vector<std::uint32_t> out(1);
    world.library_call({}, call(0, "turn_on_hero_health(num,entity)", {bits(2.0f), MissionWorld::kHero}), out);
    CHECK_TRUE(world.take_hero_health_type() == std::optional<int>(2));
    CHECK_FALSE(world.take_hero_health_type().has_value());
}

OPENUSM_TEST(MissionWorld, boss_health_panel_follows_the_script) {
    MissionWorld world;
    std::vector<std::uint32_t> out(1);
    const auto suited = world.create_entity({}, "electro_suit", "ELECTRO_SUIT");
    const auto powered = world.create_entity({}, "electro_nosuit", "ELECTRO_UNSUITED");
    const auto show = [&](float icon, EntityHandle boss) {
        world.library_call({}, call(0, "turn_on_boss_health(num,entity)", {bits(icon), boss}), out);
    };
    CHECK_EQ(world.boss_health_icon(), -1);
    show(10, suited);
    CHECK_EQ(world.boss_health_entity(), suited);
    CHECK_EQ(world.boss_health_icon(), 10);
    show(9, powered);
    world.destroy_entity({}, suited);
    CHECK_EQ(world.boss_health_entity(), powered);
    CHECK_EQ(world.boss_health_icon(), 9);
    world.library_call({}, call(0, "turn_off_boss_health()", {}), out);
    CHECK_EQ(world.boss_health_entity(), EntityHandle{0});
    CHECK_EQ(world.boss_health_icon(), -1);
    show(9, powered);
    world.destroy_entity({}, powered);
    CHECK_EQ(world.boss_health_entity(), EntityHandle{0});
    CHECK_EQ(world.boss_health_icon(), -1);
}

// turn_on_third_party_health 0x680090: S11 shows Sable's bar, V08 Spider-Man's.
OPENUSM_TEST(MissionWorld, third_party_health_bar) {
    MissionWorld world;
    std::vector<std::uint32_t> out(1);
    const auto sable = world.create_entity({}, "characters\\sable\\sable", "sable");
    const auto show = [&](float icon, EntityHandle who) {
        world.library_call({}, call(0, "turn_on_third_party_health(num,entity)", {bits(icon), who}), out);
    };
    CHECK_EQ(world.third_party_entity(), EntityHandle{0});
    show(1, sable);
    CHECK_EQ(world.third_party_entity(), sable);
    CHECK_EQ(std::string(MissionWorld::kThirdPartyPanels[static_cast<std::size_t>(world.third_party_icon())]), std::string("HG_TP_SABLE"));
    CHECK_EQ(world.boss_health_entity(), EntityHandle{0});
    show(5, MissionWorld::kHero);  // no such panel: the bar stays as it was
    CHECK_EQ(world.third_party_entity(), sable);
    world.turn_off_third_party();
    CHECK_EQ(world.third_party_entity(), EntityHandle{0});
    show(1, sable);
    world.destroy_entity({}, sable);
    CHECK_EQ(world.third_party_entity(), EntityHandle{0});
}

// entity::set_velocity(vector3d) 0x665E60: along the entity's own axes. S08's
// headache stops the hero with a zero.
OPENUSM_TEST(MissionWorld, set_velocity_reaches_the_hero_once) {
    MissionWorld world;
    std::vector<std::uint32_t> out(1);
    world.entity(MissionWorld::kHero)->facing = {1, 0, 0};
    const auto push = [&](float x, float y, float z) {
        world.library_call({}, call(7, "set_velocity(vector3d)", {MissionWorld::kHero, bits(x), bits(y), bits(z)}), out);
    };
    CHECK_TRUE(!world.take_hero_velocity());
    push(0, 2, 5);
    const auto speed = world.take_hero_velocity();
    CHECK_TRUE(speed && std::fabs(speed->x - 5) < 1e-4f && std::fabs(speed->y - 2) < 1e-4f && std::fabs(speed->z) < 1e-4f);
    CHECK_TRUE(!world.take_hero_velocity());
    push(0, 0, 0);
    const auto still = world.take_hero_velocity();
    CHECK_TRUE(still && still->x == 0 && still->y == 0 && still->z == 0);
}

// wait_rotate 0x683380 with the matrix of 0x5BD4D0: S02's backpack on a bone,
// S10's car on its roof, and what is turned before it is attached (V08).
OPENUSM_TEST(MissionWorld, wait_rotate_turns_about_the_entitys_own_axes) {
    MissionWorld world;
    std::vector<std::uint32_t> out(1);
    const auto make = [&](const char* type) { return world.create_entity({}, type, ""); };
    const auto turn = [&](EntityHandle who, float x, float y, float z, float by) {
        CHECK_TRUE(world.library_call({}, call(7, "wait_rotate(vector3d,num,num)", {who, bits(x), bits(y), bits(z), bits(by), bits(0)}), out));
    };
    const auto near = [](const ScriptVector3& v, float x, float y, float z) {
        return std::abs(v.x - x) < 1e-3f && std::abs(v.y - y) < 1e-3f && std::abs(v.z - z) < 1e-3f;
    };
    constexpr float kQuarter = 1.5707963f;
    const auto car = make("vehicles\\entities\\vcl_modcar");
    world.entity(car)->position = {5, 1, 7};
    turn(car, 0, 0, 1, 2 * kQuarter);
    CHECK_TRUE(world.entity(car)->up && near(*world.entity(car)->up, 0, -1, 0));
    CHECK_TRUE(near(world.entity(car)->facing, 0, 0, 1) && near(world.entity(car)->position, 5, 1, 7));
    turn(car, 0, 0, 1, 2 * kQuarter);
    CHECK_TRUE(!world.entity(car)->up);
    turn(car, 0, 1, 0, kQuarter);  // row 2 of 0x5BD4D0: (-sin, 0, cos)
    CHECK_TRUE(near(world.entity(car)->facing, -1, 0, 0));

    // A bone that lies on its back: side +x, up +z, ahead -y.
    const auto hero = MissionWorld::kHero;
    world.set_bone_place([](EntityHandle, const std::string&) {
        return std::optional(MissionWorld::Bone{{1, 2, 3}, std::array<ScriptVector3, 3>{{{1, 0, 0}, {0, 0, 1}, {0, -1, 0}}}});
    });
    world.library_call({}, call(7, "get_member(str)", {hero, 0}, {std::nullopt, "Bip01 Spine2"}), out);
    const auto spine = out[0];
    const auto pack = make("items\\entities\\backpack");
    world.library_call({}, call(7, "set_parent(entity)", {pack, spine}), out);
    turn(pack, 0, 0, 1, -kQuarter);
    world.entity_set_rel_position({}, pack, {-0.05f, 0, 0.075f});
    CHECK_TRUE(near(world.entity(pack)->position, 0.95f, 2 - 0.075f, 3));
    CHECK_TRUE(near(world.entity(pack)->facing, 0, -1, 0));
    CHECK_TRUE(world.entity(pack)->up && near(*world.entity(pack)->up, -1, 0, 0));
    // Turned first and attached afterwards: the same.
    const auto cloud = make("effects\\entities\\fx_electro_cloud_o");
    turn(cloud, 0, 0, 1, -kQuarter);
    world.library_call({}, call(7, "set_parent(entity)", {cloud, spine}), out);
    CHECK_TRUE(world.entity(cloud)->up && near(*world.entity(cloud)->up, -1, 0, 0));
}

OPENUSM_TEST(MissionWorld, dialog_box_answers_2_when_closed) {
    MissionWorld world;
    std::vector<std::uint32_t> out(1);
    const auto first = call(0, "bring_up_dialog_box_title(num,num,num,...)", {bits(53), bits(1), bits(52), bits(3)});
    CHECK_FALSE(world.library_call({}, first, out));
    CHECK_TRUE(world.dialog().has_value());
    auto again = first;
    again.recall = true;
    CHECK_FALSE(world.library_call({}, again, out));
    world.close_dialog();
    CHECK_TRUE(world.library_call({}, again, out));
    CHECK_EQ(flt(out[0]), 2.0f);  // 0x60DC20: a box without a choice
    CHECK_FALSE(world.dialog().has_value());
}

// 0x673418: a box brought up over another one leaves two scripts waiting, and
// both go on with the answer (sh01's help box over the reward of the last event).
OPENUSM_TEST(MissionWorld, a_box_over_another_lets_both_scripts_go_on) {
    MissionWorld world;
    std::vector<std::uint32_t> out(1);
    auto reward = call(0, "bring_up_dialog_box_title(num,num,num,...)", {bits(23), bits(1), bits(175), bits(3)});
    auto help = call(0, "bring_up_dialog_box_title(num,num,num,...)", {bits(131), bits(1), bits(130), bits(3)});
    CHECK_FALSE(world.library_call({}, reward, out));
    CHECK_FALSE(world.library_call({}, help, out));
    reward.recall = help.recall = true;
    CHECK_FALSE(world.library_call({}, reward, out));
    CHECK_FALSE(world.library_call({}, help, out));
    world.close_dialog(0);
    CHECK_TRUE(world.library_call({}, reward, out));
    CHECK_EQ(flt(out[0]), 0.0f);
    out[0] = bits(7);
    CHECK_TRUE(world.library_call({}, help, out));
    CHECK_EQ(flt(out[0]), 0.0f);
}

OPENUSM_TEST(MissionWorld, a_pack_in_a_district_slot_is_a_pushed_pack) {
    MissionWorld world;
    std::vector<std::uint32_t> out(1);
    world.library_call({}, call(0, "push_pack_into_district_slot(str)", {1}, {"S10_P2"}), out);
    CHECK_EQ(world.pushed_packs().count("s10_p2"), std::size_t{1});
    world.library_call({}, call(0, "is_pack_pushed(str)", {1}, {"s10_p2"}), out);
    CHECK_EQ(out[0], bits(1));
}

// A moving pad in GF points due -Z, not towards the same
// absolute point measured from the city origin. The camera is not involved.
OPENUSM_TEST(MissionWorld, moving_race_pad_faces_its_destination_in_xz) {
    MissionWorld world;
    std::vector<std::uint32_t> out(1);
    const auto pad = world.create_entity({}, "effects\\entities\\fx_tmvenompad", "");
    auto* e = world.entity(pad);
    CHECK_TRUE(e != nullptr);
    e->position = {205.473f,129.082f,-934.878f};
    world.library_call({}, call(7, "set_abs_xz_facing(vector3d)", {pad,bits(205.473f),bits(129.082f),bits(-966.878f)}), out);
    CHECK_TRUE(e->facing.x == 0 && e->facing.y == 0 && e->facing.z < -0.99999f && e->facing.z > -1.00001f);
    e->position = {6,80,8};
    world.library_call({}, call(7, "set_abs_xz_facing(vector3d)", {pad,bits(9),bits(-2),bits(12)}), out);
    CHECK_TRUE(e->facing.x > 0.59999f && e->facing.x < 0.60001f && e->facing.y == 0 &&
               e->facing.z > 0.79999f && e->facing.z < 0.80001f);
    // The script's translation does not redefine its initial facing.
    world.entity_set_rel_position({},pad,{8,80,11});
    CHECK_TRUE(e->facing.x > 0.59999f && e->facing.x < 0.60001f && e->facing.y == 0);
    world.library_call({}, call(7, "set_abs_xz_facing(vector3d)", {pad,bits(8),bits(11),bits(11)}), out);
    CHECK_TRUE(e->facing.x == 0 && e->facing.y == 0 && e->facing.z == 0);
    CHECK_TRUE(!world.take_hero_turn());
}

// The two stationary targets in GF and PH point due -Z.
OPENUSM_TEST(MissionWorld, stationary_race_copter_faces_marker_point) {
    MissionWorld world;
    NativeCaller race;
    race.executable = "VENOM_TRICK_RACE";
    std::vector<std::uint32_t> out(1);
    const auto ship = world.create_entity(race, "vehicles\\entities\\vcl_sablecopter", "");
    auto* e = world.entity(ship);
    CHECK_TRUE(e != nullptr);
    const auto check = [&](const ScriptVector3& origin, const ScriptVector3& target) {
        e->position = origin;
        world.library_call(race, call(7, "set_abs_xz_facing(vector3d)", {ship,bits(target.x),bits(target.y),bits(target.z)}), out);
        CHECK_TRUE(e->facing.x == 0 && e->facing.y == 0 && e->facing.z < -0.99999f && e->facing.z > -1.00001f);
    };
    check({329.674f,64.5f,-584.334f},{329.674f,62.836f,-591.334f});
    check({-143.228f,184.0f,1334.193f},{-143.228f,184.0f,1330.193f});
    // NATIVE regression control: no change for a different script or
    // for the aircraft carried by a moving pilot.
    NativeCaller other;
    other.executable = "OTHER_CALLER";
    const auto unchanged = [&](const NativeCaller& who) {
        world.library_call(who, call(7, "set_abs_xz_facing(vector3d)", {ship,bits(1.0f),bits(2.0f),bits(3.0f)}), out);
        CHECK_TRUE(e->facing.x == 1 && e->facing.y == 2 && e->facing.z == 3);
    };
    unchanged(other);
    e->parent = MissionWorld::kHero;
    unchanged(race);
    CHECK_TRUE(!world.take_hero_turn());
}

OPENUSM_TEST(MissionWorld, the_script_turns_the_hero_once) {
    MissionWorld world;
    std::vector<std::uint32_t> out(1);
    world.library_call({}, call(7, "set_xz_facing(vector3d)", {MissionWorld::kHero, bits(1), bits(0), bits(0)}), out);
    const auto turn = world.take_hero_turn();
    CHECK_TRUE(turn && turn->x == 1.0f && turn->z == 0.0f);
    CHECK_TRUE(!world.take_hero_turn());
}

OPENUSM_TEST(MissionWorld, script_sounds_and_vibrations_reach_the_viewer) {
    MissionWorld world;
    std::vector<std::uint32_t> out(1);
    world.library_call({}, call(0, "create_sound_inst(str)", {1}, {"rain"}), out);
    const auto rain = out[0];
    world.library_call({}, call(0, "create_stompable_music_sound_inst(str)", {1}, {"tune"}), out);
    const auto tune = out[0];
    CHECK_TRUE(rain != tune);
    world.library_call({}, call(26, "play_3d(vector3d,num)", {rain, bits(1), bits(2), bits(3), bits(0)}), out);
    world.library_call({}, call(26, "set_entity(entity)", {tune, MissionWorld::kHero}), out);
    world.library_call({}, call(26, "play(num)", {tune, bits(0)}), out);
    world.library_call({}, call(26, "fade_out(num)", {tune, bits(1.5f)}), out);
    world.library_call({}, call(26, "stop(num)", {rain, bits(0)}), out);
    const auto sounds = world.take_sounds();
    CHECK_EQ(sounds.size(), 4u);
    if (sounds.size() != 4) return;
    CHECK_TRUE(sounds[0].name == "rain" && !sounds[0].music && sounds[0].instance == rain);
    CHECK_TRUE(sounds[0].position && sounds[0].position->y == 2.0f);
    CHECK_TRUE(sounds[1].name == "tune" && sounds[1].music && sounds[1].position.has_value());
    CHECK_TRUE(!sounds[2].stop && sounds[2].fade_out == 1.5f);
    CHECK_TRUE(sounds[3].stop && sounds[3].instance == rain);
    CHECK_TRUE(world.take_sounds().empty());

    world.library_call({}, call(0, "vibrate_controller(num,num)", {bits(0.5f), bits(0.25f)}), out);
    world.library_call({}, call(0, "stop_vibration()", {}), out);
    const auto rumbles = world.take_rumbles();
    CHECK_EQ(rumbles.size(), 2u);
    if (rumbles.size() != 2) return;
    CHECK_TRUE(rumbles[0].magnitude == 0.5f && rumbles[0].seconds == 0.25f && !rumbles[0].stop);
    CHECK_TRUE(rumbles[1].stop);
}

OPENUSM_TEST(MissionWorld, a_waited_line_lasts_until_its_speaker_is_quiet) {
    MissionWorld world;
    world.set_voice_length([](const std::string& line) { return line == "long" ? 2.0f : 1.0f; });
    std::vector<std::uint32_t> out(1);
    auto first = call(7, "ai_wait_say_file(str,num,num)", {MissionWorld::kHero, 1, bits(2), bits(1)}, {std::nullopt, "short"});
    auto second = first;
    second.strings[1] = "long";
    CHECK_FALSE(world.library_call({}, first, out));
    first.recall = second.recall = true;
    world.step(0.5f);
    CHECK_FALSE(world.library_call({}, first, out));
    // A second script speaks through the same actor: its line (mode 2) waits
    // for the first to end, and both scripts for the actor to be quiet.
    second.recall = false;
    CHECK_FALSE(world.library_call({}, second, out));
    second.recall = true;
    CHECK_EQ(world.take_sounds().size(), 1u);
    world.step(0.6f);
    CHECK_EQ(world.take_sounds().size(), 1u);
    world.step(1.5f);
    CHECK_FALSE(world.library_call({}, first, out));
    world.step(0.6f);
    CHECK_TRUE(world.library_call({}, first, out));
    CHECK_TRUE(world.library_call({}, second, out));
    CHECK_EQ(flt(out[0]), 1.0f);
}

// 0x66D8F0 / 0x66DA20: the lines of an actor's sound group go through the same
// voice box: a low one is dropped while he speaks, a higher one cuts him.
OPENUSM_TEST(MissionWorld, a_sound_group_line_goes_through_the_voice_box) {
    MissionWorld world;
    std::vector<std::string> said;
    world.set_line_speaker([&](EntityHandle who, const GabRequest& line) {
        CHECK_EQ(who, MissionWorld::kHero);
        CHECK_TRUE(line.kind == GabKind::sound);
        if (line.text == "missing") return 0.0f;
        said.push_back(line.text);
        return 1.0f;
    });
    std::vector<std::uint32_t> out(1);
    const auto say = [&](const char* signature, const char* group, float mode, float priority, bool recall = false) {
        auto c = call(7, signature, {MissionWorld::kHero, 1, bits(mode), bits(priority)}, {std::nullopt, group});
        c.recall = recall;
        return world.library_call({}, c, out);
    };
    const char* const now = "ai_say_sound_group(str,num,num)";
    const char* const wait = "ai_wait_say_sound_group(str,num,num)";
    CHECK_TRUE(say(now, "taunt", 0, 1));
    CHECK_EQ(flt(out[0]), 1.0f);
    CHECK_TRUE(say(now, "low", 0, 1));      // not above him: dropped
    CHECK_FALSE(say(wait, "hit", 0, 2));    // above him: cuts the taunt
    CHECK_FALSE(say(wait, "hit", 0, 2, true));
    world.step(1.1f);
    CHECK_TRUE(say(wait, "hit", 0, 2, true));
    CHECK_TRUE(said == (std::vector<std::string>{"taunt", "hit"}));
    CHECK_TRUE(say(now, "missing", 0, 2));
    CHECK_EQ(flt(out[0]), 0.0f);
    // shut_up_all_ai_voice_boxes() 0x66EC10
    CHECK_TRUE(say(now, "taunt", 0, 1));
    CHECK_TRUE(say(now, "next", 2, 1));
    CHECK_TRUE(world.library_call({}, call(0, "shut_up_all_ai_voice_boxes()", {}), out));
    CHECK_FALSE(world.talking(MissionWorld::kHero));
    world.step(2.0f);
    CHECK_EQ(said.size(), 3u);
}

OPENUSM_TEST(MissionWorld, mission_end_signals) {
    MissionWorld world;
    std::vector<std::uint32_t> out(1);
    world.library_call({}, call(0, "is_mission_active()", {}), out);
    CHECK_EQ(flt(out[0]), 1.0f);
    world.raise("MISSION_END", 0);
    CHECK_TRUE(world.mission_end() == MissionWorld::End::Success);
    world.library_call({}, call(0, "is_mission_active()", {}), out);
    CHECK_EQ(flt(out[0]), 0.0f);
    MissionWorld failed;
    failed.raise("MISSION_END_FAIL", 0);
    CHECK_TRUE(failed.mission_end() == MissionWorld::End::Failure);
}

OPENUSM_TEST(MissionWorld, subdue_and_damage_raise_entity_signals) {
    MissionWorld world;
    const auto thug = world.create_entity({}, "characters\\gang_skin_base\\gang_skin_base", std::string("THUG"));
    world.set_ifc(thug, "HIT_POINTS", 30);
    world.damage(thug, 10);
    CHECK_EQ(world.raised().back().first, retail_signal_hash("DAMAGED"));
    CHECK_EQ(world.entity(thug)->ifc.at(script_string_hash(std::string("HIT_POINTS"))), 20.0f);
    world.subdue(thug);
    CHECK_EQ(world.raised().back().first, retail_signal_hash("SUBDUED"));
    CHECK_EQ(world.raised().back().second, thug);
    CHECK_EQ(world.find_entity_by_name(script_string_hash(std::string("THUG"))), thug);
    // 0x4FE0EA: his last hit point went, once.
    const auto destroyed = [&](EntityHandle who) {
        std::size_t n = 0;
        for (const auto& [name, entity] : world.raised()) n += name == retail_signal_hash("DESTROYED") && entity == who;
        return n;
    };
    CHECK_EQ(destroyed(thug), std::size_t{1});
    // Knocked out by a blow, then tied: DESTROYED first, SUBDUED later.
    const auto other = world.create_entity({}, "characters\\gang_skin_base\\gang_skin_base", std::string("OTHER"));
    world.set_ifc(other, "HIT_POINTS", 5);
    world.damage(other, 8);
    CHECK_EQ(world.raised().back().first, retail_signal_hash("DESTROYED"));
    world.damage(other, 8);
    world.subdue(other);
    CHECK_EQ(world.raised().back().first, retail_signal_hash("SUBDUED"));
    CHECK_EQ(destroyed(other), std::size_t{1});
}

// apply_damage (0x666E20) of a script reaches the objects of the map: V10's
// floor_breakA finds its panels by name and takes 1000 from each.
OPENUSM_TEST(MissionWorld, script_damage_reaches_the_map_objects) {
    MissionWorld world;
    world.map_place = [](const std::string&) -> std::optional<MissionWorld::MapPlace> {
        MissionWorld::MapPlace place;
        place.hit_points = 10;
        return place;
    };
    const auto panel = world.find_named("CE_INT_A_CE_INTA_FLRDROPA01");
    CHECK_TRUE(panel != 0);
    world.damage_object(panel, 1000);
    const auto thug = world.create_entity({}, "characters\\gang_skin_base\\gang_skin_base", std::string("THUG"));
    world.damage_object(thug, 5);  // no object of the map
    const auto taken = world.take_object_damage();
    CHECK_EQ(taken.size(), std::size_t{1});
    CHECK_EQ(taken[0].first, script_string_hash(std::string("CE_INT_A_CE_INTA_FLRDROPA01")));
    CHECK_EQ(taken[0].second, 1000.0f);
    CHECK_TRUE(world.take_object_damage().empty());
}

// 0x640F10: type 2 and shown on the minimap, but no guidance arrow yet.
OPENUSM_TEST(MissionWorld, new_entity_tracker_is_an_enabled_enemy_dot) {
    MissionWorld world;
    std::vector<std::uint32_t> out(1);
    const auto thug = world.create_entity({}, "thug", std::string("THUG"));
    world.library_call({}, call(0, "create_entity_tracker(entity)", {thug}), out);
    CHECK_EQ(world.trackers().count(out[0]), std::size_t{1});
    const auto& tracker = world.trackers().at(out[0]);
    CHECK_EQ(tracker.entity, thug);
    CHECK_EQ(tracker.poi_icon, 2.0f);
    CHECK_TRUE(tracker.mini_map_active);
    CHECK_FALSE(tracker.poi_active);
}

// 0x641120: only another type rebuilds the dot, and the new dot is enabled.
OPENUSM_TEST(MissionWorld, set_poi_icon_enables_the_dot_when_the_type_changes) {
    MissionWorld world;
    std::vector<std::uint32_t> out(1);
    const auto thug = world.create_entity({}, "thug", std::string("THUG"));
    world.library_call({}, call(0, "create_entity_tracker(entity)", {thug}), out);
    const auto id = out[0];
    world.library_call({}, call(12, "set_mini_map_active(num)", {id, bits(0)}), out);
    CHECK_FALSE(world.trackers().at(id).mini_map_active);
    world.library_call({}, call(12, "set_poi_icon(num)", {id, bits(2)}), out);
    CHECK_FALSE(world.trackers().at(id).mini_map_active);
    world.library_call({}, call(12, "set_poi_icon(num)", {id, bits(14)}), out);
    CHECK_TRUE(world.trackers().at(id).mini_map_active);
    CHECK_EQ(world.trackers().at(id).poi_icon, 14.0f);
    CHECK_FALSE(world.trackers().at(id).poi_active);
}

// 0x618E60: the thug health bar belongs to a tracker of type 2 only.
OPENUSM_TEST(MissionWorld, only_a_poi_of_type_2_has_the_health_widget) {
    MissionWorld world;
    std::vector<std::uint32_t> out(1);
    const auto thug = world.create_entity({}, "thug", std::string("THUG"));
    world.library_call({}, call(0, "create_entity_tracker(entity)", {thug}), out);
    const auto id = out[0];
    const auto shown = [&] { return world.trackers().at(id).health_widget; };
    CHECK_FALSE(shown());  // 0x640F10 grants no slot
    world.library_call({}, call(12, "set_poi_icon(num)", {id, bits(15)}), out);
    world.library_call({}, call(12, "set_health_widget_active(num)", {id, bits(1)}), out);
    CHECK_FALSE(shown());
    world.library_call({}, call(12, "set_poi_icon(num)", {id, bits(2)}), out);
    CHECK_TRUE(shown());
    world.library_call({}, call(12, "set_health_widget_active(num)", {id, bits(0)}), out);  // as every script does
    CHECK_FALSE(shown());
}

// 0x641500: one tracker per entity.
OPENUSM_TEST(MissionWorld, create_entity_tracker_returns_the_existing_one) {
    MissionWorld world;
    std::vector<std::uint32_t> out(1);
    const auto thug = world.create_entity({}, "thug", std::string("THUG"));
    const auto other = world.create_entity({}, "thug", std::string("OTHER"));
    const auto create = [&](EntityHandle entity) {
        world.library_call({}, call(0, "create_entity_tracker(entity)", {entity}), out);
        return out[0];
    };
    const auto first = create(thug);
    world.library_call({}, call(12, "set_poi_icon(num)", {first, bits(14)}), out);
    CHECK_EQ(create(thug), first);
    CHECK_EQ(world.trackers().at(first).poi_icon, 14.0f);
    CHECK_TRUE(create(other) != first);
    CHECK_EQ(world.trackers().size(), std::size_t{2});
}

// The timer_widget natives (0x672810..0x672940) drive one mission timer.
OPENUSM_TEST(MissionWorld, timer_widget_natives) {
    MissionWorld world;
    std::vector<std::uint32_t> out(1);
    world.timer_widget_set_time(30);
    world.library_call({}, call(0, "timer_widget_start()", {}), out);
    world.step(2);
    world.library_call({}, call(0, "timer_widget_get_time()", {}), out);
    CHECK_EQ(out[0], bits(28));
    CHECK_FALSE(world.timer().visible());  // no story script turns it on
    (void)world.take_sounds();
    world.library_call({}, call(0, "timer_widget_turn_on()", {}), out);
    CHECK_TRUE(world.timer().visible());
    const auto sounds = world.take_sounds();
    CHECK_EQ(sounds.size(), std::size_t{1});
    if (!sounds.empty()) CHECK_TRUE(sounds[0].name == "FE_TIMER_START");
    world.library_call({}, call(0, "timer_widget_stop()", {}), out);
    world.step(2);
    CHECK_EQ(world.timer().time(), 28.0f);
}

OPENUSM_TEST(MissionWorld, chase_meter_natives) {
    MissionWorld world;
    std::vector<std::uint32_t> out(1);
    world.library_call({}, call(0, "distance_chase_widget_turn_on(num,num)", {bits(0), bits(1)}), out);
    CHECK_FALSE(world.chase_meter().visible());  // no pack with a panel yet
    CHECK_TRUE(world.take_sounds().empty());
    world.chase_meter().load(1);
    world.library_call({}, call(0, "distance_chase_widget_turn_on(num,num)", {bits(0), bits(1)}), out);
    world.library_call({}, call(0, "distance_chase_widget_set_pos(num)", {bits(0.25f)}), out);
    CHECK_TRUE(world.chase_meter().visible());
    CHECK_EQ(world.chase_meter().pos(), 0.25f);
    auto sounds = world.take_sounds();
    CHECK_EQ(sounds.size(), std::size_t{1});
    if (!sounds.empty()) CHECK_TRUE(sounds[0].name == "FE_CHASE_METER_OPEN");
    world.library_call({}, call(0, "distance_chase_widget_turn_off()", {}), out);
    world.step(1);
    CHECK_FALSE(world.chase_meter().visible());
    sounds = world.take_sounds();
    CHECK_EQ(sounds.size(), std::size_t{1});
}

// ---------------------------------------------------------------------------
namespace {

std::optional<std::vector<std::uint8_t>> payload(const std::string& pack, std::uint32_t hash,
                                                 std::optional<std::uint32_t> type) {
    const auto bytes = fs::read_file(pack);
    if (!bytes) return std::nullopt;
    const auto dir = format::parse_pcpack_directory(bytes->data(), bytes->size());
    if (!dir) return std::nullopt;
    for (const auto& e : dir->generic_entries) {
        if (e.name_hash != hash || (type && e.key_type != *type) || !e.payload_size) continue;
        const auto view = format::pcpack_payload_view(bytes->data(), bytes->size(), e);
        if (!view) return std::nullopt;
        return std::vector<std::uint8_t>(view->data, view->data + view->size);
    }
    return std::nullopt;
}

struct Played {
    MissionWorld::End end = MissionWorld::End::None;
    int frames = 0;
    std::size_t faults = 0, unbound = 0;
    std::vector<std::string> cuts;
    std::set<std::uint32_t> raised;
    int beams = 0, subdued = 0;
    std::string fault0;                 // the first fault's reason
    std::vector<std::string> unbound_list;  // "class:slot" of each unbound native
};

// The CITY_ARENA mission table supplies the instance-info record of the
// script (its first instance with script data), as the viewer does.
std::optional<Played> play(const std::string& root, const std::string& script, int max_frames) {
    std::string up = script, lo = script;
    for (auto& c : up) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    const auto table = payload(root + "/CITY_ARENA.PCPACK", retail_hash("all_slc_functions_mac"), std::nullopt);
    const auto game = payload(root + "/GAME.PCPACK", retail_hash("master"), 42u);
    const auto shared = payload(root + "/GAME.PCPACK", retail_hash("master"), 43u);
    const auto code = payload(root + "/PK_" + up + ".PCPACK", retail_hash(lo.c_str()), 15u);
    if (!table || !game || !shared || !code) return std::nullopt;
    const auto library = parse_library_table(table->data(), table->size());
    auto image = parse_program_image(code->data(), code->size());
    if (!library || !image) return std::nullopt;

    MissionWorld world;
    world.set_auto_close_dialogs(true);
    if (const auto msn = payload(root + "/CITY_ARENA.PCPACK", retail_hash("CITY_ARENA"), 27u)) {
        if (const auto t = format::parse_pc_mission_table(msn->data(), msn->size())) {
            for (const auto& c : t->conditions) {
                std::string k = c.script;
                for (auto& ch : k) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                if (k != lo || c.instances.empty() || c.instances.front().script_data.empty()) continue;
                const auto& in = c.instances.front();
                if (const auto sd = payload(root + "/CITY_ARENA.PCPACK", retail_hash(in.script_data), 16u)) {
                    ScriptInstanceInfo info;
                    info.bytes = *sd;
                    if (in.transform) info.mission_po = *in.transform;
                    world.set_instance_info(info);
                }
                break;
            }
        }
    }
    Vm vm;
    vm.set_library(*library);
    vm.set_global_variables(*parse_global_variable_block(game->data(), game->size()));
    vm.set_global_variables(*parse_global_variable_block(shared->data(), shared->size()));
    bind_mission_natives(vm, world);
    bind_mission_world_natives(vm, world);
    world.attach(vm);
    if (!vm.load(std::move(*image))) return std::nullopt;
    world.set_hero_hit_points(100, 100);

    Played out;
    const auto hp = script_string_hash(std::string("HIT_POINTS"));
    std::set<EntityHandle> armed;
    std::map<EntityHandle, int> age;
    EntityHandle beam_seen = 0;
    int beam_dwell = 0, cut_frames = 0;
    for (int f = 0; f < max_frames && world.mission_end() == MissionWorld::End::None; ++f) {
        out.frames = f;
        // The player: watches the cut scene for 3 s, flies to the beam the
        // script shows after 1.5 s, steps into the newest trigger every 2 s.
        if (world.cut_scene_playing() && ++cut_frames > 90) {
            world.finish_cut_scene();
            cut_frames = 0;
        }
        const bool free = !world.hero_frozen() && !world.cut_scene_playing();
        EntityHandle beam = 0, trigger = 0;
        for (const auto& [h, e] : world.entities()) {
            if (e.type_name.find("light_beam") != std::string::npos && e.visible && e.position.x != -999.0f) beam = h;
            if (e.kind == WorldEntity::Kind::Trigger && !e.hero_inside) trigger = h;
        }
        if (beam && free) {
            if (beam != beam_seen) beam_seen = beam, beam_dwell = 0;
            if (++beam_dwell == 45) {
                auto p = world.entity(beam)->position;
                p.y += 0.9f;
                world.set_hero_position(p);
                ++out.beams;
            }
        }
        if (trigger && free && f % 60 == 30) {
            const auto& t = *world.entity(trigger);
            const auto* follow = t.trigger_follows ? world.entity(t.trigger_follows) : nullptr;
            world.set_hero_position(follow ? follow->position : t.position);
        }
        // Fights: spawned characters get hit points; the boss takes 10 every
        // second; other enemies are subdued after 8 s.
        EntityHandle to_subdue = 0;
        for (const auto& [h, e] : world.entities()) {
            if (e.kind != WorldEntity::Kind::Created || e.type_name.find("characters") == std::string::npos) continue;
            if (armed.insert(h).second) {
                world.set_ifc(h, "HIT_POINTS", 100);
                world.set_ifc(h, "MAX_HIT_POINTS", 100);
                continue;
            }
            const bool ally = e.name.find("COP") != std::string::npos || e.name.find("woman") != std::string::npos ||
                              e.name.find("SHOCKER") != std::string::npos;
            const auto found = e.ifc.find(hp);
            if (!ally && free && found != e.ifc.end() && found->second > 0 && ++age[h] >= 240) to_subdue = h;
        }
        if (to_subdue) {
            world.subdue(to_subdue);
            ++out.subdued;
        }
        if (const auto boss = world.boss_health_entity(); boss && free && f % 30 == 0) world.damage(boss, 10);
        vm.run_frame(1.0f / 30.0f);
        world.step(1.0f / 30.0f);
        world.screen().advance(1.0f / 30.0f);
    }
    out.end = world.mission_end();
    out.faults = vm.faults().size();
    out.unbound = vm.unbound_natives().size();
    if (!vm.faults().empty()) out.fault0 = vm.faults().front().reason;
    for (const auto& u : vm.unbound_natives())
    {
        char word[16] = "";
        if (u.table_word) std::snprintf(word, sizeof word, "=%08X", *u.table_word);
        out.unbound_list.push_back(std::to_string(u.library_class) + ":" + std::to_string(u.slot) + word);
    }
    out.cuts = world.cut_scene_names();
    for (const auto& [signal, source] : world.raised()) out.raised.insert(signal);
    return out;
}

}  // namespace

OPENUSM_TEST(MissionWorldCorpus, s02_workout_script_plays_to_mission_end) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the S02 script");
    const auto played = play(root, "s02_workout", 20000);
    CHECK_TRUE(played.has_value());
    if (!played) return;
    CHECK_EQ(played->faults, std::size_t{0});
    CHECK_EQ(played->unbound, std::size_t{0});
    CHECK_TRUE(played->end == MissionWorld::End::Success);
    CHECK_TRUE(played->raised.count(retail_signal_hash("MISSION_END")) == 1);
    // The five in-game cut scenes, in story order.
    const std::vector<std::string> cuts{"s02_wk_igc1", "s02_wk_igc2", "s02_wk_igc3", "s02_wk_igc4", "s02_wk_igc5"};
    std::vector<std::string> seen;
    for (const auto& c : played->cuts)
        if (std::find(cuts.begin(), cuts.end(), c) != cuts.end()) seen.push_back(c);
    CHECK_TRUE(seen == cuts);
    CHECK_TRUE(played->beams >= 12);   // 13 finger_of_god records, the last at 0,0,0
    CHECK_TRUE(played->subdued >= 7);  // 3 muggers, then wave 2's four
}

// N01 diagnostic: plays each story chapter's script in the bare mission world
// and prints how far it got. Only S02 is asserted (above); this test reports,
// it does not judge, because the bare world has no cut-scene player, combat or
// streaming. OPENUSM_MISSION_SURVEY=a,b,... limits the list.
OPENUSM_TEST(MissionWorldCorpus, story_chapter_survey) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the story scripts");
    std::vector<std::string> scripts{
        "v01_opening_igc", "v01_feeding_time", "v02_wolverine", "s03_rhino_rampage_enc", "s04_rhino_beatdown",
        "v03_opening_igc", "v03_throw_down", "s08_class_trip", "s09_igc1", "v07_opening_igc", "v07_electro_chase",
        "v08_electro_finale", "s05_opening_igc", "s05_sky_chase", "s06_skyscraper_battle", "v09_opening_igc",
        "v09_great_escape", "v09_ending_igc", "s07_opening_igc", "s07_gg_vs_spidey", "s07_ending_igc",
        "v10_beetle_battle", "s10_spidey_vs_sable", "s11_defend_sable", "v12_venvscar", "s13_final_battle",
        "s13_ending_igc"};
    if (const char* only = std::getenv("OPENUSM_MISSION_SURVEY"); only && *only) {
        scripts.clear();
        std::string list = only;
        for (std::size_t at = 0; at <= list.size();) {
            const auto end = std::min(list.find(',', at), list.size());
            if (end > at) scripts.push_back(list.substr(at, end - at));
            at = end + 1;
        }
    }
    int loaded = 0;
    for (const auto& script : scripts) {
        const auto played = play(root, script, 20000);
        if (!played) {
            std::printf("SURVEY %s load=0\n", script.c_str());
            continue;
        }
        ++loaded;
        std::string unbound;
        for (const auto& u : played->unbound_list) unbound += " " + u;
        const char* end = played->end == MissionWorld::End::Success ? "success"
                          : played->end == MissionWorld::End::Failure ? "failure" : "none";
        std::printf("SURVEY %s end=%s frames=%d faults=%zu fault0=[%s] cuts=%zu beams=%d subdued=%d unbound=%zu%s\n",
                    script.c_str(), end, played->frames, played->faults, played->fault0.c_str(), played->cuts.size(),
                    played->beams, played->subdued, played->unbound, unbound.c_str());
    }
    CHECK_TRUE(loaded > 0);  // positive control: the survey read at least one script
}

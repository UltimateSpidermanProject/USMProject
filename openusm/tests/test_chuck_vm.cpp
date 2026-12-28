// Tests for the CHUCK virtual machine port (engine/core/chuck_vm).
//
// Synthetic tests build small programs word by word and pin each opcode's
// retail semantics (vm_thread::run, 0x5ADD00). The corpus test loads real
// mission scripts when OPENUSM_CORPUS is set and runs their initialisation
// until every thread blocks on a native the port does not bind.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "core/chuck_vm.h"
#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "test_harness.h"

namespace {

using namespace openusm;
using namespace openusm::chuck;
using Code = std::vector<std::uint16_t>;

constexpr std::uint8_t NUL = 0, NUM = 1, NUMR = 2, STR = 3, WRD = 4, PCR = 5, SPR = 6, POPO = 7, SDR = 8, SFR = 9,
                       LFR = 10, SIG = 15, PSIG = 16, GV = 17;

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
void ins1(Code& c, std::uint8_t opcode, std::uint8_t type, std::int32_t word) {
    c.push_back(opw(opcode, type));
    c.push_back(static_cast<std::uint16_t>(word & 0xFFFF));
}
void ins2(Code& c, std::uint8_t opcode, std::uint8_t type, std::uint16_t w0, std::uint16_t w1) {
    c.push_back(opw(opcode, type));
    c.push_back(w0);
    c.push_back(w1);
}
void numop(Code& c, std::uint8_t opcode, std::uint8_t type, float value) {
    const auto b = bits(value);
    ins2(c, opcode, type, static_cast<std::uint16_t>(b >> 16), static_cast<std::uint16_t>(b & 0xFFFF));
}
void psh(Code& c, float value) { numop(c, 29, NUM, value); }
void ret(Code& c) { ins(c, 30, NUL); }

struct Fn {
    Code code;
    std::uint32_t parms = 0;
    std::uint32_t name = 0;  // short name; 0 -> unique per function
};

struct Obj {
    std::vector<Fn> fns;
    std::uint32_t flags = 0, data = 16;
    std::vector<std::uint8_t> statics = std::vector<std::uint8_t>(16, 0);
};

ProgramImage build(std::vector<Obj> objects, std::vector<std::string> strings = {}, std::vector<LinkRecordImage> links = {},
                   std::vector<Fn> extras = {}) {
    ProgramImage img;
    img.name = "TEST";
    img.flags = 2;
    img.script.name = "TEST";
    img.script.strings = std::move(strings);
    std::size_t index = 0;
    const auto add = [&](const Fn& f, std::uint32_t owner) {
        format::PcScriptFunction pf;
        pf.owner = owner;
        pf.full_name = 0x1000u + static_cast<std::uint32_t>(index);
        pf.name = f.name ? f.name : 0x2000u + static_cast<std::uint32_t>(index);
        pf.argument_bytes = f.parms;
        pf.flags = 4;
        pf.first_word = img.script.code.size();
        pf.word_count = f.code.size();
        img.script.code.insert(img.script.code.end(), f.code.begin(), f.code.end());
        img.script.functions.push_back(pf);
        return index++;
    };
    for (std::size_t o = 0; o < objects.size(); ++o) {
        ObjectImage oi;
        oi.name = 0x100u + static_cast<std::uint32_t>(o);
        oi.flags = objects[o].flags;
        oi.data_blocksize = objects[o].data;
        oi.static_data = objects[o].statics;
        const auto first = index;
        for (const auto& f : objects[o].fns) oi.functions.push_back(add(f, oi.name));
        img.script.objects.push_back(oi.name);
        img.script.functions_by_object_name.push_back({first, objects[o].fns.size()});
        img.objects.push_back(oi);
        img.by_name.push_back(o);
    }
    std::size_t extra = 0;
    for (auto& l : links)
        if (l.kind == -1) l.parameter_builder = add(extras.at(extra++), img.objects[l.object].name);
    img.links = std::move(links);
    img.script.link_records = img.links.size();
    return img;
}

struct Env {
    Vm vm;
    Executable* exe = nullptr;
    Instance* inst = nullptr;
    explicit Env(std::vector<Obj> objects, std::vector<std::string> strings = {}, Host host = {},
                 Vm::Config config = {})
        : vm(std::move(host), config) {
        auto loaded = vm.load(build(std::move(objects), std::move(strings)));
        exe = *loaded;
        inst = vm.add_game_init_instance(*exe->objects[0], 7, 0);
    }
    Thread* thread(std::size_t fn) { return vm.add_thread(*inst, FunctionRef{exe, fn}); }
    float top(const Thread* t) {
        std::uint32_t v = 0;
        vm.memory().read_u32(t->sp - 4, v);
        return flt(v);
    }
    std::uint32_t top_u32(const Thread* t) {
        std::uint32_t v = 0;
        vm.memory().read_u32(t->sp - 4, v);
        return v;
    }
    std::uint32_t depth(const Thread* t) const { return t->sp - t->stack_base; }
    Address statics(std::size_t object = 0) const { return exe->objects[object]->static_data; }
};

// Runs a one-function program to completion and returns the top of stack.
float eval(const Code& body) {
    Code c = body;
    ret(c);
    Env env({Obj{{Fn{c}}}});
    auto* t = env.thread(0);
    if (!env.vm.run_thread(*t)) return std::nanf("");
    return env.top(t);
}

}  // namespace

// ---------------------------------------------------------------------------
OPENUSM_TEST(ChuckVm, arithmetic_operand_forms) {
    Code c;
    // ADD NUM / NULL
    c.clear(); psh(c, 2); numop(c, 0, NUM, 3); CHECK_EQ(eval(c), 5.0f);
    c.clear(); psh(c, 2); psh(c, 3); ins(c, 0, NUL); CHECK_EQ(eval(c), 5.0f);
    // SUB: NUMR arg - top, NUM top - arg, NULL a - b
    c.clear(); psh(c, 3); numop(c, 34, NUMR, 10); CHECK_EQ(eval(c), 7.0f);
    c.clear(); psh(c, 3); numop(c, 34, NUM, 10); CHECK_EQ(eval(c), -7.0f);
    c.clear(); psh(c, 10); psh(c, 3); ins(c, 34, NUL); CHECK_EQ(eval(c), 7.0f);
    // DIV: NUMR arg / top, NUM top / arg, NULL a / b
    c.clear(); psh(c, 4); numop(c, 9, NUMR, 2); CHECK_EQ(eval(c), 0.5f);
    c.clear(); psh(c, 4); numop(c, 9, NUM, 2); CHECK_EQ(eval(c), 2.0f);
    c.clear(); psh(c, 9); psh(c, 3); ins(c, 9, NUL); CHECK_EQ(eval(c), 3.0f);
    // MUL NUM / NULL
    c.clear(); psh(c, 4); numop(c, 22, NUM, 2.5f); CHECK_EQ(eval(c), 10.0f);
    c.clear(); psh(c, 4); psh(c, -2); ins(c, 22, NUL); CHECK_EQ(eval(c), -8.0f);
    // INC / DEC / NEG
    c.clear(); psh(c, 4); ins(c, 14, NUL); CHECK_EQ(eval(c), 5.0f);
    c.clear(); psh(c, 4); ins(c, 8, NUL); CHECK_EQ(eval(c), 3.0f);
    c.clear(); psh(c, 4); ins(c, 24, NUL); CHECK_EQ(eval(c), -4.0f);
    // ADD with an unhandled operand form leaves the stack unchanged
    c.clear(); psh(c, 4); numop(c, 0, NUMR, 1); CHECK_EQ(eval(c), 4.0f);
}

OPENUSM_TEST(ChuckVm, integer_operations_truncate_through_ftol) {
    Code c;
    c.clear(); psh(c, 6.9f); numop(c, 1, NUM, 3); CHECK_EQ(eval(c), 2.0f);     // AND
    c.clear(); psh(c, 5); psh(c, 3); ins(c, 35, NUL); CHECK_EQ(eval(c), 6.0f);  // XOR
    c.clear(); psh(c, 4); numop(c, 27, NUM, 1); CHECK_EQ(eval(c), 5.0f);       // OR
    c.clear(); psh(c, 2); numop(c, 31, NUMR, 3); CHECK_EQ(eval(c), 12.0f);     // SHL arg << top
    c.clear(); psh(c, 3); numop(c, 31, NUM, 2); CHECK_EQ(eval(c), 12.0f);      // SHL top << arg
    c.clear(); psh(c, -8); psh(c, 1); ins(c, 32, NUL); CHECK_EQ(eval(c), -4.0f); // SHR is arithmetic
    c.clear(); psh(c, 1); psh(c, 33); ins(c, 31, NUL); CHECK_EQ(eval(c), 2.0f);  // count & 31
    c.clear(); psh(c, -7); psh(c, 3); ins(c, 21, NUL); CHECK_EQ(eval(c), -1.0f); // MOD (idiv)
    c.clear(); psh(c, 3); numop(c, 21, NUMR, 10); CHECK_EQ(eval(c), 1.0f);     // MOD arg % top
    c.clear(); psh(c, 0); ins(c, 26, NUL); CHECK_EQ(eval(c), -1.0f);           // NOT
    c.clear(); psh(c, 0); ins(c, 18, NUL); CHECK_EQ(eval(c), 1.0f);            // LNT
    c.clear(); psh(c, 2); ins(c, 18, NUL); CHECK_EQ(eval(c), 0.0f);
    // A zero divisor faults the thread (the retail game takes #DE).
    c.clear(); psh(c, 3); psh(c, 0); ins(c, 21, NUL); ret(c);
    Env env({Obj{{Fn{c}}}});
    auto* t = env.thread(0);
    CHECK_FALSE(env.vm.run_thread(*t));
    CHECK_TRUE(t->state == Thread::State::Faulted);
    CHECK_EQ(env.vm.faults().size(), std::size_t{1});
}

OPENUSM_TEST(ChuckVm, comparisons_and_nan) {
    Code c;
    c.clear(); psh(c, 3); numop(c, 12, NUMR, 5); CHECK_EQ(eval(c), 1.0f);  // GE: 5 >= 3
    c.clear(); psh(c, 3); numop(c, 12, NUM, 5); CHECK_EQ(eval(c), 0.0f);   // GE: 3 >= 5
    c.clear(); psh(c, 1); psh(c, 2); ins(c, 20, NUL); CHECK_EQ(eval(c), 1.0f);  // LT 1 < 2
    c.clear(); psh(c, 2); psh(c, 2); ins(c, 13, NUL); CHECK_EQ(eval(c), 0.0f);  // GT
    c.clear(); psh(c, 2); psh(c, 2); ins(c, 16, NUL); CHECK_EQ(eval(c), 1.0f);  // LE
    c.clear(); psh(c, 2); numop(c, 11, NUM, 2); CHECK_EQ(eval(c), 1.0f);        // EQ
    const float nan = std::nanf("");
    c.clear(); psh(c, nan); numop(c, 11, NUM, nan); CHECK_EQ(eval(c), 0.0f);    // EQ NaN
    c.clear(); psh(c, nan); numop(c, 23, NUM, nan); CHECK_EQ(eval(c), 1.0f);    // NE NaN
    c.clear(); psh(c, nan); numop(c, 20, NUM, 1); CHECK_EQ(eval(c), 0.0f);      // LT NaN
}

OPENUSM_TEST(ChuckVm, branches) {
    Code c;
    // BF pops and branches on zero; displacement in bytes from the next instruction.
    c.clear(); psh(c, 0); ins1(c, 2, PCR, 8); psh(c, 1); ret(c); psh(c, 2);
    CHECK_EQ(eval(c), 2.0f);
    c.clear(); psh(c, 1); ins1(c, 2, PCR, 8); psh(c, 1); ret(c); psh(c, 2);
    CHECK_EQ(eval(c), 1.0f);
    // Opcode 50 branches on zero without popping.
    c.clear(); psh(c, 0); ins1(c, 50, PCR, 8); psh(c, 1); ret(c);
    CHECK_EQ(eval(c), 0.0f);
    // BRA backwards: count down from 3.
    c.clear(); psh(c, 3); ins(c, 8, NUL); ins(c, 10, NUL); ins1(c, 2, PCR, 4); ins1(c, 3, PCR, -12);
    CHECK_EQ(eval(c), 0.0f);
}

OPENUSM_TEST(ChuckVm, stack_frames_dup_pop_spa) {
    Code c;
    c.clear(); psh(c, 3); ins(c, 10, NUL); ins(c, 0, NUL); CHECK_EQ(eval(c), 6.0f);  // DUP NULL
    // POP SPR: copy top to SP + off, then drop it.
    c.clear(); psh(c, 1); psh(c, 2); ins1(c, 28, SPR, -8); CHECK_EQ(eval(c), 2.0f);
    // PSH SPR reads relative to SP.
    c.clear(); psh(c, 5); psh(c, 6); ins1(c, 29, SPR, -8); CHECK_EQ(eval(c), 5.0f);
    // DUP with an explicit data size of 8 copies two cells.
    c.clear(); psh(c, 1); psh(c, 2); c.push_back(opw(10, NUL) | 0x80u); c.push_back(8); ins(c, 0, NUL);
    CHECK_EQ(eval(c), 3.0f);
    // SPA moves SP and destroys frame objects at or above it, last first.
    std::vector<std::uint32_t> destroyed;
    Host host;
    host.destroy_frame_object = [&](Thread&, std::uint32_t key) { destroyed.push_back(key); };
    c.clear(); psh(c, 1); ins2(c, 4, LFR, 0, 0); ins2(c, 4, LFR, 0, 1); ins1(c, 33, WRD, -4); ret(c);
    Env env({Obj{{Fn{c}}}}, {}, host);
    env.vm.bind_native(0, 0, [](NativeContext& n) { return n.register_frame_object(11); });
    env.vm.bind_native(0, 1, [](NativeContext& n) { return n.register_frame_object(22); });
    auto* t = env.thread(0);
    CHECK_TRUE(env.vm.run_thread(*t));
    CHECK_EQ(env.depth(t), 0u);
    CHECK_EQ(destroyed.size(), std::size_t{2});
    CHECK_EQ(destroyed[0], 22u);
    CHECK_EQ(destroyed[1], 11u);
}

OPENUSM_TEST(ChuckVm, static_and_instance_data) {
    Code c;
    psh(c, 4); ins2(c, 28, SDR, 0, 4);          // static+4 = 4
    ins2(c, 29, SDR, 0, 4); ins(c, 14, NUL);    // push static+4, +1
    psh(c, 7); psh(c, 2); ins1(c, 57, WRD, 4); ins2(c, 28, SDR, 0, 0);  // static[2] = 7 (indexed POP)
    psh(c, 5); ins2(c, 29, SDR, 0, 12); ins1(c, 28, POPO, 4);          // instance.data+4 = 5
    ins2(c, 29, SDR, 0, 12); ins1(c, 29, POPO, 4);                      // push instance.data+4
    ret(c);
    Env env({Obj{{Fn{c}}}});
    env.vm.memory().write_u32(env.statics() + 12, env.inst->object_address);
    auto* t = env.thread(0);
    CHECK_TRUE(env.vm.run_thread(*t));
    std::uint32_t v = 0;
    env.vm.memory().read_u32(env.statics() + 4, v);
    CHECK_EQ(flt(v), 4.0f);
    env.vm.memory().read_u32(env.statics() + 8, v);
    CHECK_EQ(flt(v), 7.0f);
    env.vm.memory().read_u32(env.inst->data + 4, v);
    CHECK_EQ(flt(v), 5.0f);
    CHECK_EQ(env.top(t), 5.0f);
    CHECK_EQ(env.depth(t), 8u);
    std::uint32_t below = 0;
    env.vm.memory().read_u32(t->sp - 8, below);
    CHECK_EQ(flt(below), 5.0f);
}

OPENUSM_TEST(ChuckVm, indexed_loads) {
    // 59: drop the pushed base element, pop the index, load base + i * size
    // where base is the previous instruction's operand.
    Code c;
    psh(c, 2); ins2(c, 29, SDR, 0, 0); ins1(c, 59, WRD, 4); ret(c);
    {
        Env env({Obj{{Fn{c}}}});
        env.vm.memory().write_u32(env.statics() + 8, bits(9.5f));
        auto* t = env.thread(0);
        CHECK_TRUE(env.vm.run_thread(*t));
        CHECK_EQ(env.top(t), 9.5f);
        CHECK_EQ(env.depth(t), 4u);
    }
    // 58: pop instance, A, B; load size bytes at data + B * size + A.
    c.clear(); psh(c, 1); psh(c, 0); ins2(c, 29, SDR, 0, 12); ins1(c, 58, WRD, 8); ret(c);
    {
        Env env({Obj{{Fn{c}}}});
        env.vm.memory().write_u32(env.statics() + 12, env.inst->object_address);
        env.vm.memory().write_u32(env.inst->data + 8, bits(99.0f));
        auto* t = env.thread(0);
        CHECK_TRUE(env.vm.run_thread(*t));
        CHECK_EQ(env.depth(t), 8u);
        std::uint32_t v = 0;
        env.vm.memory().read_u32(t->stack_base, v);
        CHECK_EQ(flt(v), 99.0f);
    }
    // 56: element (index + 1) * size past the previous SPR offset.
    c.clear(); psh(c, 10); psh(c, 20); psh(c, 30); psh(c, 1); ins1(c, 29, SPR, -16); ins1(c, 56, WRD, 4);
    CHECK_EQ(eval(c), 20.0f);
}

OPENUSM_TEST(ChuckVm, strings_and_temp_registers) {
    Code c;
    ins2(c, 29, STR, 0, 0); ins2(c, 29, STR, 1, 0); ins1(c, 53, WRD, 0); ret(c);
    Env env({Obj{{Fn{c}}}}, {"ab", "cd", "ab"});
    auto* t = env.thread(0);
    CHECK_TRUE(env.vm.run_thread(*t));
    CHECK_EQ(env.vm.memory().read_string(env.top_u32(t)).value_or("?"), std::string("abcd"));

    Code e;
    ins2(e, 29, STR, 0, 0); ins2(e, 29, STR, 2, 0); ins(e, 37, NUL); ret(e);
    Env env2({Obj{{Fn{e}}}}, {"ab", "cd", "ab"});
    auto* t2 = env2.thread(0);
    CHECK_TRUE(env2.vm.run_thread(*t2));
    CHECK_EQ(env2.top(t2), 1.0f);  // distinct pointers, equal text
    Code n;
    ins2(n, 29, STR, 0, 0); ins2(n, 38, STR, 1, 0); ret(n);
    Env env3({Obj{{Fn{n}}}}, {"ab", "cd"});
    auto* t3 = env3.thread(0);
    CHECK_TRUE(env3.vm.run_thread(*t3));
    CHECK_EQ(env3.top(t3), 1.0f);

    const auto text = [](float value, std::uint8_t opcode) {
        Code k;
        psh(k, value);
        ins1(k, opcode, WRD, 0);
        ret(k);
        Env x({Obj{{Fn{k}}}});
        auto* tt = x.thread(0);
        x.vm.run_thread(*tt);
        return x.vm.memory().read_string(x.top_u32(tt)).value_or("?");
    };
    CHECK_EQ(text(-7.9f, 51), std::string("-7"));
    CHECK_EQ(text(0.0f, 51), std::string("0"));
    CHECK_EQ(text(3.0e9f, 51), std::string("-1294967296"));  // low dword of the 64-bit fistp
    CHECK_EQ(text(std::nanf(""), 51), std::string("0"));
    CHECK_EQ(text(1.5f, 52), std::string("1.500"));
    // 64 rotating registers: the 65th install reuses the first.
    Vm vm;
    const auto first = vm.install_temp_string("x");
    for (int i = 0; i < 63; ++i) vm.install_temp_string("y");
    CHECK_EQ(vm.install_temp_string("z"), first);
    CHECK_EQ(vm.install_temp_string(std::string(400, 'q')) - first, 256u);
    CHECK_EQ(vm.memory().read_string(first + 256).value_or("").size(), std::size_t{255});
}

OPENUSM_TEST(ChuckVm, subroutines_and_natives) {
    Code c0, c1;
    psh(c0, 5); ins2(c0, 5, SFR, 0, 1); ins2(c0, 4, LFR, 3, 5); ret(c0);
    ins(c1, 14, NUL); ret(c1);
    Env env({Obj{{Fn{c0}, Fn{c1}}}});
    auto* t = env.thread(0);
    // Unbound native: the thread stops at the call with the stack intact.
    CHECK_FALSE(env.vm.run_thread(*t));
    CHECK_TRUE(t->state == Thread::State::BlockedOnHost);
    CHECK_EQ(env.vm.unbound_natives().size(), std::size_t{1});
    CHECK_EQ(env.vm.unbound_natives()[0].library_class, std::uint16_t{3});
    CHECK_EQ(env.vm.unbound_natives()[0].slot, std::uint16_t{5});
    CHECK_EQ(env.top(t), 6.0f);
    const auto blocked_pc = *t->pc;
    CHECK_FALSE(env.vm.run_thread(*t));
    CHECK_EQ(*t->pc, blocked_pc);
    CHECK_EQ(env.vm.unbound_natives()[0].hits, std::size_t{2});
    // Bound: first entry yields, the recall completes and pops/pushes.
    std::vector<NativeEntry> entries;
    env.vm.bind_native(3, 5, [&](NativeContext& n) {
        entries.push_back(n.entry());
        if (n.entry() == NativeEntry::First) {
            n.pop_num();  // effect discarded: SP is restored on a yield
            return false;
        }
        const auto v = n.pop_num();
        n.push_num(*v * 10);
        return true;
    });
    CHECK_FALSE(env.vm.run_thread(*t));
    CHECK_EQ(*t->pc, blocked_pc);
    CHECK_EQ(t->entry, 1u);
    CHECK_TRUE(t->last_block_pc.has_value());
    CHECK_EQ(env.top(t), 6.0f);
    CHECK_TRUE(env.vm.run_thread(*t));
    CHECK_EQ(entries.size(), std::size_t{2});
    CHECK_TRUE(entries[1] == NativeEntry::Recall);
    CHECK_EQ(env.top(t), 60.0f);
    CHECK_EQ(t->entry, 0u);
    // Recall timer accumulates time_inc on the same call and wraps above 10 s.
    Code w;
    ins2(w, 4, LFR, 0, 0);
    ret(w);
    Env env2({Obj{{Fn{w}}}});
    env2.vm.bind_native(0, 0, [](NativeContext&) { return false; });
    auto* t2 = env2.thread(0);
    for (int i = 0; i < 4; ++i) {
        env2.vm.run_instance(*env2.inst, false);
    }
    CHECK_EQ(t2->block_time, 0.0f);  // time_inc is 0 outside run_frame
}

OPENUSM_TEST(ChuckVm, sub_and_parallel_threads) {
    Code c0, c1;
    psh(c0, 9); ins2(c0, 6, SFR, 0, 1); ret(c0);
    ins(c1, 14, NUL); ret(c1);
    Env env({Obj{{Fn{c0}, Fn{c1, 4}}}});
    auto* t = env.thread(0);
    t->tag = 77;
    CHECK_TRUE(env.vm.run_thread(*t));
    CHECK_EQ(env.depth(t), 0u);
    CHECK_EQ(env.inst->threads.size(), std::size_t{2});
    auto* child = env.inst->threads.back().get();
    CHECK_EQ(child->parent, t->id);
    CHECK_EQ(child->tag, 77u);
    CHECK_EQ(env.top(child), 9.0f);
    CHECK_TRUE(env.vm.run_thread(*child));
    CHECK_EQ(env.top(child), 10.0f);

    // BTH pops the target instance first; an instance with flags bit 0 starts
    // a suspendable thread suspended, and a non-suspendable parent clears it.
    Code p0;
    psh(p0, 1); ins2(p0, 29, SDR, 0, 0); ins2(p0, 7, SFR, 0, 1); ret(p0);
    Env env2({Obj{{Fn{p0}, Fn{c1, 4}}}});
    auto* other = env2.vm.add_game_init_instance(*env2.exe->objects[0], 8, 1);
    env2.vm.memory().write_u32(env2.statics(), other->object_address);
    auto* t2 = env2.thread(0);
    CHECK_TRUE(env2.vm.run_thread(*t2));
    CHECK_EQ(other->threads.size(), std::size_t{1});
    CHECK_TRUE(other->threads.front()->suspended());
    auto* t3 = env2.thread(0);
    t3->flags = 0;
    CHECK_TRUE(env2.vm.run_thread(*t3));
    CHECK_FALSE(other->threads.back()->suspended());
}

OPENUSM_TEST(ChuckVm, kill_and_massacre) {
    Code loop, killer, self, mass;
    ins2(loop, 4, LFR, 0, 0); ret(loop);
    ins2(killer, 15, SFR, 0, 0); psh(killer, 1); ret(killer);
    ins2(self, 15, SFR, 0, 2); psh(self, 1); ret(self);
    ins(mass, 54, NUL); ret(mass);
    Env env({Obj{{Fn{loop, 0, 0x55}, Fn{killer}, Fn{self, 0, 0x55}, Fn{mass}}}});
    auto* a = env.thread(0);
    auto* b = env.thread(0);
    auto* k = env.thread(1);
    (void)a;
    (void)b;
    // KIL SFR deletes every other thread whose function has the same short name.
    CHECK_TRUE(env.vm.run_thread(*k));
    CHECK_EQ(env.inst->threads.size(), std::size_t{1});
    // A thread killing its own function is told to die but not deleted inside.
    env.thread(0);
    auto* s = env.thread(2);
    CHECK_TRUE(env.vm.run_thread(*s));
    CHECK_EQ(env.depth(s), 0u);  // stopped at KIL, before the push
    CHECK_EQ(env.inst->threads.size(), std::size_t{2});
    // Opcode 54 with no operand deletes every other thread and kills the caller.
    env.thread(0);
    env.thread(0);
    auto* m = env.thread(3);
    CHECK_TRUE(env.vm.run_thread(*m));
    CHECK_EQ(env.inst->threads.size(), std::size_t{1});
    CHECK_TRUE(env.inst->threads.front().get() == m);
    // KIL with no operand ends the thread.
    Code k0;
    ins(k0, 15, NUL);
    psh(k0, 1);
    ret(k0);
    Env env2({Obj{{Fn{k0}}}});
    auto* t = env2.thread(0);
    CHECK_TRUE(env2.vm.run_thread(*t));
    CHECK_EQ(env2.depth(t), 0u);
}

OPENUSM_TEST(ChuckVm, events_and_signals) {
    std::vector<EventCallbackRequest> callbacks;
    std::vector<std::pair<std::uint32_t, Address>> raised;
    Host host;
    host.resolve_signal = [](const std::string& name) -> std::optional<std::uint32_t> {
        if (name == "hit") return 1234u;
        return std::nullopt;
    };
    // The parameters are popped stack bytes: the host must copy them at once.
    Vm* vm_of_env = nullptr;
    std::vector<float> parameters;
    host.create_event_callback = [&](const EventCallbackRequest& r) {
        callbacks.push_back(r);
        std::uint32_t p = 0;
        vm_of_env->memory().read_u32(r.parameters, p);
        parameters.push_back(flt(p));
    };
    host.raise_event = [&](Thread&, std::uint32_t sig, ArgType, Address target) { raised.emplace_back(sig, target); };
    Code c0, c1;
    psh(c0, 77); psh(c0, 5); ins2(c0, 29, SDR, 0, 12); ins2(c0, 43, SFR, 0, 1);
    ins2(c0, 47, SIG, 0, 0); ins2(c0, 29, SDR, 0, 12); ins2(c0, 47, PSIG, 0, 0);
    ins2(c0, 29, SIG, 0, 0); psh(c0, 3); ins2(c0, 29, PSIG, 0, 0);
    ins2(c0, 47, SIG, 1, 0); ret(c0);
    ret(c1);
    Env env({Obj{{Fn{c0}, Fn{c1, 4}}}}, {"hit", "miss"}, host);
    vm_of_env = &env.vm;
    env.vm.memory().write_u32(env.statics() + 12, env.inst->object_address);
    auto* t = env.thread(0);
    CHECK_FALSE(env.vm.run_thread(*t));  // "miss" has no signal
    CHECK_TRUE(t->state == Thread::State::BlockedOnHost);
    CHECK_EQ(callbacks.size(), std::size_t{1});
    CHECK_EQ(callbacks[0].signal, bits(77));
    CHECK_EQ(callbacks[0].target_instance, env.inst->object_address);
    CHECK_EQ(callbacks[0].parameter_bytes, 4u);
    CHECK_EQ(parameters.size(), std::size_t{1});
    CHECK_EQ(parameters[0], 5.0f);
    CHECK_EQ(callbacks[0].parameters, t->stack_base + 4);
    CHECK_EQ(raised.size(), std::size_t{2});
    CHECK_EQ(raised[0].first, 1234u);
    CHECK_EQ(raised[0].second, 0u);
    CHECK_EQ(raised[1].second, env.inst->object_address);
    CHECK_EQ(t->signal_source, bits(3));
    CHECK_EQ(env.top_u32(t), 1234u);
    CHECK_EQ(env.depth(t), 8u);
}

OPENUSM_TEST(ChuckVm, global_variables_link_lazily) {
    Code c;
    ins2(c, 29, GV, 4, 1);
    ins2(c, 29, GV, 0, 0);
    ins(c, 0, NUL);
    ret(c);
    Env env({Obj{{Fn{c}}}});
    auto* t = env.thread(0);
    CHECK_FALSE(env.vm.run_thread(*t));
    CHECK_TRUE(t->state == Thread::State::BlockedOnHost);
    GlobalVariableBlock game, shared;
    game.game = true;
    game.initial.assign(8, 0);
    const auto b = bits(2.5f);
    std::memcpy(game.initial.data() + 4, &b, 4);
    shared.initial.assign(4, 0);
    const auto s = bits(1.0f);
    std::memcpy(shared.initial.data(), &s, 4);
    env.vm.set_global_variables(game);
    env.vm.set_global_variables(shared);
    CHECK_TRUE(env.vm.run_thread(*t));
    CHECK_EQ(env.top(t), 3.5f);
}

OPENUSM_TEST(ChuckVm, first_run_links_and_constructors) {
    Code ctor0, ctor1, builder;
    ret(ctor0);
    ins2(ctor1, 28, SDR, 0, 16);  // constructor stores its parameter to global static +16
    ret(ctor1);
    psh(builder, 8);
    ret(builder);
    Obj global{{Fn{ctor0, 4}}, 1, 0, std::vector<std::uint8_t>(20, 0xEE)};
    Obj other{{Fn{ctor1, 8}}, 0, 4, {}};
    std::vector<LinkRecordImage> links(4);
    links[0].kind = -1; links[0].object = 1; links[0].static_offset = 0; links[0].instance_name = 0x51;
    links[1].kind = -4; links[1].object = 1; links[1].static_offset = 4; links[1].value = 0x1234;
    links[2].kind = 0;  links[2].object = 1; links[2].static_offset = 8;
    links[3].kind = -2; links[3].object = 1; links[3].static_offset = 12; links[3].instance_name = 0x52;
    Vm vm;
    auto exe = *vm.load(build({global, other}, {"name"}, links, {Fn{builder}}));
    auto& g = *exe->objects[0];
    CHECK_TRUE(g.global_instance != nullptr);
    CHECK_EQ(g.global_instance->name, retail_hash("__auto"));
    vm.run_frame(1.0f / 30.0f);
    std::uint32_t v = 0;
    vm.memory().read_u32(g.static_data + 0, v);
    auto* made = vm.instance_at(v);
    CHECK_TRUE(made != nullptr);
    CHECK_EQ(made->name, 0x51u);
    vm.memory().read_u32(g.static_data + 4, v);
    CHECK_EQ(v, 0x1234u);
    vm.memory().read_u32(g.static_data + 8, v);
    CHECK_EQ(vm.memory().read_string(v).value_or("?"), std::string("name"));
    vm.memory().read_u32(g.static_data + 12, v);
    CHECK_TRUE(vm.instance_at(v) != nullptr);
    CHECK_EQ(vm.instance_at(v)->flags & 4u, 4u);  // 0x5AB030 sets bit 2
    CHECK_TRUE(vm.instance_at(v)->threads.empty());
    vm.memory().read_u32(g.static_data + 16, v);
    CHECK_EQ(flt(v), 8.0f);  // builder output reached the constructor
    CHECK_TRUE(made->threads.empty());
    CHECK_TRUE(vm.faults().empty());
}

OPENUSM_TEST(ChuckVm, faults_are_reported_not_silent) {
    Code spin;
    ins1(spin, 3, PCR, -4);
    Vm::Config config;
    config.instruction_budget = 100;
    Env env({Obj{{Fn{spin}}}}, {}, {}, config);
    auto* t = env.thread(0);
    CHECK_FALSE(env.vm.run_thread(*t));
    CHECK_TRUE(t->state == Thread::State::Faulted);
    Code bounded;
    psh(bounded, 4);
    const auto next_word = bounded.size();
    ret(bounded);
    config.instruction_budget = 1;
    Env limited({Obj{{Fn{bounded}}}}, {}, {}, config);
    auto* limited_thread = limited.thread(0);
    CHECK_FALSE(limited.vm.run_thread(*limited_thread));
    CHECK_TRUE(limited_thread->pc && *limited_thread->pc == next_word);
    CHECK_EQ(limited.vm.faults().size(), std::size_t{1});
    CHECK_EQ(limited.vm.faults().front().word, next_word);
    CHECK_FALSE(limited.vm.run_thread(*limited_thread));
    CHECK_EQ(limited.vm.faults().size(), std::size_t{1});
    Code under;
    ins(under, 0, NUL);
    ret(under);
    Env env2({Obj{{Fn{under}}}});
    auto* t2 = env2.thread(0);
    CHECK_FALSE(env2.vm.run_thread(*t2));
    CHECK_TRUE(t2->state == Thread::State::Faulted);
    // Inert opcodes still consume their operands.
    Code inert;
    psh(inert, 4);
    ins2(inert, 60, NUM, 0x7F, 0x7F);
    ins(inert, 25, NUL);
    ret(inert);
    CHECK_EQ(eval(inert), 4.0f);
}

OPENUSM_TEST(ChuckVm, memory_copies_like_rep_movs) {
    Memory m;
    const auto base = m.map(16, Memory::Kind::Host, "t");
    for (std::uint8_t i = 0; i < 8; ++i) *m.bytes(base + i, 1) = i;
    CHECK_TRUE(m.movs(base + 1, base, 8));
    const std::uint8_t expected[9] = {0, 0, 1, 2, 3, 3, 5, 6, 7};
    CHECK_BYTES_EQ_PTR(m.bytes(base, 9), expected, 9);
    CHECK_FALSE(m.movs(base + 12, base, 8));  // crosses the end of the region
    CHECK_TRUE(m.region_of(base + 16) == nullptr);
}

// ---------------------------------------------------------------------------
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

OPENUSM_TEST(ChuckVmCorpus, mission_initialisation_runs_until_natives) {
    const char* root_env = std::getenv("OPENUSM_CORPUS");
    if (!root_env || !*root_env) SKIP_AT("set OPENUSM_CORPUS to run mission scripts on the CHUCK VM");
    const std::string root = root_env;

    const auto table = generic_payload(root + "/CITY_ARENA.PCPACK", retail_hash("all_slc_functions_mac"), std::nullopt);
    CHECK_TRUE(table.has_value());
    const auto library = parse_library_table(table->bytes.data(), table->bytes.size());
    CHECK_OK(library, "all_slc_functions_mac");
    std::size_t library_total = 0;
    for (const auto& c : *library) library_total += c.size();
    const auto gv = generic_payload(root + "/GAME.PCPACK", retail_hash("master"), 42u);
    const auto sv = generic_payload(root + "/GAME.PCPACK", retail_hash("master"), 43u);
    CHECK_TRUE(gv && sv);
    const auto game = parse_global_variable_block(gv->bytes.data(), gv->bytes.size());
    const auto shared = parse_global_variable_block(sv->bytes.data(), sv->bytes.size());
    CHECK_OK(game, "script_gv master");
    CHECK_OK(shared, "script_sv master");
    CHECK_TRUE(game->game);
    CHECK_FALSE(shared->game);

    const std::vector<std::string> missions = {
        "S01_FATHERS_PRIDE", "S02_WORKOUT", "S03_RHINO_RAMPAGE_ENC", "S04_RHINO_BEATDOWN", "S05_SKY_CHASE",
        "S06_SKYSCRAPER_BATTLE", "S07_GG_VS_SPIDEY", "S08_CLASS_TRIP", "S10_SPIDEY_VS_SABLE", "S11_DEFEND_SABLE",
        "S13_FINAL_BATTLE", "V01_FEEDING_TIME", "V02_WOLVERINE", "V03_THROW_DOWN", "V07_ELECTRO_CHASE",
        "V08_ELECTRO_FINALE", "V09_GREAT_ESCAPE", "V10_BEETLE_BATTLE", "V12_VENVSCAR", "CREDITS"};
    std::map<std::pair<std::uint16_t, std::uint16_t>, std::set<std::string>> first_needed;
    std::map<std::pair<std::uint16_t, std::uint16_t>, std::uint32_t> table_word;
    std::size_t loaded = 0, total_faults = 0;
    for (const auto& mission : missions) {
        const auto payload = generic_payload(root + "/PK_" + mission + ".PCPACK", retail_hash(mission.c_str()), 15u);
        CHECK_MSG(payload.has_value(), mission);
        auto image = parse_program_image(payload->bytes.data(), payload->bytes.size());
        CHECK_OK(image, mission);
        Vm vm;
        vm.set_library(*library);
        vm.set_global_variables(*game);
        vm.set_global_variables(*shared);
        const auto exe = vm.load(std::move(*image));
        CHECK_OK(exe, mission);
        ++loaded;
        for (int frame = 0; frame < 4; ++frame) vm.run_frame(1.0f / 30.0f);
        std::size_t threads = 0, blocked = 0, faulted = 0, instances = 0;
        std::map<std::string, std::size_t> reasons;
        for (const auto& object : (*exe)->objects)
            for (const auto& instance : object->instances) {
                ++instances;
                for (const auto& t : instance->threads) {
                    ++threads;
                    if (t->state == Thread::State::BlockedOnHost) {
                        ++blocked;
                        ++reasons[t->fault.rfind("unbound native", 0) == 0 ? std::string("unbound native") : t->fault];
                    }
                    if (t->state == Thread::State::Faulted) ++faulted;
                }
            }
        for (const auto& f : vm.faults())
            std::printf("    [chuck] %s fault fn=0x%08X word=%zu: %s\n", mission.c_str(), f.function, f.word,
                        f.reason.c_str());
        total_faults += vm.faults().size();
        std::printf("    [chuck] %-24s instances=%zu threads=%zu blocked=%zu faulted=%zu unbound_natives=%zu", mission.c_str(),
                    instances, threads, blocked, faulted, vm.unbound_natives().size());
        for (const auto& [why, n] : reasons) std::printf(" [%s x%zu]", why.c_str(), n);
        std::printf("\n");
        for (const auto& u : vm.unbound_natives()) {
            first_needed[{u.library_class, u.slot}].insert(mission);
            if (u.table_word) table_word[{u.library_class, u.slot}] = *u.table_word;
        }
        CHECK_MSG(threads > 0 && blocked > 0, mission + " did not reach a native");
    }
    CHECK_EQ(loaded, missions.size());
    CHECK_EQ(total_faults, std::size_t{0});
    std::vector<std::pair<std::size_t, std::pair<std::uint16_t, std::uint16_t>>> ranked;
    for (const auto& [key, set] : first_needed) ranked.emplace_back(set.size(), key);
    std::sort(ranked.begin(), ranked.end(), [](const auto& a, const auto& b) {
        return a.first != b.first ? a.first > b.first : a.second < b.second;
    });
    std::printf("    [chuck] library: %zu classes, %zu natives; %zu distinct natives block %zu missions' first frames\n",
                library->size(), library_total, ranked.size(), missions.size());
    std::printf("    [chuck] SLF_LIST counts=");
    for (const auto& c : *library) std::printf("%zu,", c.size());
    std::printf("\n");
    for (const auto& [count, key] : ranked) {
        const auto word = table_word.count(key) ? table_word[key] : 0u;
        std::printf("    [chuck]   class %u slot %u (SLF word 0x%08X) : %zu missions\n", key.first, key.second, word,
                    count);
    }
}

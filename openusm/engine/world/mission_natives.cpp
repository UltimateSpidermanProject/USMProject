#include "world/mission_natives.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <limits>
#include <map>
#include <memory>
#include <vector>

#include "core/retail_string_hash.h"
#include "format/generic_mash_header.h"

// Retail operator() of each native (vtable slot 1), USM.exe PC 2005:
//   wait_frame()                       0x663110
//   hero()                             0x67BBA0
//   initialize_encounter_object()      0x664490
//   timer_widget_set_time(num)         0x672890
//   blackscreen_on(num)                0x673800
//   blackscreen_off(num)               0x673850
//   create_debug_menu_entry(str)       0x67C1E0
//   create_entity(str)                 0x67BC10
//   create_entity(str,str)             0x67BD40
//   create_entity_list()               0x6860D0
//   freeze_hero(num)                   0x679A50
//   set_time_of_day(num)               0x6640E0
//   entity::set_rel_position(vector3d) 0x67AFF0
//   vector3d::vector3d(num,num,num)    0x6794B0
//   district::district(str)            0x6785A0
//   destroy_entity(entity)             0x67C010
//   enable_mini_map(num)               0x672B60
//   get_time_of_day()                  0x664150
//   float_random(num)                  0x663300
//   create_cut_scene(str)              0x670AF0
//   end_cut_scenes()                   0x670C80
//   is_cut_scene_playing()             0x670CA0
//   cut_scene::wait_play()             0x670CF0
//   cut_scene::wait_play(entity_list)  0x670D40

namespace openusm::world {

using chuck::NativeContext;
using chuck::NativeEntry;

float blackscreen_on_argument(float seconds) noexcept {
    // fcomp [0x89BCA8] (0.07f); `test ah,0x41; jne` takes the 0.0 path when
    // C0 or C3 is set: less, equal, or unordered.
    return seconds > 0.07f ? seconds : 0.0f;
}

void MissionFade::on(float seconds) noexcept {
    if (state_ == State::Black || state_ == State::Loading) return;
    state_ = State::Darkening;
    if (seconds > 0) rate_ = 1.0f/seconds;
    else {
        alpha_ = 1;
        rate_ = std::numeric_limits<float>::max();
    }
}

void MissionFade::off(float seconds) noexcept {
    if (state_ == State::Clear) return;
    state_ = State::Revealing;
    if (seconds > 0) rate_ = -1.0f/seconds;
    else {
        alpha_ = 0;
        rate_ = -std::numeric_limits<float>::max();
    }
    // 0x5BAC00, constants 0x89130C and 0x3F75F5F6.
    if (alpha_ >= 250.0f/255.0f) alpha_ = 245.0f/255.0f;
}

void MissionFade::advance(float dt) noexcept {
    // 0x5E172A..0x5E17B0: transition only after crossing the boundary.
    if (!(dt > 0) || !std::isfinite(dt)) return;
    alpha_ += dt*rate_;
    if (alpha_ < 0) {
        alpha_ = rate_ = 0;
        if (state_ == State::Revealing) state_ = State::Clear;
    } else if (alpha_ > 1) {
        alpha_ = 1;
        rate_ = 0;
        if (state_ == State::Darkening) state_ = State::Black;
    }
}

std::uint8_t MissionFade::opacity() const noexcept {
    // 0x5BAE20..0x5BAE8A: truncate, then saturate the last four levels.
    if (alpha_ < 0.0001f) return 0;
    const auto value = static_cast<unsigned>(static_cast<double>(alpha_)*255.0);
    return static_cast<std::uint8_t>(value > 250 ? 255 : value);
}

bool freeze_hero_argument(float value) noexcept {
    // fld 0.0; fld num; fucompp; `test ah,0x44; jnp` -> false only when C3
    // alone is set (equal). Unordered sets C3 and C2, so NaN freezes.
    return !(value == 0.0f);
}

std::int32_t retail_ftol(float value) noexcept {
    // _ftol 0x822160: fistp QWORD after forcing truncation; low dword. NaN and
    // |x| >= 2^63 store the integer indefinite 0x8000000000000000 -> 0.
    const double v = value;
    if (std::isnan(v) || v >= 9223372036854775808.0 || v < -9223372036854775808.0) return 0;
    const auto wide = static_cast<std::int64_t>(std::trunc(v));
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(static_cast<std::uint64_t>(wide)));
}

float timer_widget_clamp(float seconds, float max_seconds) noexcept {
    // 0x615BF0: +0x24 = t; fcomp 0.0 `test ah,5; jp`: below zero (C0 only)
    // stores 0 and returns; otherwise fcomp [+0x2C] `test ah,0x41; jne`
    // stores max only when t > max (no flag set). NaN sets C0|C2|C3 and
    // survives both tests unchanged.
    if (seconds < 0.0f) return 0.0f;
    if (seconds > max_seconds) return max_seconds;
    return seconds;
}

std::uint32_t script_string_hash(const std::optional<std::string>& text) noexcept {
    // string_hash(0, s, 0) 0x547A00 -> 0x542710: an empty string is 0
    // without hashing; a null pointer leaves 0.
    if (!text || text->empty()) return 0;
    return retail_hash(*text);
}

std::string cut_scene_resource_name(const std::string& s) {
    // 0x41FD30 is rfind(ch, start), start -1 meaning "from the end".
    const auto rfind = [&](char ch, long start) -> long {
        if (s.empty()) return -1;
        long i = start < 0 ? static_cast<long>(s.size()) - 1 : start;
        for (; i >= 0; --i)
            if (s[static_cast<std::size_t>(i)] == ch) return i;
        return -1;
    };
    const long slash = rfind('\\', -1);
    const long first = slash < 0 ? 0 : slash + 1;
    const long dot = rfind('.', -1);
    if (dot >= 0) {
        const long previous = rfind('.', dot - 1);
        if (previous < 0 || previous + 1 != dot) {
            // name = substr(first, dot - first); a dot inside the directory
            // part gives a negative length (INFERENCE: treated as empty).
            if (dot <= first) return std::string();
            return s.substr(static_cast<std::size_t>(first), static_cast<std::size_t>(dot - first));
        }
    }
    return s.substr(static_cast<std::size_t>(first));
}

float float_random_value(std::int32_t rand_value, float scale) noexcept {
    // fild rand; fmul dword [0x87E690]; fmul dword num; fstp dword.
    const long double v = static_cast<long double>(rand_value) * static_cast<long double>(3.0518509447574615e-05f) *
                          static_cast<long double>(scale);
    return static_cast<float>(v);
}

NativeCaller native_caller(const chuck::Thread& thread) {
    NativeCaller caller;
    caller.thread_tag = thread.tag;
    const chuck::Executable* exe = nullptr;
    if (thread.instance && thread.instance->object) exe = thread.instance->object->executable;
    if (!exe) exe = thread.function.executable;
    if (exe) caller.executable = exe->image.name;
    // 0x59F2C0: the function holding the PC (0x59ED70), else the thread's
    // entry function (+0x10); its owner script_object's name.
    const chuck::Executable* code = thread.function.executable;
    if (code && thread.pc) {
        for (const auto& f : code->image.script.functions) {
            if (*thread.pc >= f.first_word && *thread.pc < f.first_word + f.word_count) {
                caller.object_name = f.owner;
                return caller;
            }
        }
    }
    if (code && thread.function.index < code->image.script.functions.size())
        caller.object_name = thread.function.function().owner;
    return caller;
}

namespace {

// A str argument: the cell holds a pointer into VM memory. 0 is a null
// string_hash source; anything else must be a mapped string.
bool pop_str_cell(NativeContext& n, std::optional<std::string>& out) {
    const auto cell = n.pop_u32();
    if (!cell) return false;
    if (*cell == 0) {
        out.reset();
        return true;
    }
    out = n.vm().memory().read_string(*cell);
    if (!out) {
        n.fail("str argument is not a mapped string");
        return false;
    }
    return true;
}


std::uint32_t u32_le(const std::vector<std::uint8_t>& b, std::size_t o) {
    std::uint32_t v = 0;
    std::memcpy(&v, b.data() + o, 4);
    return v;
}

float f32_bits(std::uint32_t bits) {
    float f;
    std::memcpy(&f, &bits, 4);
    return f;
}

std::uint32_t bits_f32(float f) {
    std::uint32_t b;
    std::memcpy(&b, &f, 4);
    return b;
}

// 0x48A720 (args x, z): |z| < 0.001 -> (|x| < 0.001 -> 0, x > 0 -> pi/2,
// else -pi/2); otherwise atan2(x, z).
float retail_xz_angle(float x, float z) {
    if (std::fabs(z) < 0.001f) {
        if (std::fabs(x) < 0.001f) return 0.0f;
        return x > 0.0f ? 1.5707964f : -1.5707964f;
    }
    return std::atan2(x, z);
}

// 0x4BAB00 -> 0x415A30: row-vector product a * b.
std::array<float, 16> mat_mul(const std::array<float, 16>& a, const std::array<float, 16>& b) {
    std::array<float, 16> r{};
    for (std::size_t i = 0; i < 4; ++i)
        for (std::size_t j = 0; j < 4; ++j)
            r[i * 4 + j] = a[i * 4 + 0] * b[0 * 4 + j] + a[i * 4 + 1] * b[1 * 4 + j] + a[i * 4 + 2] * b[2 * 4 + j] +
                           a[i * 4 + 3] * b[3 * 4 + j];
    return r;
}

// One parsed script_instance_info row and the byte offset of each
// initializer value (types 0/3/4 and their 0x8000 forms), in row order.
struct InfoRow {
    std::uint32_t name_offset = 0;
    std::uint16_t field = 0;
    std::uint8_t parent = 0xFF, count = 0;
};
struct InfoArg {
    std::uint16_t field = 0, type = 0;
    std::uint32_t value = 0;
    std::size_t blob = 0;  // offset of the fixed-up value, when it has one
};
struct ParsedInfo {
    std::vector<InfoRow> rows;
    std::vector<InfoArg> args;
    std::size_t strings = 0, string_bytes = 0;
};

std::optional<ParsedInfo> parse_info(const std::vector<std::uint8_t>& b) {
    const auto header = mash::parse_generic_mash_header(b.data(), b.size(), 0);
    if (!header || header->field_8 < 0x28 || static_cast<std::size_t>(header->field_8) > b.size()) return std::nullopt;
    const std::size_t end = static_cast<std::size_t>(header->field_8);
    const auto rows_word = u32_le(b, 0x14), args_word = u32_le(b, 0x1C);
    if (rows_word >> 16 != 0x100 || args_word >> 16 != 0x100) return std::nullopt;
    ParsedInfo p;
    const std::size_t n = rows_word & 0xFFFF, na = args_word & 0xFFFF;
    const std::size_t arg_rows = 0x28 + n * 12;
    std::size_t blob = arg_rows + na * 8;
    if (blob > end) return std::nullopt;
    for (std::size_t i = 0; i < n; ++i) {
        const auto link = u32_le(b, 0x28 + i * 12 + 8);
        p.rows.push_back({u32_le(b, 0x28 + i * 12), static_cast<std::uint16_t>(link),
                          static_cast<std::uint8_t>(link >> 16), static_cast<std::uint8_t>(link >> 24)});
    }
    for (std::size_t j = 0; j < na; ++j) {
        const auto key = u32_le(b, arg_rows + j * 8);
        InfoArg a{static_cast<std::uint16_t>(key), static_cast<std::uint16_t>(key >> 16), u32_le(b, arg_rows + j * 8 + 4), 0};
        std::size_t size = 0;
        switch (a.type & 0xFF) {
            case 0: size = 4; break;
            case 3: size = 12; break;
            case 4: size = 16; break;
            default: break;
        }
        if (size) {
            blob = (blob + 3) & ~std::size_t{3};
            a.blob = blob;
            blob += size;
            if (blob > end) return std::nullopt;
        }
        p.args.push_back(a);
    }
    p.strings = (blob + 3) & ~std::size_t{3};
    p.string_bytes = u32_le(b, 0x24);
    if (p.strings > end || p.string_bytes > end - p.strings) return std::nullopt;
    for (const auto& r : p.rows)
        if (r.name_offset >= p.string_bytes) return std::nullopt;
    return p;
}

std::string info_string(const std::vector<std::uint8_t>& b, const ParsedInfo& p, std::uint32_t offset) {
    if (offset >= p.string_bytes) return {};
    const char* s = reinterpret_cast<const char*>(b.data() + p.strings + offset);
    const void* nul = std::memchr(s, 0, p.string_bytes - offset);
    return std::string(s, nul ? static_cast<std::size_t>(static_cast<const char*>(nul) - s) : p.string_bytes - offset);
}

}  // namespace

std::uint32_t retail_signal_hash(const std::string& signal_name) noexcept {
    const auto colon = signal_name.rfind(':');
    return script_string_hash(colon == std::string::npos ? signal_name : signal_name.substr(colon + 1));
}

std::array<float, 3> transform_point(const std::array<float, 3>& p, const std::array<float, 16>& m) noexcept {
    // 0x5BD230: out[k] = ((m[8+k]*z + m[4+k]*y) + m[k]*x) + m[12+k].
    std::array<float, 3> r{};
    for (std::size_t k = 0; k < 3; ++k) r[k] = ((m[8 + k] * p[2] + m[4 + k] * p[1]) + m[k] * p[0]) + m[12 + k];
    return r;
}

std::array<float, 4> compose_pose_with_po(const std::array<float, 4>& pose, const std::array<float, 16>& po) noexcept {
    // 0x64DE60: identity, then 0x5BD430(yaw) -> m00=cos, m02=sin, m20=-sin,
    // m22=cos; row 3 = pose xyz.
    const float c = std::cos(pose[3]), sn = std::sin(pose[3]);
    const std::array<float, 16> m{{c, 0, sn, 0, 0, 1, 0, 0, -sn, 0, c, 0, pose[0], pose[1], pose[2], 1}};
    const auto r = mat_mul(m, po);  // 0x4BAB00
    // 0x64DDB0: position = row 3; facing from row 2 (x, z), normalised when
    // x*x + z*z exceeds [0x86F854]; yaw = -angle(x, z).
    float x = r[8], z = r[10];
    const float len2 = x * x + z * z;
    if (len2 > 1e-10f) {
        const float inv = 1.0f / std::sqrt(len2);
        x *= inv;
        z *= inv;
    }
    return {r[12], r[13], r[14], -retail_xz_angle(x, z)};
}

InstanceInfoResult initialize_game_init_instances(chuck::Vm& vm, chuck::Executable& exe, const ScriptInstanceInfo& info,
                                                  std::uint32_t owner, MissionHost& host) {
    InstanceInfoResult result;
    const auto parsed = parse_info(info.bytes);
    if (!parsed) return result;
    result.parsed = true;
    const auto& b = info.bytes;
    const auto& p = *parsed;
    // The string table is the resource's own memory in retail; type-2 rows
    // store pointers into it, so it is mapped once for this application.
    const chuck::Address strings =
        vm.memory().map(p.string_bytes ? p.string_bytes : 1, chuck::Memory::Kind::StringTable, "script_instance_info strings");
    if (p.string_bytes) std::memcpy(vm.memory().bytes(strings, p.string_bytes), b.data() + p.strings, p.string_bytes);

    const auto find_object = [&](std::uint32_t name) -> chuck::Object* {  // 0x58F1C0(se, name)
        for (auto& o : exe.objects)
            if (o->image && o->image->name == name) return o.get();
        return nullptr;
    };
    static const std::uint32_t auto_name = retail_hash("_auto_inst_mjd");  // [0x88F8A4]
    std::vector<std::optional<chuck::Address>> data(p.rows.size());       // row +4

    // 0x5A3790(entry, data, strings, po).
    const auto apply = [&](const InfoArg& a, chuck::Address base) {
        auto& mem = vm.memory();
        const chuck::Address dest = base + a.field;
        const auto blob_u32 = [&](std::size_t k) { return u32_le(b, a.blob + 4 * k); };
        switch (a.type) {
            case 0: return mem.write_u32(dest, blob_u32(0));
            case 2: return mem.write_u32(dest, strings + a.value);
            case 3:
                return mem.write_u32(dest, blob_u32(0)) && mem.write_u32(dest + 4, blob_u32(1)) &&
                       mem.write_u32(dest + 8, blob_u32(2));
            case 4:
                return mem.write_u32(dest, blob_u32(0)) && mem.write_u32(dest + 4, blob_u32(1)) &&
                       mem.write_u32(dest + 8, blob_u32(2)) && mem.write_u32(dest + 12, blob_u32(3));
            case 5: {  // entity by name; not found -> fail, nothing written
                const auto handle = host.find_entity_by_name(script_string_hash(info_string(b, p, a.value)));
                return handle != 0 && mem.write_u32(dest, handle);
            }
            case 6:  // [0x95FF98]->0x54A170(name) +0x1C; no corpus row uses it (UNKNOWN subsystem): 0, fail
                mem.write_u32(dest, 0);
                return false;
            case 0x8003: {
                const auto r = transform_point({f32_bits(blob_u32(0)), f32_bits(blob_u32(1)), f32_bits(blob_u32(2))},
                                               info.mission_po);
                return mem.write_u32(dest, bits_f32(r[0])) && mem.write_u32(dest + 4, bits_f32(r[1])) &&
                       mem.write_u32(dest + 8, bits_f32(r[2]));
            }
            case 0x8004: {
                const auto r = compose_pose_with_po(
                    {f32_bits(blob_u32(0)), f32_bits(blob_u32(1)), f32_bits(blob_u32(2)), f32_bits(blob_u32(3))},
                    info.mission_po);
                return mem.write_u32(dest, bits_f32(r[0])) && mem.write_u32(dest + 4, bits_f32(r[1])) &&
                       mem.write_u32(dest + 8, bits_f32(r[2])) && mem.write_u32(dest + 12, bits_f32(r[3]));
            }
            default: return false;  // type 1 and anything else
        }
    };
    const auto new_child = [&](std::size_t i, chuck::Object& object) -> chuck::Instance* {
        auto* inst = vm.add_plain_instance(object, auto_name);  // 0x5AB0B0
        const auto parent = p.rows[i].parent;
        // parent row +4 + field = instance; an uninitialised parent row would
        // be a stray retail write (not reproduced).
        if (parent < data.size() && data[parent]) vm.memory().write_u32(*data[parent] + p.rows[i].field, inst->object_address);
        ++result.children;
        return inst;
    };

    std::size_t arg = 0;
    for (std::size_t i = 0; i < p.rows.size(); ++i) {
        const auto& r = p.rows[i];
        const std::uint32_t name = script_string_hash(info_string(b, p, r.name_offset));
        chuck::Instance* inst = nullptr;
        bool skip_advances = true;
        if (owner == 0) {
            // 0x5AB990: a failed lookup leaves `arg` where it is (retail
            // quirk: the next row then reads this row's initializers).
            skip_advances = false;
            if (auto* o = find_object(name)) {
                if (r.parent == 0xFF) {
                    if (!o->instances.empty()) inst = o->instances.front().get();  // [[obj+0x2C]]
                } else {
                    inst = new_child(i, *o);
                }
            }
        } else if (r.parent == 0xFF ? name == owner
                                    : (r.parent < p.rows.size() &&
                                       script_string_hash(info_string(b, p, p.rows[r.parent].name_offset)) == owner)) {
            // 0x5ABB00: only the owner's own row and its direct children.
            if (auto* o = find_object(name)) {
                if (r.parent == 0xFF) {
                    if (!o->instances.empty()) inst = o->instances.front().get();
                } else {
                    inst = new_child(i, *o);
                }
            }
        }
        if (!inst) {
            if (skip_advances) arg += r.count;
            continue;
        }
        if (r.parent == 0xFF) ++result.roots;
        data[i] = inst->data;  // row +4 = instance+0x14
        for (std::size_t k = 0; k < r.count; ++k, ++arg) {
            if (arg >= p.args.size()) break;
            if (apply(p.args[arg], inst->data)) ++result.rows_applied;
            else ++result.failed_rows;
        }
    }
    return result;
}

bool resident_world_library_call(const LibraryCall& call, std::vector<std::uint32_t>& results) {
    const auto is = [&call](const char* signature) { return std::strcmp(call.signature, signature) == 0; };
    const auto answer = [&results](float value) {
        if (!results.empty()) results[0] = bits_f32(value);
        return true;
    };
    // 0x6769B0: float(district+0xC0) for a known name, else 0.0.
    if (is("district_id(str)"))
        return answer(!call.strings.empty() && call.strings[0] && !call.strings[0]->empty() ? 1.0f : 0.0f);
    // 0x676AB0: (district+0x50 >> 4) & 1; 0x676190: the pack's pushed flag.
    if (is("is_district_loaded(num)") || is("is_pack_pushed(str)")) return answer(1.0f);
    // 0x66E1C0 entity::is_valid() / 0x67ECE0 sound_inst::is_valid(): a
    // non-null handle the host handed out stays alive (INFERENCE: nothing in
    // a resident world destroys it behind the script's back).
    if (is("is_valid()")) return answer(!call.args.empty() && call.args[0] != 0 ? 1.0f : 0.0f);
    return false;
}

const std::vector<EngineNative>& engine_natives() {
    // (class, slot) from SLF_LIST: each class's registration order in
    // 0x64EB60's constructors (class 7: 286 entries, the two that a plain
    // identifier scan misses are operator!=(entity) at 147 and
    // operator==(entity) at 148; both are bound natively below). pops/pushes
    // read from each operator()'s
    // `[vm_stack+0x184]` arithmetic. Only rows marked may_yield have an
    // `xor al,al` return; the rest always `mov al,1`.
    static const std::vector<EngineNative> table{
        // global functions
        {0, 113, "distance3d(vector3d,vector3d)", 0x672010, 6, 1, 0u, false},
        // N03: show_score_widget(num) 0x672520: pop num; IGO+0x50 score
        // widget 0x6283D0(num != 0.0). VMG_HOT_PURSUIT. VERIFIED (slot: the
        // SLF_LIST class-0 rank of the signature, registered at 0x65BEAA).
        {0, 340, "show_score_widget(num)", 0x672520, 1, 0, 0u, false},
        // N03: create_interaction(string_hash,num,str) 0x66FA00: pop this,
        // the hash, num and the .interact path (16 bytes); 0x4DAF20 adds the
        // interaction (ftol(num)). No push. Registered at 0x6587EC. INFERENCE:
        // class 4 = interactable_interface and slot 4 = its sorted rank
        // (S04 _s04_rhino_beatdown pushes ifc, hash, 2, 'rhinoattach.interact').
        {4, 4, "create_interaction(string_hash,num,str)", 0x66FA00, 4, 0, 8u, false},
        // N03: add_point_trigger(string_hash,num,vector3d,num) 0x66FBE0: pop
        // 0x1C bytes; 0x4D3D60(hash, ftol(num) != 0, vector, radius). No push.
        // Registered at 0x65878A (rank 2 of the same sorted class; S04 pushes
        // ifc, hash, 1, (0,2,-1.5), 3).
        {4, 2, "add_point_trigger(string_hash,num,vector3d,num)", 0x66FBE0, 7, 0, 0u, false},
        // N03: set_score_widget_score(num) 0x672570: pop num; IGO+0x50
        // 0x615CF0(ftol(num)). VMG_HOT_PURSUIT. Registered at 0x65B96A.
        {0, 316, "set_score_widget_score(num)", 0x672570, 1, 0, 0u, false},
        {0, 116, "distance_chase_widget_turn_on(num,num)", 0x672980, 2, 0, 0u, false},
        {0, 331, "set_traffic_model_usage(num,num)", 0x677840, 2, 0, 0u, false},
        {0, 332, "set_vibration_resume(num)", 0x67A5B0, 1, 0, 0u, false},
        {0, 432, "turn_off_boss_health()", 0x672B00, 0, 0, 0u, false},
        {0, 438, "turn_on_third_party_health(num,entity)", 0x680090, 2, 0, 0u, false},
        {0, 284, "remove_glass_house(str)", 0x6623A0, 1, 0, 1u, false},
        {0, 79, "create_trigger(entity,num)", 0x67FC50, 2, 1, 0u, false},
        {0, 128, "enable_controls(num)", 0x673AF0, 1, 0, 0u, false},
        {0, 6, "add_civilian_info_entity(entity,num,num,num)", 0x6810F0, 4, 1, 0u, false},
        {0, 38, "clear_civilians_within_radius(vector3d,num)", 0x677930, 4, 0, 0u, false},
        {0, 46, "col_check(vector3d,vector3d,num)", 0x663770, 7, 1, 0u, false},
        {0, 177, "get_col_hit_norm()", 0x663990, 0, 3, 0u, false},
        {0, 258, "is_point_under_water(vector3d)", 0x664540, 3, 1, 0u, false},
        {0, 178, "get_col_hit_pos()", 0x663950, 0, 3, 0u, false},
        {0, 60, "create_entity_tracker(entity)", 0x677650, 1, 1, 0u, false},
        {0, 272, "pop_pack(str)", 0x680870, 1, 0, 1u, true},
        {0, 5, "add_civilian_info(vector3d,num,num,num)", 0x680FE0, 6, 1, 0u, false},
        {0, 83, "create_vector3d_list()", 0x685F20, 0, 1, 0u, false},
        {0, 127, "enable_civilians(num)", 0x677940, 1, 0, 0u, false},
        {0, 200, "get_mission_marker(num)", 0x682F10, 1, 3, 0u, false},
        {0, 214, "get_pack_size(str)", 0x676D70, 1, 1, 1u, false},
        // 0x676190: `xor al,al` before the push while the pack is pending.
        {0, 251, "is_pack_pushed(str)", 0x676190, 1, 1, 1u, true},
        {0, 279, "push_pack_into_district_slot(str)", 0x682B80, 1, 0, 1u, true},
        {0, 330, "set_traffic_density(num)", 0x677A10, 1, 0, 0u, false},
        {0, 352, "spiderman_camera_enable_combat(num)", 0x679640, 1, 0, 0u, false},
        {0, 415, "swap_hero_costume(str)", 0x676C50, 1, 0, 1u, true},
        {0, 13, "add_glass_house(str)", 0x6798A0, 1, 0, 1u, false},
        {0, 45, "clear_traffic_within_radius(vector3d,num)", 0x6778F0, 4, 0, 0u, false},
        {0, 54, "create_debug_menu_entry(str,str)", 0x678210, 2, 1, 3u, false},
        {0, 67, "create_polytube()", 0x680510, 0, 1, 0u, false},
        {0, 71, "create_sound_inst(str)", 0x67E920, 1, 1, 1u, false},
        {0, 80, "create_trigger(str,vector3d,num)", 0x67FB60, 5, 1, 1u, false},
        {0, 110, "disable_subtitles()", 0x6640B0, 0, 0, 0u, false},
        {0, 122, "district_id(str)", 0x6769B0, 1, 1, 1u, false},
        {0, 126, "enable_ai(num)", 0x662F90, 1, 0, 0u, false},
        {0, 136, "enable_physics(num)", 0x663020, 1, 0, 0u, false},
        {0, 140, "enable_subtitles()", 0x6640A0, 0, 0, 0u, false},
        {0, 142, "enable_traffic(num)", 0x6779C0, 1, 0, 0u, false},
        {0, 149, "entity_exists(str)", 0x668BF0, 1, 1, 1u, false},
        {0, 150, "entity_get_entity_tracker(entity)", 0x6697F0, 1, 1, 0u, false},
        {0, 151, "entity_has_entity_tracker(entity)", 0x669790, 1, 1, 0u, false},
        {0, 156, "find_entity(str)", 0x668B90, 1, 1, 1u, false},
        {0, 160, "find_trigger(str)", 0x67F900, 1, 1, 1u, false},
        {0, 173, "get_available_stack_size()", 0x676E30, 0, 1, 0u, false},
        {0, 219, "get_platform()", 0x661F20, 0, 1, 0u, false},
        {0, 223, "get_time_inc()", 0x6633B0, 0, 1, 0u, false},
        {0, 241, "is_district_loaded(num)", 0x676AB0, 1, 1, 0u, false},
        {0, 247, "is_mission_active()", 0x676F20, 0, 1, 0u, false},
        {0, 262, "lock_all_districts()", 0x676C10, 0, 0, 0u, false},
        // N17: the rest of the district/streamer natives (district_locks.h).
        {0, 263, "lock_district(num)", 0x676A70, 1, 0, 0u, false},
        {0, 164, "force_streamer_refresh()", 0x676B70, 0, 0, 0u, false},
        {0, 307, "set_max_streaming_distance(num)", 0x676B90, 1, 0, 0u, false},
        {0, 440, "unlock_all_exterior_districts()", 0x676C30, 0, 0, 0u, false},
        {0, 154, "find_district_for_point(vector3d)", 0x663560, 3, 1, 0u, false},
        {0, 157, "find_innermost_district(vector3d)", 0x6635A0, 3, 1, 0u, false},
        {0, 267, "malor(vector3d,num)", 0x664180, 4, 0, 0u, false},
        {0, 277, "purge_district(num)", 0x676BD0, 1, 0, 0u, false},
        {0, 278, "push_pack(str)", 0x680730, 1, 0, 1u, false},
        {0, 299, "set_dialog_box_flavor(num)", 0x673600, 1, 0, 0u, false},
        {0, 311, "set_mission_text_box_flavor(num)", 0x673640, 1, 0, 0u, false},
        {0, 313, "set_parking_density(num)", 0x677A40, 1, 0, 0u, false},
        {0, 350, "spiderman_camera_autocorrect(num)", 0x679000, 1, 0, 0u, false},
        {0, 414, "subtitle(num,num,num,num,num,num)", 0x673900, 6, 0, 0u, false},
        {0, 434, "turn_off_mission_text()", 0x673060, 0, 0, 0u, false},
        {0, 436, "turn_on_boss_health(num,entity)", 0x67FFF0, 2, 0, 0u, false},
        {0, 437, "turn_on_hero_health(num,entity)", 0x680040, 2, 0, 0u, false},
        // entity (class 7; `this` is the first cell)
        {7, 68, "get_abs_position()", 0x665260, 1, 3, 0u, false},
        {7, 72, "get_ai_param_int(str)", 0x669C70, 2, 1, 2u, false},
        {7, 83, "get_facing()", 0x6655B0, 1, 3, 0u, false},
        {7, 88, "get_ifc_num(str)", 0x67D3F0, 2, 1, 2u, false},
        {7, 173, "pre_roll(num)", 0x66F4F0, 2, 0, 0u, false},
        {7, 182, "reset_ai()", 0x669B30, 1, 0, 0u, false},
        {7, 192, "set_ai_param_int(str,num)", 0x67C660, 3, 0, 2u, false},
        {7, 200, "set_distance_clip(num)", 0x666D70, 2, 0, 0u, false},
        {7, 205, "set_ifc_num(str,num)", 0x67D4F0, 3, 0, 2u, false},
        {7, 237, "set_state(num,num)", 0x66F670, 3, 0, 0u, false},
        {7, 244, "set_visible(num)", 0x666A70, 2, 0, 0u, false},
        {7, 245, "set_visible_and_disable_fading(num)", 0x666B70, 2, 0, 0u, false},
        {7, 159, "physical_ifc_manage_standing(num)", 0x66C890, 2, 0, 0u, false},
        {7, 187, "set_ai_param_float(str,num)", 0x669F40, 3, 0, 2u, false},
        {7, 190, "set_ai_param_hash(str,str)", 0x66A080, 3, 0, 6u, false},
        {7, 218, "set_invulnerable(num)", 0x6666C0, 2, 0, 0u, false},
        {7, 221, "set_parent(entity)", 0x67AEF0, 2, 0, 0u, false},
        {7, 231, "set_render_color(vector3d)", 0x66BC20, 4, 0, 0u, false},
        {7, 247, "setup_tether(vector3d,num)", 0x66B540, 5, 0, 0u, false},
        {12, 7, "set_poi_icon(num)", 0x677480, 2, 0, 0u, false},
        {26, 12, "is_valid()", 0x67ECE0, 1, 1, 0u, false},
        // sound_inst::play / stop have an `xor al,al` (yield) return.
        {26, 13, "play(num)", 0x67F390, 2, 0, 0u, true},
        {26, 20, "stop(num)", 0x67F750, 2, 0, 0u, true},
        {38, 8, "size()", 0x680160, 1, 1, 0u, false},
        {7, 57, "disable_collisions()", 0x668F10, 1, 0, 0u, false},
        // Slots 104..128 are unshifted: their call sites push exactly the
        // signature (get_member("POLICE_GEAR"), ifl_lock(106.0), ifl_play()).
        {7, 104, "get_member(str)", 0x6682B0, 2, 1, 2u, false},
        {7, 109, "get_rel_position()", 0x6659B0, 1, 3, 0u, false},
        {7, 111, "get_render_alpha()", 0x66BF10, 1, 1, 0u, false},
        {7, 126, "ifl_lock(num)", 0x6695E0, 2, 0, 0u, false},
        {7, 128, "ifl_play()", 0x6696B0, 1, 0, 0u, false},
        // Slot 136: every candidate name (is_a_car .. is_visible, indices
        // 132..137) is a pop-1/push-1 predicate, so the contract is exact.
        {7, 136, "is_valid()", 0x66E1C0, 1, 1, 0u, false},
        {7, 137, "is_visible()", 0x6669F0, 1, 1, 0u, false},
        {7, 146, "neutral(entity)", 0x66F010, 2, 1, 0u, false},
        {7, 20, "ai_traffic_goto(vector3d,num,num,num)", 0x67DB00, 7, 0, 0u, false},
        {7, 224, "set_path_graph_start_node(num)", 0x67CE50, 2, 0, 0u, false},
        {23, 28, "set_material(str)", 0x6745D0, 2, 0, 2u, false},
        {0, 441, "unlock_district(num)", 0x676A30, 1, 0, 0u, false},
        {0, 36, "chase_cam()", 0x67BBD0, 0, 1, 0u, false},
        {0, 72, "create_stompable_music_sound_inst(str)", 0x67EA10, 1, 1, 1u, false},
        {0, 81, "create_trigger(vector3d,num)", 0x67FA80, 4, 1, 0u, false},
        {0, 114, "distance_chase_widget_set_pos(num)", 0x6729F0, 1, 0, 0u, false},
        {0, 411, "stop_all_sounds()", 0x66EC20, 0, 0, 0u, false},
        {0, 413, "stop_vibration()", 0x67A590, 0, 0, 0u, false},
        {0, 419, "timer_widget_set_count_up(num)", 0x6728F0, 1, 0, 0u, false},
        {0, 443, "vibrate_controller(num,num)", 0x67A510, 2, 0, 0u, false},
        // 0x66D320: the first entry starts the line and yields; recalls
        // yield until it ends, then push the result.
        {7, 26, "ai_wait_say_file(str,num,num)", 0x66D320, 4, 1, 2u, true, true},
        {7, 52, "create_interactable_ifc()", 0x66F7C0, 1, 1, 0u, false},
        {7, 166, "physical_ifc_start_prop_physics(vector3d,num)", 0x681800, 5, 0, 0u, false},
        {7, 210, "set_inode_param_entity(str,str,entity)", 0x67C890, 4, 0, 6u, false},
        {7, 211, "set_inode_param_float(str,str,num)", 0x66A6C0, 4, 0, 6u, false},
        {23, 35, "set_tiles_per_meter(num)", 0x674C40, 2, 0, 0u, false},
        {0, 341, "shut_up_all_ai_voice_boxes()", 0x66EC10, 0, 0, 0u, false},
        {0, 418, "timer_widget_get_time()", 0x6728C0, 0, 1, 0u, false},
        {0, 421, "timer_widget_start()", 0x672850, 0, 0, 0u, false},
        {7, 10, "ai_say_file(str,num,num)", 0x66D1F0, 4, 1, 2u, false},
        {7, 155, "physical_ifc_is_biped_physics_running()", 0x66C990, 1, 1, 0u, false},
        {7, 174, "push_ai_base_machine(str)", 0x66AD70, 2, 1, 2u, true},
        // N01: pop_ai_base_machine() 0x66AF20 (vtable 0x89B164): pop this;
        // unresolved -> push 0.0. First entry 0x6A1300(8) starts the pop
        // (false -> push 0.0, done) else yields; recall polls 0x68FB90 and
        // pushes 1.0 when it finished. S02 victim_run_away / stop_puppet.
        {7, 172, "pop_ai_base_machine()", 0x66AF20, 1, 1, 0u, true},
        // N01, stack effects read off each operator() (vm_stack+0x184
        // adjustments and stores):
        // get_render_color() 0x66BE20 pops this, pushes a vector3d (V01
        // take_out_the_garbage); create_physical_interface() 0x66C650 pops
        // this (V01 create_balloon_kid); timer_widget_stop() 0x672870,
        // distance_chase_widget_turn_off() 0x6729D0 and
        // spiderman_camera_clear_fixedstatic() 0x6795D0 take nothing;
        // get_current_view_cam_pos() 0x662930 pushes a vector3d;
        // trigger::contains(entity) 0x671470 pops 2, pushes 1;
        // trigger::get_triggered_ent() 0x67F8B0 pops 1, pushes 1;
        // interactable_interface::one_shot(string_hash) 0x66FAE0 pops 2;
        // entity::ai_traffic_spawn_near(vector3d) 0x67DB80 pops 4;
        // entity::ifl_damage_lock(num) 0x669560 pops 2;
        // entity::ai_wait_say_sound_group(str,num,num) 0x66DA20 pops 4,
        // pushes 1 and yields while the line plays (`xor al,al`).
        {7, 112, "get_render_color()", 0x66BE20, 1, 3, 0u, false},
        {7, 53, "create_physical_interface()", 0x66C650, 1, 0, 0u, false},
        {0, 422, "timer_widget_stop()", 0x672870, 0, 0, 0u, false},
        {0, 115, "distance_chase_widget_turn_off()", 0x6729D0, 0, 0, 0u, false},
        {0, 351, "spiderman_camera_clear_fixedstatic()", 0x6795D0, 0, 0, 0u, false},
        // N01: spiderman_camera_set_fixedstatic(vector3d,vector3d) 0x6795A0
        // pops 24 bytes (eye, target) and returns 1; it hands both to the
        // camera's +0x1A0 object through vtable +0x1C (0x4B32D0). V02's
        // start_track_and_field_battle (@22B2) calls it.
        {0, 354, "spiderman_camera_set_fixedstatic(vector3d,vector3d)", 0x6795A0, 6, 0, 0u, false},
        // N01: entity::get_interactable_ifc() 0x66F840 pops this and pushes
        // actor +0x80 (0 for a non-actor); entity::force_activate_interaction
        // (string_hash,interactable_interface) 0x67DFF0 pops 3 and calls
        // 0x4CF490 (world/interaction.h).
        {7, 97, "get_interactable_ifc()", 0x66F840, 1, 1, 0u, false},
        {7, 65, "force_activate_interaction(string_hash,interactable_interface)", 0x67DFF0, 3, 0, 0u, false},
        {0, 182, "get_current_view_cam_pos()", 0x662930, 0, 3, 0u, false},
        {34, 0, "contains(entity)", 0x671470, 2, 1, 0u, false},
        {34, 3, "get_triggered_ent()", 0x67F8B0, 1, 1, 0u, false},
        {4, 8, "one_shot(string_hash)", 0x66FAE0, 2, 0, 0u, false},
        {7, 24, "ai_traffic_spawn_near(vector3d)", 0x67DB80, 4, 0, 0u, false},
        {7, 125, "ifl_damage_lock(num)", 0x669560, 2, 0, 0u, false},
        {7, 29, "ai_wait_say_sound_group(str,num,num)", 0x66DA20, 4, 1, 2u, true},
        // destroy_threat_assessment_meter(tam) 0x678060 pops 1;
        // get_current_view_cam_z_facing() 0x6628D0 pushes a vector3d;
        // timer_widget_turn_off() 0x672830 takes nothing;
        // interactable_interface::nondirectional(string_hash) 0x66FB30 pops 2;
        // entity::ai_traffic_follow_vehicle(entity) 0x67DD70 pops 2;
        // entity::set_ifc_vec(str,vector3d) 0x67D6E0 pops 5;
        // entity::wait_translate(vector3d,num) 0x684120 pops 5, returns 0 on
        // its first entry and on each recall moves the rest of the vector
        // over the rest of the time (stored back in the argument cells)
        // until the time is under 1e-4 (0x8711FC).
        {0, 103, "destroy_threat_assessment_meter(tam)", 0x678060, 1, 0, 0u, false},
        {0, 185, "get_current_view_cam_z_facing()", 0x6628D0, 0, 3, 0u, false},
        {0, 423, "timer_widget_turn_off()", 0x672830, 0, 0, 0u, false},
        {0, 424, "timer_widget_turn_on()", 0x672810, 0, 0, 0u, false},
        {4, 7, "nondirectional(string_hash)", 0x66FB30, 2, 0, 0u, false},
        {7, 17, "ai_traffic_follow_vehicle(entity)", 0x67DD70, 2, 0, 0u, false},
        {7, 207, "set_ifc_vec(str,vector3d)", 0x67D6E0, 5, 0, 2u, false},
        {7, 279, "wait_translate(vector3d,num)", 0x684120, 5, 0, 0u, true, true},
        // angle_between(vector3d,vector3d) 0x672070 pops 6, pushes 1;
        // create_threat_assessment_meter() 0x678030 pushes 1;
        // entity::add_exclusive_interactor(string_hash,interactable_interface)
        // 0x67DF70 pops 3; entity::ai_traffic_follow_entity(entity,num)
        // 0x67DD10 pops 3; entity::enable_collisions(num) 0x66DE70 pops 2.
        {0, 20, "angle_between(vector3d,vector3d)", 0x672070, 6, 1, 0u, false},
        {0, 77, "create_threat_assessment_meter()", 0x678030, 0, 1, 0u, false},
        {7, 2, "add_exclusive_interactor(string_hash,interactable_interface)", 0x67DF70, 3, 0, 0u, false},
        {7, 16, "ai_traffic_follow_entity(entity,num)", 0x67DD10, 3, 0, 0u, false},
        {7, 62, "enable_collisions(num)", 0x66DE70, 2, 0, 0u, false},
        // create_polytube(str) 0x6805E0 pops 1, pushes 1; tam::set_type(num)
        // 0x6781D0 pops 2; interactable_interface::set_activation_button(
        // string_hash,num) 0x66FA80 pops 3; entity::
        // physical_ifc_is_prop_physics_running() 0x66E9F0 pops 1, pushes 1;
        // entity::get_ifc_vec(str) 0x67D5B0 pops 2, pushes 3; entity::
        // physical_ifc_stop_biped_physics() 0x66CAC0 and entity::
        // remove_vehicle_from_traffic_system() 0x67DE30 pop 1.
        {0, 68, "create_polytube(str)", 0x6805E0, 1, 1, 1u, false},
        {30, 3, "set_type(num)", 0x6781D0, 2, 0, 0u, false},
        {4, 9, "set_activation_button(string_hash,num)", 0x66FA80, 3, 0, 0u, false},
        {7, 158, "physical_ifc_is_prop_physics_running()", 0x66E9F0, 1, 1, 0u, false},
        {7, 90, "get_ifc_vec(str)", 0x67D5B0, 2, 3, 2u, false},
        {7, 167, "physical_ifc_stop_biped_physics()", 0x66CAC0, 1, 0, 0u, false},
        {7, 181, "remove_vehicle_from_traffic_system()", 0x67DE30, 1, 0, 0u, false},
        // polytube::set_force_start(num) 0x674550 pops 2; tam::set_entity(
        // entity) 0x6780B0 pops 2, tam::set_pos(vector3d) 0x678110 pops 4,
        // tam::set_state(num) 0x678180 pops 2; interactable_interface::
        // disable_interaction / enable_interaction(string_hash) 0x66F950 /
        // 0x66F900 pop 2; cos(num) 0x663F20 pops 1, pushes fcos; entity::
        // get_ai_param_float(str) 0x669BC0 pops 2, pushes 1;
        // spiderman_is_on_ground() 0x6792A0 pushes 1 (the hero's
        // locomotion +0x8C vtable +0x20, 0 without a hero).
        {23, 27, "set_force_start(num)", 0x674550, 2, 0, 0u, false},
        {30, 0, "set_entity(entity)", 0x6780B0, 2, 0, 0u, false},
        {30, 1, "set_pos(vector3d)", 0x678110, 4, 0, 0u, false},
        {30, 2, "set_state(num)", 0x678180, 2, 0, 0u, false},
        {4, 5, "disable_interaction(string_hash)", 0x66F950, 2, 0, 0u, false},
        {4, 6, "enable_interaction(string_hash)", 0x66F900, 2, 0, 0u, false},
        {0, 49, "cos(num)", 0x663F20, 1, 1, 0u, false},
        {7, 70, "get_ai_param_float(str)", 0x669BC0, 2, 1, 2u, false},
        {0, 372, "spiderman_is_on_ground()", 0x6792A0, 0, 1, 0u, false},
        // entity::physical_ifc_set_pendulum(entity,num) 0x66CD90 pops 3;
        // entity::get_district() 0x669710 pops 1, pushes the region holding
        // the entity (0x52DFF0), 0 for a null entity; destroy_entity_list(
        // entity_list) 0x686F10 pops 1; entity::
        // physical_ifc_cancel_all_velocity() 0x66C920 pops 1.
        {7, 163, "physical_ifc_set_pendulum(entity,num)", 0x66CD90, 3, 0, 0u, false},
        {7, 82, "get_district()", 0x669710, 1, 1, 0u, false},
        {0, 94, "destroy_entity_list(entity_list)", 0x686F10, 1, 0, 0u, false},
        {7, 151, "physical_ifc_cancel_all_velocity()", 0x66C920, 1, 0, 0u, false},
        // polytube::simulate_tether(entity,entity,num) 0x674EC0 pops 4.
        {23, 38, "simulate_tether(entity,entity,num)", 0x674EC0, 4, 0, 0u, false},
        // entity::physical_ifc_clear_pendulum() 0x66CEE0 pops 1; entity::
        // set_throwable(num) 0x666960 pops 2 (V01's beatdown, both no-ops
        // for the viewer's bodies).
        {7, 152, "physical_ifc_clear_pendulum()", 0x66CEE0, 1, 0, 0u, false},
        {7, 239, "set_throwable(num)", 0x666960, 2, 0, 0u, false},
        // polytube::simulate_slack(vector3d,vector3d,num) 0x674E60 pops 8
        // (add -0x20): the balloon's string, drawn by nothing in the viewer.
        {23, 37, "simulate_slack(vector3d,vector3d,num)", 0x674E60, 8, 0, 0u, false},
        {7, 240, "set_time_dilation(num)", 0x66C270, 2, 0, 0u, false},
        {7, 233, "set_scale(num)", 0x685B80, 2, 0, 0u, false},
        {7, 243, "set_velocity(vector3d)", 0x665E60, 4, 0, 0u, false},
        {7, 256, "wait_change_color(vector3d,vector3d,num)", 0x67B870, 8, 0, 0u, true, true},
        {7, 285, "was_occluded_last_frame()", 0x667AB0, 1, 1, 0u, false},
        {23, 20, "set_additive(num)", 0x6743F0, 2, 0, 0u, false},
        {23, 24, "set_control_pt(num,vector3d)", 0x6828D0, 5, 0, 0u, false},
        {0, 248, "is_mission_loading()", 0x676F60, 0, 1, 0u, false},
        {0, 368, "spiderman_is_crawling()", 0x679160, 0, 1, 0u, false},
        {7, 35, "apply_directed_damage_cat(num,vector3d,str,num)", 0x667190, 7, 0, 32u, false},
        {7, 228, "set_po_facing(vector3d)", 0x683240, 4, 0, 0u, false},
        {23, 10, "get_num_control_pts()", 0x6803A0, 1, 1, 0u, false},
        {25, 1, "clear_callbacks()", 0x67E800, 1, 0, 0u, false},
        {0, 274, "pre_roll_all_pfx(num)", 0x664510, 1, 0, 0u, false},
        {0, 22, "apply_radius_damage(vector3d,num,num,num,num)", 0x6633E0, 7, 0, 0u, false},
        // 0x6762B0: yields while the script manager is busy (0x5BB640), then
        // unloads (0x5BB3F0) and completes.
        {0, 439, "unload_script()", 0x6762B0, 0, 0, 0u, true},
        {23, 6, "get_control_pt(num)", 0x682920, 2, 3, 0u, false},
        {7, 5, "add_vehicle_to_traffic_system(num)", 0x67DDD0, 2, 0, 0u, false},
        {7, 12, "ai_say_sound_group(str,num,num)", 0x66D8F0, 4, 1, 2u, false},
        {7, 15, "ai_traffic_come_on_camera(vector3d,vector3d,num)", 0x67DCC0, 8, 0, 0u, false},
        {7, 36, "apply_explosive_damage(num,vector3d)", 0x67B470, 5, 0, 0u, false},
        {7, 61, "enable_collisions()", 0x668F70, 1, 0, 0u, false},
        {7, 208, "set_ignore_limbo(num)", 0x66EB00, 2, 0, 0u, false},
        {7, 214, "set_inode_param_hash(str,str,str)", 0x66A880, 4, 0, 14u, false},
        {7, 215, "set_inode_param_int(str,str,num)", 0x67C7F0, 4, 0, 6u, false},
        {7, 217, "set_inode_param_vector3d(str,str,vector3d)", 0x66A970, 6, 0, 6u, false},
        {7, 220, "set_member_hidden(num)", 0x668400, 2, 0, 0u, false},
        {7, 223, "set_path_graph(str)", 0x67CD00, 2, 0, 2u, false},
        {7, 230, "set_render_alpha(num)", 0x66BD60, 2, 0, 0u, false},
        {7, 258, "wait_change_render_color(vector3d,num,num)", 0x67D0D0, 6, 0, 0u, true, true},
        {23, 19, "reserve_control_pts(num)", 0x686B50, 2, 0, 0u, false},
        {25, 0, "clear_callback(str)", 0x670DE0, 2, 0, 2u, false},
        {7, 50, "compute_sector()", 0x665540, 1, 0, 0u, false},
        {7, 94, "get_inode_param_int(str,str)", 0x66A320, 3, 1, 6u, false},
        // entity::get_inode_param_float(str,str) 0x66A240 pops 3 (add -0xC),
        // pushes the param of the entity's AI inode (0 when unset). V02's
        // wolverine_grapple_watch polls "wolverine"/"interaction_started".
        {7, 92, "get_inode_param_float(str,str)", 0x66A240, 3, 1, 6u, false},
        {7, 198, "set_crawlable(num)", 0x666AF0, 2, 0, 0u, false},
        {7, 249, "suspend()", 0x668EA0, 1, 0, 0u, false},
        {7, 252, "unsuspend()", 0x669030, 1, 0, 0u, false},
        {10, 3, "get_index(num)", 0x6826E0, 2, 1, 0u, false},
        {12, 6, "set_poi_active(num)", 0x6774F0, 2, 0, 0u, false},
        {38, 4, "get_index(num)", 0x682570, 2, 3, 0u, false},
        {7, 250, "teleport_to_point(vector3d)", 0x665E00, 4, 0, 0u, false},
        {23, 1, "build(num,num)", 0x682170, 3, 0, 0u, false},
        {23, 31, "set_num_sides(num)", 0x674B60, 2, 0, 0u, false},
        {23, 36, "set_tube_radius(num)", 0x674A70, 2, 0, 0u, false},
        // 0x67F4D0 can return `sete al` (ebx == 0) without the push.
        {26, 14, "play_3d(vector3d,num)", 0x67F4D0, 5, 0, 0u, true},
        {42, 13, "purge()", 0x6786E0, 1, 0, 0u, false},
        {7, 4, "add_selectable_target(entity)", 0x67CAF0, 2, 0, 0u, false},
        {7, 21, "ai_traffic_set_value(num,num)", 0x67DAA0, 3, 0, 0u, false},
        {7, 48, "change_ai_base_machine(str)", 0x66AA20, 2, 1, 2u, true},
        {7, 185, "set_abs_xz_facing(vector3d)", 0x6830E0, 4, 0, 0u, false},
        {7, 209, "set_immobile(num)", 0x66E290, 2, 0, 0u, false},
        {7, 234, "set_scripted_target(entity)", 0x67CBF0, 2, 0, 0u, false},
        {7, 273, "wait_rotate(vector3d,num,num)", 0x683380, 6, 0, 0u, true, true},
        {23, 0, "add_control_pt(vector3d)", 0x674350, 4, 0, 0u, false},
        {26, 16, "set_entity(entity)", 0x67EE90, 2, 0, 0u, false},
        // N34: the end of every mission's music (118 calls in the scripts).
        {26, 2, "fade_out(num)", 0x67F280, 2, 0, 0u, false},
        {34, 7, "set_multiple_entrance(num)", 0x671640, 2, 0, 0u, false},
        {38, 0, "add(vector3d)", 0x686E80, 4, 0, 0u, false},
        {7, 232, "set_render_scale(vector3d)", 0x66BB90, 4, 0, 0u, false},
        {7, 246, "set_xz_facing(vector3d)", 0x67B150, 4, 0, 0u, false},
        {10, 0, "add(entity)", 0x686F60, 2, 0, 0u, false},
        {12, 4, "set_health_widget_active(num)", 0x677570, 2, 0, 0u, false},
        {12, 5, "set_mini_map_active(num)", 0x677370, 2, 0, 0u, false},
        {23, 3, "clear_simulations()", 0x674F50, 1, 0, 0u, false},
        {34, 11, "set_use_any_char(num)", 0x6715D0, 2, 0, 0u, false},
        {37, 0, "get_facing()", 0x67FF90, 4, 3, 0u, false},
        // entity_list, posfacing3d, district
        {10, 7, "size()", 0x6802E0, 1, 1, 0u, false},
        {37, 1, "get_position()", 0x672390, 4, 3, 0u, false},
        {42, 14, "set_variant(num)", 0x678A40, 2, 0, 0u, false},
        {42, 15, "unlock()", 0x678680, 1, 0, 0u, false},
        // N17: district::lock / get_id (null -> -1.0) / is_loaded ((+0x50 >> 4) & 1)
        // / is_locked (+0x50 & 1) / contains_point (region OBB).
        {42, 12, "lock()", 0x678620, 1, 0, 0u, false},
        {42, 3, "get_id()", 0x678740, 1, 1, 0u, false},
        {42, 10, "is_loaded()", 0x6787A0, 1, 1, 0u, false},
        {42, 11, "is_locked()", 0x678810, 1, 1, 0u, false},
        {42, 0, "contains_point(vector3d)", 0x6788D0, 4, 1, 0u, false},
        {42, 5, "get_neighborhood()", 0x678B30, 1, 1, 0u, false},
        // 0x678880: district null or (district+0x50 >> 4) & 1 -> complete;
        // otherwise `xor al,al` (yield, recalled next frame).
        {42, 16, "wait_for_load()", 0x678880, 1, 0, 0u, true},
    };
    return table;
}

namespace {

// vector3d (class 35) operators, 0x671950..0x671F30. Each pops its operands
// (the vector `this` is the lowest three cells) and writes its result over
// them. Arithmetic is x87: products and sums stay in extended precision and
// round to float on the store, which double reproduces for these operands.
std::optional<std::array<float, 3>> pop_vector3(chuck::NativeContext& n) {
    std::array<float, 3> v{};
    for (int i = 2; i >= 0; --i) {
        const auto c = n.pop_num();
        if (!c) return std::nullopt;
        v[static_cast<std::size_t>(i)] = *c;
    }
    return v;
}

bool push_vector3(chuck::NativeContext& n, const std::array<double, 3>& v) {
    return n.push_num(static_cast<float>(v[0])) && n.push_num(static_cast<float>(v[1])) &&
           n.push_num(static_cast<float>(v[2]));
}

double wide(const std::array<float, 3>& v, std::size_t i) { return static_cast<double>(v[i]); }

// fucompp + `test ah,0x44; jp`: equal only when ordered and equal.
bool vector3_equal(const std::array<float, 3>& a, const std::array<float, 3>& b) {
    return a[0] == b[0] && a[1] == b[1] && a[2] == b[2];
}

void bind_vector3d_operators(chuck::Vm& vm) {
    using namespace native_slot;
    // SLF_LIST class 0 slot 84, cross(vector3d,vector3d).
    vm.bind_native(0, 84, [](NativeContext& n) {
        const auto rhs = pop_vector3(n);
        const auto lhs = rhs ? pop_vector3(n) : std::nullopt;
        if (!lhs) return true;
        push_vector3(n, {
            wide(*lhs, 1) * wide(*rhs, 2) - wide(*lhs, 2) * wide(*rhs, 1),
            wide(*lhs, 2) * wide(*rhs, 0) - wide(*lhs, 0) * wide(*rhs, 2),
            wide(*lhs, 0) * wide(*rhs, 1) - wide(*lhs, 1) * wide(*rhs, 0)
        });
        return true;
    });
    // SLF_LIST class 0 slot 268, normal(vector3d).
    vm.bind_native(0, 268, [](NativeContext& n) {
        const auto v = pop_vector3(n);
        if (!v) return true;
        const double x = wide(*v, 0), y = wide(*v, 1), z = wide(*v, 2);
        const double length = std::sqrt(x*x + y*y + z*z);
        if (length > 0 && std::isfinite(length)) push_vector3(n, {x/length,y/length,z/length});
        else push_vector3(n, {});
        return true;
    });
    const auto unary = [&vm](std::uint16_t slot, double (*f)(const std::array<float, 3>&)) {
        vm.bind_native(kVector3d, slot, [f](NativeContext& n) {
            const auto v = pop_vector3(n);
            if (v) n.push_num(static_cast<float>(f(*v)));
            return true;
        });
    };
    // 0x671CB0 length(): sqrt(x*x + y*y + z*z).
    unary(0, [](const std::array<float, 3>& v) {
        const double x = wide(v, 0), y = wide(v, 1), z = wide(v, 2);
        return std::sqrt(x * x + y * y + z * z);
    });
    // 0x671D20 length2(): x*x + y*y + z*z.
    unary(1, [](const std::array<float, 3>& v) {
        const double x = wide(v, 0), y = wide(v, 1), z = wide(v, 2);
        return x * x + y * y + z * z;
    });
    // 0x671E60 x(), 0x671EB0 y(), 0x671F00 z(): the component, unchanged.
    unary(9, [](const std::array<float, 3>& v) { return static_cast<double>(v[0]); });
    unary(12, [](const std::array<float, 3>& v) { return static_cast<double>(v[1]); });
    unary(13, [](const std::array<float, 3>& v) { return static_cast<double>(v[2]); });
    // 0x671DA0 xy_norm(): sqrt(x*x + y*y); 0x671E00 xz_norm(): sqrt(x*x + z*z).
    unary(10, [](const std::array<float, 3>& v) {
        const double x = wide(v, 0), y = wide(v, 1);
        return std::sqrt(x * x + y * y);
    });
    unary(11, [](const std::array<float, 3>& v) {
        const double x = wide(v, 0), z = wide(v, 2);
        return std::sqrt(x * x + z * z);
    });
    // 0x671B90 operator==(vector3d) / 0x671C20 operator!=(vector3d): pop
    // six cells, push 1.0 or 0.0.
    for (const std::uint16_t slot : std::initializer_list<std::uint16_t>{2, 7})
        vm.bind_native(kVector3d, slot, [slot](NativeContext& n) {
            const auto b = pop_vector3(n);
            const auto a = b ? pop_vector3(n) : std::nullopt;
            if (!a) return true;
            const bool equal = vector3_equal(*a, *b);
            n.push_num((slot == 7) == equal ? 1.0f : 0.0f);
            return true;
        });
    // 0x671990 operator+(vector3d): b + a; 0x671A10 operator-(vector3d): a - b.
    vm.bind_native(kVector3d, 4, [](NativeContext& n) {
        const auto b = pop_vector3(n);
        const auto a = b ? pop_vector3(n) : std::nullopt;
        if (a) push_vector3(n, {wide(*b, 0) + wide(*a, 0), wide(*b, 1) + wide(*a, 1), wide(*b, 2) + wide(*a, 2)});
        return true;
    });
    vm.bind_native(kVector3d, 5, [](NativeContext& n) {
        const auto b = pop_vector3(n);
        const auto a = b ? pop_vector3(n) : std::nullopt;
        if (a) push_vector3(n, {wide(*a, 0) - wide(*b, 0), wide(*a, 1) - wide(*b, 1), wide(*a, 2) - wide(*b, 2)});
        return true;
    });
    // 0x671A90 operator*(num): s * component; 0x671B10 operator/(num): the
    // reciprocal 1.0 ([0x86F840]) / s, then times each component.
    for (const std::uint16_t slot : std::initializer_list<std::uint16_t>{3, 6})
        vm.bind_native(kVector3d, slot, [slot](NativeContext& n) {
            const auto s = n.pop_num();
            const auto v = s ? pop_vector3(n) : std::nullopt;
            if (!v) return true;
            const double k = slot == 3 ? static_cast<double>(*s) : 1.0 / static_cast<double>(*s);
            push_vector3(n, {k * wide(*v, 0), k * wide(*v, 1), k * wide(*v, 2)});
            return true;
        });
}

// ---- script containers (N03) ------------------------------------------------
// entity_list (class 10), vector3d_list (class 38) and the polytube's control
// points (class 23) are plain engine vectors. The scripts that wait on them
// (effects_common animate_trail, rain_system ground_splashing, S13
// animate_fire_lights) loop until a size is non-zero, so a host that answers
// 0 spins them without a yield. Their contents are kept here.
struct ScriptContainers {
    std::map<std::uint32_t, std::vector<std::uint32_t>> entity_lists;
    std::map<std::uint32_t, std::vector<std::array<float, 3>>> vector3d_lists;
    // polytube entity -> its control points (entity +0x80, 12-byte vec3s).
    std::map<std::uint32_t, std::vector<std::array<float, 3>>> control_points;
    std::uint32_t next_vector3d_list = 1;
};

// fild of the element count (0x6802E0 / 0x680160 / 0x6803A0).
float count_as_num(std::size_t count) { return static_cast<float>(static_cast<std::int32_t>(count)); }

// The containers of a VM, for the natives other modules bind (entity_list_add,
// vector_list_add). An entry goes with its VM.
std::map<const chuck::Vm*, std::weak_ptr<ScriptContainers>>& container_stores() {
    static std::map<const chuck::Vm*, std::weak_ptr<ScriptContainers>> stores;
    return stores;
}
std::shared_ptr<ScriptContainers> containers_of(const chuck::Vm& vm) {
    const auto found = container_stores().find(&vm);
    return found == container_stores().end() ? nullptr : found->second.lock();
}

void bind_script_containers(chuck::Vm& vm, MissionHost& host) {
    auto store = std::make_shared<ScriptContainers>();
    for (auto it = container_stores().begin(); it != container_stores().end();)
        it = it->second.expired() ? container_stores().erase(it) : std::next(it);
    container_stores()[&vm] = store;

    // distance3d(vector3d,vector3d) 0x672010: pops 6 cells; fsub per axis,
    // sum of squares, fsqrt, fstp to float. Pure, so it is computed here and
    // not asked of the host (a host answering 0 hangs rain_system
    // avoid_spidey). VERIFIED.
    vm.bind_native(0, 113, [](NativeContext& n) {
        const auto b = pop_vector3(n);
        const auto a = b ? pop_vector3(n) : std::nullopt;
        if (!a) return true;
        const double dx = wide(*a, 0) - wide(*b, 0), dy = wide(*a, 1) - wide(*b, 1), dz = wide(*a, 2) - wide(*b, 2);
        n.push_num(static_cast<float>(std::sqrt(dx * dx + dy * dy + dz * dz)));
        return true;
    });

    // entity_list::add(entity) 0x686F60: pop list + entity; push_back
    // (0x64BE50) only when the handle resolves (0x601580). INFERENCE: handle
    // 0 is the one that never resolves here. No push.
    vm.bind_native(10, 0, [store](NativeContext& n) {
        const auto e = n.pop_u32();
        const auto list = e ? n.pop_u32() : std::nullopt;
        if (!list) return true;
        if (*e != 0) store->entity_lists[*list].push_back(*e);
        return true;
    });
    // entity_list::size() 0x6802E0: pop list; push float(count) (0 for an
    // empty vector). VERIFIED.
    vm.bind_native(10, 7, [store](NativeContext& n) {
        const auto list = n.pop_u32();
        if (!list) return true;
        const auto it = store->entity_lists.find(*list);
        n.push_num(count_as_num(it == store->entity_lists.end() ? 0 : it->second.size()));
        return true;
    });
    // entity_list::get_index(num) 0x6826E0: pop list + num; when count > num
    // (fcomp, `test ah,0x41; jnp`) and num >= 0 ([0x871780], `test ah,5;
    // jnp`) push list[ftol(num)], else push 0. Retail has no null-list check
    // and a NaN index passes both tests and reads list[0x80000000]; the port
    // answers 0 for both. VERIFIED (NaN: NATIVE).
    vm.bind_native(10, 3, [store](NativeContext& n) {
        const auto index = n.pop_num();
        const auto list = index ? n.pop_u32() : std::nullopt;
        if (!list) return true;
        std::uint32_t result = 0;
        const auto it = store->entity_lists.find(*list);
        if (it != store->entity_lists.end() && !std::isnan(*index) &&
            count_as_num(it->second.size()) > *index && *index >= 0.0f) {
            const auto i = static_cast<std::size_t>(retail_ftol(*index));
            if (i < it->second.size()) result = it->second[i];
        }
        n.push_u32(result);
        return true;
    });

    // entity_list::remove(entity) 0x686670: every entry that is this entity;
    // nothing for a handle that resolves to none. No push.
    if (!vm.is_bound(10, 4))
        vm.bind_native(10, 4, [store](NativeContext& n) {
            const auto e = n.pop_u32();
            const auto list = e ? n.pop_u32() : std::nullopt;
            if (!list || *e == 0) return true;
            auto& held = store->entity_lists[*list];
            held.erase(std::remove(held.begin(), held.end(), *e), held.end());
            return true;
        });
    // destroy_vector3d_list(vector3d_list) 0x686E30.
    if (!vm.is_bound(0, 105))
        vm.bind_native(0, 105, [store](NativeContext& n) {
            if (const auto list = n.pop_u32()) store->vector3d_lists.erase(*list);
            return true;
        });

    // create_vector3d_list() 0x685F20: a new empty 16-byte vector (0x661410)
    // registered with the executable; push it. The value is opaque to the
    // scripts (INFERENCE: any distinct non-zero handle).
    vm.bind_native(0, 83, [store](NativeContext& n) {
        const std::uint32_t handle = store->next_vector3d_list++;
        store->vector3d_lists[handle];
        n.push_u32(handle);
        return true;
    });
    // vector3d_list::add(vector3d) 0x686E80: pop list + 3 cells; push_back
    // (0x48FEC0). No push. VERIFIED.
    vm.bind_native(38, 0, [store](NativeContext& n) {
        const auto v = pop_vector3(n);
        const auto list = v ? n.pop_u32() : std::nullopt;
        if (!list) return true;
        store->vector3d_lists[*list].push_back(*v);
        return true;
    });
    // vector3d_list::size() 0x680160: pop list; push float(count). VERIFIED.
    vm.bind_native(38, 8, [store](NativeContext& n) {
        const auto list = n.pop_u32();
        if (!list) return true;
        const auto it = store->vector3d_lists.find(*list);
        n.push_num(count_as_num(it == store->vector3d_lists.end() ? 0 : it->second.size()));
        return true;
    });
    // vector3d_list::get_index(num) 0x682570: pop list + num; push the three
    // cells of list[ftol(num)]. Retail has no bounds check; the port pushes
    // the zero vector out of range (NATIVE).
    vm.bind_native(38, 4, [store](NativeContext& n) {
        const auto index = n.pop_num();
        const auto list = index ? n.pop_u32() : std::nullopt;
        if (!list) return true;
        std::array<double, 3> v{};
        const auto it = store->vector3d_lists.find(*list);
        const auto i = retail_ftol(*index);
        if (it != store->vector3d_lists.end() && i >= 0 && static_cast<std::size_t>(i) < it->second.size())
            v = {wide(it->second[static_cast<std::size_t>(i)], 0), wide(it->second[static_cast<std::size_t>(i)], 1),
                 wide(it->second[static_cast<std::size_t>(i)], 2)};
        push_vector3(n, v);
        return true;
    });

    // create_polytube() 0x680510: a new entity (0x5E0810, flags 0x2000)
    // whose handle [+0x1C] is pushed. The host creates it as an entity.
    vm.bind_native(0, 67, [store, &host](NativeContext& n) {
        const EntityHandle e = host.create_entity(native_caller(n.thread()), "polytube", std::nullopt);
        if (e != 0) store->control_points[e];
        n.push_u32(e);
        return true;
    });
    // A polytube resolves (0x602260) when it was made by create_polytube.
    const auto points = [store](std::uint32_t polytube) -> std::vector<std::array<float, 3>>* {
        const auto it = store->control_points.find(polytube);
        return it == store->control_points.end() ? nullptr : &it->second;
    };
    // reserve_control_pts(num) 0x686B50 -> 0x48FCE0(ftol(num)): frees the
    // point vectors (+0x4, +0x24; size 0), sets +0x3D, then reserves
    // (0x48F9E0 grows capacity only). VERIFIED: the count becomes 0.
    vm.bind_native(23, 19, [points](NativeContext& n) {
        const auto count = n.pop_num();
        const auto tube = count ? n.pop_u32() : std::nullopt;
        if (!tube) return true;
        if (auto* p = points(*tube)) {
            p->clear();
            const auto c = retail_ftol(*count);
            if (c > 0) p->reserve(static_cast<std::size_t>(c));
        }
        return true;
    });
    // add_control_pt(vector3d) 0x674350 -> 0x48B4B0: the point, through
    // 0x48AAC0 with the entity's po, appended by 0x5ADA40 (0x48FEC0
    // push_back on +0x80). INFERENCE: 0x48AAC0 (add) and 0x5BD230 (get) are
    // inverse transforms, so the port keeps the point as given.
    vm.bind_native(23, 0, [points](NativeContext& n) {
        const auto v = pop_vector3(n);
        const auto tube = v ? n.pop_u32() : std::nullopt;
        if (!tube) return true;
        if (auto* p = points(*tube)) p->push_back(*v);
        return true;
    });
    // set_control_pt(num,vector3d) 0x6828D0 -> 0x48F090 -> 0x48F030: when
    // 0 <= ftol(num) < count, overwrite that point (untransformed). VERIFIED.
    vm.bind_native(23, 24, [points](NativeContext& n) {
        const auto v = pop_vector3(n);
        const auto index = v ? n.pop_num() : std::nullopt;
        const auto tube = index ? n.pop_u32() : std::nullopt;
        if (!tube) return true;
        if (auto* p = points(*tube)) {
            const auto i = retail_ftol(*index);
            if (i >= 0 && static_cast<std::size_t>(i) < p->size()) (*p)[static_cast<std::size_t>(i)] = *v;
        }
        return true;
    });
    // get_num_control_pts() 0x6803A0: pop polytube; push float(count)
    // (0x502D80), 0 when it does not resolve. VERIFIED.
    vm.bind_native(23, 10, [points](NativeContext& n) {
        const auto tube = n.pop_u32();
        if (!tube) return true;
        const auto* p = points(*tube);
        n.push_num(count_as_num(p ? p->size() : 0));
        return true;
    });
    // get_control_pt(num) 0x682920: pop polytube + num; the zero vector when
    // it does not resolve, else 0x48E4E0(ftol(num)) (no bounds check: the
    // port pushes the zero vector out of range, NATIVE).
    vm.bind_native(23, 6, [points](NativeContext& n) {
        const auto index = n.pop_num();
        const auto tube = index ? n.pop_u32() : std::nullopt;
        if (!tube) return true;
        std::array<double, 3> v{};
        const auto* p = points(*tube);
        const auto i = retail_ftol(*index);
        if (p && i >= 0 && static_cast<std::size_t>(i) < p->size()) {
            const auto& q = (*p)[static_cast<std::size_t>(i)];
            v = {wide(q, 0), wide(q, 1), wide(q, 2)};
        }
        push_vector3(n, v);
        return true;
    });
}

}  // namespace

void entity_list_add(const chuck::Vm& vm, std::uint32_t list, EntityHandle entity) {
    if (const auto store = containers_of(vm); store && entity) store->entity_lists[list].push_back(entity);
}
std::vector<EntityHandle> entity_list_items(const chuck::Vm& vm, std::uint32_t list) {
    const auto store = containers_of(vm);
    if (!store) return {};
    const auto found = store->entity_lists.find(list);
    if (found == store->entity_lists.end()) return {};
    return {found->second.begin(), found->second.end()};
}
void vector_list_add(const chuck::Vm& vm, std::uint32_t list, const ScriptVector3& value) {
    if (const auto store = containers_of(vm)) store->vector3d_lists[list].push_back({value.x, value.y, value.z});
}
void add_polytube(const chuck::Vm& vm, EntityHandle tube) {
    if (const auto store = containers_of(vm); store && tube) store->control_points[tube];
}
std::vector<std::array<float, 3>>* polytube_points(const chuck::Vm& vm, EntityHandle tube) {
    const auto store = containers_of(vm);
    if (!store) return nullptr;
    const auto found = store->control_points.find(tube);
    return found == store->control_points.end() ? nullptr : &found->second;
}

void bind_mission_natives(chuck::Vm& vm, MissionHost& host) {
    using namespace native_slot;

    // ---- interpreter hooks (installed only where the embedder left a gap) --
    auto& h = vm.host();
    if (!h.resolve_signal)
        h.resolve_signal = [](const std::string& name) -> std::optional<std::uint32_t> { return retail_signal_hash(name); };
    if (!h.resolve_class_value) {
        // slc class vtbl+4. Class 7 entity 0x65EFD0: "NULL" -> 0, else the
        // entity named string_hash(name) (retail dereferences a missing one;
        // the port yields 0). Class 24 script_controller 0x65F560: "NULL" ->
        // 0, CONTROLLER_1/2 -> the two controllers, anything else 0. Other
        // classes are not modelled and stay unresolved.
        h.resolve_class_value = [&host](std::uint16_t cls, const std::string& name) -> std::optional<std::uint32_t> {
            if (cls == 7) return name == "NULL" ? 0u : host.find_entity_by_name(script_string_hash(name));
            if (cls == 24) {
                if (name == "CONTROLLER_1") return host.script_controller(1);
                if (name == "CONTROLLER_2") return host.script_controller(2);
                return 0u;
            }
            return std::nullopt;
        };
    }
    if (!h.create_event_callback)
        h.create_event_callback = [&host](const chuck::EventCallbackRequest& r) { host.create_event_callback(r); };
    if (!h.raise_event)
        h.raise_event = [&host](chuck::Thread& t, std::uint32_t sig, chuck::ArgType ty, chuck::Address target) {
            host.raise_event(t, sig, ty, target);
        };
    if (!h.raise_all_event) h.raise_all_event = [&host](chuck::Thread& t, std::uint32_t sig) { host.raise_all_event(t, sig); };

    // ---- engine natives passed to the host ---------------------------------
    for (const auto& e : engine_natives()) {
        vm.bind_native(e.library_class, e.slot, [&host, e, told = false](NativeContext& n) mutable {
            LibraryCall call;
            call.library_class = e.library_class;
            call.slot = e.slot;
            call.signature = e.signature;
            call.address = e.address;
            call.args.assign(e.pops, 0);
            call.strings.assign(e.pops, std::nullopt);
            for (int i = e.pops - 1; i >= 0; --i) {  // first argument is the lowest cell
                const auto v = n.pop_u32();
                if (!v) return true;
                call.args[static_cast<std::size_t>(i)] = *v;
                if ((e.string_cells >> i) & 1u && *v) call.strings[static_cast<std::size_t>(i)] = n.vm().memory().read_string(*v);
            }
            call.recall = n.entry() != NativeEntry::First;
            std::vector<std::uint32_t> results(e.pushes, 0u);
            const bool done = host.library_call(native_caller(n.thread()), call, results);
            if (!done && !e.may_yield && !told) {  // a call of the script nobody plays yet
                told = true;
                std::printf("NATIVE_UNANSWERED %s\n", call.signature);
            }
            if (e.first_entry_yields && !call.recall && e.pops > 0 && call.args[0] != 0) return false;
            if (!done && e.may_yield) return false;  // 0x58F7E0 restores sp
            for (const auto r : results) n.push_u32(r);
            return true;
        });
    }

    // debug_menu_entry (class 9): the release build keeps no debug menu.
    // Setters 9..17 are 0x6794D0 (`sp -= 8`, return 1); getters 1-3, 5-8 are
    // 0x678280 (pop this, push 0.0) and 0, 4 are 0x678240 (pop this, push
    // install_temp_string("")).
    for (std::uint16_t slot = 9; slot <= 17; ++slot)
        vm.bind_native(9, slot, [](NativeContext& n) {
            (void)n.pop_u32();
            (void)n.pop_u32();
            return true;
        });
    for (const std::uint16_t slot : std::initializer_list<std::uint16_t>{1, 2, 3, 5, 6, 7, 8})
        vm.bind_native(9, slot, [](NativeContext& n) {
            if (n.pop_u32()) n.push_num(0.0f);
            return true;
        });
    for (const std::uint16_t slot : std::initializer_list<std::uint16_t>{0, 4})
        vm.bind_native(9, slot, [](NativeContext& n) {
            if (n.pop_u32()) n.push_u32(n.vm().install_temp_string(""));
            return true;
        });

    // 0x663120 delay(num): pop num (edi = the argument cell, esi = the cell
    // just above it). First entry: [esi] = 0.0, yield. Recall (the stack was
    // restored, so the same cells): [esi] += time_inc ([0x961930] via
    // 0x58F400); yield while [esi] < num (fcomp, C0), else complete.
    vm.bind_native(kGlobal, 90, [](NativeContext& n) {
        const auto seconds = n.pop_num();
        if (!seconds) return true;
        const chuck::Address scratch = n.thread().sp + 4;
        std::uint32_t bits = 0;
        if (n.entry() == NativeEntry::First) {
            n.vm().memory().write_u32(scratch, 0);
            return false;
        }
        n.vm().memory().read_u32(scratch, bits);
        const float elapsed = f32_bits(bits) + n.vm().time_inc();
        n.vm().memory().write_u32(scratch, bits_f32(elapsed));
        return !(elapsed < *seconds);
    });

    // SLF_LIST 0:342, sine in radians (0x663EF0).
    vm.bind_native(kGlobal, 342, [](NativeContext& n) {
        if (const auto radians = n.pop_num()) n.push_num(std::sin(*radians));
        return true;
    });

    // 0x672C00 set_mission_text(num,...): the LAST cell is the argument
    // count; it pops that cell, then ftol(count * 4.0f) bytes ([0x871BDC]);
    // the first popped-below cell is the text id. Completes (al = bl = 1).
    vm.bind_native(kGlobal, 310, [&host](NativeContext& n) {
        const auto count = n.pop_num();
        if (!count) return true;
        const std::int32_t bytes = retail_ftol(*count * 4.0f);
        LibraryCall call;
        call.library_class = kGlobal;
        call.slot = 310;
        call.signature = "set_mission_text(num,...)";
        call.address = 0x672C00;
        const std::size_t cells = bytes > 0 ? static_cast<std::size_t>(bytes) / 4 : 0;
        call.args.assign(cells, 0);
        call.strings.assign(cells, std::nullopt);
        for (std::size_t i = cells; i-- > 0;) {
            const auto v = n.pop_u32();
            if (!v) return true;
            call.args[i] = *v;
        }
        std::vector<std::uint32_t> none;
        host.library_call(native_caller(n.thread()), call, none);
        return true;
    });

    // 0x666600 operator==(entity) / 0x666660 operator!=(entity): pop two
    // cells, compare them as integers, push 1.0 or 0.0. Completes.
    for (const std::uint16_t slot : std::initializer_list<std::uint16_t>{147, 148})
        vm.bind_native(kEntity, slot, [slot](NativeContext& n) {
            const auto b = n.pop_u32();
            const auto a = b ? n.pop_u32() : std::nullopt;
            if (a) n.push_num((slot == 148) == (*a == *b) ? 1.0f : 0.0f);
            return true;
        });

    // string_hash (class 40). Each hashes a str cell with string_hash(0, s,
    // 0) 0x547A00 (script_string_hash) and completes.
    // 0x678460 operator==(str): pop this, str; push this == hash(str).
    // 0x678400 operator==(string_hash): pop two hashes; push a == b.
    // 0x6783A0 set(str): pop this, str; push hash(str).
    // 0x6782F0 string_hash(str): pop str; push hash(str).
    const auto str_cell = [](NativeContext& n, std::uint32_t cell) -> std::optional<std::string> {
        if (!cell) return std::nullopt;
        return n.vm().memory().read_string(cell);
    };
    vm.bind_native(40, 0, [str_cell](NativeContext& n) {
        const auto text = n.pop_u32();
        const auto self = text ? n.pop_u32() : std::nullopt;
        if (self) n.push_num(*self == script_string_hash(str_cell(n, *text)) ? 1.0f : 0.0f);
        return true;
    });
    vm.bind_native(40, 1, [](NativeContext& n) {
        const auto b = n.pop_u32();
        const auto a = b ? n.pop_u32() : std::nullopt;
        if (a) n.push_num(*a == *b ? 1.0f : 0.0f);
        return true;
    });
    vm.bind_native(40, 2, [str_cell](NativeContext& n) {
        const auto text = n.pop_u32();
        const auto self = text ? n.pop_u32() : std::nullopt;
        if (self) n.push_u32(script_string_hash(str_cell(n, *text)));
        return true;
    });
    vm.bind_native(40, 3, [str_cell](NativeContext& n) {
        const auto text = n.pop_u32();
        if (text) n.push_u32(script_string_hash(str_cell(n, *text)));
        return true;
    });
    // 0x678350 to_string(): 0x5374B0 returns the dictionary name when a
    // string_hash dictionary is loaded ([0x95C7E0]), else sprintf("0x%08x")
    // into a static buffer (0x95C7D0). INFERENCE: the release build loads no
    // dictionary, so the hex form is what scripts see.
    vm.bind_native(40, 4, [](NativeContext& n) {
        const auto self = n.pop_u32();
        if (!self) return true;
        char text[16];
        std::snprintf(text, sizeof text, "0x%08x", static_cast<unsigned>(*self));
        n.push_u32(n.vm().install_temp_string(text));
        return true;
    });

    // 0x676B20 wait_for_streamer_to_reach_equilibrium(): no stack effect; the
    // cell at sp counts settled frames. First entry: [sp] = 0, yield. Recall:
    // equilibrium (0x53A850) -> ++[sp], complete once it exceeds 3; otherwise
    // [sp] = 0 and yield again.
    vm.bind_native(kGlobal, 451, [&host](NativeContext& n) {
        const chuck::Address counter = n.thread().sp;
        std::uint32_t frames = 0;
        if (n.entry() == NativeEntry::First || !host.streamer_at_equilibrium()) {
            n.vm().memory().write_u32(counter, 0);
            return false;
        }
        n.vm().memory().read_u32(counter, frames);
        n.vm().memory().write_u32(counter, ++frames);
        return frames > 3;
    });

    // 0x673240 bring_up_dialog_box_title(num,num,num,...): the last cell is
    // the argument count; pop it and ftol(count * 4.0f) bytes. First entry
    // opens the box and yields; recalls yield while it is up (0x60C160), then
    // push the chosen entry (0x60DC20, an int pushed as a float) and complete.
    // The host gets each entry as a library_call: `recall` false opens the
    // box, true polls it (return false = still up; results[0] = the choice).
    vm.bind_native(kGlobal, 31, [&host](NativeContext& n) {
        const auto count = n.pop_num();
        if (!count) return true;
        const std::int32_t bytes = retail_ftol(*count * 4.0f);
        LibraryCall call;
        call.library_class = kGlobal;
        call.slot = 31;
        call.signature = "bring_up_dialog_box_title(num,num,num,...)";
        call.address = 0x673240;
        const std::size_t cells = bytes > 0 ? static_cast<std::size_t>(bytes) / 4 : 0;
        call.args.assign(cells, 0);
        call.strings.assign(cells, std::nullopt);
        for (std::size_t i = cells; i-- > 0;) {
            const auto v = n.pop_u32();
            if (!v) return true;
            call.args[i] = *v;
        }
        call.recall = n.entry() != NativeEntry::First;
        std::vector<std::uint32_t> results(1, 0u);
        const bool closed = host.library_call(native_caller(n.thread()), call, results);
        if (!call.recall || !closed) return false;
        n.push_u32(results[0]);
        return true;
    });

    // 0x663110: `return entry != 0` -- yields on the first entry, completes
    // on the recall one frame later. No stack effect.
    vm.bind_native(kGlobal, kWaitFrame, [](NativeContext& n) { return n.entry() != NativeEntry::First; });

    // 0x67BBA0: push hero ? hero->my_handle : 0. Completes.
    vm.bind_native(kGlobal, kHero, [&host](NativeContext& n) {
        n.push_u32(host.hero());
        return true;
    });

    // 0x664490. First entry: initialize_game_init_instances(se, owner); true
    // completes, false notifies the mission manager (0x5BB3F0) and yields.
    // Recall: yields unconditionally (`test ecx,ecx; jne` -> return false),
    // so a failed initialisation parks the thread on this call for good.
    // No stack effect either way.
    vm.bind_native(kGlobal, kInitializeEncounterObject, [&host](NativeContext& n) {
        if (n.entry() != NativeEntry::First) return false;
        const auto caller = native_caller(n.thread());
        bool ok = false;
        chuck::Executable* exe = n.vm().find_executable(caller.executable);
        auto info = exe ? host.encounter_instance_info(caller) : std::nullopt;
        if (info) ok = initialize_game_init_instances(n.vm(), *exe, *info, caller.object_name, host).parsed;
        else ok = host.initialize_encounter_objects(caller);
        if (ok) return true;
        host.encounter_initialization_failed();
        return false;
    });

    // 0x672890: pop num; widget->set_time(num). Completes.
    vm.bind_native(kGlobal, kTimerWidgetSetTime, [&host](NativeContext& n) {
        const auto v = n.pop_num();
        if (!v) return true;
        host.timer_widget_set_time(*v);
        return true;
    });

    // 0x673800: pop num; mission_manager->blackscreen_on(num > 0.07 ? num : 0).
    vm.bind_native(kGlobal, kBlackscreenOn, [&host](NativeContext& n) {
        const auto v = n.pop_num();
        if (!v) return true;
        host.blackscreen_on(blackscreen_on_argument(*v));
        return true;
    });

    // 0x673850: pop num; mission_manager->blackscreen_off(num). Completes.
    vm.bind_native(kGlobal, kBlackscreenOff, [&host](NativeContext& n) {
        const auto v = n.pop_num();
        if (!v) return true;
        host.blackscreen_off(*v);
        return true;
    });

    // 0x67C1E0: pop str; push 0. The release build keeps no debug menu, so
    // the string is never read and no host call is made. Completes.
    vm.bind_native(kGlobal, kCreateDebugMenuEntry, [](NativeContext& n) {
        if (!n.pop_u32()) return true;
        n.push_u32(0);
        return true;
    });

    // 0x67BC10: pop str (type); push the new entity's handle or 0. Completes.
    vm.bind_native(kGlobal, kCreateEntity, [&host](NativeContext& n) {
        std::optional<std::string> type;
        if (!pop_str_cell(n, type)) return true;
        n.push_u32(host.create_entity(native_caller(n.thread()), type.value_or(std::string{}), std::nullopt));
        return true;
    });

    // 0x67BD40: sp -= 8; [sp] = type, [sp+4] = name; push the handle.
    vm.bind_native(kGlobal, kCreateEntityNamed, [&host](NativeContext& n) {
        std::optional<std::string> name, type;
        if (!pop_str_cell(n, name) || !pop_str_cell(n, type)) return true;
        n.push_u32(host.create_entity(native_caller(n.thread()), type.value_or(std::string{}),
                                      name.value_or(std::string{})));
        return true;
    });

    // 0x6860D0: push the new entity_list. Completes.
    vm.bind_native(kGlobal, kCreateEntityList, [&host](NativeContext& n) {
        n.push_u32(host.create_entity_list(native_caller(n.thread())));
        return true;
    });

    // 0x679A50: pop num; freeze(num != 0). Completes.
    vm.bind_native(kGlobal, kFreezeHero, [&host](NativeContext& n) {
        const auto v = n.pop_num();
        if (!v) return true;
        host.freeze_hero(freeze_hero_argument(*v));
        return true;
    });

    // 0x6640E0: pop num; 0x408790(_ftol(num)). Completes.
    vm.bind_native(kGlobal, kSetTimeOfDay, [&host](NativeContext& n) {
        const auto v = n.pop_num();
        if (!v) return true;
        host.set_time_of_day(retail_ftol(*v));
        return true;
    });

    // 0x67AFF0: sp -= 16; [sp] = entity, [sp+4..+16] = x, y, z. Completes,
    // whether or not the handle resolves.
    vm.bind_native(kEntity, kEntitySetRelPosition, [&host](NativeContext& n) {
        const auto z = n.pop_num();
        const auto y = n.pop_num();
        const auto x = n.pop_num();
        const auto entity = n.pop_u32();
        if (!x || !y || !z || !entity) return true;
        host.entity_set_rel_position(native_caller(n.thread()), *entity, ScriptVector3{*x, *y, *z});
        return true;
    });

    // 0x6794B0: `mov al,1; ret 8`. The three num arguments already ARE the
    // vector3d value; the constructor leaves them on the stack untouched.
    vm.bind_native(kVector3d, kVector3dConstructor, [](NativeContext&) { return true; });
    bind_vector3d_operators(vm);

    // 0x67C010: pop entity; the host unregisters and destroys. Completes.
    vm.bind_native(kGlobal, kDestroyEntity, [&host](NativeContext& n) {
        const auto e = n.pop_u32();
        if (!e) return true;
        host.destroy_entity(native_caller(n.thread()), *e);
        return true;
    });

    // 0x672B60: pop num; mini map enabled = (num != 0). Completes.
    vm.bind_native(kGlobal, kEnableMiniMap, [&host](NativeContext& n) {
        const auto v = n.pop_num();
        if (!v) return true;
        host.enable_mini_map(freeze_hero_argument(*v));
        return true;
    });

    // 0x664150: push float(time of day). Completes.
    vm.bind_native(kGlobal, kGetTimeOfDay, [&host](NativeContext& n) {
        n.push_num(static_cast<float>(host.time_of_day()));
        return true;
    });

    // 0x663280 random(num): n = ftol(num); n <= 0 -> 0.0 (rand is not
    // called); otherwise ftol(rand() * n * 2^-15 [0x87E694]) as a float. The
    // product is exact in double (rand < 2^15). Completes.
    vm.bind_native(kGlobal, 281, [&host](NativeContext& n) {
        const auto v = n.pop_num();
        if (!v) return true;
        const std::int32_t range = retail_ftol(*v);
        float result = 0.0f;
        if (range > 0) {
            const double product = static_cast<double>(host.crt_rand()) * range * (1.0 / 32768.0);
            result = static_cast<float>(static_cast<std::int32_t>(product));
        }
        n.push_num(result);
        return true;
    });

    // 0x663300: pop num; push float(rand()) / 32767 * num. Completes.
    vm.bind_native(kGlobal, kFloatRandom, [&host](NativeContext& n) {
        const auto v = n.pop_num();
        if (!v) return true;
        n.push_num(float_random_value(host.crt_rand(), *v));
        return true;
    });

    // ---- cut scenes ------------------------------------------------------
    // 0x670AF0: pop str; push the cut-scene resource (or 0). Completes.
    vm.bind_native(kGlobal, kCreateCutScene, [&host](NativeContext& n) {
        std::optional<std::string> name;
        if (!pop_str_cell(n, name)) return true;
        const std::string text = name.value_or(std::string{});
        n.push_u32(host.create_cut_scene(native_caller(n.thread()), text,
                                         script_string_hash(cut_scene_resource_name(text))));
        return true;
    });

    // 0x663B60: pop the str, load_and_play_movie(str, str, 0), return 1.
    vm.bind_native(kGlobal, kPlayPrerender, [&host](NativeContext& n) {
        std::optional<std::string> name;
        if (!pop_str_cell(n, name)) return true;
        host.play_prerender(name.value_or(std::string{}));
        return true;
    });

    // 0x670C80: player->end (0x740960). No stack effect; completes.
    vm.bind_native(kGlobal, kEndCutScenes, [&host](NativeContext&) {
        host.end_cut_scenes();
        return true;
    });

    // 0x670CA0: push float(player+0xE1 || player+0xE2). Completes.
    vm.bind_native(kGlobal, kIsCutScenePlaying, [&host](NativeContext& n) {
        n.push_num(host.cut_scene_playing() ? 1.0f : 0.0f);
        return true;
    });

    // 0x670CF0: pop the cut_scene on every entry. First entry: play, yield.
    // Recall: complete once nothing is playing, else yield again.
    vm.bind_native(kCutScene, kCutSceneWaitPlay, [&host](NativeContext& n) {
        const auto cs = n.pop_u32();
        if (!cs) return true;
        if (n.entry() == NativeEntry::First) {
            host.play_cut_scene(*cs, std::nullopt);
            return false;
        }
        return !host.cut_scene_playing();
    });

    // 0x670D40: sp -= 8; [sp] = cut_scene, [sp+4] = entity_list; as above.
    vm.bind_native(kCutScene, kCutSceneWaitPlayList, [&host](NativeContext& n) {
        const auto list = n.pop_u32();
        const auto cs = n.pop_u32();
        if (!list || !cs) return true;
        if (n.entry() == NativeEntry::First) {
            host.play_cut_scene(*cs, *list);
            return false;
        }
        return !host.cut_scene_playing();
    });

    // 0x6785A0: pop str; push terrain ? terrain->find_region(hash(str)) : 0.
    vm.bind_native(kDistrict, kDistrictByName, [&host](NativeContext& n) {
        std::optional<std::string> name;
        if (!pop_str_cell(n, name)) return true;
        n.push_u32(host.district(script_string_hash(name)));
        return true;
    });

    // Containers and pure math, answered here rather than by the host (they
    // replace the engine_natives() rows of the same slots).
    bind_script_containers(vm, host);
}

}  // namespace openusm::world

#include "core/chuck_vm.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>

#include "core/retail_string_hash.h"

// Retail references used throughout (USM.exe, PC 2005, image base 0x400000):
//   vm_thread::run                         0x5ADD00 (operand table 0x5AEF48/0x5AEF58,
//                                                    opcode table 0x5AEF6C)
//   vm_thread ctor / dtor                  0x5A5420 / 0x5A55E0
//   vm_thread::push_PC / pop_PC            0x5A56F0 / 0x5A0C10
//   vm_stack::push                         0x502AC0
//   vm_thread::call_script_library_function 0x58F7E0
//   vm_thread::create_event_callback       0x58F890 (static variant 0x58F900)
//   vm_thread::raise_event / raise_all     0x599710 / 0x58F960
//   vm_thread::spawn_sub_thread / parallel 0x5AB670 / 0x5AB710
//   script_instance ctor / add_thread      0x5AAA40 / 0x5AAC20
//   script_instance::delete_thread         0x5AAE60
//   script_instance::kill_thread           0x5AD8D0
//   script_instance::massacre_threads      0x5ADB80 (descendants 0x5AD960)
//   script_instance::run                   0x5AF660 (build_parameters 0x5AF500)
//   script_object::create_auto_instance    0x5AAEF0
//   script_object::add_instance            0x5AB120 / 0x5AB200 (game-init 0x5AB030)
//   script_executable::first_run           0x5AB440
//   script_executable::run                 0x5AF990
//   script_manager::run                    0x5AF9F0
//   vm_executable::link_un_mash            0x59F000 (table 0x59F274/0x59F2A0)
//   install_temp_string                    0x599680 (64 x 256 at 0x961940, index 0x967E0C)
//   chuck_strcpy / chuck_itoa / chuck_ftoa 0x58FAE0 / 0x58FB60 / 0x58FBC0
//   _ftol (64-bit fistp, truncating)       0x822160
//   game/shared variable containers        [0x965EEC] / [0x965EF0], un_mash 0x599440

namespace openusm::chuck {
namespace {

constexpr std::uint32_t kStackBytes = 0x180;          // vm_thread+0x20..+0x1A0
constexpr std::uint32_t kTempStrings = 64, kTempStringBytes = 256;
constexpr std::uint32_t kInstanceObjectBytes = 0x40;  // stand-in; scripts only hold the address
constexpr std::uint32_t kFunctionTokenBase = 0xFE000000u;
constexpr std::uint32_t kLibraryTokenBase = 0xFD000000u;

float as_float(std::uint32_t bits) noexcept {
    float f;
    std::memcpy(&f, &bits, 4);
    return f;
}
std::uint32_t as_bits(float f) noexcept {
    std::uint32_t bits;
    std::memcpy(&bits, &f, 4);
    return bits;
}
std::int32_t s16(std::uint32_t value) noexcept { return static_cast<std::int16_t>(value & 0xFFFFu); }

// _ftol at 0x822160: fistp QWORD after correcting the rounding toward zero,
// returning the low dword. NaN and |x| >= 2^63 give the x87 integer
// indefinite 0x8000000000000000, whose low dword is 0.
std::int32_t ftol(float value) noexcept {
    const double v = value;
    if (std::isnan(v) || v >= 9223372036854775808.0 || v < -9223372036854775808.0) return 0;
    const auto wide = static_cast<std::int64_t>(std::trunc(v));
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(static_cast<std::uint64_t>(wide)));
}

std::uint32_t truth(bool value) noexcept { return as_bits(value ? 1.0f : 0.0f); }

// Operand words per argument type, as vm_executable::link_un_mash consumes them.
constexpr std::array<int, 18> kOperandWords{{0, 2, 2, 2, 1, 1, 1, 1, 2, 2, 2, 2, -1, -1, -1, 2, 2, 2}};

struct Reader {
    const std::uint8_t* data;
    std::size_t size, at = 0;
    bool ok = true;
    const std::uint8_t* take(std::size_t n) {
        if (!ok || n > size - at) {
            ok = false;
            return nullptr;
        }
        const auto* p = data + at;
        at += n;
        return p;
    }
    std::uint32_t u32() {
        const auto* p = take(4);
        std::uint32_t v = 0;
        if (p) std::memcpy(&v, p, 4);
        return v;
    }
    void align(std::size_t n) {
        const auto pad = (n - at % n) % n;
        take(pad);
    }
};

std::uint32_t u32_at(const std::uint8_t* p, std::size_t offset) {
    std::uint32_t v;
    std::memcpy(&v, p + offset, 4);
    return v;
}

}  // namespace

const char* opcode_name(std::uint8_t opcode) noexcept {
    static const char* const names[] = {
        "ADD", "AND", "BF", "BRA", "BSL", "BSR", "BST", "BTH", "DEC", "DIV", "DUP", "EQ", "GE", "GT",
        "INC", "KIL", "LE", "OP17", "LNT", "OP19", "LT", "MOD", "MUL", "NE", "NEG", "NOP", "NOT", "OR",
        "POP", "PSH", "RET", "SHL", "SHR", "SPA", "SUB", "XOR", "OP36", "STR_EQ", "STR_NE", "OP39",
        "OP40", "OP41", "OP42", "ECB", "ESB", "ECO", "SCO", "RAISE_EVENT", "RAISE_ALL_EVENT",
        "KILL_OTHER", "BF_KEEP", "NUM_TO_STR", "FLOAT_TO_STR", "STR_CAT", "MASSACRE", "MS2",
        "IDX_STACK_LOAD", "IDX_STORE", "IDX_INSTANCE_LOAD", "IDX_STATIC_LOAD", "OP60", "OP61", "OP62",
        "OP63", "OP64", "OP65"};
    return opcode < sizeof(names) / sizeof(names[0]) ? names[opcode] : "INERT";
}

// ---------------------------------------------------------------------------
Address Memory::map(std::size_t size, Kind kind, std::string label) {
    const Address base = next_;
    // 16-byte aligned with a 16-byte unmapped gap, so a copy can never run
    // from one allocation into the next unnoticed.
    next_ = static_cast<Address>(base + ((size + 15u) & ~std::size_t{15}) + 16u);
    Region region;
    region.base = base;
    region.kind = kind;
    region.bytes.assign(size, 0);
    region.label = std::move(label);
    regions_.emplace(base, std::move(region));
    return base;
}

void Memory::unmap(Address base) { regions_.erase(base); }

const Memory::Region* Memory::region_of(Address address) const {
    auto it = regions_.upper_bound(address);
    if (it == regions_.begin()) return nullptr;
    --it;
    const auto& r = it->second;
    if (address - r.base >= r.bytes.size() && !(r.bytes.empty() && address == r.base)) return nullptr;
    return &r;
}

std::uint8_t* Memory::bytes(Address address, std::size_t n) {
    return const_cast<std::uint8_t*>(static_cast<const Memory*>(this)->bytes(address, n));
}

const std::uint8_t* Memory::bytes(Address address, std::size_t n) const {
    const auto* r = region_of(address);
    if (!r) return nullptr;
    const std::size_t offset = address - r->base;
    if (n > r->bytes.size() - offset) return nullptr;
    return r->bytes.data() + offset;
}

bool Memory::read_u32(Address address, std::uint32_t& out) const {
    const auto* p = bytes(address, 4);
    if (!p) return false;
    std::memcpy(&out, p, 4);
    return true;
}

bool Memory::write_u32(Address address, std::uint32_t value) {
    auto* p = bytes(address, 4);
    if (!p) return false;
    std::memcpy(p, &value, 4);
    return true;
}

std::optional<std::string> Memory::read_string(Address address) const {
    const auto* r = region_of(address);
    if (!r) return std::nullopt;
    const auto* begin = r->bytes.data() + (address - r->base);
    const auto* end = r->bytes.data() + r->bytes.size();
    const auto* nul = static_cast<const std::uint8_t*>(std::memchr(begin, 0, static_cast<std::size_t>(end - begin)));
    if (!nul) return std::nullopt;
    return std::string(reinterpret_cast<const char*>(begin), reinterpret_cast<const char*>(nul));
}

bool Memory::movs(Address destination, Address source, std::uint32_t count) {
    if (count == 0) return true;
    auto* d = bytes(destination, count);
    const auto* s = bytes(source, count);
    if (!d || !s) return false;
    // rep movsd then rep movsb: front to back, dword granular. A forward
    // byte loop reproduces the overlap behaviour for every overlap whose
    // distance is not 1..3 bytes; a dword copy is emulated for those.
    const std::uint32_t dwords = count / 4;
    for (std::uint32_t i = 0; i < dwords; ++i) {
        std::uint8_t tmp[4];
        std::memcpy(tmp, s + 4 * i, 4);
        std::memcpy(d + 4 * i, tmp, 4);
    }
    for (std::uint32_t i = dwords * 4; i < count; ++i) d[i] = s[i];
    return true;
}

// ---------------------------------------------------------------------------
Result<ProgramImage> parse_program_image(const std::uint8_t* data, std::size_t size) noexcept {
    try {
        auto script = format::parse_pc_script(data, size);
        if (!script) return script.error();
        ProgramImage image;
        image.script = std::move(script.value());
        image.name = image.script.name;
        Reader r{data, size};
        r.take(0x10);
        const auto* header = r.take(0x5C);
        if (!header) return Error::TruncatedInput;
        image.flags = u32_at(header, 0x50);
        const auto code_bytes = u32_at(header, 0x24);
        const auto objects = u32_at(header, 0x30);
        const auto strings = u32_at(header, 0x3C);
        const auto links = u32_at(header, 0x58);
        r.take(code_bytes);
        r.align(4);
        r.take(std::size_t{objects} * 4);
        std::size_t next_function = 0;
        for (std::uint32_t i = 0; i < objects && r.ok; ++i) {
            r.align(8);
            const auto* rec = r.take(0x34);
            if (!rec) break;
            ObjectImage object;
            object.name = u32_at(rec, 0x00);
            object.data_blocksize = u32_at(rec, 0x1C);
            object.destructor_slot = static_cast<std::int32_t>(u32_at(rec, 0x28));
            object.flags = u32_at(rec, 0x30);
            const auto static_size = u32_at(rec, 0x10);
            const auto functions = u32_at(rec, 0x24);
            r.align(4);
            if (const auto* bytes = r.take(static_size)) object.static_data.assign(bytes, bytes + static_size);
            r.align(4);
            r.take(std::size_t{functions} * (4 + 0x24));
            for (std::uint32_t f = 0; f < functions; ++f) object.functions.push_back(next_function++);
            image.objects.push_back(std::move(object));
        }
        r.align(4);
        for (std::uint32_t i = 0; i < objects && r.ok; ++i) image.by_name.push_back(r.u32());
        r.align(4);
        r.take(std::size_t{strings} * 4);
        for (std::uint32_t i = 0; i < strings && r.ok; ++i) {
            r.align(4);
            r.take(r.u32());
        }
        r.align(4);
        for (std::uint32_t i = 0; i < links && r.ok; ++i) {
            const auto* rec = r.take(0x1C);
            if (!rec) break;
            LinkRecordImage link;
            link.instance_name = u32_at(rec, 0x00);
            link.static_offset = u32_at(rec, 0x0C);
            link.kind = static_cast<std::int32_t>(u32_at(rec, 0x10));
            link.value = u32_at(rec, 0x14);
            link.object = u32_at(rec, 0x18);
            if (link.kind == -1) link.parameter_builder = next_function++;
            image.links.push_back(link);
        }
        if (!r.ok || next_function != image.script.functions.size() || image.objects.size() != objects)
            return Error::ValidationFailed;
        for (const auto index : image.by_name)
            if (index >= objects) return Error::OffsetOutOfRange;
        for (const auto& link : image.links)
            if (link.object >= objects) return Error::OffsetOutOfRange;
        return image;
    } catch (const std::bad_alloc&) {
        return Error::OutOfMemory;
    }
}

Result<GlobalVariableBlock> parse_global_variable_block(const std::uint8_t* data, std::size_t size) noexcept {
    try {
        // Generic mash header (0x10), then the container record un_mashed at
        // 0x599440: +0 data size, +4 data, +0xC name table, +0x10 count,
        // +0x18 flags (bit 1 = game variables, otherwise shared).
        Reader r{data, size};
        r.take(0x10);
        const auto* rec = r.take(0x1C);
        if (!rec) return Error::TruncatedInput;
        GlobalVariableBlock block;
        const auto bytes = u32_at(rec, 0x00);
        const auto count = u32_at(rec, 0x10);
        block.game = ((u32_at(rec, 0x18) >> 1) & 1u) != 0;
        r.align(4);
        if (const auto* p = r.take(bytes)) block.initial.assign(p, p + bytes);
        r.align(4);
        r.align(4);
        const auto* table = r.take(std::size_t{count} * 8);
        r.align(4);
        for (std::uint32_t i = 0; i < count && r.ok && table; ++i) {
            r.align(4);
            const auto length = r.u32();
            const auto* name = r.take(length);
            if (!name || !length || name[length - 1] != 0) return Error::ValidationFailed;
            block.names.emplace_back(std::string(reinterpret_cast<const char*>(name), length - 1),
                                     u32_at(table, i * 8 + 4));
        }
        if (!r.ok) return Error::TruncatedInput;
        r.align(16);
        if (r.at != size) return Error::BadSize;
        for (const auto& [name, offset] : block.names)
            if (offset >= bytes) return Error::OffsetOutOfRange;
        return block;
    } catch (const std::bad_alloc&) {
        return Error::OutOfMemory;
    }
}

Result<LibraryTable> parse_library_table(const std::uint8_t* data, std::size_t size) noexcept {
    try {
        Reader r{data, size};
        const auto classes = r.u32();
        LibraryTable table;
        for (std::uint32_t c = 0; c < classes && r.ok; ++c) {
            const auto count = r.u32();
            if (!r.ok || count > (size - r.at) / 4) return Error::TruncatedInput;
            std::vector<std::uint32_t> words(count);
            for (auto& w : words) w = r.u32();
            table.push_back(std::move(words));
        }
        if (!r.ok) return Error::TruncatedInput;
        return table;
    } catch (const std::bad_alloc&) {
        return Error::OutOfMemory;
    }
}

const format::PcScriptFunction& FunctionRef::function() const { return executable->image.script.functions[index]; }

// ---------------------------------------------------------------------------
std::optional<std::uint32_t> NativeContext::pop_u32() {
    std::uint32_t v = 0;
    const auto* r = vm_.memory().region_of(thread_.sp - 4);
    if (!r || r->base != thread_.stack_base || !vm_.memory().read_u32(thread_.sp - 4, v)) {
        fail("native popped below the thread stack");
        return std::nullopt;
    }
    thread_.sp -= 4;
    return v;
}
std::optional<float> NativeContext::pop_num() {
    const auto v = pop_u32();
    if (!v) return std::nullopt;
    return as_float(*v);
}
std::optional<std::string> NativeContext::pop_string() {
    const auto v = pop_u32();
    if (!v) return std::nullopt;
    auto s = vm_.memory().read_string(*v);
    if (!s) fail("native string argument is not a mapped string");
    return s;
}
bool NativeContext::push_u32(std::uint32_t value) {
    const auto* r = vm_.memory().region_of(thread_.sp);
    if (!r || r->base != thread_.stack_base || !vm_.memory().write_u32(thread_.sp, value)) {
        fail("native pushed past the thread stack");
        return false;
    }
    thread_.sp += 4;
    return true;
}
bool NativeContext::push_num(float value) { return push_u32(as_bits(value)); }
bool NativeContext::register_frame_object(std::uint32_t key, std::optional<Address> address) {
    thread_.frame_objects.emplace_back(key, address.value_or(thread_.sp));
    return true;
}

// ---------------------------------------------------------------------------
Vm::Vm(Host host) : Vm(std::move(host), Config{}) {}
Vm::Vm(Host host, Config config) : host_(std::move(host)), config_(config) {
    temp_strings_ = memory_.map(kTempStrings * kTempStringBytes, Memory::Kind::TempStrings, "temp strings 0x961940");
}
Vm::~Vm() = default;

Address Vm::install_temp_string(const std::string& text) {
    // 0x599680: the index is used, then incremented, wrapping at 64.
    const Address buffer = temp_strings_ + temp_index_ * kTempStringBytes;
    temp_index_ = (temp_index_ + 1) % kTempStrings;
    auto* p = memory_.bytes(buffer, kTempStringBytes);
    if (!p) return buffer;
    // chuck_strcpy (0x58FAE0): at most n-1 characters, then NUL at n-1.
    const auto n = std::min<std::size_t>(text.size(), kTempStringBytes - 1);
    std::memcpy(p, text.data(), n);
    p[n] = 0;
    p[kTempStringBytes - 1] = 0;
    return buffer;
}

void Vm::set_global_variables(const GlobalVariableBlock& block) {
    auto& slot = block.game ? game_vars_ : shared_vars_;
    if (slot) memory_.unmap(*slot);
    slot = memory_.map(block.initial.size(), block.game ? Memory::Kind::GameVariables : Memory::Kind::SharedVariables,
                       block.game ? "game variables" : "shared variables");
    std::copy(block.initial.begin(), block.initial.end(), memory_.bytes(*slot, block.initial.size()));
    (block.game ? game_vars_size_ : shared_vars_size_) = block.initial.size();
}

void Vm::bind_native(std::uint16_t library_class, std::uint16_t slot, NativeFunction function) {
    natives_[{library_class, slot}] = std::move(function);
}

bool Vm::is_bound(std::uint16_t library_class, std::uint16_t slot) const {
    return natives_.count({library_class, slot}) != 0;
}

std::size_t Vm::library_function_count() const {
    std::size_t n = 0;
    for (const auto& c : library_) n += c.size();
    return n;
}

Instance* Vm::instance_at(Address object_address) const {
    const auto it = instances_.find(object_address);
    return it == instances_.end() ? nullptr : it->second;
}

Executable* Vm::find_executable(const std::string& name) const {
    for (const auto& e : executables_)
        if (e->image.name == name) return e.get();
    return nullptr;
}

std::optional<FunctionRef> Vm::find_function(Executable& executable, std::uint32_t full_name) const {
    const auto& fns = executable.image.script.functions;
    for (std::size_t i = 0; i < fns.size(); ++i)
        if (fns[i].full_name == full_name) return FunctionRef{&executable, i};
    return std::nullopt;
}

void Vm::record_fault(const Thread& thread, std::size_t word, std::string reason) {
    VmFault f;
    f.executable = thread.function.executable ? thread.function.executable->image.name : std::string();
    f.function = thread.function.executable ? thread.function.function().full_name : 0;
    f.word = word;
    f.thread = thread.id;
    f.reason = std::move(reason);
    faults_.push_back(std::move(f));
}

void Vm::record_unbound(const Thread& thread, std::size_t word, std::uint16_t cls, std::uint16_t slot) {
    for (auto& u : unbound_)
        if (u.library_class == cls && u.slot == slot) {
            ++u.hits;
            return;
        }
    UnboundNative u;
    u.library_class = cls;
    u.slot = slot;
    if (cls < library_.size() && slot < library_[cls].size()) u.table_word = library_[cls][slot];
    u.executable = thread.function.executable->image.name;
    u.function = thread.function.function().full_name;
    u.word = word;
    u.hits = 1;
    unbound_.push_back(u);
}

// ---------------------------------------------------------------------------
// Loading and linking.
Result<Executable*> Vm::load(ProgramImage image) {
    auto exe = std::make_unique<Executable>();
    exe->image = std::move(image);
    exe->runtime_flags = exe->image.flags;
    auto& img = exe->image;
    // Permanent strings: one region laid out like the mash (4-aligned,
    // NUL-terminated), so reading past a string stays in readable bytes.
    std::size_t total = 0;
    for (const auto& s : img.script.strings) total += (s.size() + 1 + 3) & ~std::size_t{3};
    const Address strings = memory_.map(std::max<std::size_t>(total, 4), Memory::Kind::StringTable,
                                        img.name + " permanent strings");
    std::size_t at = 0;
    for (const auto& s : img.script.strings) {
        exe->strings.push_back(static_cast<Address>(strings + at));
        std::memcpy(memory_.bytes(static_cast<Address>(strings + at), s.size() + 1), s.c_str(), s.size() + 1);
        at += (s.size() + 1 + 3) & ~std::size_t{3};
    }
    Executable* raw = exe.get();
    executables_.push_back(std::move(exe));
    // script_object::un_mash (0x5AB350) per object in declaration order.
    for (std::size_t i = 0; i < img.objects.size(); ++i) {
        auto object = std::make_unique<Object>();
        object->executable = raw;
        object->declaration_index = i;
        object->image = &img.objects[i];
        object->static_data = memory_.map(img.objects[i].static_data.size(), Memory::Kind::StaticData,
                                          img.name + " object static data");
        std::copy(img.objects[i].static_data.begin(), img.objects[i].static_data.end(),
                  memory_.bytes(object->static_data, img.objects[i].static_data.size()));
        raw->objects.push_back(std::move(object));
    }
    link(*raw);
    for (auto& object : raw->objects)
        if (object->image->flags & 1u) create_auto_instance(*object, 0.0f);
    return raw;
}

void Vm::unload(Executable& exe) {
    // 0x5AF320 per object, declaration order: 0x5ADB80(0, 0), the parameter
    // builder (+0x28) freed, then the destructor (+0x28 slot) as a new thread
    // holding only the instance pointer.
    for (auto& object : exe.objects)
        for (auto& instance : object->instances) {
            massacre_threads(*instance, std::nullopt, nullptr);
            instance->parameter_builder.reset();
            const auto slot = object->image->destructor_slot;
            if (slot < 0 || static_cast<std::size_t>(slot) >= object->image->functions.size()) continue;
            auto* t = add_thread(*instance, {&exe, object->image->functions[static_cast<std::size_t>(slot)]});
            memory_.write_u32(t->sp, instance->object_address);
            t->sp += 4;
        }
    // 0x5AF800..0x5AF8A9: last object first, over and over until no thread is
    // left. NATIVE bound: retail would hang on a destructor that never ends.
    const auto busy = [&exe] {
        for (const auto& object : exe.objects)
            for (const auto& instance : object->instances)
                for (const auto& t : instance->threads)
                    if (t->state != Thread::State::Faulted) return true;
        return false;
    };
    for (int round = 0; round < 10000 && busy(); ++round)
        for (std::size_t i = exe.objects.size(); i-- > 0;)
            for (auto& instance : exe.objects[i]->instances) run_instance(*instance, true);
    for (auto& object : exe.objects) {
        while (!object->instances.empty()) remove_instance(*object->instances.front());
        memory_.unmap(object->static_data);
    }
    if (!exe.strings.empty()) memory_.unmap(exe.strings.front());
    for (auto it = executables_.begin(); it != executables_.end(); ++it)
        if (it->get() == &exe) {
            executables_.erase(it);
            return;
        }
}

void Vm::link(Executable& exe) {
    // vm_executable::link_un_mash (0x59F000) for every function body.
    const auto& script = exe.image.script;
    exe.linked.assign(script.code.size(), 0);
    exe.link_state.assign(script.code.size(), 0);
    for (const auto& function : script.functions) {
        const auto decoded = format::decode_pc_script_function(script, function);
        if (!decoded) continue;  // reported when a thread reaches the words
        for (const auto& ins : *decoded) link_operand(exe, ins.word);
    }
    exe.linked_done = true;
}

void Vm::link_operand(Executable& exe, std::size_t word) {
    const auto& script = exe.image.script;
    const auto& code = script.code;
    if (word >= code.size()) return;
    const auto opword = code[word];
    const auto type = static_cast<std::uint8_t>(opword & 0x7Fu);
    std::size_t at = word + 1 + ((opword & 0x80u) ? 1u : 0u);
    if (type >= kOperandWords.size() || kOperandWords[type] != 2 || at + 2 > code.size()) return;
    const std::uint16_t w0 = code[at], w1 = code[at + 1];
    std::optional<std::uint32_t> value;
    switch (type) {
    case 3:  // STR -> permanent_strings[w0]
        if (w0 < exe.strings.size()) value = exe.strings[w0];
        break;
    case 8:  // SDR -> objects_by_name[w0]->static buffer + w1
        if (w0 < exe.image.by_name.size()) value = exe.objects[exe.image.by_name[w0]]->static_data + w1;
        break;
    case 9: {  // SFR -> objects_by_name[w0]->funcs[w1]
        format::PcScriptInstruction ins;
        ins.word = word;
        ins.argument_type = type;
        ins.arguments = {w0, w1};
        if (const auto index = format::resolve_pc_script_function(script, ins))
            value = kFunctionTokenBase + static_cast<std::uint32_t>(*index);
        break;
    }
    case 10:  // LFR -> slc class list [0x965EC8][w0]->funcs[w1]
        if (w0 < 0x1000u && w1 < 0x1000u) value = kLibraryTokenBase | (std::uint32_t{w0} << 12) | w1;
        break;
    case 11:  // CLV -> class[w0] vtbl[1](mString(permanent string w1))
        if (host_.resolve_class_value && w1 < script.strings.size())
            value = host_.resolve_class_value(w0, script.strings[w1]);
        break;
    case 15:
    case 16:  // SIG / PSIG -> [0x965F08](permanent string w0); w1 unused
        if (host_.resolve_signal && w0 < script.strings.size()) value = host_.resolve_signal(script.strings[w0]);
        break;
    case 17:  // w1 == 1 ? game variables + w0 : shared variables + w0
        if (w1 == 1 ? (game_vars_ && w0 < game_vars_size_) : (shared_vars_ && w0 < shared_vars_size_))
            value = (w1 == 1 ? *game_vars_ : *shared_vars_) + w0;
        break;
    default:  // NUM / NUMR stay raw
        return;
    }
    exe.link_state[word] = value ? 1 : 2;
    exe.linked[word] = value.value_or(0);
}

// ---------------------------------------------------------------------------
// Instances and threads.
Instance* Vm::new_instance(Object& object, std::uint32_t name, std::uint32_t flags) {
    // script_instance ctor 0x5AAA40; data zeroed by 0x5A0BB0.
    auto instance = std::make_unique<Instance>();
    instance->object = &object;
    instance->name = name;
    instance->flags = flags;
    instance->data_size = object.image->data_blocksize;
    instance->data = memory_.map(instance->data_size, Memory::Kind::InstanceData, "instance data");
    instance->object_address = memory_.map(kInstanceObjectBytes, Memory::Kind::InstanceObject, "script_instance");
    Instance* raw = instance.get();
    instances_[raw->object_address] = raw;
    object.instances.push_back(std::move(instance));
    return raw;
}

std::unique_ptr<Thread> Vm::make_thread(Instance* instance, FunctionRef function, std::uint32_t user_data) {
    // vm_thread ctor 0x5A5420: flags = SUSPENDABLE, PC = start, SP = buffer,
    // entry = first, id = ++0x965F0C. Retail stack memory comes from a pool
    // and is not cleared; the port zeroes it (INFERENCE).
    auto t = std::make_unique<Thread>();
    t->id = ++thread_counter_;
    t->instance = instance;
    t->function = function;
    t->user_data = user_data;
    t->stack_base = memory_.map(kStackBytes, Memory::Kind::ThreadStack, "thread stack");
    t->sp = t->stack_base;
    t->pc = function.function().first_word;
    return t;
}

Thread* Vm::add_thread(Instance& instance, FunctionRef function) {
    // 0x5AAC20: appended at the tail; an instance with flags bit 0 starts a
    // suspendable thread suspended.
    auto t = make_thread(&instance, function, 0);
    if ((instance.flags & 1u) && (t->flags & Thread::Suspendable)) t->flags |= Thread::Suspended;
    Thread* raw = t.get();
    instance.threads.push_back(std::move(t));
    return raw;
}

void Vm::destroy_thread(Thread& thread) {
    // dtor 0x5A55E0: frame objects destroyed LIFO through [0x965F20].
    // (inst->run_callbacks(1, thread) has no host counterpart here.)
    while (!thread.frame_objects.empty()) {
        const auto key = thread.frame_objects.back().first;
        thread.frame_objects.pop_back();
        if (host_.destroy_frame_object) host_.destroy_frame_object(thread, key);
    }
    memory_.unmap(thread.stack_base);
}

void Vm::delete_thread(Instance& instance, Thread& thread) {
    // 0x5AAE60: clear parent links naming it, unlink, destroy.
    const auto id = thread.id;
    for (auto& e : executables_)
        for (auto& o : e->objects)
            for (auto& i : o->instances)
                for (auto& t : i->threads)
                    if (t->parent == id) t->parent = 0;
    for (auto it = instance.threads.begin(); it != instance.threads.end(); ++it)
        if (it->get() == &thread) {
            auto owned = std::move(*it);
            instance.threads.erase(it);
            destroy_thread(*owned);
            return;
        }
}

void Vm::kill_thread(Instance& instance, std::optional<FunctionRef> function, const Thread* keep) {
    // 0x5AD8D0: delete every other thread whose function has the same short
    // name (vm_executable+8) as the argument.
    if (!function) return;
    const auto name = function->function().name;
    std::vector<Thread*> victims;
    for (auto& t : instance.threads)
        if (t.get() != keep && t->function.function().name == name) victims.push_back(t.get());
    for (auto* t : victims) delete_thread(instance, *t);
}

void Vm::massacre_threads(Instance& instance, std::optional<FunctionRef> function, const Thread* keep) {
    // 0x5ADB80: no function -> every thread but keep; otherwise every thread
    // but keep with the same short name, each after its descendants
    // (0x5AD960; the port searches the same instance -- INFERENCE).
    if (!function) {
        std::vector<Thread*> victims;
        for (auto& t : instance.threads)
            if (t.get() != keep) victims.push_back(t.get());
        for (auto* t : victims) delete_thread(instance, *t);
        return;
    }
    const auto name = function->function().name;
    std::function<void(std::uint32_t)> descendants = [&](std::uint32_t id) {
        std::vector<Thread*> children;
        for (auto& t : instance.threads)
            if (t->parent == id && t.get() != keep) children.push_back(t.get());
        for (auto* c : children) {
            descendants(c->id);
            delete_thread(instance, *c);
        }
    };
    std::vector<Thread*> victims;
    for (auto& t : instance.threads)
        if (t.get() != keep && t->function.function().name == name) victims.push_back(t.get());
    for (auto* v : victims) {
        bool alive = false;
        for (auto& t : instance.threads) alive = alive || t.get() == v;
        if (!alive) continue;
        descendants(v->id);
        delete_thread(instance, *v);
    }
}

void Vm::remove_instance(Instance& instance) {
    // INFERENCE: threads deleted, instance unlinked and freed; no destructor
    // thread is started here.
    while (!instance.threads.empty()) delete_thread(instance, *instance.threads.front());
    auto& list = instance.object->instances;
    if (instance.object->global_instance == &instance) instance.object->global_instance = nullptr;
    instances_.erase(instance.object_address);
    memory_.unmap(instance.data);
    memory_.unmap(instance.object_address);
    for (auto it = list.begin(); it != list.end(); ++it)
        if (it->get() == &instance) {
            list.erase(it);
            return;
        }
}

Instance* Vm::create_auto_instance(Object& object, float argument) {
    // 0x5AAEF0: only when the constructor takes exactly 4 parameter bytes.
    if (object.image->functions.empty()) return nullptr;
    const FunctionRef con{object.executable, object.image->functions[0]};
    if (con.function().argument_bytes != 4) return nullptr;
    const bool global = (object.image->flags & 1u) != 0;
    auto* instance = new_instance(object, retail_hash("__auto"), 0);
    if (!global) {  // non-global: moved to the front
        auto owned = std::move(object.instances.back());
        object.instances.pop_back();
        object.instances.push_front(std::move(owned));
    } else {
        object.global_instance = instance;
    }
    auto* t = add_thread(*instance, con);
    const std::uint32_t pushed = global ? as_bits(argument) : instance->object_address;
    memory_.write_u32(t->sp, pushed);
    t->sp += 4;
    return instance;
}

Instance* Vm::add_instance(Object& object, std::uint32_t name, const std::uint8_t* parameters,
                           Thread** constructor_thread) {
    // 0x5AB120: thread on funcs[0], push the instance pointer, then
    // (parms - 4, or parms when the constructor is static) bytes of data.
    auto* instance = new_instance(object, name, 0);
    if (object.image->functions.empty()) return instance;
    const FunctionRef con{object.executable, object.image->functions[0]};
    auto* t = add_thread(*instance, con);
    memory_.write_u32(t->sp, instance->object_address);
    t->sp += 4;
    const auto& f = con.function();
    const std::uint32_t n = (f.flags & 1u) ? f.argument_bytes : f.argument_bytes - 4;
    if (parameters && n && n <= kStackBytes - 4) {
        std::memcpy(memory_.bytes(t->sp, n), parameters, n);
        t->sp += n;
    }
    if (constructor_thread) *constructor_thread = t;
    return instance;
}

Instance* Vm::add_instance(Object& object, std::uint32_t name, std::optional<FunctionRef> builder) {
    // 0x5AB200: thread on funcs[0] with the instance pointer pushed; the
    // parameter builder runs later from script_instance::run.
    auto* instance = new_instance(object, name, 0);
    if (!object.image->functions.empty()) {
        auto* t = add_thread(*instance, FunctionRef{object.executable, object.image->functions[0]});
        memory_.write_u32(t->sp, instance->object_address);
        t->sp += 4;
    }
    instance->parameter_builder = builder;
    return instance;
}

Instance* Vm::add_game_init_instance(Object& object, std::uint32_t name, std::uint32_t flags) {
    return new_instance(object, name, flags | 4u);  // 0x5AB030: no thread
}

Instance* Vm::add_plain_instance(Object& object, std::uint32_t name) {
    return new_instance(object, name, 0);  // 0x5AB0B0: no thread, flags 0
}

void Vm::build_parameters(Instance& instance) {
    // 0x5AF500: run the builder once on a temporary instance, then copy the
    // constructor's parameter bytes from the builder stack's START onto the
    // head thread. (Retail builds the temporary through 0x5AB120, which also
    // creates an unused constructor thread; the port does not, so later
    // thread ids differ by one per builder -- ids are not script-visible.)
    if (!instance.parameter_builder) return;
    const auto builder = *instance.parameter_builder;
    instance.parameter_builder.reset();
    auto* temp = new_instance(*instance.object, retail_hash("__parms_builder"), 0);
    auto* t = add_thread(*temp, builder);
    run_thread(*t);
    if (!instance.threads.empty() && !instance.object->image->functions.empty()) {
        const FunctionRef con{instance.object->executable, instance.object->image->functions[0]};
        const auto& f = con.function();
        const std::uint32_t n = (f.flags & 1u) ? f.argument_bytes : f.argument_bytes - 4;
        auto& head = *instance.threads.front();
        if (!memory_.movs(head.sp, t->stack_base, n)) record_fault(head, 0, "parameter builder copy out of range");
        else head.sp += n;
    }
    remove_instance(*temp);
}

void Vm::first_run(Executable& exe) {
    // 0x5AB440: only for executables from a mash (flags bit 1).
    exe.first_run_pending = false;
    if (!(exe.image.flags & 2u) || exe.objects.empty()) return;
    auto& global = *exe.objects[0];  // global_script_object = objects[0] (0x5B02BE)
    const auto size = global.image->static_data.size();
    if (size) std::memset(memory_.bytes(global.static_data, size), 0, size);
    for (const auto& rec : exe.image.links) {
        auto& so = *exe.objects[exe.image.by_name[rec.object]];
        std::uint32_t value = 0;
        switch (rec.kind) {
        case -1:
        case -3: {
            std::optional<FunctionRef> builder;
            if (rec.parameter_builder) builder = FunctionRef{&exe, *rec.parameter_builder};
            value = add_instance(so, rec.instance_name, builder)->object_address;
            break;
        }
        case -2:
            value = add_game_init_instance(so, rec.instance_name, 0)->object_address;
            break;
        case -4:
            value = rec.value;
            break;
        default:
            if (rec.kind >= 0 && static_cast<std::size_t>(rec.kind) < exe.strings.size()) value = exe.strings[static_cast<std::size_t>(rec.kind)];
        }
        memory_.write_u32(global.static_data + rec.static_offset, value);
    }
}

void Vm::run_frame(float time_inc, bool force) {
    // script_manager::run 0x5AF9F0. Executables run in load order; retail
    // iterates a map (0x965EE4) whose order is INFERENCE.
    time_inc_ = time_inc;
    for (auto& e : executables_)
        if (e->first_run_pending) first_run(*e);
    for (std::size_t i = 0; i < executables_.size(); ++i)
        if (!(executables_[i]->runtime_flags & 8u)) run_executable(*executables_[i], force);
}

void Vm::run_executable(Executable& exe, bool force) {
    for (auto& object : exe.objects) {  // declaration order
        for (auto it = object->instances.begin(); it != object->instances.end();) {
            auto& instance = **it;
            ++it;
            run_instance(instance, force);
        }
    }
}

void Vm::run_instance(Instance& instance, bool force) {
    instance.flags |= 2u;
    build_parameters(instance);
    for (auto it = instance.threads.begin(); it != instance.threads.end();) {
        Thread& t = **it;
        if (t.state != Thread::State::Faulted && (force || !t.suspended()) && run_thread(t)) {
            auto owned = std::move(*it);
            it = instance.threads.erase(it);
            const auto id = owned->id;
            for (auto& e : executables_)
                for (auto& o : e->objects)
                    for (auto& i : o->instances)
                        for (auto& x : i->threads)
                            if (x->parent == id) x->parent = 0;
            destroy_thread(*owned);
        } else {
            ++it;
        }
    }
}

std::optional<FunctionRef> Vm::resolve_sfr(Executable& exe, std::uint32_t operand) const {
    if (operand < kFunctionTokenBase) return std::nullopt;
    const auto index = operand - kFunctionTokenBase;
    if (index >= exe.image.script.functions.size()) return std::nullopt;
    return FunctionRef{&exe, index};
}

// ---------------------------------------------------------------------------
// vm_thread::run (0x5ADD00).
bool Vm::run_thread(Thread& t) {
    if (t.state == Thread::State::Faulted) return false;
    if (!t.pc || !t.function.executable) return true;
    auto& exe = *t.function.executable;
    const auto& code = exe.image.script.code;
    Memory& m = memory_;
    t.state = Thread::State::Runnable;
    t.fault.clear();

    std::uint32_t arg = 0, prev_arg = 0;
    bool running = true, kill = false;
    bool indexed = false;
    std::int32_t element_size = 0;
    float element_index = 0;
    std::uint8_t last_opcode = 0;
    std::size_t budget = config_.instruction_budget;
    std::size_t op_pc = *t.pc;

    const auto fault = [&](std::string why) {
        t.state = Thread::State::Faulted;
        t.fault = why;
        t.pc = op_pc;
        record_fault(t, op_pc, std::move(why));
        running = false;
        kill = false;
    };
    const auto in_stack = [&](Address a, std::uint32_t n) {
        return a >= t.stack_base && a + n <= t.stack_base + kStackBytes && a + n >= a;
    };
    const auto top_addr = [&]() { return t.sp - 4; };
    const auto read = [&](Address a, std::uint32_t& v) {
        if (!m.read_u32(a, v)) {
            fault("read of unmapped address");
            return false;
        }
        return true;
    };
    const auto write = [&](Address a, std::uint32_t v) {
        if (!m.write_u32(a, v)) {
            fault("write to unmapped address");
            return false;
        }
        return true;
    };
    const auto copy = [&](Address dst, Address src, std::uint32_t n) {
        if (!m.movs(dst, src, n)) {
            fault("copy over unmapped memory");
            return false;
        }
        return true;
    };
    const auto pop = [&](std::uint32_t& v) {
        if (!in_stack(t.sp - 4, 4)) {
            fault("stack underflow (retail reads below the stack buffer)");
            return false;
        }
        t.sp -= 4;
        return read(t.sp, v);
    };
    const auto push = [&](std::uint32_t v) {
        if (!in_stack(t.sp, 4)) {
            fault("stack overflow (retail writes into the thread object)");
            return false;
        }
        if (!write(t.sp, v)) return false;
        t.sp += 4;
        return true;
    };
    const auto push_from = [&](Address src, std::uint32_t n) {  // vm_stack::push 0x502AC0
        if (!in_stack(t.sp, n)) {
            fault("stack overflow (retail writes into the thread object)");
            return false;
        }
        if (!copy(t.sp, src, n)) return false;
        t.sp += n;
        return true;
    };
    const auto top = [&](float& v) {
        std::uint32_t bits;
        if (!in_stack(top_addr(), 4)) {
            fault("stack underflow");
            return false;
        }
        if (!read(top_addr(), bits)) return false;
        v = as_float(bits);
        return true;
    };
    const auto set_top = [&](std::uint32_t bits) { return write(top_addr(), bits); };
    const auto instance_data = [&](std::uint32_t pointer, Address& data) {
        auto* inst = instance_at(pointer);
        if (!inst) {
            fault("instance pointer does not name a script_instance");
            return false;
        }
        data = inst->data;
        return true;
    };
    const auto block = [&](std::string why) {  // yield before the instruction, report
        t.state = Thread::State::BlockedOnHost;
        t.fault = std::move(why);
        t.pc = op_pc;
        running = false;
    };

    while (running) {
        op_pc = *t.pc;
        if (budget == 0) {
            fault("instruction budget exhausted");
            break;
        }
        --budget;
        if (last_opcode != 60 && last_opcode != 61) prev_arg = arg;
        if (op_pc >= code.size()) {
            fault("PC outside the code image");
            break;
        }
        std::size_t pc = op_pc;
        const std::uint16_t opword = code[pc++];
        const std::uint8_t opcode = static_cast<std::uint8_t>(opword >> 8);
        const std::uint8_t type = opword & 0x7Fu;
        std::uint32_t dsize = 4;
        if (opword & 0x80u) {
            if (pc >= code.size()) {
                fault("truncated instruction");
                break;
            }
            dsize = code[pc++];
        }
        if (type >= kOperandWords.size() || kOperandWords[type] < 0) {
            fault("argument type outside the retail operand table");
            break;
        }
        const int words = kOperandWords[type];
        if (pc + static_cast<std::size_t>(words) > code.size()) {
            fault("truncated instruction");
            break;
        }
        if (words == 2) {
            switch (exe.link_state[op_pc]) {
            case 0:
                arg = (std::uint32_t{code[pc]} << 16) | code[pc + 1];
                break;
            case 1:
                arg = exe.linked[op_pc];
                break;
            default: {
                // Retry: the host may have bound the resolver since linking.
                link_operand(exe, op_pc);
                if (exe.link_state[op_pc] == 1) {
                    arg = exe.linked[op_pc];
                    break;
                }
                block("operand of argument type " + std::to_string(type) + " is not resolvable by the host");
                continue;
            }
            }
        } else if (words == 1) {
            arg = (arg & 0xFFFF0000u) | code[pc];
        }
        if (!running) break;
        pc += static_cast<std::size_t>(words);
        t.pc = pc;
        last_opcode = opcode;
        const auto branch = [&](std::uint32_t offset) {
            const std::int32_t bytes = s16(offset);
            if (bytes & 1) {
                fault("odd branch displacement");
                return;
            }
            t.pc = static_cast<std::size_t>(static_cast<std::int64_t>(pc) + bytes / 2);
        };

        // Binary numeric helper: NUMR (arg op top), NUM (top op arg), NULL (a op b).
        const auto binary = [&](auto&& opf, bool numr, bool num, bool null) {
            float a, b;
            if (type == 2 && numr) {
                if (!top(b)) return;
                set_top(opf(as_float(arg), b));
            } else if (type == 1 && num) {
                if (!top(a)) return;
                set_top(opf(a, as_float(arg)));
            } else if (type == 0 && null) {
                std::uint32_t bits;
                if (!pop(bits) || !top(a)) return;
                set_top(opf(a, as_float(bits)));
            } else {
                ++inert_executed_;
            }
        };
        const auto fbin = [&](auto&& f) { return [f](float a, float b) { return as_bits(f(a, b)); }; };

        switch (opcode) {
        case 0:  // ADD: NUM top = arg + top; NULL a + b
            binary(fbin([](float a, float b) { return a + b; }), false, true, true);
            break;
        case 1:   // AND
        case 27:  // OR
        case 35:  // XOR
            binary(
                [opcode](float a, float b) {
                    const auto x = ftol(a), y = ftol(b);
                    const std::int32_t r = opcode == 1 ? (x & y) : opcode == 27 ? (x | y) : (x ^ y);
                    return as_bits(static_cast<float>(r));
                },
                false, true, true);
            break;
        case 2: {  // BF: pop; branch when zero
            std::uint32_t v;
            if (!pop(v)) break;
            if (as_float(v) == 0.0f) branch(arg);
            break;
        }
        case 3:  // BRA
            branch(arg);
            break;
        case 4: {  // BSL -> call_script_library_function (0x58F7E0)
            if (type != 10 || arg < kLibraryTokenBase || arg >= kFunctionTokenBase) {
                fault("BSL without a library function operand");
                break;
            }
            const auto cls = static_cast<std::uint16_t>((arg >> 12) & 0xFFFu);
            const auto slot = static_cast<std::uint16_t>(arg & 0xFFFu);
            const auto found = natives_.find({cls, slot});
            if (found == natives_.end()) {
                record_unbound(t, op_pc, cls, slot);
                block("unbound native class " + std::to_string(cls) + " slot " + std::to_string(slot));
                break;
            }
            const Address old_sp = t.sp;
            NativeContext ctx(*this, t, static_cast<NativeEntry>(t.entry));
            const bool done = found->second(ctx);
            if (ctx.failure()) {
                t.sp = old_sp;
                fault("native class " + std::to_string(cls) + " slot " + std::to_string(slot) + ": " + *ctx.failure());
                break;
            }
            if (done) {
                t.entry = 0;
                t.last_block_pc.reset();
            } else {
                t.pc = op_pc;
                t.sp = old_sp;
                t.entry = 1;
                if (t.last_block_pc && *t.last_block_pc == op_pc) {
                    t.block_time += time_inc_;
                    if (t.block_time > 10.0f) t.block_time = 0;  // [0x871D34] = 10.0
                } else {
                    t.last_block_pc = op_pc;
                    t.block_time = 0;
                }
                running = false;
            }
            break;
        }
        case 5: {  // BSR: push_PC, jump
            const auto f = resolve_sfr(exe, arg);
            if (!f) {
                fault("BSR without a script function operand");
                break;
            }
            t.pc_stack.push_back(pc);
            t.pc = f->function().first_word;
            break;
        }
        case 6:    // BST spawn_sub_thread (0x5AB670)
        case 7: {  // BTH spawn_parallel_thread (0x5AB710): pops the target instance
            const auto f = resolve_sfr(exe, arg);
            if (!f) {
                fault("thread spawn without a script function operand");
                break;
            }
            Instance* target = t.instance;
            if (opcode == 7) {
                std::uint32_t p;
                if (!pop(p)) break;
                target = instance_at(p);
                if (!target) {
                    fault("BTH target is not a script_instance");
                    break;
                }
            }
            const std::uint32_t parms = f->function().argument_bytes;
            if (!in_stack(t.sp - parms, parms) || parms > kStackBytes) {
                fault("spawn parameters below the stack");
                break;
            }
            auto* child = add_thread(*target, *f);
            child->parent = t.id;
            child->flags = (child->flags & ~std::uint32_t{Thread::Suspendable}) | (t.flags & Thread::Suspendable);
            if (!(t.flags & Thread::Suspendable)) child->flags &= ~std::uint32_t{Thread::Suspended};
            child->tag = t.tag;
            m.movs(child->sp, t.sp - parms, parms);
            child->sp += parms;
            t.sp -= parms;
            break;
        }
        case 8:
        case 14: {  // DEC / INC
            float v;
            if (top(v)) set_top(as_bits(opcode == 8 ? v - 1.0f : v + 1.0f));
            break;
        }
        case 9:  // DIV: NUMR arg/top, NUM top/arg, NULL a/b
            binary(fbin([](float a, float b) { return a / b; }), true, true, true);
            break;
        case 10: {  // DUP (0x5AF074)
            if (type == 0) {
                push_from(t.sp - dsize, dsize);
            } else if (type == 6) {
                copy(t.sp + static_cast<Address>(s16(arg)), t.sp - dsize, dsize);
            } else if (type == 7) {
                std::uint32_t p;
                Address data;
                if (pop(p) && instance_data(p, data)) copy(data + static_cast<Address>(s16(arg)), t.sp - dsize, dsize);
            } else if (type == 8) {
                copy(arg, t.sp - dsize, dsize);
            } else {
                ++inert_executed_;
            }
            break;
        }
        case 11:
        case 23: {  // EQ / NE (NULL, NUM); NaN compares unequal
            const bool eq = opcode == 11;
            binary([eq](float a, float b) { return truth(eq ? a == b : !(a == b)); }, false, true, true);
            break;
        }
        case 12:  // GE
            binary([](float a, float b) { return truth(a >= b); }, true, true, true);
            break;
        case 13:  // GT
            binary([](float a, float b) { return truth(a > b); }, true, true, true);
            break;
        case 16:  // LE
            binary([](float a, float b) { return truth(a <= b); }, true, true, true);
            break;
        case 20:  // LT
            binary([](float a, float b) { return truth(a < b); }, true, true, true);
            break;
        case 15: {  // KIL
            if (type == 0) {
                running = false;
                kill = true;
                break;
            }
            if (type != 9) {
                ++inert_executed_;
                break;
            }
            const auto f = resolve_sfr(exe, arg);
            if (!f) {
                fault("KIL without a script function operand");
                break;
            }
            const Thread* keep = nullptr;
            if (t.function == *f) {
                running = false;
                kill = true;
                keep = &t;
            }
            kill_thread(*t.instance, f, keep);
            break;
        }
        case 18: {  // LNT
            float v;
            if (top(v)) set_top(truth(v == 0.0f));
            break;
        }
        case 21: {  // MOD (integer; a zero divisor faults the retail game)
            const auto mod = [&](std::int32_t x, std::int32_t y, std::uint32_t& out) {
                if (y == 0 || (x == std::numeric_limits<std::int32_t>::min() && y == -1)) {
                    fault("integer divide fault in MOD (retail #DE)");
                    return false;
                }
                out = as_bits(static_cast<float>(x % y));
                return true;
            };
            float a, b;
            std::uint32_t out;
            if (type == 2) {
                if (top(b) && mod(ftol(as_float(arg)), ftol(b), out)) set_top(out);
            } else if (type == 1) {
                if (top(a) && mod(ftol(a), ftol(as_float(arg)), out)) set_top(out);
            } else if (type == 0) {
                std::uint32_t bits;
                if (pop(bits) && top(a) && mod(ftol(a), ftol(as_float(bits)), out)) set_top(out);
            } else {
                ++inert_executed_;
            }
            break;
        }
        case 22:  // MUL: NUM arg*top; NULL a*b
            binary(fbin([](float a, float b) { return b * a; }), false, true, true);
            break;
        case 24: {  // NEG (fchs)
            float v;
            if (top(v)) set_top(as_bits(v) ^ 0x80000000u);
            break;
        }
        case 26: {  // NOT
            float v;
            if (top(v)) set_top(as_bits(static_cast<float>(~ftol(v))));
            break;
        }
        case 28: {  // POP (0x5AF098)
            if (type == 0) {
                if (!in_stack(t.sp - dsize, dsize)) {
                    fault("stack underflow");
                    break;
                }
                t.sp -= dsize;
                break;
            }
            if (type != 6 && type != 7 && type != 8 && type != 17) {
                ++inert_executed_;
                break;
            }
            Address base = 0;
            if (type == 6) base = t.sp + static_cast<Address>(s16(arg));
            if (type == 7) {
                std::uint32_t p;
                Address data;
                if (!pop(p) || !instance_data(p, data)) break;
                base = data + static_cast<Address>(s16(arg));
            }
            if (type == 8 || type == 17) base = arg;
            std::uint32_t n = dsize;
            if (indexed) {
                indexed = false;
                n = static_cast<std::uint32_t>(element_size);
                base += static_cast<Address>(ftol(element_index) * element_size);
            }
            if (!in_stack(t.sp - n, n)) {
                fault("stack underflow");
                break;
            }
            if (copy(base, t.sp - n, n)) t.sp -= n;
            break;
        }
        case 29: {  // PSH (0x5AF0C0)
            switch (type) {
            case 1:
            case 3:
            case 11:
                push(arg);
                break;
            case 6:
                push_from(t.sp + static_cast<Address>(s16(arg)), dsize);
                break;
            case 7: {
                std::uint32_t p;
                Address data;
                if (pop(p) && instance_data(p, data)) push_from(data + static_cast<Address>(s16(arg)), dsize);
                break;
            }
            case 8:
            case 17:
                push_from(arg, dsize);
                break;
            case 15:
                t.signal_source = 0;
                push(arg);
                break;
            case 16: {
                std::uint32_t v;
                if (!pop(v)) break;
                t.signal_source = v;
                push(arg);
                break;
            }
            default:
                ++inert_executed_;
            }
            break;
        }
        case 30:  // RET: pop_PC; an empty PC stack ends the thread
            if (t.pc_stack.empty()) {
                t.pc.reset();
                running = false;
                kill = true;
            } else {
                t.pc = t.pc_stack.back();
                t.pc_stack.pop_back();
            }
            break;
        case 31:
        case 32:  // SHL / SHR (sar), count & 31
            binary(
                [opcode](float a, float b) {
                    const auto x = ftol(a);
                    const auto c = static_cast<std::uint32_t>(ftol(b)) & 31u;
                    const std::int32_t r =
                        opcode == 31 ? static_cast<std::int32_t>(static_cast<std::uint32_t>(x) << c) : (x >> c);
                    return as_bits(static_cast<float>(r));
                },
                true, true, true);
            break;
        case 33: {  // SPA: move SP, then destroy frame objects at or above it
            const Address sp = t.sp + static_cast<Address>(s16(arg));
            if (!in_stack(sp, 0) || sp > t.stack_base + kStackBytes) {
                fault("SPA moves SP outside the stack");
                break;
            }
            t.sp = sp;
            while (!t.frame_objects.empty() && t.frame_objects.back().second >= t.sp) {
                const auto key = t.frame_objects.back().first;
                t.frame_objects.pop_back();
                if (host_.destroy_frame_object) host_.destroy_frame_object(t, key);
            }
            break;
        }
        case 34:  // SUB: NUMR arg-top, NUM top-arg, NULL a-b
            binary(fbin([](float a, float b) { return a - b; }), true, true, true);
            break;
        case 37:
        case 38: {  // STR_EQ / STR_NE
            std::uint32_t a = 0, b = arg;
            if (type == 0) {
                if (!pop(b)) break;
            } else if (type != 3) {
                ++inert_executed_;
                break;
            }
            if (!in_stack(top_addr(), 4) || !read(top_addr(), a)) break;
            const auto sa = m.read_string(a), sb = m.read_string(b);
            if (!sa || !sb) {
                fault("string comparison on an unmapped string");
                break;
            }
            const bool equal = std::strcmp(sa->c_str(), sb->c_str()) == 0;
            set_top(truth(opcode == 37 ? equal : !equal));
            break;
        }
        case 43:
        case 44:
        case 45:
        case 46: {  // ECB / ESB / ECO / SCO (0x58F890, 0x58F900)
            const auto f = resolve_sfr(exe, arg);
            if (!f) {
                fault("event callback without a script function operand");
                break;
            }
            if (!host_.create_event_callback) {
                block("no host for create_event_callback");
                break;
            }
            const bool is_static = opcode == 44 || opcode == 46;
            const std::uint32_t parms = f->function().argument_bytes;
            EventCallbackRequest req;
            req.thread = &t;
            req.opcode = static_cast<Opcode>(opcode);
            req.function = *f;
            req.parameter_bytes = parms;
            req.flag = opcode == 45 || opcode == 46;
            req.signal_source = t.signal_source;
            if (!is_static) {
                std::uint32_t target;
                if (!pop(target)) break;
                req.target_instance = target;
            } else {
                req.target_instance = t.instance->object_address;
            }
            if (!in_stack(t.sp - parms - 4, parms + 4)) {
                fault("event callback parameters below the stack");
                break;
            }
            t.sp -= parms;
            req.parameters = t.sp;
            std::uint32_t signal;
            if (!pop(signal)) break;
            req.signal = signal;
            host_.create_event_callback(req);
            break;
        }
        case 47: {  // raise_event (0x599710)
            if (!host_.raise_event) {
                block("no host for raise_event");
                break;
            }
            std::uint32_t target = 0;
            if (type == 16 && !pop(target)) break;
            host_.raise_event(t, arg, static_cast<ArgType>(type), target);
            break;
        }
        case 48:  // raise_all_event (0x58F960)
            if (!host_.raise_all_event) {
                block("no host for raise_all_event");
                break;
            }
            host_.raise_all_event(t, arg);
            break;
        case 49:
        case 55: {  // kill_thread / massacre_threads on a popped instance
            std::uint32_t p;
            if (!pop(p)) break;
            auto* si = instance_at(p);
            if (!si) {
                fault("thread kill on something that is not a script_instance");
                break;
            }
            const auto f = resolve_sfr(exe, arg);
            if (!f) {
                fault("thread kill without a script function operand");
                break;
            }
            if (t.instance == si && t.function == *f) {
                running = false;
                kill = true;
            }
            if (opcode == 49) kill_thread(*si, f, kill ? &t : nullptr);
            else massacre_threads(*si, f, &t);
            break;
        }
        case 50: {  // branch when top is zero, no pop
            float v;
            if (top(v) && v == 0.0f) branch(arg);
            break;
        }
        case 51:
        case 52: {  // number to temp string (chuck_itoa / chuck_ftoa)
            std::uint32_t bits;
            if (!pop(bits)) break;
            std::string text;
            if (opcode == 51) {
                // chuck_itoa 0x58FB60: wrapping negate, idiv digits, reverse.
                std::int32_t n = ftol(as_float(bits));
                const bool negative = n < 0;
                if (negative) n = static_cast<std::int32_t>(0u - static_cast<std::uint32_t>(n));
                do {
                    text.push_back(static_cast<char>('0' + n % 10));
                    n /= 10;
                } while (n != 0);
                if (negative) text.push_back('-');
                std::reverse(text.begin(), text.end());
            } else {
                // chuck_ftoa 0x58FBC0: _snprintf("%.3f"); host formatting is
                // used (PARTIAL: msvcr71 renders NaN/inf differently).
                char buffer[512];
                std::snprintf(buffer, sizeof(buffer), "%.3f", static_cast<double>(as_float(bits)));
                buffer[255] = 0;
                text = buffer;
            }
            push(install_temp_string(text));
            break;
        }
        case 53: {  // string concatenation into a temp string
            std::uint32_t b, a;
            if (!pop(b) || !pop(a)) break;
            const auto sa = m.read_string(a), sb = m.read_string(b);
            if (!sa || !sb) {
                fault("string concatenation on an unmapped string");
                break;
            }
            // chuck_strcpy(buf, a, 256); strncat(buf, b, 256); buf[255] = 0.
            // (Retail strncat can overrun the 256-byte static buffer at
            // 0x967E90; the overrun is not modelled.)
            std::string text = sa->substr(0, 255) + sb->substr(0, 256);
            push(install_temp_string(text.substr(0, 255)));
            break;
        }
        case 54: {  // massacre the caller's instance
            if (type == 0) {
                massacre_threads(*t.instance, std::nullopt, &t);
                running = false;
                kill = true;
                break;
            }
            const auto f = resolve_sfr(exe, arg);
            if (!f) {
                fault("massacre without a script function operand");
                break;
            }
            massacre_threads(*t.instance, f, &t);
            break;
        }
        case 56: {  // indexed load relative to the stack (prev_arg = SPR offset)
            const std::int32_t es = s16(arg);
            const Address sp = t.sp - static_cast<Address>(es) - 4;
            std::uint32_t idx_bits;
            if (!in_stack(sp, 4) || !read(sp, idx_bits)) {
                if (running) fault("stack underflow");
                break;
            }
            const Address src = sp + static_cast<Address>(s16(prev_arg)) +
                                static_cast<Address>((ftol(as_float(idx_bits)) + 1) * es);
            if (!in_stack(sp, static_cast<std::uint32_t>(es))) {
                fault("stack overflow");
                break;
            }
            if (copy(sp, src, static_cast<std::uint32_t>(es))) t.sp = sp + static_cast<Address>(es);
            break;
        }
        case 57: {  // arm an indexed POP
            std::uint32_t v;
            if (!pop(v)) break;
            indexed = true;
            element_size = s16(arg);
            element_index = as_float(v);
            break;
        }
        case 58: {  // indexed load from an instance
            const std::int32_t es = s16(arg);
            std::uint32_t p, ia, ib;
            Address data;
            if (!pop(p) || !pop(ia) || !pop(ib) || !instance_data(p, data)) break;
            const Address src = data + static_cast<Address>(ftol(as_float(ib)) * es + ftol(as_float(ia)));
            push_from(src, static_cast<std::uint32_t>(es));
            break;
        }
        case 59: {  // indexed load from static data (prev_arg = SDR address)
            const std::int32_t es = s16(arg);
            if (!in_stack(t.sp - static_cast<Address>(es), static_cast<std::uint32_t>(es))) {
                fault("stack underflow");
                break;
            }
            t.sp -= static_cast<Address>(es);
            std::uint32_t idx_bits;
            if (!pop(idx_bits)) break;
            const Address src = prev_arg + static_cast<Address>(ftol(as_float(idx_bits)) * es);
            push_from(src, static_cast<std::uint32_t>(es));
            break;
        }
        default:  // 17, 19, 25, 36, 39-42, 60-65 and >= 0x42: no operation
            ++inert_executed_;
            break;
        }
    }
    if (!kill && t.state == Thread::State::Runnable && !t.pc) kill = true;
    return kill;
}

}  // namespace openusm::chuck

#pragma once

// CHUCK script virtual machine, ported from the retail PC interpreter.
//
// Provenance: every opcode and scheduling rule below was read from the
// USM.exe (PC, 2005) disassembly. The retail interpreter is vm_thread::run at
// 0x5ADD00 (argument-type table 0x5AEF48/0x5AEF58, opcode table 0x5AEF6C,
// 66 entries). Addresses are cited per rule in chuck_vm.cpp. Nothing here is
// taken from the decompiled corpus; where its names were useful they are only
// names.
//
// Memory model. Retail CHUCK manipulates raw 32-bit pointers: strings, static
// data, instance pointers and game variables are all addresses held in 4-byte
// stack cells. The port keeps that model with a private 32-bit address space
// (Memory) whose regions stand for the retail allocations. A stray pointer
// that would have crashed or corrupted the retail game faults the thread
// instead; that is the only deliberate departure and it is reported.
//
// Natives. A library call (BSL, operand class/slot) is dispatched to a
// pluggable table. An unbound native never runs and never guesses its stack
// effect: the thread stops before the call with the stack untouched and the
// call is reported (unbound_natives()). Binding it later lets the thread
// resume exactly at that call.

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <list>
#include <map>
#include <memory>
#include <optional>
#include <utility>
#include <string>
#include <unordered_map>
#include <vector>

#include "core/result.h"
#include "format/pc_script.h"

namespace openusm::chuck {

using Address = std::uint32_t;

// ---------------------------------------------------------------------------
// Opcodes (high byte of the opword). Mnemonics for 0..46 and 55 are the
// retail enum names; the others have no retail name in the evidence and are
// named after the behaviour of their 0x5ADD00 handler.
enum class Opcode : std::uint8_t {
    Add = 0, And = 1, Bf = 2, Bra = 3, Bsl = 4, Bsr = 5, Bst = 6, Bth = 7,
    Dec = 8, Div = 9, Dup = 10, Eq = 11, Ge = 12, Gt = 13, Inc = 14, Kil = 15,
    Le = 16, Lnt = 18, Lt = 20, Mod = 21, Mul = 22, Ne = 23, Neg = 24, Nop = 25,
    Not = 26, Or = 27, Pop = 28, Psh = 29, Ret = 30, Shl = 31, Shr = 32, Spa = 33,
    Sub = 34, Xor = 35, StrEq = 37, StrNe = 38, Ecb = 43, Esb = 44, Eco = 45, Sco = 46,
    RaiseEvent = 47, RaiseAllEvent = 48, KillOther = 49, BfKeep = 50,
    NumToStr = 51, FloatToStr = 52, StrCat = 53, Massacre = 54, Ms2 = 55,
    IndexedStackLoad = 56, IndexedStore = 57, IndexedInstanceLoad = 58,
    IndexedStaticLoad = 59, Marker = 60,
};

// Operand kinds (low 7 bits of the opword).
enum class ArgType : std::uint8_t {
    Null = 0, Num = 1, NumR = 2, Str = 3, Word = 4, Pcr = 5, Spr = 6, Popo = 7,
    Sdr = 8, Sfr = 9, Lfr = 10, Clv = 11, Sig = 15, PSig = 16, GlobalVar = 17,
};

[[nodiscard]] const char* opcode_name(std::uint8_t opcode) noexcept;

// ---------------------------------------------------------------------------
// 32-bit address space standing in for retail heap/static memory.
class Memory {
public:
    enum class Kind : std::uint8_t {
        ThreadStack, InstanceObject, InstanceData, StaticData, StringTable,
        TempStrings, GameVariables, SharedVariables, Host,
    };
    struct Region {
        Address base = 0;
        Kind kind = Kind::Host;
        std::vector<std::uint8_t> bytes;
        std::string label;
    };

    Address map(std::size_t size, Kind kind, std::string label);
    void unmap(Address base);
    [[nodiscard]] const Region* region_of(Address address) const;
    // Pointer to n bytes at address, or nullptr when the range is not inside
    // one mapped region.
    [[nodiscard]] std::uint8_t* bytes(Address address, std::size_t n);
    [[nodiscard]] const std::uint8_t* bytes(Address address, std::size_t n) const;
    bool read_u32(Address address, std::uint32_t& out) const;
    bool write_u32(Address address, std::uint32_t value);
    // NUL-terminated string at address; nullopt when it runs off its region.
    [[nodiscard]] std::optional<std::string> read_string(Address address) const;
    // rep movsd then rep movsb, front to back, exactly as the retail copies
    // (overlapping ranges therefore behave like the retail ones).
    bool movs(Address destination, Address source, std::uint32_t count);

private:
    std::map<Address, Region> regions_;
    Address next_ = 0x00100000;
};

// ---------------------------------------------------------------------------
// Parsed script image (script_executable mash). parse_program_image reads the
// object records, static data and link records that pc_script skips.
struct ObjectImage {
    std::uint32_t name = 0;
    std::uint32_t flags = 0;            // script_object+0x30; bit 0 = global
    std::uint32_t data_blocksize = 0;   // script_object+0x1C, instance data size
    std::int32_t destructor_slot = -1;  // script_object+0x28
    std::vector<std::uint8_t> static_data;
    std::vector<std::size_t> functions;  // indices into script.functions, slot order
};

struct LinkRecordImage {             // script_executable::info_t, 0x1C bytes
    std::uint32_t instance_name = 0; // +0x00
    std::uint32_t static_offset = 0; // +0x0C into the global object static data
    std::int32_t kind = 0;           // +0x10: -1,-3 instance, -2 game-init instance, -4 value, >=0 string
    std::uint32_t value = 0;         // +0x14
    std::uint32_t object = 0;        // +0x18, name-order object index
    std::optional<std::size_t> parameter_builder;  // kind -1: function appended after the records
};

struct ProgramImage {
    std::string name;
    std::uint32_t flags = 0;  // script_executable+0x50; bit 1 = from mash (first_run applies)
    format::PcScriptExecutable script;
    std::vector<ObjectImage> objects;      // declaration order
    std::vector<std::size_t> by_name;      // name-order index -> declaration index
    std::vector<LinkRecordImage> links;
};

[[nodiscard]] Result<ProgramImage> parse_program_image(const std::uint8_t* data, std::size_t size) noexcept;

// script_gv / script_sv resource "master" (GAME.PCPACK, key types 42 and 43).
struct GlobalVariableBlock {
    bool game = false;  // container flags bit 1: game (operand word 1 == 1) else shared
    std::vector<std::uint8_t> initial;
    std::vector<std::pair<std::string, std::uint32_t>> names;  // name -> byte offset
};
[[nodiscard]] Result<GlobalVariableBlock> parse_global_variable_block(const std::uint8_t* data,
                                                                       std::size_t size) noexcept;

// all_slc_functions_mac (SLF_LIST, CITY_ARENA.PCPACK): per library class, one
// 32-bit word per function slot. The words are NOT signature-string hashes
// (none is in string_hash_dictionary.txt); names come from the registration
// order recovered by analysis/slf_names.py, keyed by (class, slot).
using LibraryTable = std::vector<std::vector<std::uint32_t>>;
[[nodiscard]] Result<LibraryTable> parse_library_table(const std::uint8_t* data, std::size_t size) noexcept;

// ---------------------------------------------------------------------------
class Vm;
struct Instance;
struct Executable;

struct FunctionRef {
    Executable* executable = nullptr;
    std::size_t index = 0;  // into executable->image.script.functions
    [[nodiscard]] const format::PcScriptFunction& function() const;
    bool operator==(const FunctionRef& other) const noexcept {
        return executable == other.executable && index == other.index;
    }
};

struct Thread {
    enum Flag : std::uint32_t { Suspended = 1, Suspendable = 2 };
    enum class State : std::uint8_t { Runnable, BlockedOnHost, Faulted };

    std::uint32_t id = 0;              // +0x1E4, ++0x965F0C
    Instance* instance = nullptr;      // +0x0C
    FunctionRef function;              // +0x10
    std::uint32_t parent = 0;          // +0x14, spawning thread id (0 = none)
    std::uint32_t signal_source = 0;   // +0x18, set by PSH SIG/PSIG
    std::uint32_t flags = Suspendable; // +0x1C
    Address stack_base = 0;            // +0x20..+0x1A0, 0x180 bytes
    Address sp = 0;                    // +0x1A4
    std::optional<std::size_t> pc;     // +0x1AC, word index into the code image
    std::optional<std::size_t> last_block_pc;  // +0x1B0
    float block_time = 0;              // +0x1B4
    std::vector<std::size_t> pc_stack; // +0x1B8
    std::vector<std::pair<std::uint32_t, Address>> frame_objects;  // +0x1C8
    std::uint32_t entry = 0;           // +0x1D8, 0 first entry, 1 recall
    std::uint32_t user_data = 0;       // +0x1DC
    std::uint32_t tag = 0;             // +0x1E0, inherited by spawned threads

    State state = State::Runnable;
    std::string fault;                 // reason when Faulted or BlockedOnHost

    [[nodiscard]] bool suspended() const noexcept { return (flags & Suspended) != 0; }
};

struct Object;
struct Instance {
    Address object_address = 0;  // what scripts hold: the script_instance pointer
    std::uint32_t name = 0;
    Address data = 0;
    std::uint32_t data_size = 0;
    std::uint32_t flags = 0;     // +0x30; bit 0 suspends new threads
    Object* object = nullptr;
    std::optional<FunctionRef> parameter_builder;  // +0x28
    std::list<std::unique_ptr<Thread>> threads;
};

struct Object {
    Executable* executable = nullptr;
    std::size_t declaration_index = 0;
    const ObjectImage* image = nullptr;
    Address static_data = 0;
    std::list<std::unique_ptr<Instance>> instances;
    Instance* global_instance = nullptr;
};

struct Executable {
    ProgramImage image;
    std::vector<std::unique_ptr<Object>> objects;  // declaration order
    std::vector<Address> strings;                  // permanent string addresses
    std::vector<std::uint32_t> linked;             // per code word: resolved operand
    std::vector<std::uint8_t> link_state;          // 0 raw, 1 resolved, 2 unresolved
    bool linked_done = false, first_run_pending = true;
    std::uint32_t runtime_flags = 0;               // bit 3 skips the executable in run_frame
};

// Host side of the engine function pointers the retail interpreter calls.
struct EventCallbackRequest {  // [0x965F10](thread, signal, field_18, target, function, params, flag)
    Thread* thread = nullptr;
    Opcode opcode = Opcode::Ecb;
    std::uint32_t signal = 0;
    std::uint32_t signal_source = 0;
    Address target_instance = 0;
    FunctionRef function;
    Address parameters = 0;
    std::uint32_t parameter_bytes = 0;
    bool flag = false;  // false for ECB/ESB, true for ECO/SCO
};

struct Host {
    std::function<std::optional<std::uint32_t>(const std::string&)> resolve_signal;  // [0x965F08]
    std::function<std::optional<std::uint32_t>(std::uint16_t, const std::string&)> resolve_class_value;  // slc vtbl+4
    std::function<void(const EventCallbackRequest&)> create_event_callback;          // [0x965F10]
    std::function<void(Thread&, std::uint32_t, ArgType, Address)> raise_event;       // [0x965F14]
    std::function<void(Thread&, std::uint32_t)> raise_all_event;                     // [0x965F18]
    std::function<void(Thread&, std::uint32_t)> destroy_frame_object;                // [0x965F20]
};

enum class NativeEntry : std::uint32_t { First = 0, Recall = 1 };

class NativeContext {
public:
    NativeContext(Vm& vm, Thread& thread, NativeEntry entry) : vm_(vm), thread_(thread), entry_(entry) {}
    [[nodiscard]] Vm& vm() noexcept { return vm_; }
    [[nodiscard]] Thread& thread() noexcept { return thread_; }
    [[nodiscard]] NativeEntry entry() const noexcept { return entry_; }
    // Stack access in retail vm_stack terms. A failure marks the call failed.
    std::optional<std::uint32_t> pop_u32();
    std::optional<float> pop_num();
    std::optional<std::string> pop_string();
    bool push_u32(std::uint32_t value);
    bool push_num(float value);
    // field_1C8: destroyed through Host::destroy_frame_object when SPA drops
    // the stack below address, or when the thread is deleted.
    bool register_frame_object(std::uint32_t key, std::optional<Address> address = std::nullopt);
    void fail(std::string reason) { failure_ = std::move(reason); }
    [[nodiscard]] const std::optional<std::string>& failure() const noexcept { return failure_; }

private:
    Vm& vm_;
    Thread& thread_;
    NativeEntry entry_;
    std::optional<std::string> failure_;
};

// Return true when the call completed. false makes the thread yield and the
// same call is re-entered next frame with NativeEntry::Recall (0x58F7E0).
using NativeFunction = std::function<bool(NativeContext&)>;

struct UnboundNative {
    std::uint16_t library_class = 0, slot = 0;
    std::optional<std::uint32_t> table_word;  // SLF_LIST word for the slot, when the table is set
    std::string executable;
    std::uint32_t function = 0;  // full name hash of the calling function
    std::size_t word = 0;
    std::size_t hits = 0;
};

struct VmFault {
    std::string executable;
    std::uint32_t function = 0;
    std::size_t word = 0;
    std::uint32_t thread = 0;
    std::string reason;
};

class Vm {
public:
    struct Config {
        // Not retail: retail runs a thread until it yields; a script loop
        // without a yield would hang the game. Exceeding this faults instead.
        std::size_t instruction_budget = 1000000;
    };

    explicit Vm(Host host = {});
    Vm(Host host, Config config);
    ~Vm();
    Vm(const Vm&) = delete;
    Vm& operator=(const Vm&) = delete;

    Host& host() noexcept { return host_; }
    Memory& memory() noexcept { return memory_; }

    // script_executable::un_mash (objects in declaration order; a global
    // object gets an "__auto" instance whose constructor thread starts with
    // num 0.0, 0x5AB350 -> 0x5AAEF0).
    Result<Executable*> load(ProgramImage image);
    // vm_executable::link_un_mash (0x59F000) for every function.
    void link(Executable& executable);
    // script_manager's unload (0x5B04F0 -> 0x5AF780): every thread of every
    // instance dies, each object's destructor runs to its end inside this
    // call, and the executable leaves the manager. Not from a running thread.
    void unload(Executable& executable);
    // script_manager::run (0x5AF9F0): first_run for pending executables, then
    // every executable, object, instance and thread in retail order.
    void run_frame(float time_inc, bool force = false);
    void run_executable(Executable& executable, bool force);  // 0x5AF990
    void run_instance(Instance& instance, bool force);        // 0x5AF660

    void set_global_variables(const GlobalVariableBlock& block);
    // The mapped shared ("sharedvar+N") or game variable block: address and
    // size, none before set_global_variables. A host carries the shared block
    // into a restarted mission (S02's sharedvar+400 picks the retry point).
    [[nodiscard]] std::optional<std::pair<Address, std::size_t>> variable_block(bool game) const noexcept {
        const auto& slot = game ? game_vars_ : shared_vars_;
        if (!slot) return std::nullopt;
        return std::make_pair(*slot, game ? game_vars_size_ : shared_vars_size_);
    }
    void set_library(LibraryTable table) { library_ = std::move(table); }
    void bind_native(std::uint16_t library_class, std::uint16_t slot, NativeFunction function);
    [[nodiscard]] bool is_bound(std::uint16_t library_class, std::uint16_t slot) const;
    [[nodiscard]] std::size_t library_function_count() const;

    // Engine-side entry points.
    Instance* add_instance(Object& object, std::uint32_t name, const std::uint8_t* parameters,
                           Thread** constructor_thread);                       // 0x5AB120
    Instance* add_instance(Object& object, std::uint32_t name, std::optional<FunctionRef> builder);  // 0x5AB200
    Instance* add_game_init_instance(Object& object, std::uint32_t name, std::uint32_t flags);  // 0x5AB030
    // 0x5AB0B0: a plain instance (ctor 0x5AAA40, flags 0, data zeroed) appended
    // to the object's instance list (0x59ECC0). No constructor thread. Used by
    // script_instance_info initialisation for "_auto_inst_mjd" children.
    Instance* add_plain_instance(Object& object, std::uint32_t name);
    Instance* create_auto_instance(Object& object, float argument);           // 0x5AAEF0
    Thread* add_thread(Instance& instance, FunctionRef function);              // 0x5AAC20
    void delete_thread(Instance& instance, Thread& thread);                    // 0x5AAE60
    void kill_thread(Instance& instance, std::optional<FunctionRef> function, const Thread* keep);  // 0x5AD8D0
    void massacre_threads(Instance& instance, std::optional<FunctionRef> function, const Thread* keep);  // 0x5ADB80
    void remove_instance(Instance& instance);                                  // 0x5ADC60

    // Runs one thread until it yields, blocks or dies (vm_thread::run);
    // returns true when the retail interpreter would report "kill me".
    bool run_thread(Thread& thread);

    [[nodiscard]] Instance* instance_at(Address object_address) const;
    [[nodiscard]] Executable* find_executable(const std::string& name) const;
    [[nodiscard]] std::optional<FunctionRef> find_function(Executable& executable, std::uint32_t full_name) const;
    [[nodiscard]] const std::vector<std::unique_ptr<Executable>>& executables() const noexcept { return executables_; }
    [[nodiscard]] const std::vector<UnboundNative>& unbound_natives() const noexcept { return unbound_; }
    [[nodiscard]] const std::vector<VmFault>& faults() const noexcept { return faults_; }
    [[nodiscard]] float time_inc() const noexcept { return time_inc_; }
    // Opcodes in 0x5AEF6C that do nothing (17, 19, 25, 36, 39-42, 60-65,
    // >65) still consume their operands; their executions are counted here.
    [[nodiscard]] std::size_t inert_opcodes_executed() const noexcept { return inert_executed_; }

    // install_temp_string (0x599680): 64 rotating 256-byte registers.
    Address install_temp_string(const std::string& text);

private:
    friend class NativeContext;
    Address new_stack(Thread& thread);
    std::unique_ptr<Thread> make_thread(Instance* instance, FunctionRef function, std::uint32_t user_data);
    void destroy_thread(Thread& thread);
    Instance* new_instance(Object& object, std::uint32_t name, std::uint32_t flags);
    void first_run(Executable& executable);  // 0x5AB440
    void build_parameters(Instance& instance);  // 0x5AF500
    void record_fault(const Thread& thread, std::size_t word, std::string reason);
    void record_unbound(const Thread& thread, std::size_t word, std::uint16_t cls, std::uint16_t slot);
    std::optional<FunctionRef> resolve_sfr(Executable& executable, std::uint32_t operand) const;
    void link_operand(Executable& executable, std::size_t word);

    Host host_;
    Config config_;
    Memory memory_;
    std::vector<std::unique_ptr<Executable>> executables_;
    std::unordered_map<Address, Instance*> instances_;
    std::map<std::pair<std::uint16_t, std::uint16_t>, NativeFunction> natives_;
    LibraryTable library_;
    std::vector<UnboundNative> unbound_;
    std::vector<VmFault> faults_;
    Address temp_strings_ = 0;
    std::uint32_t temp_index_ = 0;          // 0x967E0C
    std::uint32_t thread_counter_ = 0;      // 0x965F0C
    float time_inc_ = 0;                    // 0x961930
    std::optional<Address> game_vars_, shared_vars_;
    std::size_t game_vars_size_ = 0, shared_vars_size_ = 0;
    std::size_t inert_executed_ = 0;
};

}  // namespace openusm::chuck

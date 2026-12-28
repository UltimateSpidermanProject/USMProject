#pragma once

// CHUCK script library functions ("natives") that the campaign mission scripts
// call first, ported from the retail PC executable.
//
// Provenance. Every native below was located and read in the USM.exe (PC,
// 2005) disassembly; nothing is taken from the decompiled corpus, whose names
// were only used to label retail functions.
//
// How the retail game dispatches a native. BSL calls
// vm_thread::call_script_library_function (0x58F7E0), which loads the
// script_library_class::function object named by the linked operand and calls
// vtable slot 1 (`call [vtbl+4]`) as
//     bool operator()(vm_stack& stack, entry_t entry)
// with ecx = the function object, `stack` = vm_thread+0x20 and `entry` =
// vm_thread+0x1D8. vm_stack+0x184 is the stack pointer (vm_thread+0x1A4) and
// vm_stack+0x188 is the owning vm_thread. The vtables are two entries long:
// [0] the shared destructor 0x67ADE0, [1] operator(). Global functions are
// built by 0x58EE30 followed by `mov [obj], vtbl`; class functions by a
// per-class constructor that stores the vtable itself. The (class, slot) of a
// native is its index in the SLF_LIST class tables (all_slc_functions_mac):
// slot = strcmp rank of the signature string inside its class, class = the
// creation order of the script_library_class objects in the registration
// function 0x64EB60 plus 3 (class 0 = the global functions; classes 1 and 2
// are num and str, which have no functions). That mapping reproduces all 43
// SLF_LIST class counts except class 9 (debug_menu_entry, held in a register)
// -- e.g. 7 = entity (286), 35 = vector3d (14), 42 = district (17).
//
// Stack effect. A native pops its arguments from the thread stack in vm_stack
// terms (`sp -= n`; the FIRST argument is the LOWEST address) and pushes its
// result. A native that returns false yields: 0x58F7E0 restores the stack
// pointer it saved before the call, so the arguments are popped again on the
// recall. chuck::Vm reproduces exactly that, so every native here pops on
// both entries.
//
// Entity handles. The VM sees an entity as its entity_base_vhandle, the u32 at
// entity+0x1C (my_handle). Retail resolves it with 0x601580: 0 is null; the
// slot is `handle & 0x3FFF`, must be < 0x2800, and the 8-byte table entry at
// [0x95A0D0] + slot*8 must hold {entity*, handle} with the SAME handle,
// otherwise the handle is stale and resolves to null. The port hands the u32
// to MissionHost unchanged; vhandle_slot() is the exact range rule.
//
// Engine effects go through MissionHost. What the natives do to the VM stack
// and when they yield is exact; what the engine then does with the values is
// the host's job, and each host method documents the retail behaviour it must
// reproduce.

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/chuck_vm.h"

namespace openusm::world {

using EntityHandle = std::uint32_t;  // retail entity_base_vhandle; 0 = none

// 0x601580: the handle table slot of a non-null, in-range handle. Whether the
// slot still holds that handle (staleness) is the host's table to check.
inline constexpr std::uint32_t kVhandleSlotMask = 0x3FFFu;
inline constexpr std::uint32_t kVhandleSlotCount = 0x2800u;
[[nodiscard]] constexpr std::optional<std::uint32_t> vhandle_slot(EntityHandle handle) noexcept {
    if (handle == 0) return std::nullopt;
    const std::uint32_t slot = handle & kVhandleSlotMask;
    if (slot >= kVhandleSlotCount) return std::nullopt;
    return slot;
}

struct ScriptVector3 {  // a CHUCK vector3d: three num cells, x lowest
    float x = 0, y = 0, z = 0;
};

// A type-16 script_instance_info generic mash (0x599780 layout: 12-byte
// instance rows at +0x28, 8-byte initializer rows, the initializer values in
// row order, then the string table) plus the 4x4 row-major transform (rows at
// floats 0,4,8,12; points are row vectors, p * M) its 0x8003/0x8004
// initializers are composed with.
struct ScriptInstanceInfo {
    std::vector<std::uint8_t> bytes;
    std::array<float, 16> mission_po{{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}};
};

// One engine-native call handed to MissionHost::library_call.
struct LibraryCall {
    std::uint16_t library_class = 0, slot = 0;
    const char* signature = "";   // retail signature string, e.g. "malor(vector3d,num)"
    std::uint32_t address = 0;    // retail operator() address, for traces
    std::vector<std::uint32_t> args;                 // raw cells; `this` first for class functions
    std::vector<std::optional<std::string>> strings; // decoded str cells (same index), else nullopt
    bool recall = false;                             // vm_thread+0x1D8 != 0
};

// Context of the calling script, for host calls that the retail engine ties
// to the running executable.
struct NativeCaller {
    std::string executable;          // script_instance+0x2C -> script_object+0x4 -> script_executable
    std::uint32_t object_name = 0;   // owner object of the function holding the PC (0x59F2C0)
    std::uint32_t thread_tag = 0;    // vm_thread+0x1E0
};

// Every piece of engine state the natives below touch. Methods are called only
// from bound natives, on the script thread, with exactly the values retail
// passes to the engine function named in the comment.
class MissionHost {
public:
    virtual ~MissionHost() = default;

    // hero() 0x67BBA0: world_dynamics_system ([0x95C770]) +0x230 is the hero
    // entity* of player 0; the native pushes hero->my_handle (+0x1C), or 0
    // when there is no hero.
    virtual EntityHandle hero() = 0;

    // initialize_encounter_object() 0x664490 -> 0x5ABCC0
    // (initialize_game_init_instances(se, owner_name)). Retail: true at once in
    // the packer ([0x9682E4]) or when the executable's script_manager entry
    // (0x59EE10) has no instance-info key (+0xC); otherwise the key's
    // resource is looked up plainly and then in each ready pack slot of
    // partition 6 (0x531B30); none found -> false. Found -> the mash is
    // fixed up once (0x5B41C0) and either initialize_single(se, owner, po)
    // (0x5ABB00, owner != 0) or initialize(se, po) (0x5AB990), with po =
    // mission_manager::get_mission_key_po (0x5BB0D0) -- i.e. the encounter
    // object's game-init script instances are created at the mission key
    // transform. Return that bool.
    virtual bool initialize_encounter_objects(const NativeCaller& caller) = 0;
    // Called when initialize_encounter_objects returned false. Retail
    // mission_manager 0x5BB3F0: if a mission is loaded (+0x40 != 0) and +0x50
    // is clear, set +0x50 = 1 and +0x80 = 0. The calling thread then yields
    // forever (see bind_mission_natives).
    virtual void encounter_initialization_failed() = 0;

    // timer_widget_set_time(num) 0x672890 -> 0x615BF0 on the timer widget
    // ([[0x937B18]], IGOFrontEnd+0). The widget stores
    // timer_widget_clamp(seconds, widget+0x2C) at +0x24.
    virtual void timer_widget_set_time(float seconds) = 0;

    // blackscreen_on(num) 0x673800 -> mission_manager 0x5BACA0, with the
    // argument already reduced by blackscreen_on_argument(). Retail: ignored
    // in states 3/4; else +0x4 = 0; duration 0 -> immediate full black
    // (alpha +0xF4 = 1.0, rate +0xF8 = FLT_MAX); otherwise rate = 1/seconds;
    // state +0xFC = 1, the frontend ([0x9682E0]) +0x166 = 1.
    virtual void blackscreen_on(float seconds) = 0;
    // blackscreen_off(num) 0x673850 -> mission_manager 0x5BAD80 unchanged.
    // Retail: nothing when state +0xFC is 0; duration 0 -> alpha 0, rate
    // -FLT_MAX; otherwise rate = -(1/seconds); state = 2, frontend +0x166 = 0.
    virtual void blackscreen_off(float seconds) = 0;

    // district(str) 0x6785A0 (class 42 constructor). Retail: when the world
    // has no terrain (+0x1AC) the result is 0 without hashing; otherwise
    // terrain 0x534920 looks the name hash up in its region map (+0x5C) and
    // returns the region* (0 when absent). Return the value scripts should
    // hold for that district (retail: the region pointer), 0 for none.
    virtual std::uint32_t district(std::uint32_t name_hash) = 0;

    // set_time_of_day(num) 0x6640E0 -> 0x408790(_ftol(num)). Retail accepts
    // 0..3 (stores it at 0x91E000 and reloads the lighting) and ignores
    // anything else.
    virtual void set_time_of_day(std::int32_t index) = 0;

    // freeze_hero(num) 0x679A50 -> 0x514F00 on [[0x9685D4]+0x30] with
    // freeze_hero_argument(num).
    virtual void freeze_hero(bool frozen) = 0;

    // create_entity(str) 0x67BC10 / create_entity(str,str) 0x67BD40. Retail
    // builds the entity through world+0x74 (wds_entity_manager 0x5E0D40 /
    // 0x5E0DE0, flags 0x82000) from the type name (and, for the two-argument
    // form, the entity name), places it at (-999,-999,-999), and registers
    // its handle with the calling script_executable (0x5A34B0, list type
    // [0x937B80]) so it is destroyed with the executable. Return its handle,
    // 0 when creation failed (the one-argument form then registers nothing).
    virtual EntityHandle create_entity(const NativeCaller& caller, const std::string& type_name,
                                       const std::optional<std::string>& entity_name) = 0;

    // create_entity_list() 0x6860D0: a new, empty entity_list (16 bytes,
    // 0x6615B0) registered with the calling executable (list type
    // [0x937BA4]). Return the value scripts hold (retail: the pointer).
    virtual std::uint32_t create_entity_list(const NativeCaller& caller) = 0;

    // entity::set_rel_position(vector3d) 0x67AFF0. Retail: a stale or null
    // handle does nothing. When the entity is the world's camera
    // (world+0x6C), the call is dropped unless float(camera+0x1D8) equals the
    // calling thread's tag (vm_thread+0x1E0, compared as a float). Otherwise
    // the relative position is set (through the physical interface, as a
    // delta from the current po translation, when the entity is physical and
    // flagged 0x80000; else directly via 0x48C600), then the entity's region
    // and visibility are refreshed.
    virtual void entity_set_rel_position(const NativeCaller& caller, EntityHandle entity,
                                         const ScriptVector3& position) = 0;

    // destroy_entity(entity) 0x67C010. Retail first unregisters the handle
    // from the calling executable's allocated list (0x5A0790, type
    // [0x937B80]) whether or not it resolves; a stale handle stops there.
    // Then, when the entity has a script-instance owner (vfunc +0x64 true,
    // +0x78 -> +0x10 instance) belonging to the SAME executable as the
    // calling instance, wds_entity_manager 0x5DBBC0(entity, 0) destroys it;
    // otherwise 0x5D6F70(entity) does.
    virtual void destroy_entity(const NativeCaller& caller, EntityHandle entity) = 0;

    // ---- cut scenes -------------------------------------------------------
    // create_cut_scene(str) 0x670AF0. Retail splits the argument as a
    // filespec (0x5BBF90, see cut_scene_resource_name), hashes the name part,
    // fetches resource {hash, type 0x39} (0x531B30) and, the first time an
    // executable creates a cut scene (0x5A07F0 finds no entry of list type
    // [0x937B90]), registers that list type with value 1 (0x5A34B0). Return
    // the value scripts hold (retail: the cut-scene resource pointer, 0 when
    // the resource is absent -- the native pushes it either way).
    virtual std::uint32_t create_cut_scene(const NativeCaller& caller, const std::string& script_name,
                                           std::uint32_t resource_name_hash) = 0;
    // cut_scene::wait_play() / wait_play(entity_list), first entry: the
    // cut-scene player singleton (0x7411C0) starts the scene, 0x742190(cs) or
    // 0x742440(cs, list). Retail ignores a null scene or one whose +0x4C or
    // +0x14 is 0. The list value is passed unchanged (0 allowed).
    virtual void play_cut_scene(std::uint32_t cut_scene, const std::optional<std::uint32_t>& entity_list) = 0;
    // is_cut_scene_playing() 0x670CA0 and the wait_play recall: player+0xE1
    // or player+0xE2 is set.
    virtual bool cut_scene_playing() = 0;
    // end_cut_scenes() 0x670C80 -> player 0x740960: stop the playing scenes.
    virtual void end_cut_scenes() = 0;
    // play_prerender(str) 0x663B60 -> movie_manager::load_and_play_movie
    // (0x6299E0)(name, name, false): the pre-rendered Bink movie of that name
    // (Data/movies/pc/<name>.dat). The native completes at once; it neither
    // yields nor pushes a value.
    virtual void play_prerender(const std::string& movie_name) = 0;

    // ---- misc -------------------------------------------------------------
    // get_time_of_day() 0x664150: the int at 0x91E000 (set_time_of_day's
    // store), pushed as a num.
    virtual std::int32_t time_of_day() = 0;
    // float_random(num) 0x663300: one CRT rand() ([0x86F2E8]) per call.
    virtual std::int32_t crt_rand() = 0;
    // enable_mini_map(num) 0x672B60 -> 0x619800 on [[0x937B18]+4] with
    // (num != 0), NaN enabling -- the same fucompp rule as freeze_hero.
    virtual void enable_mini_map(bool enabled) = 0;

    // ---- engine hooks with safe defaults ------------------------------------
    // Everything below has a default so an existing host keeps compiling; the
    // defaults are what a host with no world can honestly answer.

    // The type-16 script_instance_info resource initialize_encounter_object
    // must apply for `caller` (retail 0x5ABCC0: the executable's
    // script_manager entry key +0xC, looked up plainly and then in the pack
    // slots of partition 6) and the mission key transform
    // (mission_manager::get_mission_key_po 0x5BB0D0). For the campaign that
    // resource is the MSN instance's `script_data` (CITY_ARENA, key type 16)
    // and the po is that instance's transform. nullopt means "the host does
    // not model it" and falls back to initialize_encounter_objects().
    virtual std::optional<ScriptInstanceInfo> encounter_instance_info(const NativeCaller&) { return std::nullopt; }

    // entity lookup by name hash (0x4DC300(hash, 0x1D, 1)): the entity's
    // my_handle (+0x1C), 0 when there is no such entity. Used by the entity
    // class-value operand (CLV, slc vtbl+4 0x65EFD0) and by initializer
    // type 5.
    virtual EntityHandle find_entity_by_name(std::uint32_t name_hash) {
        (void)name_hash;
        return 0;
    }
    // script_controller class value (0x65F560): CONTROLLER_1 -> [[0x96BB40]+0x1C],
    // CONTROLLER_2 -> [[0x96BB40]+0x64]. index is 1 or 2.
    virtual std::uint32_t script_controller(int index) {
        (void)index;
        return 0;
    }

    // Event engine (installed by 0x58F740 at 0x660817): create callback
    // 0x64EA70 -> 0x4EE8B0, raise 0x64EAA0 -> 0x4EE9F0, raise all 0x64EAC0 ->
    // 0x4DB9B0. The defaults register nothing and deliver nothing, so ECB/ESB/
    // ECO/SCO and RAISE_EVENT complete instead of parking the thread.
    virtual void create_event_callback(const chuck::EventCallbackRequest& request) { (void)request; }
    virtual void raise_event(chuck::Thread& thread, std::uint32_t signal, chuck::ArgType type, chuck::Address target) {
        (void)thread, (void)signal, (void)type, (void)target;
    }
    virtual void raise_all_event(chuck::Thread& thread, std::uint32_t signal) { (void)thread, (void)signal; }

    // Engine-side natives whose VM contract (cells popped / pushed, never
    // yields) is ported exactly but whose world effect belongs to the host.
    // `results` arrives sized to the retail push count and zero-filled; the
    // host writes raw cells (a num is its float bits). See engine_natives().
    // Return false only for a may_yield native whose retail condition is not
    // met yet (the call is recalled next frame with the stack restored).
    // 0x53A850, polled by wait_for_streamer_to_reach_equilibrium(): true
    // when no district load or unload is pending. A host without streaming
    // is always settled.
    virtual bool streamer_at_equilibrium() { return true; }
    virtual bool library_call(const NativeCaller& caller, const LibraryCall& call, std::vector<std::uint32_t>& results) {
        (void)caller, (void)call, (void)results;
        return true;
    }
};

// (class, slot) of each native, as linked in the SLF_LIST tables.
namespace native_slot {
inline constexpr std::uint16_t kGlobal = 0, kEntity = 7, kCutScene = 8, kVector3d = 35, kDistrict = 42;
inline constexpr std::uint16_t kCreateCutScene = 52;        // create_cut_scene(str)
inline constexpr std::uint16_t kDestroyEntity = 93;         // destroy_entity(entity)
inline constexpr std::uint16_t kEnableMiniMap = 132;        // enable_mini_map(num)
inline constexpr std::uint16_t kEndCutScenes = 146;         // end_cut_scenes()
inline constexpr std::uint16_t kFloatRandom = 162;          // float_random(num)
inline constexpr std::uint16_t kGetTimeOfDay = 224;         // get_time_of_day()
inline constexpr std::uint16_t kIsCutScenePlaying = 240;    // is_cut_scene_playing()
inline constexpr std::uint16_t kPlayPrerender = 271;        // play_prerender(str)
inline constexpr std::uint16_t kCutSceneWaitPlay = 0;       // cut_scene::wait_play()
inline constexpr std::uint16_t kCutSceneWaitPlayList = 1;   // cut_scene::wait_play(entity_list)
inline constexpr std::uint16_t kBlackscreenOff = 27;        // blackscreen_off(num)
inline constexpr std::uint16_t kBlackscreenOn = 28;         // blackscreen_on(num)
inline constexpr std::uint16_t kCreateDebugMenuEntry = 53;  // create_debug_menu_entry(str)
inline constexpr std::uint16_t kCreateEntity = 56;          // create_entity(str)
inline constexpr std::uint16_t kCreateEntityNamed = 57;     // create_entity(str,str)
inline constexpr std::uint16_t kCreateEntityList = 59;      // create_entity_list()
inline constexpr std::uint16_t kFreezeHero = 166;           // freeze_hero(num)
inline constexpr std::uint16_t kHero = 231;                 // hero()
inline constexpr std::uint16_t kInitializeEncounterObject = 235;  // initialize_encounter_object()
inline constexpr std::uint16_t kSetTimeOfDay = 329;         // set_time_of_day(num)
inline constexpr std::uint16_t kTimerWidgetSetTime = 420;   // timer_widget_set_time(num)
inline constexpr std::uint16_t kWaitFrame = 453;            // wait_frame()
inline constexpr std::uint16_t kEntitySetRelPosition = 229; // entity::set_rel_position(vector3d)
inline constexpr std::uint16_t kVector3dConstructor = 8;    // vector3d::vector3d(num,num,num)
inline constexpr std::uint16_t kDistrictByName = 2;         // district::district(str)
}  // namespace native_slot

// Binds every native in this file. The host must outlive the VM bindings.
void bind_mission_natives(chuck::Vm& vm, MissionHost& host);

// ---- exact retail argument rules, exposed for the host and the tests ------
// blackscreen_on 0x673800: `num > 0.07f` passes num, anything else (including
// NaN) passes 0.0 -- an immediate black screen.
[[nodiscard]] float blackscreen_on_argument(float seconds) noexcept;

// mission_manager +0xF4/+0xF8/+0xFC, PC 0x5BACA0 / 0x5BAD80.
// The script binding already reduced short on() requests to zero.
class MissionFade {
public:
    enum class State { Clear, Darkening, Revealing, Black, Loading };
    void on(float seconds) noexcept;
    void off(float seconds) noexcept;
    void advance(float dt) noexcept;
    [[nodiscard]] State state() const noexcept { return state_; }
    [[nodiscard]] float alpha() const noexcept { return alpha_; }
    [[nodiscard]] std::uint8_t opacity() const noexcept;
private:
    State state_ = State::Clear;
    float alpha_ = 0, rate_ = 0;
};
// freeze_hero 0x679A50: `num != 0.0` (fucompp), so NaN freezes.
[[nodiscard]] bool freeze_hero_argument(float value) noexcept;
// _ftol 0x822160: truncation to 64 bits, low dword kept (so 2^32 + 5 -> 5);
// NaN and |x| >= 2^63 give the low dword of the x87 integer indefinite, 0.
[[nodiscard]] std::int32_t retail_ftol(float value) noexcept;
// timer_widget::set_time 0x615BF0: below 0 -> 0, above max -> max, NaN kept.
[[nodiscard]] float timer_widget_clamp(float seconds, float max_seconds) noexcept;
// string_hash(0, s, 0) (0x547A00 -> 0x542710): null or "" -> 0, else the
// retail string hash.
[[nodiscard]] std::uint32_t script_string_hash(const std::optional<std::string>& text) noexcept;

// filespec 0x5BBF90 as create_cut_scene uses it: the name is what follows
// the last '\\' up to the last '.', or the whole tail when there is no '.'
// or the last '.' directly follows another '.'.
[[nodiscard]] std::string cut_scene_resource_name(const std::string& script_name);
// float_random 0x663300: float(rand) * 3.0518509e-05f ([0x87E690], 1/32767)
// * num, evaluated on the x87 stack and stored as a float.
[[nodiscard]] float float_random_value(std::int32_t rand_value, float scale) noexcept;

// The caller context retail derives for `thread` (see NativeCaller).
[[nodiscard]] NativeCaller native_caller(const chuck::Thread& thread);

// signal operand resolver [0x965F08] = 0x64EA50 -> 0x4C0440: the string_hash
// of the text after the LAST ':' of the signal name (strrchr), or of the
// whole name when it has none.
[[nodiscard]] std::uint32_t retail_signal_hash(const std::string& signal_name) noexcept;

// script_instance_info initialisation, 0x5ABCC0 after the resource was found:
// owner != 0 -> initialize_single(se, owner, po) 0x5ABB00, else
// initialize(se, po) 0x5AB990, both applying initializer rows through
// 0x5A3790. Returns false only when `info` is not a valid resource (retail
// would not have found one); per-row failures are retail-silent and are
// counted in `failed_rows`.
struct InstanceInfoResult {
    bool parsed = false;
    std::size_t roots = 0, children = 0, rows_applied = 0, failed_rows = 0;
};
InstanceInfoResult initialize_game_init_instances(chuck::Vm& vm, chuck::Executable& executable,
                                                  const ScriptInstanceInfo& info, std::uint32_t owner,
                                                  MissionHost& host);

// 0x64DE60 / 0x64DDB0 helpers of initializer 0x8004: pose {x,y,z,yaw} ->
// yaw matrix with that translation, composed with po, back to a pose.
[[nodiscard]] std::array<float, 4> compose_pose_with_po(const std::array<float, 4>& pose,
                                                        const std::array<float, 16>& po) noexcept;
// 0x5BD230: p * po for a point.
[[nodiscard]] std::array<float, 3> transform_point(const std::array<float, 3>& p, const std::array<float, 16>& po) noexcept;

// Appends to an entity_list / vector3d_list of the VM's scripts, for natives
// bound elsewhere (add(entity) 0x686F60, add(vector3d) 0x686E80).
void entity_list_add(const chuck::Vm& vm, std::uint32_t list, EntityHandle entity);
[[nodiscard]] std::vector<EntityHandle> entity_list_items(const chuck::Vm& vm, std::uint32_t list);
void vector_list_add(const chuck::Vm& vm, std::uint32_t list, const ScriptVector3& value);
// Gives an entity made by create_polytube(str) its control points.
void add_polytube(const chuck::Vm& vm, EntityHandle tube);
// The control points of a polytube (world points), null for another entity.
[[nodiscard]] std::vector<std::array<float, 3>>* polytube_points(const chuck::Vm& vm, EntityHandle tube);

// The engine natives bound through MissionHost::library_call.
struct EngineNative {
    std::uint16_t library_class, slot;
    const char* signature;
    std::uint32_t address;  // retail operator()
    std::uint8_t pops, pushes;
    std::uint32_t string_cells;  // bit i: cell i (first cell = bit 0) is a str
    bool may_yield;              // operator() has an `xor al,al` return
    // The first entry yields whenever `this` (cell 0) is non-null (timed
    // waits: 0x67B870 stores the start state and returns 0); the host then
    // decides on each recall. Without it a host that completes at once turns
    // a script's `while` around the wait into a loop with no yield.
    bool first_entry_yields = false;
};
[[nodiscard]] const std::vector<EngineNative>& engine_natives();

// Answers for a host whose whole city is resident (the viewer streams every
// district itself): district_id(str) is non-zero for a named district,
// is_district_loaded / is_pack_pushed report loaded, wait-style calls
// complete. Returns false for any call it does not answer, leaving results
// untouched. INFERENCE: retail reads these from the streamer (0x524030,
// 0x534920), which a resident world never has pending.
bool resident_world_library_call(const LibraryCall& call, std::vector<std::uint32_t>& results);

}  // namespace openusm::world

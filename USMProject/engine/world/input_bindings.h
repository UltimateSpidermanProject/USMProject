#pragma once

// N22: the retail PC key / mouse / gamepad remapping ("ADVANCED OPTIONS" of
// the PC options screen), ported from USM.exe.
//
// Evidence (VERIFIED, PC_EXE unless marked):
//  * Default table 0x88D648: 18 records of 0x48 bytes, one per action, in
//    this order. Record = name (char[0x28]) | +0x28 action id (u32) | +0x2C
//    opposite action id (u32, 0 = none; used by the axis pairs) | three
//    8-byte default bindings {u16 code, u16 device, u32 flags}. Flags 1 marks
//    a RESERVED binding (only Pause/ESC carries it). code 0xFFFF / device 0
//    is an empty slot.
//  * Devices 0x9556C9: NONE, KEYBOARD, MOUSE, GAMEPAD0..GAMEPAD9 (0..12).
//  * The input settings hold, per action, 72 bytes = 6 x {active, code,
//    value}; the action value is the one with the largest |value|
//    (0x821E90). The options screen edits 3 slots per action (columns
//    OPT_CTRL_PRIMARY / SECONDARY / TERTIARY, "1ST / 2ND / 3RD").
//  * Capture (0x5A9C50): the screen scans DIK codes 0..0xEC; a key held by a
//    reserved binding (0x586E60) or SysRq (0xB7) is refused with the
//    HARDCODED message; otherwise 0x586EE0 clears that (device, code) from
//    EVERY slot of every action (device 0, code 0xFFFF) and the selected slot
//    receives it. So a rebind steals the key; it never swaps.
//  * Names: keyboard names come from MapVirtualKey(sc) -> char (0x8218B0,
//    with 0xB4->'\'', '['->0xAB, ']'->0xAC, '_'->0xAA, 0xBA->0xB0 for the font)
//    overwritten by the named keys registered at 0x5AC8A3 (ESC, BACK, ...,
//    F15). Mouse and gamepad names are built by 0x8208B0 / 0x820A3A.
//    Every name string is then looked up in usm_lte.usm (KEY=TEXT).
//
// The viewer reads keyboard state by Windows virtual key; dik_to_vk() is the
// standard DirectInput scan code -> VK mapping for the keys a US layout
// produces (INFERENCE: retail reads DirectInput directly, so the scan code is
// the identity; the VK translation is the port's).

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace openusm::world::input {

enum class Action : std::uint8_t {
    Forward, Backward, TurnLeft, TurnRight, Jump, StickToWalls, Punch, Kick, ThrowWeb, BlackButton,
    CameraUp, CameraDown, CameraLeft, CameraRight, CameraCenter, Pause, BackButton, ScreenShot,
};
inline constexpr std::size_t kActionCount = 18;
inline constexpr std::size_t kSlotCount = 3;

enum class Device : std::uint16_t { None = 0, Keyboard = 1, Mouse = 2, Gamepad0 = 3 };
inline constexpr std::uint16_t kGamepadLast = 12;  // GAMEPAD9
inline constexpr std::uint16_t kNoCode = 0xFFFF;

struct Binding {
    std::uint16_t device = 0;   // Device
    std::uint16_t code = kNoCode;
    bool reserved = false;      // flags & 1 (0x586E60)
    [[nodiscard]] bool empty() const noexcept { return device == 0 || code == kNoCode; }
    friend bool operator==(const Binding& a, const Binding& b) noexcept {
        return a.device == b.device && a.code == b.code && a.reserved == b.reserved;
    }
};

struct ActionInfo {
    const char* name;            // record name; also the usm_lte.usm key
    const char* venom_name;      // usm_lte.usm key used while playing Venom (nullptr = same)
    std::uint32_t id, opposite;  // +0x28, +0x2C
    std::array<Binding, kSlotCount> defaults;
};

// 0x88D648 (Venom label keys: usm_lte.usm PunchVenom / KickVenom /
// ThrowWebVenom / BlackButtonVenom).
[[nodiscard]] const std::array<ActionInfo, kActionCount>& actions() noexcept;
[[nodiscard]] const ActionInfo& info(Action action) noexcept;

// DIK scan codes the capture loop scans (0x5A9CC1: 0..0xEC).
inline constexpr std::uint16_t kCaptureScanEnd = 0xED;
inline constexpr std::uint16_t kDikSysRq = 0xB7;  // refused like a reserved key (0x5A9D37)

enum class AssignResult { Assigned, Reserved };

// Named layouts of the controls screen. Retail is 0x88D648. USMProject is NATIVE:
// the viewer's own keys (F punch, G kick, C walls, E web swing, Q web attack),
// which were its defaults before the retail table was.
enum class Preset { Retail, USMProject };

// NATIVE: an XInput pad named by the codes its buttons have for retail, which
// reads DirectInput: buttons 1..10 are A B X Y LB RB BACK START L3 R3 and both
// triggers share axis 3, the left one positive.
struct PadState {
    std::uint16_t buttons = 0;  // XINPUT_GAMEPAD::wButtons
    bool left_trigger = false, right_trigger = false;
};
inline constexpr std::uint16_t kPadLeftTrigger = 0x05, kPadRightTrigger = 0x06;
// The code of a button that may be given to an action: not START, BACK nor the
// D-pad, which the menus keep. nullopt when none of those is down.
[[nodiscard]] std::optional<std::uint16_t> pad_code(const PadState& state) noexcept;
[[nodiscard]] bool pad_holds(const PadState& state, std::uint16_t code) noexcept;
[[nodiscard]] const char* pad_label(std::uint16_t code) noexcept;  // "A", "LT"; nullptr when unknown
// The actions the pad's buttons take; the sticks keep the walk and the camera.
[[nodiscard]] bool pad_action(Action action) noexcept;

class Bindings {
public:
    Bindings() { reset(); }
    // OPT_DEFAULT ("REVERT TO DEFAULT"): every slot back to 0x88D648. NATIVE:
    // that table leaves both web buttons and the camera off the pad and gives
    // B to the walls, so four third slots carry the viewer's layout instead.
    void reset() noexcept;
    // The pad's button for the action: its slot, or the one of the default
    // layout while its slots hold keys and no other action has taken it.
    [[nodiscard]] std::optional<std::uint16_t> pad_button(Action action) const noexcept;
    void apply(Preset preset) noexcept;
    [[nodiscard]] const Binding& slot(Action action, std::size_t index) const noexcept {
        return slots_[static_cast<std::size_t>(action)][index];
    }
    // 0x586E60 for keyboard codes plus the SysRq rule.
    [[nodiscard]] bool reserved(Binding binding) const noexcept;
    // 0x5A9C50 -> 0x586EE0: refuse a reserved key, otherwise clear the
    // (device, code) from every slot and store it in the chosen slot. A
    // reserved slot itself cannot be overwritten.
    AssignResult assign(Action action, std::size_t index, Binding binding) noexcept;
    // Every action one of whose slots holds (device, code).
    [[nodiscard]] bool bound(Action action, std::uint16_t device, std::uint16_t code) const noexcept;
    // Viewer persistence (NATIVE: retail keeps these in its own settings
    // store, whose format is not ported). One line per non-empty slot:
    // "<action name> <slot> <device> <code>".
    [[nodiscard]] std::string serialize() const;
    // Lines that do not parse or name an unknown action are ignored; slots
    // not mentioned keep their current value.
    void parse(std::string_view text);
    friend bool operator==(const Bindings& a, const Bindings& b) noexcept { return a.slots_ == b.slots_; }

private:
    std::array<std::array<Binding, kSlotCount>, kActionCount> slots_{};
};

// usm_lte.usm: "KEY=TEXT" lines (CRLF), "\n" escapes a line break.
using LocalizedTable = std::map<std::string, std::string, std::less<>>;
[[nodiscard]] LocalizedTable parse_localized(std::string_view text);

// The retail name of a binding before localization (0x8208B0 / 0x820A3A):
// the usm_lte.usm key plus its "%s" argument when it has one. key_char gives
// the one-character name of a keyboard scan code (MapVirtualKey on Windows);
// return 0 when the key has no character.
struct BindingName {
    std::string key;       // e.g. "ESC", "MouseLeft", "GamepadBtn"; or the literal character
    std::string argument;  // "%s" value, e.g. "4", "LX+"; empty when none
    bool literal = false;  // key is the keyboard character itself (no table lookup)
};
[[nodiscard]] std::optional<BindingName> binding_name(Binding binding,
                                                      const std::function<char(std::uint16_t)>& key_char);
// Localized display text ("NONE" for an empty slot via the table's NONE key).
[[nodiscard]] std::string binding_text(Binding binding, const LocalizedTable& table,
                                       const std::function<char(std::uint16_t)>& key_char);

// 0x8218B0's substitutions for the font: 0xB4->'\'', '['->0xAB, ']'->0xAC,
// '_'->0xAA, 0xBA->0xB0.
[[nodiscard]] char font_key_char(char c) noexcept;

// Standard DIK -> Windows VK for a US keyboard; nullopt when unmapped.
[[nodiscard]] std::optional<int> dik_to_vk(std::uint16_t dik) noexcept;
[[nodiscard]] std::optional<std::uint16_t> vk_to_dik(int vk) noexcept;
// Mouse button codes (0x8208B0: 9 left, 10 right, 11 middle, 12..16 BTN 4..8)
// to Windows VK; nullopt for axes / wheel.
[[nodiscard]] std::optional<int> mouse_code_to_vk(std::uint16_t code) noexcept;
[[nodiscard]] std::optional<std::uint16_t> vk_to_mouse_code(int vk) noexcept;

}  // namespace openusm::world::input

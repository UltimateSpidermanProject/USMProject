#include "world/input_bindings.h"

#include <cstdio>
#include <sstream>

namespace openusm::world::input {
namespace {

constexpr std::uint16_t kKeyboard = 1, kMouse = 2, kPad0 = 3;
constexpr Binding key(std::uint16_t code, bool reserved = false) { return {kKeyboard, code, reserved}; }
constexpr Binding mouse(std::uint16_t code) { return {kMouse, code, false}; }
constexpr Binding pad(std::uint16_t code) { return {kPad0, code, false}; }
constexpr Binding none() { return {}; }

// 0x88D648, record by record (name, +0x28 id, +0x2C opposite, 3 bindings).
const std::array<ActionInfo, kActionCount> kActions{{
    {"Forward", nullptr, 1, 2, {key(0x11), key(0xC8), pad(0x04)}},
    {"Backward", nullptr, 2, 1, {key(0x1F), key(0xD0), pad(0x03)}},
    {"TurnLeft", nullptr, 3, 4, {key(0x1E), key(0xCB), pad(0x02)}},
    {"TurnRight", nullptr, 4, 3, {key(0x20), key(0xCD), pad(0x01)}},
    {"Jump", nullptr, 9, 0, {key(0x39), none(), pad(0x15)}},
    {"StickToWalls", nullptr, 10, 0, {key(0x21), key(0x2A), pad(0x16)}},
    {"Punch", "PunchVenom", 11, 0, {key(0x10), key(0x1D), pad(0x17)}},
    {"Kick", "KickVenom", 12, 0, {key(0x12), key(0x38), pad(0x18)}},
    {"ThrowWeb", "ThrowWebVenom", 13, 0, {mouse(0x0A), key(0x2E), none()}},
    {"BlackButton", "BlackButtonVenom", 14, 0, {mouse(0x09), key(0x2F), none()}},
    {"CameraUp", nullptr, 5, 6, {key(0x48), key(0xC9), none()}},
    {"CameraDown", nullptr, 6, 5, {key(0x50), key(0xD1), none()}},
    {"CameraLeft", nullptr, 7, 8, {key(0x4B), none(), none()}},
    {"CameraRight", nullptr, 8, 7, {key(0x4D), none(), none()}},
    {"CameraCenter", nullptr, 17, 0, {key(0x30), none(), none()}},
    {"Pause", nullptr, 15, 0, {key(0x01, true), none(), none()}},
    {"BackButton", nullptr, 16, 0, {key(0x32), none(), none()}},
    {"ScreenShot", nullptr, 18, 0, {key(0x57), none(), none()}},
}};

// Named keys registered by 0x5AC8A3.. (DIK code -> usm_lte.usm key).
struct NamedKey { std::uint16_t code; const char* name; };
constexpr NamedKey kNamedKeys[] = {
    {0x01, "ESC"}, {0x0E, "BACK"}, {0x0F, "TAB"}, {0x1C, "ENTER"}, {0x9D, "RCTRL"}, {0x1D, "LCTRL"},
    {0x2A, "LSHIFT"}, {0x36, "RSHIFT"}, {0x39, "SPACE"}, {0x3A, "CAPSL"}, {0x46, "SCROLL"}, {0x38, "LALT"},
    {0xB8, "RALT"}, {0xC5, "PAUSE"}, {0xC7, "HOME"}, {0xC9, "PGUP"}, {0xC8, "UP"}, {0xCB, "LEFT"},
    {0xD0, "DOWN"}, {0xCD, "RIGHT"}, {0xD3, "DEL"}, {0xD2, "INS"}, {0xCF, "END"}, {0xD1, "PGDWN"},
    {0xDD, "MENU"}, {0xB3, "KP,"}, {0x53, "KP."}, {0x9C, "KPEnter"}, {0x45, "NumL"}, {0x52, "KP0"},
    {0x4F, "KP1"}, {0x50, "KP2"}, {0x51, "KP3"}, {0x4B, "KP4"}, {0x4C, "KP5"}, {0x4D, "KP6"},
    {0x47, "KP7"}, {0x48, "KP8"}, {0x49, "KP9"}, {0x3B, "F1"}, {0x3C, "F2"}, {0x3D, "F3"},
    {0x3E, "F4"}, {0x3F, "F5"}, {0x40, "F6"}, {0x41, "F7"}, {0x42, "F8"}, {0x43, "F9"},
    {0x44, "F10"}, {0x57, "F11"}, {0x58, "F12"}, {0x64, "F13"}, {0x65, "F14"},
};
constexpr NamedKey kF15{0x66, "F15"};

const char* named_key(std::uint16_t code) {
    for (const auto& entry : kNamedKeys)
        if (entry.code == code) return entry.name;
    return code == kF15.code ? kF15.name : nullptr;
}

// Standard DirectInput scan code -> Windows virtual key (US layout).
struct DikVk { std::uint16_t dik; int vk; };
constexpr DikVk kDikVk[] = {
    {0x01, 0x1B}, {0x02, '1'}, {0x03, '2'}, {0x04, '3'}, {0x05, '4'}, {0x06, '5'}, {0x07, '6'}, {0x08, '7'},
    {0x09, '8'}, {0x0A, '9'}, {0x0B, '0'}, {0x0C, 0xBD}, {0x0D, 0xBB}, {0x0E, 0x08}, {0x0F, 0x09},
    {0x10, 'Q'}, {0x11, 'W'}, {0x12, 'E'}, {0x13, 'R'}, {0x14, 'T'}, {0x15, 'Y'}, {0x16, 'U'}, {0x17, 'I'},
    {0x18, 'O'}, {0x19, 'P'}, {0x1A, 0xDB}, {0x1B, 0xDD}, {0x1C, 0x0D}, {0x1D, 0xA2}, {0x1E, 'A'},
    {0x1F, 'S'}, {0x20, 'D'}, {0x21, 'F'}, {0x22, 'G'}, {0x23, 'H'}, {0x24, 'J'}, {0x25, 'K'}, {0x26, 'L'},
    {0x27, 0xBA}, {0x28, 0xDE}, {0x29, 0xC0}, {0x2A, 0xA0}, {0x2B, 0xDC}, {0x2C, 'Z'}, {0x2D, 'X'},
    {0x2E, 'C'}, {0x2F, 'V'}, {0x30, 'B'}, {0x31, 'N'}, {0x32, 'M'}, {0x33, 0xBC}, {0x34, 0xBE},
    {0x35, 0xBF}, {0x36, 0xA1}, {0x37, 0x6A}, {0x38, 0xA4}, {0x39, 0x20}, {0x3A, 0x14}, {0x3B, 0x70},
    {0x3C, 0x71}, {0x3D, 0x72}, {0x3E, 0x73}, {0x3F, 0x74}, {0x40, 0x75}, {0x41, 0x76}, {0x42, 0x77},
    {0x43, 0x78}, {0x44, 0x79}, {0x45, 0x90}, {0x46, 0x91}, {0x47, 0x67}, {0x48, 0x68}, {0x49, 0x69},
    {0x4A, 0x6D}, {0x4B, 0x64}, {0x4C, 0x65}, {0x4D, 0x66}, {0x4E, 0x6B}, {0x4F, 0x61}, {0x50, 0x62},
    {0x51, 0x63}, {0x52, 0x60}, {0x53, 0x6E}, {0x57, 0x7A}, {0x58, 0x7B}, {0x64, 0x7C}, {0x65, 0x7D},
    {0x66, 0x7E}, {0x9D, 0xA3}, {0xB5, 0x6F}, {0xB8, 0xA5}, {0xC5, 0x13}, {0xC7, 0x24}, {0xC8, 0x26},
    {0xC9, 0x21}, {0xCB, 0x25}, {0xCD, 0x27}, {0xCF, 0x23}, {0xD0, 0x28}, {0xD1, 0x22}, {0xD2, 0x2D},
    {0xD3, 0x2E},
};

struct PadButton { std::uint16_t code, bit; const char* label; };
constexpr PadButton kPadButtons[] = {
    {0x15, 0x1000, "A"}, {0x16, 0x2000, "B"}, {0x17, 0x4000, "X"}, {0x18, 0x8000, "Y"}, {0x19, 0x0100, "LB"},
    {0x1A, 0x0200, "RB"}, {0x1D, 0x0040, "L3"}, {0x1E, 0x0080, "R3"},
};
struct PadDefault { Action action; std::uint16_t code; };
constexpr PadDefault kPadDefaults[] = {
    {Action::Jump, 0x15}, {Action::StickToWalls, kPadLeftTrigger}, {Action::Punch, 0x17}, {Action::Kick, 0x18},
    {Action::ThrowWeb, kPadRightTrigger}, {Action::BlackButton, 0x16}, {Action::CameraCenter, 0x1D},
};
// Written first in a saved mapping; without it the pad's slots were only shown.
constexpr const char* kPadMark = "PadLayout";

}  // namespace

std::optional<std::uint16_t> pad_code(const PadState& state) noexcept {
    for (const auto& button : kPadButtons)
        if (state.buttons & button.bit) return button.code;
    if (state.left_trigger) return kPadLeftTrigger;
    if (state.right_trigger) return kPadRightTrigger;
    return std::nullopt;
}

bool pad_holds(const PadState& state, std::uint16_t code) noexcept {
    if (code == kPadLeftTrigger) return state.left_trigger;
    if (code == kPadRightTrigger) return state.right_trigger;
    for (const auto& button : kPadButtons)
        if (button.code == code) return (state.buttons & button.bit) != 0;
    return false;
}

const char* pad_label(std::uint16_t code) noexcept {
    if (code == kPadLeftTrigger) return "LT";
    if (code == kPadRightTrigger) return "RT";
    for (const auto& button : kPadButtons)
        if (button.code == code) return button.label;
    return nullptr;
}

bool pad_action(Action action) noexcept {
    for (const auto& entry : kPadDefaults)
        if (entry.action == action) return true;
    return false;
}

const std::array<ActionInfo, kActionCount>& actions() noexcept { return kActions; }
const ActionInfo& info(Action action) noexcept { return kActions[static_cast<std::size_t>(action)]; }

void Bindings::reset() noexcept {
    for (std::size_t a = 0; a < kActionCount; ++a) slots_[a] = kActions[a].defaults;
    for (const auto& entry : kPadDefaults) slots_[static_cast<std::size_t>(entry.action)][2] = pad(entry.code);
}

std::optional<std::uint16_t> Bindings::pad_button(Action action) const noexcept {
    for (const auto& slot : slots_[static_cast<std::size_t>(action)])
        if (slot.device >= kPad0 && pad_label(slot.code)) return slot.code;
    for (const auto& entry : kPadDefaults) {
        if (entry.action != action) continue;
        for (const auto& row : slots_)
            for (const auto& slot : row)
                if (slot.device >= kPad0 && slot.code == entry.code) return std::nullopt;
        // Emptied by another choice, not hidden behind a key: it stays without.
        if (slots_[static_cast<std::size_t>(action)][2].empty()) return std::nullopt;
        return entry.code;
    }
    return std::nullopt;
}

void Bindings::apply(Preset preset) noexcept {
    reset();
    if (preset != Preset::USMProject) return;
    assign(Action::StickToWalls, 0, key(0x2E));  // C
    assign(Action::Punch, 0, key(0x21));         // F
    assign(Action::ThrowWeb, 1, key(0x12));      // E
    assign(Action::Kick, 0, key(0x22));          // G
    assign(Action::BlackButton, 2, key(0x10));   // Q
}

bool Bindings::reserved(Binding binding) const noexcept {
    if (binding.device != kKeyboard) return false;
    if (binding.code == kDikSysRq) return true;
    for (const auto& row : slots_)
        for (const auto& slot : row)
            if (slot.reserved && slot.device == kKeyboard && slot.code == binding.code) return true;
    return false;
}

AssignResult Bindings::assign(Action action, std::size_t index, Binding binding) noexcept {
    auto& target = slots_[static_cast<std::size_t>(action)][index];
    if (target.reserved || reserved(binding)) return AssignResult::Reserved;
    for (auto& row : slots_)
        for (auto& slot : row)
            if (slot.device == binding.device && slot.code == binding.code) slot = {0, kNoCode, false};
    target = {binding.device, binding.code, false};
    return AssignResult::Assigned;
}

bool Bindings::bound(Action action, std::uint16_t device, std::uint16_t code) const noexcept {
    for (const auto& slot : slots_[static_cast<std::size_t>(action)])
        if (!slot.empty() && slot.device == device && slot.code == code) return true;
    return false;
}

std::string Bindings::serialize() const {
    std::ostringstream out;
    out << kPadMark << " 1 0 0\n";
    for (std::size_t a = 0; a < kActionCount; ++a)
        for (std::size_t s = 0; s < kSlotCount; ++s) {
            const auto& slot = slots_[a][s];
            out << kActions[a].name << ' ' << s << ' ' << slot.device << ' ' << slot.code << '\n';
        }
    return out.str();
}

void Bindings::parse(std::string_view text) {
    const bool pad_known = text.find(kPadMark) != std::string_view::npos;
    std::istringstream in{std::string(text)};
    std::string line;
    while (std::getline(in, line)) {
        std::istringstream row(line);
        std::string name;
        unsigned slot = 0, device = 0, code = 0;
        if (!(row >> name >> slot >> device >> code) || slot >= kSlotCount || device > kGamepadLast ||
            code > kNoCode)
            continue;
        for (std::size_t a = 0; a < kActionCount; ++a) {
            if (name != kActions[a].name) continue;
            auto& target = slots_[a][slot];
            if (target.reserved) break;  // reserved slots never change
            if (!pad_known && slot == 2 && (device == 0 || device >= kPad0) && pad_action(static_cast<Action>(a))) break;
            target = {static_cast<std::uint16_t>(device), static_cast<std::uint16_t>(code), false};
            break;
        }
    }
}

LocalizedTable parse_localized(std::string_view text) {
    LocalizedTable table;
    std::size_t at = 0;
    while (at < text.size()) {
        auto end = text.find('\n', at);
        if (end == std::string_view::npos) end = text.size();
        auto line = text.substr(at, end - at);
        at = end + 1;
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        const auto equal = line.find('=');
        if (equal == std::string_view::npos || equal == 0) continue;
        std::string value;
        for (std::size_t i = equal + 1; i < line.size(); ++i) {
            if (line[i] == '\\' && i + 1 < line.size() && line[i + 1] == 'n') {
                value += '\n';
                ++i;
            } else value += line[i];
        }
        table.emplace(std::string(line.substr(0, equal)), std::move(value));
    }
    return table;
}

char font_key_char(char c) noexcept {
    switch (static_cast<unsigned char>(c)) {
    case 0xB4: return '\'';
    case '[': return static_cast<char>(0xAB);
    case ']': return static_cast<char>(0xAC);
    case '_': return static_cast<char>(0xAA);
    case 0xBA: return static_cast<char>(0xB0);
    default: return c;
    }
}

std::optional<BindingName> binding_name(Binding binding, const std::function<char(std::uint16_t)>& key_char) {
    if (binding.empty()) return std::nullopt;
    const auto code = binding.code;
    if (binding.device == kKeyboard) {
        if (code >= 0x100) return BindingName{" ", "", true};  // 0x8208E3
        if (const char* name = named_key(code)) return BindingName{name, "", false};
        const char c = key_char ? key_char(code) : '\0';
        if (!c) return BindingName{"", "", true};
        return BindingName{std::string(1, font_key_char(c)), "", true};
    }
    if (binding.device == kMouse) {
        switch (code) {
        case 9: return BindingName{"MouseLeft", "", false};
        case 10: return BindingName{"MouseRight", "", false};
        case 11: return BindingName{"MouseMiddle", "", false};
        case 12: case 13: case 14: case 15: case 16:
            return BindingName{"MouseBtn", std::to_string(code - 8), false};  // '4'..'8'
        case 1: return BindingName{"MouseWheelUp", "", false};
        case 2: return BindingName{"MouseWheelDown", "", false};
        case 0: return BindingName{"MouseAxis", "Z", false};
        case 3: return BindingName{"MouseAxis", "Y", false};
        case 4: return BindingName{"MouseAxis", "X", false};
        case 5: return BindingName{"MouseAxis", "Y-", false};
        case 6: return BindingName{"MouseAxis", "Y+", false};
        case 7: return BindingName{"MouseAxis", "X-", false};
        case 8: return BindingName{"MouseAxis", "X+", false};
        default: return BindingName{"MouseBtn", "", false};  // 0x820953 leaves the buffer cleared
        }
    }
    if (binding.device >= kPad0 && binding.device <= kGamepadLast) {
        if (code >= 0x15 && code <= 0x31) return BindingName{"GamepadBtn", std::to_string(code - 0x14), false};
        if (code >= 1 && code <= 4) {
            static constexpr std::array<const char*, 4> kStick{"LX+", "LX-", "LY+", "LY-"};
            return BindingName{"GamepadAxis", kStick[code - 1], false};
        }
        if (code >= 5 && code <= 0x10) {
            const unsigned value = code - 1u;
            return BindingName{"GamepadAxis", std::to_string((value >> 1) + 1) + ((value & 1u) ? "-" : "+"),
                               false};
        }
        if (code >= 0x11 && code <= 0x14) {
            static constexpr std::array<const char*, 4> kPov{"X+", "X-", "Y+", "Y-"};
            return BindingName{"GamepadPoV", kPov[code - 0x11], false};
        }
    }
    return std::nullopt;
}

std::string binding_text(Binding binding, const LocalizedTable& table,
                         const std::function<char(std::uint16_t)>& key_char) {
    const auto lookup = [&](std::string_view key) -> std::string {
        const auto found = table.find(key);
        return found == table.end() ? std::string(key) : found->second;
    };
    const auto name = binding_name(binding, key_char);
    if (!name) return lookup("NONE");
    if (name->literal) return name->key;
    auto text = lookup(name->key);
    if (const auto at = text.find("%s"); at != std::string::npos) text.replace(at, 2, name->argument);
    return text;
}

std::optional<int> dik_to_vk(std::uint16_t dik) noexcept {
    for (const auto& entry : kDikVk)
        if (entry.dik == dik) return entry.vk;
    return std::nullopt;
}

std::optional<std::uint16_t> vk_to_dik(int vk) noexcept {
    // Generic VK_CONTROL / VK_SHIFT / VK_MENU arrive from WM_KEYDOWN; the
    // retail scan reads the left key.
    if (vk == 0x10) vk = 0xA0;
    if (vk == 0x11) vk = 0xA2;
    if (vk == 0x12) vk = 0xA4;
    for (const auto& entry : kDikVk)
        if (entry.vk == vk) return entry.dik;
    return std::nullopt;
}

std::optional<int> mouse_code_to_vk(std::uint16_t code) noexcept {
    switch (code) {
    case 9: return 0x01;   // VK_LBUTTON
    case 10: return 0x02;  // VK_RBUTTON
    case 11: return 0x04;  // VK_MBUTTON
    case 12: return 0x05;  // VK_XBUTTON1 (retail BTN 4)
    case 13: return 0x06;  // VK_XBUTTON2 (retail BTN 5)
    default: return std::nullopt;
    }
}

std::optional<std::uint16_t> vk_to_mouse_code(int vk) noexcept {
    switch (vk) {
    case 0x01: return 9;
    case 0x02: return 10;
    case 0x04: return 11;
    case 0x05: return 12;
    case 0x06: return 13;
    default: return std::nullopt;
    }
}

}  // namespace openusm::world::input

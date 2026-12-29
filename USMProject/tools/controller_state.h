#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <optional>

namespace openusm::pad {

// DirectInput enumeration can take several frames even with no pads. Scan on
// first use, then only in response to a device change or a failed operation.
// Windows can report a burst of changes while a USB/Bluetooth device starts.
class DirectInputDiscovery {
    std::optional<std::uint64_t> due{0};
    unsigned retries = 2;
public:
    void changed(std::uint64_t now) {
        due = now + 250;
        retries = 2;
    }
    void reset_focus() {
        // Keep pending hardware notifications. Only re-arm a failed scan.
        if (retries != 2) *this = {};
    }
    bool take(std::uint64_t now) {
        if (!due || now < *due) return false;
        due.reset();
        return true;
    }
    void failed(std::uint64_t now) {
        if (due || !retries) return;
        due = now + (retries == 2 ? 500 : 1500);
        --retries;
    }
};

// Physical buttons use the XInput bit layout. User bindings are applied later,
// only to gameplay actions. Positive stick Y always means up.
enum class PromptLayout { Keyboard, Xbox, PlayStation, Nintendo };
struct State {
    std::uint16_t buttons = 0;
    std::uint8_t lt = 0, rt = 0;
    std::int16_t lx = 0, ly = 0, rx = 0, ry = 0;
    PromptLayout layout = PromptLayout::Xbox;
};
struct DirectSample {
    std::uint16_t vendor = 0, product = 0;
    std::array<std::uint16_t,6> axes{}; // X, Y, Z, Rx, Ry, Rz
    unsigned present = 0;
    std::uint32_t buttons = 0, pov = 0xffffffffu;
};

inline State map_direct(const DirectSample& s) {
    const auto has = [&](unsigned i) { return (s.present & (1u << i)) != 0; };
    const auto axis = [&](unsigned i, bool invert = false) -> std::int16_t {
        if (!has(i)) return 0;
        int value = static_cast<int>(s.axes[i])-32768;
        if (invert) value = std::min(32767,-value);
        return static_cast<std::int16_t>(value);
    };
    const auto down = [&](unsigned i) { return (s.buttons & (1u << i)) != 0; };
    State result;
    if (s.vendor==0x054c) result.layout=PromptLayout::PlayStation;
    if (s.vendor==0x057e) result.layout=PromptLayout::Nintendo;
    result.lx = axis(0);
    result.ly = axis(1,true);
    // USB/Bluetooth HID layouts. The right stick is often Z/Rz, even
    // when Windows exposes Rx/Ry as a pair of independent triggers.
    const bool sony = s.vendor == 0x054c;
    const bool logitech = s.vendor == 0x046d && (s.product == 0xc216 || s.product == 0xc218 || s.product == 0xc219);
    const bool twin = (s.vendor == 0x0079 && s.product == 0x0006) ||
                      (s.vendor == 0x0810 && s.product == 0x0001);
    const bool z_pair = has(2) && (has(5) || (has(3) && !has(4)));
    if (z_pair && (sony || s.vendor == 0x057e || !has(3) || !has(4))) {
        result.rx = axis(2);
        result.ry = axis(has(5) ? 5 : 3,true);
        if (sony && has(3) && has(4)) {
            result.lt = static_cast<std::uint8_t>(s.axes[3] >> 8);
            result.rt = static_cast<std::uint8_t>(s.axes[4] >> 8);
        }
    } else {
        result.rx = axis(3);
        result.ry = axis(4,true);
        if (has(2) && has(5)) {
            result.lt = static_cast<std::uint8_t>(s.axes[2] >> 8);
            result.rt = static_cast<std::uint8_t>(s.axes[5] >> 8);
        } else if (has(2) && has(3) && has(4)) {
            // Legacy Xbox drivers report both triggers on the same axis.
            const int z = axis(2);
            result.lt = static_cast<std::uint8_t>(std::max(0,z)/128);
            result.rt = static_cast<std::uint8_t>(std::min(255,std::max(0,-z)/128));
        }
    }
    // Bottom, right, left and top face positions, independent of the legends.
    const std::array<unsigned,4> face = (sony || logitech) ? std::array<unsigned,4>{1,2,0,3} :
        twin ? std::array<unsigned,4>{2,1,3,0} : std::array<unsigned,4>{0,1,2,3};
    for (unsigned i = 0; i < face.size(); ++i)
        if (down(face[i])) result.buttons |= static_cast<std::uint16_t>(0x1000u << i);
    const bool xbox = s.vendor == 0x045e;
    if (down(4)) result.buttons |= 0x0100;
    if (down(5)) result.buttons |= 0x0200;
    if (!xbox) {
        if (down(6)) result.lt = 255;
        if (down(7)) result.rt = 255;
    }
    if (down(xbox ? 6 : 8)) result.buttons |= 0x0020;
    if (down(xbox ? 7 : 9)) result.buttons |= 0x0010;
    if (down(xbox ? 8 : 10)) result.buttons |= 0x0040;
    if (down(xbox ? 9 : 11)) result.buttons |= 0x0080;
    if (s.pov < 36000u) {
        constexpr std::array<std::uint16_t,8> directions{1,9,8,10,2,6,4,5};
        result.buttons |= directions[((s.pov+2250u)/4500u)%8u];
    }
    return result;
}

// Keep independent histories even for idle devices. An idle virtual pad
// must not monopolize player one, nor should a held button switch back.
struct History {
    std::optional<State> last;
    std::uint16_t blocked = 0;
    bool block_lt = false, block_rt = false;
};

class Selection {
    std::optional<std::uint32_t> chosen;
    int score = -1;
    static bool moved(const State& old, const State& cur) {
        const auto tilt = [](int before,int after) {
            return std::abs(after) >= 14000 && (std::abs(before) < 14000 || (before < 0) != (after < 0));
        };
        return tilt(old.lx,cur.lx) || tilt(old.ly,cur.ly) || tilt(old.rx,cur.rx) || tilt(old.ry,cur.ry);
    }
public:
    std::optional<std::uint32_t> active;
    State before{}, current{};
    // An idle connected device (or a held button after a keyboard event)
    // must not take ownership of prompts. score>=2 means a fresh input.
    PromptLayout prompts(PromptLayout last) const {
        if (!active) return PromptLayout::Keyboard;
        if (score>=2) return current.layout;
        return last==current.layout ? last : PromptLayout::Keyboard;
    }
    void begin() { chosen.reset(); score = -1; }
    void offer(std::uint32_t id, History& history, State state) {
        if (!history.last) {
            history.blocked = state.buttons;
            history.block_lt = state.lt > 30;
            history.block_rt = state.rt > 30;
        }
        history.blocked &= state.buttons;
        state.buttons &= static_cast<std::uint16_t>(~history.blocked);
        if (state.lt <= 30) history.block_lt = false;
        if (state.rt <= 30) history.block_rt = false;
        if (history.block_lt) state.lt = 0;
        if (history.block_rt) state.rt = 0;
        const State previous = history.last.value_or(state);
        history.last = state;
        const bool press = (state.buttons & ~previous.buttons) ||
            (state.lt > 30 && previous.lt <= 30) || (state.rt > 30 && previous.rt <= 30);
        const int priority = (press ? 4 : moved(previous,state) ? 2 : 0) + (id == active ? 1 : 0);
        if (priority <= score) return;
        score = priority;
        chosen = id;
        current = state;
        before = previous;
    }
    void finish() {
        active = chosen;
        if (!active) before = current = {};
    }
};

// Only directions repeat. Use the dominant axis and a lower release
// threshold so noise at the edge of the dead zone cannot walk the menu.
struct Navigation {
    std::uint16_t held = 0;
    std::uint64_t repeat = 0;
    std::uint16_t step(const State& pad,std::uint64_t now) {
        std::uint16_t direction = pad.buttons & 15;
        if (!direction) {
            const int x = pad.lx, y = pad.ly;
            const bool horizontal = std::abs(x) > std::abs(y);
            const std::uint16_t next = horizontal ? (x > 0 ? 8 : 4) : (y > 0 ? 1 : 2);
            if (std::abs(horizontal ? x : y) >= (next == held ? 10000 : 17000)) direction = next;
        }
        if (direction != held) {
            held = direction;
            repeat = now + 380;
            return held;
        }
        if (!held || now < repeat) return 0;
        repeat = now + 110;
        return held;
    }
};

} // namespace openusm::pad

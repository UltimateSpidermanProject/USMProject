#pragma once

#include "controller_state.h"
#include "cost_span.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <memory>
#include <utility>
#include <vector>

#include <windows.h>
#ifndef DIRECTINPUT_VERSION
#define DIRECTINPUT_VERSION 0x0800
#endif
#include <dinput.h>

namespace openusm::pad {

// Only the foreground game window acquires game controllers. The device
// instance GUID survives enumeration order changes, unlike a joystick index.
class DirectInputPads {
    struct Release {
        void operator()(IDirectInput8W* input) const { input->Release(); }
        void operator()(IDirectInputDevice8W* pad) const {
            pad->Unacquire();
            pad->Release();
        }
    };
    struct Range {
        LONG low = 0, high = 65535;
        std::uint16_t normalize(LONG value) const {
            const auto span = static_cast<std::int64_t>(high) - low;
            const auto position = std::clamp<std::int64_t>(static_cast<std::int64_t>(value) - low, 0, span);
            return static_cast<std::uint16_t>((position * 65535 + span / 2) / span);
        }
    };
    struct Device {
        GUID guid{};
        std::uint32_t id = 4;
        bool seen = false, xinput = false, has_pov = false;
        std::unique_ptr<IDirectInputDevice8W,Release> handle;
        History history{};
        DirectSample sample{};
        std::array<Range,6> ranges{};

        bool has_object(DWORD offset) const {
            DIDEVICEOBJECTINSTANCEW object{};
            object.dwSize = sizeof(object);
            return SUCCEEDED(handle->GetObjectInfo(&object,offset,DIPH_BYOFFSET));
        }
        bool open(IDirectInput8W& input, HWND window, const DIDEVICEINSTANCEW& info) {
            IDirectInputDevice8W* raw = nullptr;
            if (FAILED(input.CreateDevice(info.guidInstance,&raw,nullptr))) return false;
            handle.reset(raw);
            if (FAILED(handle->SetDataFormat(&c_dfDIJoystick2)) ||
                FAILED(handle->SetCooperativeLevel(window,DISCL_FOREGROUND | DISCL_NONEXCLUSIVE))) return false;

            DIPROPGUIDANDPATH path{};
            path.diph = {sizeof(path),sizeof(DIPROPHEADER),0,DIPH_DEVICE};
            if (SUCCEEDED(handle->GetProperty(DIPROP_GUIDANDPATH,&path.diph))) {
                const auto& s = path.wszPath;
                for (std::size_t i = 0; i + 2 < std::size(s) && s[i]; ++i) {
                    if ((s[i] == L'I' || s[i] == L'i') && (s[i+1] == L'G' || s[i+1] == L'g') && s[i+2] == L'_') {
                        xinput = true;
                        break;
                    }
                }
            }
            DIPROPDWORD ids{};
            ids.diph = {sizeof(ids),sizeof(DIPROPHEADER),0,DIPH_DEVICE};
            const DWORD pair = SUCCEEDED(handle->GetProperty(DIPROP_VIDPID,&ids.diph)) ?
                ids.dwData : info.guidProduct.Data1;
            sample.vendor = static_cast<std::uint16_t>(pair & 0xffffu);
            sample.product = static_cast<std::uint16_t>(pair >> 16);
            has_pov = has_object(offsetof(DIJOYSTATE2,rgdwPOV));
            constexpr std::array<DWORD,6> offsets{
                offsetof(DIJOYSTATE2,lX),offsetof(DIJOYSTATE2,lY),offsetof(DIJOYSTATE2,lZ),
                offsetof(DIJOYSTATE2,lRx),offsetof(DIJOYSTATE2,lRy),offsetof(DIJOYSTATE2,lRz)};
            sample.axes.fill(32768);
            for (std::size_t i = 0; i < offsets.size(); ++i) {
                if (!has_object(offsets[i])) continue;
                DIPROPRANGE range{};
                range.diph = {sizeof(range),sizeof(DIPROPHEADER),offsets[i],DIPH_BYOFFSET};
                if (SUCCEEDED(handle->GetProperty(DIPROP_RANGE,&range.diph)) && range.lMin < range.lMax)
                    ranges[i] = {range.lMin,range.lMax};
                sample.present |= 1u << i;
            }
            guid = info.guidInstance;
            return true;
        }
        bool read(DIJOYSTATE2& state) const {
            return SUCCEEDED(handle->Poll()) && SUCCEEDED(handle->GetDeviceState(sizeof(state),&state));
        }
        bool update() {
            DIJOYSTATE2 state{};
            if (!read(state)) {
                // Input can be lost on Alt+Tab. Never spin on a controller
                // that is unplugged or owned by another foreground window.
                history = {};
                if (FAILED(handle->Acquire()) || !read(state)) return false;
            }
            const std::array<LONG,6> values{state.lX,state.lY,state.lZ,state.lRx,state.lRy,state.lRz};
            for (std::size_t i = 0; i < values.size(); ++i)
                if (sample.present & (1u << i)) sample.axes[i] = ranges[i].normalize(values[i]);
            sample.buttons = 0;
            for (unsigned i = 0; i < 32; ++i)
                if (state.rgbButtons[i] & 0x80u) sample.buttons |= std::uint32_t{1} << i;
            sample.pov = has_pov && state.rgdwPOV[0] < 36000u ? state.rgdwPOV[0] : 0xffffffffu;
            return true;
        }
    };

    std::unique_ptr<IDirectInput8W,Release> input_;
    std::vector<Device> devices_;
    HWND window_ = nullptr;
    DirectInputDiscovery discovery_;
    bool open_failed_ = false;

    void found(const DIDEVICEINSTANCEW& info) {
        for (auto& device : devices_) {
            if (IsEqualGUID(device.guid,info.guidInstance)) {
                device.seen = true;
                return;
            }
        }
        Device device;
        if (!device.open(*input_,window_,info)) {
            open_failed_ = true;
            return;
        }
        // Reserve 0..3 for XInput. Reuse holes only after removal.
        for (const auto& existing : devices_) {
            if (device.id < existing.id) break;
            ++device.id;
        }
        device.seen = true;
        devices_.insert(devices_.begin() + static_cast<std::ptrdiff_t>(device.id-4),std::move(device));
    }
    static BOOL CALLBACK enumerate(const DIDEVICEINSTANCEW* info, void* context) {
        try { static_cast<DirectInputPads*>(context)->found(*info); }
        catch (...) {
            static_cast<DirectInputPads*>(context)->open_failed_ = true;
            return DIENUM_STOP;
        }
        return DIENUM_CONTINUE;
    }
    bool scan() {
        const CostSpan timing("pad_discover");
        if (!input_) {
            void* api = nullptr;
            if (FAILED(DirectInput8Create(GetModuleHandleW(nullptr),DIRECTINPUT_VERSION,IID_IDirectInput8W,&api,nullptr))) return false;
            input_.reset(static_cast<IDirectInput8W*>(api));
        }
        open_failed_ = false;
        for (auto& device : devices_) device.seen = false;
        if (FAILED(input_->EnumDevices(DI8DEVCLASS_GAMECTRL,enumerate,this,DIEDFL_ATTACHEDONLY))) return false;
        devices_.erase(std::remove_if(devices_.begin(),devices_.end(),
            [](const Device& device) { return !device.seen; }),devices_.end());
        return !open_failed_;
    }
public:
    void rescan() { discovery_.changed(GetTickCount64()); }
    void reset() {
        discovery_.reset_focus();
        for (auto& device : devices_) {
            device.history = {};
            device.handle->Unacquire();
        }
    }
    void poll(HWND window, ULONGLONG now, bool have_xinput, Selection& selector) {
        if (window != window_) {
            devices_.clear();
            window_ = window;
            discovery_ = {};
        }
        if (!window_) return;
        if (discovery_.take(now) && !scan()) discovery_.failed(now);
        for (auto it = devices_.begin(); it != devices_.end();) {
            auto& device = *it;
            if (have_xinput && device.xinput) {
                device.history = {};
            } else if (!device.update()) {
                it = devices_.erase(it);
                discovery_.failed(now);
                continue;
            } else {
                selector.offer(device.id,device.history,map_direct(device.sample));
            }
            ++it;
        }
    }
};

}  // namespace openusm::pad

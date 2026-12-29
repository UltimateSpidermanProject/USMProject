#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include "controller_win32.h"
#include <xinput.h>
#include "cost_span.h"
#include "directinput_win32.h"

namespace openusm::pad {

struct WindowsControllers::Devices {
    std::array<History,XUSER_MAX_COUNT> histories{};
    std::array<ULONGLONG,XUSER_MAX_COUNT> retry{};
    DirectInputPads direct;
};

WindowsControllers::WindowsControllers() = default;
WindowsControllers::~WindowsControllers() = default;

const Selection& WindowsControllers::poll(HWND window, ULONGLONG now) {
    const CostSpan timing("pad_poll");
    if (!devices) devices = std::make_unique<Devices>();
    selection.begin();
    bool native = false;
    for (DWORD i = 0; i < XUSER_MAX_COUNT; ++i) {
        auto& history = devices->histories[i];
        if (now < devices->retry[i]) continue;
        XINPUT_STATE reading{};
        if (XInputGetState(i,&reading) != ERROR_SUCCESS) {
            history = {};
            devices->retry[i] = now+500;
            continue;
        }
        native = true;
        const auto& pad = reading.Gamepad;
        selection.offer(i,history,{pad.wButtons,pad.bLeftTrigger,pad.bRightTrigger,
                                   pad.sThumbLX,pad.sThumbLY,pad.sThumbRX,pad.sThumbRY});
    }
    devices->direct.poll(window,now,native,selection);
    selection.finish();
    return selection;
}

void WindowsControllers::rescan() {
    if (!devices) return;
    devices->retry.fill(0);
    devices->direct.rescan();
}

void WindowsControllers::reset() {
    selection = {};
    if (!devices) return;
    devices->histories = {};
    devices->retry.fill(0);
    devices->direct.reset();
}

std::optional<DWORD> WindowsControllers::rumble_slot() const {
    if (selection.active && *selection.active < XUSER_MAX_COUNT) return *selection.active;
    return std::nullopt;
}
} // namespace openusm::pad

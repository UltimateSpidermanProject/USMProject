#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include "controller_win32.h"
#include <xinput.h>
#include "cost_span.h"
#include "directinput_win32.h"

#include <atomic>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <objbase.h>

namespace openusm::pad {
namespace {

struct GenericInput {
    std::atomic<HWND> window{nullptr};
    std::atomic<bool> native{false}, stop{false}, rescan{false};
    std::atomic<unsigned> generation{0};
    std::mutex mutex;
    std::vector<DirectInputPads::Reading> readings;
    ULONGLONG sampled_at = 0;
    unsigned sampled_generation = 0;
};

void poll_generic(const std::shared_ptr<GenericInput>& bridge) {
    const auto apartment = CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    if (FAILED(apartment)) return;
    {
        DirectInputPads direct;
        std::vector<DirectInputPads::Reading> readings;
        unsigned last_generation = 0;
        bool was_active = false;
        while (!bridge->stop) {
            const HWND window = bridge->window;
            const bool active = window && GetForegroundWindow() == window;
            const unsigned generation = bridge->generation;
            const auto now = GetTickCount64();
            if (bridge->rescan.exchange(false)) direct.rescan();
            if ((was_active && !active) || generation != last_generation) direct.reset();
            was_active = active;
            last_generation = generation;
            if (active) direct.poll(window,now,bridge->native,readings);
            else readings.clear();
            {
                const std::lock_guard<std::mutex> lock(bridge->mutex);
                bridge->readings.swap(readings);
                bridge->sampled_at = now;
                bridge->sampled_generation = generation;
            }
            Sleep(active ? 8 : 40);
        }
    }
    CoUninitialize();
}

} // namespace

struct WindowsControllers::Devices {
    std::array<History,XUSER_MAX_COUNT> histories{};
    std::array<ULONGLONG,XUSER_MAX_COUNT> retry{};
    std::shared_ptr<GenericInput> generic;
    std::unordered_map<std::uint32_t,History> generic_history;

    Devices() {
        auto bridge = std::make_shared<GenericInput>();
        try {
            // Own the driver handles on this thread. A wedged driver cannot
            // delay the window, including when it closes.
            std::thread(poll_generic,bridge).detach();
            generic = std::move(bridge);
        } catch (const std::system_error&) {
            // Keyboard and XInput are still available if a thread cannot start.
        }
    }
    ~Devices() {
        if (generic) generic->stop = true;
    }

    void offer_generic(HWND window, ULONGLONG now, bool native, Selection& selection) {
        if (!generic) return;
        if (generic->window.exchange(window) != window) clear_generic();
        generic->native = native;
        const std::unique_lock<std::mutex> lock(generic->mutex,std::try_to_lock);
        if (!lock || GetForegroundWindow() != window || (now > generic->sampled_at && now - generic->sampled_at > 200) ||
            generic->sampled_generation != generic->generation) {
            if (lock) generic_history.clear();
            return;
        }
        const auto available = [&](const auto& pad) { return !native || !pad.xinput; };
        for (auto it = generic_history.begin(); it != generic_history.end();) {
            const auto id = it->first;
            if (std::none_of(generic->readings.begin(),generic->readings.end(),
                             [&](const auto& pad) { return pad.id == id && available(pad); }))
                it = generic_history.erase(it);
            else ++it;
        }
        for (const auto& pad : generic->readings)
            if (available(pad)) selection.offer(pad.id,generic_history[pad.id],pad.state);
    }

    void clear_generic() {
        generic_history.clear();
        if (generic) ++generic->generation;
    }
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
    devices->offer_generic(window,now,native,selection);
    selection.finish();
    return selection;
}

void WindowsControllers::rescan() {
    if (!devices) return;
    devices->retry.fill(0);
    if (devices->generic) devices->generic->rescan = true;
}

void WindowsControllers::reset() {
    selection = {};
    if (!devices) return;
    devices->histories = {};
    devices->retry.fill(0);
    devices->clear_generic();
}

std::optional<DWORD> WindowsControllers::rumble_slot() const {
    if (selection.active && *selection.active < XUSER_MAX_COUNT) return *selection.active;
    return std::nullopt;
}
} // namespace openusm::pad

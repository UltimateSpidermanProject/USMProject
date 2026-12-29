#pragma once

#include "controller_state.h"
#include <memory>
#include <windows.h>

namespace openusm::pad {

// One physical device selection follows the player across menus and gameplay.
class WindowsControllers {
    struct Devices;
    std::unique_ptr<Devices> devices;
    Selection selection;
public:
    WindowsControllers();
    ~WindowsControllers();
    const Selection& poll(HWND window, ULONGLONG now);
    void reset();
    void rescan();
    bool connected() const { return selection.active.has_value(); }
    const State& current() const { return selection.current; }
    PromptLayout prompts(PromptLayout last) const { return selection.prompts(last); }
    std::optional<DWORD> rumble_slot() const;
};

} // namespace openusm::pad

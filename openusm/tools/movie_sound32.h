#pragma once
// DirectSound mutes the buffers of a process whose window is not in front, and
// the movie helper never has one: Bink gets a device whose buffers always play.
#include <windows.h>
#include <mmsystem.h>
#include <dsound.h>
#include <array>
#include <cstring>

namespace openusm::movie {

using CreateBuffer = HRESULT (STDMETHODCALLTYPE*)(IDirectSound*,LPCDSBUFFERDESC,LPDIRECTSOUNDBUFFER*,LPUNKNOWN);
inline CreateBuffer original_create_buffer{};

inline HRESULT STDMETHODCALLTYPE create_heard_buffer(IDirectSound* self, LPCDSBUFFERDESC wanted, LPDIRECTSOUNDBUFFER* out, LPUNKNOWN outer) {
    if (!wanted || (wanted->dwFlags&DSBCAPS_PRIMARYBUFFER)) return original_create_buffer(self,wanted,out,outer);
    DSBUFFERDESC heard{};
    std::memcpy(&heard,wanted,wanted->dwSize < sizeof(heard) ? wanted->dwSize : sizeof(heard));
    heard.dwFlags = (heard.dwFlags&~static_cast<DWORD>(DSBCAPS_STICKYFOCUS))|DSBCAPS_GLOBALFOCUS;
    return original_create_buffer(self,&heard,out,outer);
}

// Null when there is no sound device: Bink then opens its own, as before.
inline IDirectSound* open_heard_device() {
    using Create = HRESULT (WINAPI*)(LPCGUID,LPDIRECTSOUND*,LPUNKNOWN);
    const auto library = LoadLibraryExW(L"dsound.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!library) return nullptr;
    Create create{};
    const auto address = GetProcAddress(library,"DirectSoundCreate");
    static_assert(sizeof(create) == sizeof(address));
    std::memcpy(&create,&address,sizeof(create));
    IDirectSound* device{};
    if (!create || FAILED(create(nullptr,&device,nullptr)) || !device) return nullptr;
    if (FAILED(device->SetCooperativeLevel(GetDesktopWindow(),DSSCL_PRIORITY))) {
        device->Release();
        return nullptr;
    }
    // IDirectSound: QueryInterface, AddRef, Release, CreateSoundBuffer, ... (11 entries).
    static std::array<void*,11> table;
    void** retail{};
    std::memcpy(&retail,device,sizeof(retail));
    std::memcpy(table.data(),retail,sizeof(table));
    std::memcpy(&original_create_buffer,&table[3],sizeof(void*));
    const auto mine = &create_heard_buffer;
    std::memcpy(&table[3],&mine,sizeof(void*));
    void** replaced = table.data();
    std::memcpy(static_cast<void*>(device),&replaced,sizeof(replaced));
    return device;
}

}  // namespace openusm::movie

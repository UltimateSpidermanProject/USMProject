// movie_bridge32.exe <install folder> <movie name> <block name> <viewer pid>
// Decodes one retail movie for the 64-bit viewer. Same Bink calls as the 32-bit viewer.
#include "movie_bridge.h"
#include "movie_sound32.h"
#include <array>
#include <cstring>
#include <filesystem>
#include <string>
#include <shellapi.h>

namespace {
using namespace openusm::movie_bridge;
template<typename Function>
Function function(HMODULE module, const char* name) {
    const auto address = GetProcAddress(module,name);
    static_assert(sizeof(Function) == sizeof(address));
    Function entry = nullptr;
    std::memcpy(&entry,&address,sizeof(entry));
    return entry;
}
}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    int count = 0;
    auto** args = CommandLineToArgvW(GetCommandLineW(),&count);
    if (!args || count != 5) return 2;
    const std::wstring name = args[3];
    const HANDLE mapping = OpenFileMappingW(FILE_MAP_ALL_ACCESS,FALSE,name.c_str());
    const HANDLE request = OpenEventW(SYNCHRONIZE,FALSE,(name+L"-request").c_str());
    const HANDLE reply = OpenEventW(EVENT_MODIFY_STATE,FALSE,(name+L"-reply").c_str());
    const HANDLE viewer = OpenProcess(SYNCHRONIZE,FALSE,std::wcstoul(args[4],nullptr,10));
    if (!mapping || !request || !reply || !viewer) return 3;
    auto* shared = static_cast<Shared*>(MapViewOfFile(mapping,FILE_MAP_ALL_ACCESS,0,0,sizeof(Shared)));
    if (!shared || shared->magic != kMagic) return 4;
    const auto failed = [&](int code) { shared->ready = 2; SetEvent(reply); return code; };

    const std::filesystem::path install = args[1];
    const auto module = LoadLibraryExW((install / L"binkw32.dll").c_str(),nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!module) return failed(5);
    const auto create = function<void* (WINAPI*)(const char*,DWORD)>(module,"_BinkOpen@8");
    const auto close = function<void (WINAPI*)(void*)>(module,"_BinkClose@4");
    const auto wait = function<int (WINAPI*)(void*)>(module,"_BinkWait@4");
    const auto decode = function<int (WINAPI*)(void*)>(module,"_BinkDoFrame@4");
    const auto next = function<void (WINAPI*)(void*)>(module,"_BinkNextFrame@4");
    const auto copy = function<int (WINAPI*)(void*,void*,LONG,DWORD,DWORD,DWORD,DWORD)>(module,"_BinkCopyToBuffer@28");
    const auto volume = function<void (WINAPI*)(void*,DWORD,int)>(module,"_BinkSetVolume@12");
    if (!create || !close || !wait || !decode || !next || !copy) return failed(6);
    if (const auto audio = function<DWORD (WINAPI*)(FARPROC,DWORD)>(module,"_BinkSetSoundSystem@8"))
        if (const auto directsound = GetProcAddress(module,"_BinkOpenDirectSound@4")) audio(directsound,reinterpret_cast<DWORD>(openusm::movie::open_heard_device()));
    const auto file = (install / L"Data/movies/pc" / args[2]).string();
    auto* movie = create(file.c_str(),0);
    if (!movie) return failed(7);
    std::array<DWORD,3> size{};
    std::memcpy(size.data(),movie,sizeof(size));
    if (!size[0] || !size[1] || size[0] > kMaxWidth || size[1] > kMaxHeight || !size[2]) {
        close(movie);
        return failed(8);
    }
    shared->width = size[0];
    shared->height = size[1];
    shared->frames = size[2];
    shared->ready = 1;
    SetEvent(reply);

    const HANDLE signals[]{request,viewer};
    for (bool running = true; running && WaitForMultipleObjects(2,signals,FALSE,INFINITE) == WAIT_OBJECT_0;) {
        shared->result = 0;
        switch (static_cast<Command>(shared->command)) {
        case Command::Wait: shared->result = wait(movie); break;
        case Command::Advance:
            decode(movie);
            copy(movie,shared->pixels,static_cast<LONG>(size[0]*4),size[1],0,0,3);
            if (!shared->last) next(movie);
            break;
        case Command::Mute: if (volume) volume(movie,0,0); break;
        case Command::Quit: running = false; break;
        case Command::None: break;
        }
        SetEvent(reply);
    }
    close(movie);
    return 0;
}

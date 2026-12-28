// 64-bit BinkMovie, a member of App: the same calls, answered by movie_bridge32.exe.
    struct BinkMovie {
        using Shared = openusm::movie_bridge::Shared;
        using Command = openusm::movie_bridge::Command;
        void* movie = nullptr;  // the shared block while a movie is open
        openusm::format::DdsImage frame;
        DWORD remaining = 0, decoded = 0;

        BinkMovie() = default;
        BinkMovie(const BinkMovie&) = delete;
        BinkMovie& operator=(const BinkMovie&) = delete;
        ~BinkMovie() { release(); }
        void release() {
            if (movie && process) call(Command::Quit);
            movie = nullptr;
            if (process) {
                if (WaitForSingleObject(process,2000) != WAIT_OBJECT_0) TerminateProcess(process,1);
                CloseHandle(process);
                process = nullptr;
            }
            if (shared) UnmapViewOfFile(shared);
            shared = nullptr;
            for (auto* handle : {&mapping,&request,&reply}) {
                if (*handle) CloseHandle(*handle);
                *handle = nullptr;
            }
        }
        bool open(const std::filesystem::path& install, const wchar_t* name) {
            release();
            remaining = decoded = 0;
            static unsigned serial = 0;
            const auto block = L"Local\\OpenUSM-movie-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(++serial);
            mapping = CreateFileMappingW(INVALID_HANDLE_VALUE,nullptr,PAGE_READWRITE,0,sizeof(Shared),block.c_str());
            request = CreateEventW(nullptr,FALSE,FALSE,(block+L"-request").c_str());
            reply = CreateEventW(nullptr,FALSE,FALSE,(block+L"-reply").c_str());
            if (!mapping || !request || !reply) return false;
            shared = static_cast<Shared*>(MapViewOfFile(mapping,FILE_MAP_ALL_ACCESS,0,0,sizeof(Shared)));
            if (!shared) return false;
            shared->magic = openusm::movie_bridge::kMagic;
            std::wstring self(32768,L'\0');
            self.resize(GetModuleFileNameW(nullptr,self.data(),static_cast<DWORD>(self.size())));
            const auto helper = std::filesystem::path(self).replace_filename(L"movie_bridge32.exe");
            auto line = L"\""+helper.wstring()+L"\" \""+install.wstring()+L"\" \""+name+L"\" \""+block+L"\" "+
                        std::to_wstring(GetCurrentProcessId());
            STARTUPINFOW startup{};
            startup.cb = sizeof(startup);
            PROCESS_INFORMATION started{};
            if (!CreateProcessW(helper.c_str(),line.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,nullptr,&startup,&started)) {
                std::fprintf(stderr,"MOVIE_BRIDGE %ls did not start (error %lu)\n",helper.c_str(),GetLastError());
                return false;
            }
            CloseHandle(started.hThread);
            process = started.hProcess;
            if (!answered(10000) || shared->ready != 1) return false;
            frame.width = shared->width;
            frame.height = shared->height;
            frame.row_stride = frame.width*4;
            frame.rgba.assign(frame.row_stride*frame.height,0);
            remaining = shared->frames;
            movie = shared;
            return true;
        }
        int wait(void*) { return call(Command::Wait) ? shared->result : 0; }
        void mute() { call(Command::Mute); }
        bool advance() {
            if (!remaining || (decoded && wait(movie))) return false;
            shared->last = remaining == 1 ? 1u : 0u;
            if (!call(Command::Advance)) {  // the helper is gone: end the movie
                remaining = 0;
                return false;
            }
            for (std::size_t i = 0; i < frame.rgba.size(); i += 4) {
                frame.rgba[i] = shared->pixels[i+2];
                frame.rgba[i+1] = shared->pixels[i+1];
                frame.rgba[i+2] = shared->pixels[i];
                frame.rgba[i+3] = 255;
            }
            ++decoded;
            --remaining;
            return true;
        }

    private:
        HANDLE mapping = nullptr, request = nullptr, reply = nullptr, process = nullptr;
        Shared* shared = nullptr;
        bool answered(DWORD milliseconds) const {
            const HANDLE signals[]{reply,process};
            return WaitForMultipleObjects(2,signals,FALSE,milliseconds) == WAIT_OBJECT_0;
        }
        bool call(Command command) {
            if (!process || !shared) return false;
            shared->command = static_cast<std::uint32_t>(command);
            SetEvent(request);
            return answered(5000);
        }
    };

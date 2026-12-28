// NATIVE: never extract disc data. All decoded data expires with playback.
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#include <windows.h>
#include "collector_session.h"
#include "collector_pcm.h"
#include <cstdio>
#include <cstdlib>
namespace openusm::collector {
struct Session::Job {
    HANDLE thread=nullptr;
    std::filesystem::path iso;
    std::string tag;
    std::atomic_bool cancelled{false};
    std::shared_ptr<const format::WavePcm> decoded;
    static DWORD WINAPI read(void* ptr) {
        auto& job=*static_cast<Job*>(ptr);
        try { job.decoded=iso_pcm(job.iso,job.tag,&job.cancelled); }
        catch (...) { job.decoded.reset(); }
        return 0;
    }
    ~Job() {
        if (thread) {
            cancelled.store(true);
            WaitForSingleObject(thread,INFINITE);
            CloseHandle(thread);
        }
    }
};
Session::Session()=default;
Session::~Session()=default;
void Session::stop(GameAudio& audio) {
    job.reset();
    if (started) player.stop();
    started=waiting=false;
    picture={};
    pcm.reset();
    audio.stop(AudioLayer::Collector);
}
bool Session::begin(GameAudio& audio,const std::filesystem::path& root,std::string_view movie,const char* key) {
    stop(audio);
    pc=key;
    if (!movie.empty()) try {
        namespace fs=std::filesystem;
        fs::path iso;
        if (const auto* file=_wgetenv(L"OPENUSM_COLLECTOR_ISO")) iso=file;
        else {
            auto folder=root;
            for (int i=0;i<5;++i) folder=folder.parent_path();
            std::error_code ec;
            for (fs::directory_iterator it(folder/L"ps2",ec),end; !ec && it!=end;it.increment(ec)) {
                const auto& path=it->path();
                if (_wcsicmp(path.extension().c_str(),L".iso")==0 && it->is_regular_file(ec) && lookup(path,movie)) {
                    iso=path; break;
                }
            }
        }
        if (!iso.empty()) {
            job=std::make_unique<Job>();
            job->iso=iso;
            job->tag=std::string(movie);
            job->thread=CreateThread(nullptr,0,Job::read,job.get(),0,nullptr);
            if (job->thread) { waiting=true; return true; }
            job.reset();
        }
    } catch (const std::exception& ex) {
        std::fprintf(stderr,"COLLECTOR video unavailable: %s\n",ex.what());
        stop(audio);
    }
    return audio.play(pc,1,0,1,AudioLayer::Collector);
}
bool Session::tick(GameAudio& audio) {
    if (job) {
        if (WaitForSingleObject(job->thread,0)==WAIT_TIMEOUT) return true;
        pcm=std::move(job->decoded);
        if (pcm && !pcm->samples.empty()) started=player.start(job->iso,job->tag);
        job.reset();
        since=GetTickCount64();
        if (!started) {
            stop(audio);
            return audio.play(pc,1,0,1,AudioLayer::Collector);
        }
    }
    if (started) {
        if (player.frame(picture) && waiting) {
            waiting=false;
            if (!audio.play_bonus_pcm(std::move(pcm))) { stop(audio); return false; }
            std::printf("COLLECTOR_VIDEO first=%ux%u seconds=%.2f\n",picture.width,picture.height,
                        static_cast<double>(audio.duration(AudioLayer::Collector)));
        }
        if (waiting) {
            if (GetTickCount64()-since<5000) return true;
            stop(audio);
            return audio.play(pc,1,0,1,AudioLayer::Collector);
        }
    }
    return audio.playing(AudioLayer::Collector);
}
}

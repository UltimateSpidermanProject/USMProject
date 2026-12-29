// NATIVE: original disc video, isolated audio and fallback to PC banks.
#pragma once
#include "collector_video.h"
#include "game_audio_win32.h"
#include "format/wave_bank.h"

namespace openusm::collector {
class Session {
    struct Job;
    std::unique_ptr<Job> job;
    Player player;
    std::shared_ptr<const format::WavePcm> pcm;
    std::string pc;
    bool started=false, waiting=false;
    std::uint64_t since=0;
public:
    Session();
    ~Session();
    format::DdsImage picture;
    bool begin(GameAudio&,const std::filesystem::path&,std::string_view,const char*);
    bool tick(GameAudio&);
    void stop(GameAudio&);
    bool opening() const { return waiting; }
};
}

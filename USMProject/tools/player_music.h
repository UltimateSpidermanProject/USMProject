#pragma once
#include "game_audio_win32.h"
#include <filesystem>
#include <memory>
#include <chrono>
#include <random>
#include <vector>

// The normal score still advances so scripted music events keep their timing.
class PlayerMusic {
    using Clip=std::shared_ptr<const openusm::format::WavePcm>;
    using Path=std::filesystem::path;
    enum Mode { Off, FreeRoam, Combat };
    struct Bag {
        std::vector<Path> files;
        std::size_t next=0;
        Path last;
    };
    Bag bags[3];
    std::mt19937 random{static_cast<unsigned>(std::chrono::steady_clock::now().time_since_epoch().count())};
    struct Job;
    std::unique_ptr<Job> pending;
    Mode selected=Off, playing=Off, loading=Off;
    Path requested;
    float cooldown=0;
    bool fading=false;
    static Clip decode(const Path& file);
    void start(Mode mode);
public:
    PlayerMusic();
    ~PlayerMusic();
    void scan(const Path& root) noexcept;
    bool available() const {return !bags[FreeRoam].files.empty() || !bags[Combat].files.empty();}
    void update(GameAudio& audio,bool roam,bool fighting,bool scene,float seconds);
    void reset(GameAudio& audio);
    bool test(GameAudio& audio);
};

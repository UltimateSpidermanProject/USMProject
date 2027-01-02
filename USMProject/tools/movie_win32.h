#pragma once

#include "format/dds_image.h"

#include <filesystem>
#include <memory>

namespace openusm {

// Plays the PC .dat movies on the render thread. The game owns the overlay,
// subtitle clock, skip controls and any replacement scene audio.
class BinkMovie {
public:
    BinkMovie();
    ~BinkMovie();
    BinkMovie(const BinkMovie&) = delete;
    BinkMovie& operator=(const BinkMovie&) = delete;

    bool open(const std::filesystem::path& install, const wchar_t* name,
              const std::filesystem::path& cache = {}, unsigned view_width = 0, unsigned view_height = 0);
    bool using_cached_picture() const noexcept;
    // Offline verification can wait for queued preprocessing to finish.
    static void wait_for_movie_cache();
    bool is_open() const { return state != nullptr; }
    void release();
    void mute();
    bool wait() const;
    bool advance(bool realtime = true);

    // Silent output still exercises the audio decoder during offline checks.
    void set_audio_output(bool enabled) { audio_output = enabled; }
    std::uint64_t audio_samples() const;
    double caption_seconds() const noexcept;

    format::DdsImage frame;
    unsigned remaining = 0, decoded = 0;

private:
    struct State;
    std::unique_ptr<State> state;
    bool audio_output = true;
};

}  // namespace openusm

#pragma once

#include "format/dds_image.h"

#include <filesystem>
#include <memory>

namespace openusm::movie_cache {

struct Clip {
    std::filesystem::path file;
    unsigned width = 0, height = 0, frames = 0;
    unsigned rate = 0, scale = 0;
};

// A prepared copy contains picture only. The DAT still owns the audio and clock.
class Reader {
public:
    Reader();
    ~Reader();
    bool open(const Clip& clip, unsigned width, unsigned height);
    bool read(format::DdsImage& frame);
private:
    struct State;
    std::unique_ptr<State> state;
};

class Writer {
public:
    Writer();
    ~Writer();
    bool open(const Clip& clip);
    bool write(const format::DdsImage& frame);
    bool finish();
private:
    struct State;
    std::unique_ptr<State> state;
};

}  // namespace openusm::movie_cache

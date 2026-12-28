// NATIVE: optional disc player, no runtime dependency on external executables.
#pragma once
#include <memory>
#include <filesystem>
#include <string_view>
#include "format/dds_image.h"
namespace openusm::collector {
class Player {
    struct Impl;
    std::unique_ptr<Impl> p;
public:
    Player();
    ~Player();
    bool start(const std::filesystem::path& iso,std::string_view tag);
    bool frame(format::DdsImage& out);
    void stop();
};
}

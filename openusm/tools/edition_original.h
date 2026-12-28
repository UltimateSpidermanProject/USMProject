#pragma once

// The Original edition alone (OPENUSM_REMASTER=0): the few names of the
// Remaster that the viewer mentions, showing nothing. The viewer keeps one text
// for both editions; here remaster() is always false and the compiler drops
// what depends on it. When the viewer needs a new name, add it here and in
// edition_original.inl.
// NATIVE: no retail address backs this file.

#include <array>
#include <ostream>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>

#include "format/dds_image.h"

namespace openusm::remaster {

using Image = format::DdsImage;

// The selector is present only in the Remaster. Keep its call sites inert.
enum class Part : unsigned { Menus, Pause, Gallery, Loading, Hero, Boss, Minimap, Map, Messages, Markers, Subtitles, Count };
struct Interfaces {
    constexpr bool any() const { return false; }
    bool read(std::string_view, unsigned, bool) { return false; }
    void write(std::ostream&) const {}
};
struct PartHint { const char* hint; };
inline constexpr std::array<PartHint,static_cast<std::size_t>(Part::Count)> kParts{};
struct Zone { float left, top, right, bottom; int id; };
struct Hud {
    std::wstring subtitle, timer, score;
    int alert = -1;
    std::optional<std::wstring> objective, tip;
    bool room_for_boss = false;
    float retail_above = 0;
};
struct Painter {
    static constexpr int kMapZoneFilter = 0, kMapZoneMode = 0, kMapZoneLevel = 0;
    void begin(unsigned, unsigned) {}
    const Image& finish() { return image_; }
    void picture(const Image&, float, float, float, float) {}
    void mods_rect(float, float, float, float, std::uint32_t, bool) {}
    void mods_label(const std::wstring&, float, float, float, float, std::uint32_t) {}

private:
    Image image_;
};
inline std::wstring latin(std::string_view) { return {}; }

}  // namespace openusm::remaster

// Never set on a canvas here, so the retail panels are always drawn.
struct RemasterSink {
    openusm::remaster::Hud view;
    float hero_length = 1;
    bool retail_subtitle = false;
    std::wstring text(std::string_view) const { return {}; }
    void remember(const std::wstring&) {}
    void health(float, bool) {}
    void third(float) {}
    void hint(std::string_view, bool) {}
    void tutorial(std::string_view, std::string_view) {}
    void dialog(std::string_view, std::string_view, std::string_view, std::string_view, bool, bool) {}
    void chase(float, bool, std::size_t) {}
    void race(float, float, std::string_view, std::string_view) {}
};

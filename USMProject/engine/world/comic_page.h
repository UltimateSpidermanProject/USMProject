// N05: the comic page of a cut. Each panel is a list of components drawn in
// its own order (0x738B50, order table 0x736540): camera pictures, stills and
// words (Texture, 0x73C660), flat colours (0x73D9F0), the border (0x73C370) and
// a window that crops what follows (Scissor, 0x739750). This lays one frame
// of the page out in pixels, back to front (0x733A60).
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "format/pcanim_preview.h"
#include "render/frame.h"

namespace openusm::world::comic_page {

using Box = std::array<float, 4>;  // left, top, right, bottom in pixels

// The page seen by PageCamera. Its axes are the page's X and Y, up is +Y
// (0x7392AF with the basis diag(1, 1, -1) at 0x96FE48).
struct View {
    float width = 0, height = 0;    // the window
    float eye_x = 0, eye_y = 0, eye_z = 0;
    float tangent = 0, aspect = 0;  // half the horizontal angle
    float near_plane = 0, far_plane = 0;
    bool orthographic = false;
    float page_height = 0;          // pixels the authored page takes
    // A rolled page. 0x743C40 turns the camera by B * (0,0,-r,-r), r = sqrt(1/2)
    // (B = w,-x,-y,z of the track; product 0x742980, matrix 0x588550): only a
    // turn about the page's normal is left.
    float cosine = 1, sine = 0;
    [[nodiscard]] bool valid() const noexcept { return page_height > 0; }
};
[[nodiscard]] View page_view(const format::PcanimPageSample& page, float width, float height) noexcept;

enum class Ink : std::uint8_t { None, Edge, Corner };  // us_i_gutter, us_i_gutter_corn

// What one camera of the page draws (0x738930): bits 0..4 the cast lists of
// the segment, then the world and the sky.
inline constexpr std::uint32_t kShowCast = 0x1f, kShowWorld = 0x20, kShowSky = 0x40;
inline constexpr std::uint32_t kShowAll = kShowCast | kShowWorld | kShowSky;
[[nodiscard]] constexpr std::uint32_t shows(std::uint32_t view_flags) noexcept {  // 0x735B8A..0x735C0B
    return (view_flags >> 4 & kShowCast) | (view_flags & 8u ? kShowWorld : 0u) | (view_flags & 4u ? kShowSky : 0u);
}
// The colour under it is wiped only for a whole view (0x741B3F); the others
// are laid over what the page already has.
[[nodiscard]] constexpr bool wipes(std::uint32_t shown) noexcept {
    return (shown & (kShowWorld | kShowSky)) == (kShowWorld | kShowSky);
}
// 0x740A09: list 0 is the hero, lists 1..4 the segment's names (+0x48), and an
// empty list 1 takes every other actor of the cut. The first list wins
// (0x530980). Returns the list plus one, 0 for what is in none.
[[nodiscard]] std::uint8_t cast_list(std::uint32_t name, bool in_cut,
                                     const std::vector<std::vector<std::string>>& groups) noexcept;
// 0x5309B4: a listed actor needs its bit; anything else needs the world's.
[[nodiscard]] constexpr bool drawn(std::uint32_t shown, std::uint8_t list) noexcept {
    return (shown & (list ? 1u << (list - 1u) : kShowWorld)) != 0;
}

// An actor in no list keeps index 0 of its field (+0x110 bits 9..11, only
// written for the listed ones at 0x5309E9), so it takes the look of list 0.
[[nodiscard]] constexpr std::size_t look_of(std::uint8_t list) noexcept { return list ? list - 1u : 0u; }

struct Quad {
    std::array<std::array<float, 4>, 4> points{};  // x, y, u, v as a strip
    std::string texture;                           // empty: a flat colour
    std::uint32_t argb = 0xffffffff;
    Ink ink = Ink::None;
    Box clip{};
    // Slot 9 (0x73DA60): `texture` is the colour map of what lies under the quad.
    bool grade = false;
};
// One camera picture: `box` is where its lens spans, `clip` what is seen.
struct Picture {
    std::uint32_t camera = 0;  // name hash
    Box box{}, clip{};
    float height_over_width = 0.75f;
    // Not 0: a frozen picture. The camera is drawn once and that picture stays
    // until the flag goes (view flag bit 1 at 0x735B8A; saved at 0x73CBAA, drawn
    // at 0x73D890, released at 0x735C54).
    std::uint64_t hold = 0;
    std::uint32_t shows = kShowAll;
    // Slots 10 and 11, by cast list (0x733750); `width` in units of the ink line.
    std::array<render::CastLook, 5> looks{};
};
struct Step {
    bool picture = false;
    Quad quad;
    Picture view;
};
struct Page {
    std::vector<Step> steps;
    std::size_t panels = 0;  // visible panels, positive control of a capture
};

// NATIVE: time in the authored 30 Hz clock, including subframes.
[[nodiscard]] float animation_frame(double elapsed) noexcept;
[[nodiscard]] format::PcanimPageSample sample_page(const std::vector<format::PcanimPageSample>& pages,
                                                   std::size_t frame, float fraction) noexcept;

// Integer samples retain the source poses. A fraction in [0,1) animates
// the current panel towards the next sample within its own packet.
[[nodiscard]] Page compose(const View& view, const std::vector<format::PcanimPanel>& panels, std::size_t frame,
                           float fraction = 0.0f);

}  // namespace openusm::world::comic_page

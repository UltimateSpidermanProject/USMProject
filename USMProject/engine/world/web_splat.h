#pragma once
// The web marks a fired web leaves on its surface, ported from the PC
// executable (USM.exe, image base 0x400000). VERIFIED:
//   swing_inode::do_web_splat 0x46B180(position, normal), called when the web
//   zip's web fires (0x478B5D, not for has_tentacle_zip heroes 0x478AAD, and
//   only for hero types 1 and 3, 0x478B1D) and by the swing's fire_new_web
//   (0x478A61). It spawns one of two cached effects of the world:
//     world+0x1B0  "spdywebsplatter" (0x54ABE0): a splat on a flat surface
//     world+0x1F0  "websplat_crnr"   (0x54AC80): the splat around an edge
//   both with lifetime 15.0 (+0x10), 0.5 (+0x18), 5 entities (+0x38), and
//   0.33 (+0x14), whose only reader throws the random number away (0x4EFCEB).
//   Both entities are PCMESH quads of the hero's own pack.

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>

#include "world/world_types.h"

namespace openusm::world::web_splat {

inline constexpr const char* kFlat = "spdywebsplatter";  // 0x88A4B4
inline constexpr const char* kCorner = "websplat_crnr";  // 0x88A4C4
inline constexpr float kLifetime = 15.0f;                // 0x54AC45 / 0x54ACE5
inline constexpr float kFadeShare = 0.5f;                // 0x54AC4F
inline constexpr std::size_t kSlots = 5;                 // 0x54AC63

struct Contact {
    Point point{}, normal{};
};
using Ray = std::function<std::optional<Contact>(const Point& start, const Point& end)>;

struct Placement {
    bool corner = false;
    Point position{};  // 0.1 (0x87E63C) off the surface, 0x44C3B0 / 0x44C430
    Point facing{};    // the entity's z row (set_facing 0x5BDFE0)
};
// 0x46B180. `radius` is world+0x1DC, the flat splat's entity radius.
[[nodiscard]] std::optional<Placement> place(const Ray& ray, const Point& position, const Point& normal, float radius);

// set_facing 0x5BDFE0: rows x, y, z of an entity whose z row is `facing`.
[[nodiscard]] std::array<Point, 3> facing_rows(const Point& facing) noexcept;

// cached_special_effect: spawn 0x4EFC00 takes the next entity of the ring;
// frame_advance 0x4D4FB0 counts its life down and fades its alpha.
struct Mark {
    float remaining = -1;  // <= 0: hidden
    Placement placement{};
    // 0x4D5065..0x4D508E: opaque until remaining < lifetime * 0.5, then
    // linear to 0.
    [[nodiscard]] std::uint8_t alpha() const noexcept;
};
class Cache {
public:
    void spawn(const Placement& placement) noexcept;
    void frame_advance(float dt) noexcept;
    [[nodiscard]] const std::array<Mark, kSlots>& marks() const noexcept { return marks_; }
    [[nodiscard]] std::size_t live() const noexcept;

private:
    std::array<Mark, kSlots> marks_{};
    std::size_t next_ = 0;
};

}  // namespace openusm::world::web_splat

#pragma once

// The hero's combat target, ported from the targeting inode of USM.exe (image
// base 0x400000): the hero classes 0x161 (vtable 0x87C4B0) and 0x164 (Venom,
// vtable 0x87C550). VERIFIED: read from the disassembly; the heroes' packs
// carry no parameter of their own, so the constructor's values apply.
//
// check_for_new_move (0x467140) asks for the target at every check, through
// vt+0x38 = 0x6896B0: the aim comes from the stick, a held web button also
// lets the enemies without hit points in, and 0x698590 keeps the best scored
// one when its rank is 3 or better. Punches, kicks and web moves all use it.

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

namespace openusm::world::targeting {

using Vec3 = std::array<float, 3>;  // x, y (up), z

struct Params {
    float vision_range = 20.0f;        // +0x60, vt+0x84 caps it at 75
    float vision_angle = 45.0f;        // +0x64, degrees
    float viable_radius = 8.0f;        // +0x68
    float aware_radius = 20.0f;        // +0x6C
    float ellipse_length = 7.0f;       // +0x70
    float ellipse_width = 4.0f;        // +0x74
    float close_vision_angle = 60.0f;  // +0x78, degrees
    float close_vision_range = 3.0f;   // +0x7C
    float touch_range = 1.0f;          // +0x80
};

inline constexpr int kNoRank = 7;           // 0x69803A
inline constexpr int kMaxAcceptedRank = 3;  // +0x20

struct Candidate {
    std::uint32_t id = 0;
    Vec3 position{};
    bool dead = false;     // hit points <= 0
    bool subdued = false;  // 0x4C8B90: tied for good (subdual > 1e-4, hp < 1e-4)
};

struct Pick {
    std::uint32_t id = 0;
    int rank = kNoRank;
    float distance = 0;
};

// 0x6896B0: the aim. On foot or on a wall (loco modes 1 and 2) it is the
// stick, or the actor's forward with the stick at rest; in any other mode it
// tilts 45 degrees away from the actor's up.
[[nodiscard]] Vec3 quick_aim(bool on_surface, const Vec3& stick, const Vec3& forward, const Vec3& up) noexcept;

// 0x693560: may this one be a target at all?
[[nodiscard]] bool valid_target(const Candidate& candidate, bool include_dead) noexcept;

// 0x697EF0 up to the sight test: rank 0..4 or kNoRank, and the distance it is
// compared with.
[[nodiscard]] Pick score_target(const Params& params, const Vec3& actor, const Vec3& aim,
                                const Candidate& candidate) noexcept;

// Is there a clear line from the actor to the candidate?
using SightTest = std::function<bool(const Candidate&)>;

// 0x698590. Empty when nobody ranks `max_rank` or better.
[[nodiscard]] std::optional<Pick> find_target(const Params& params, const Vec3& actor, const Vec3& aim,
                                              const std::vector<Candidate>& candidates, bool include_dead,
                                              const SightTest& clear, int max_rank = kMaxAcceptedRank);

}  // namespace openusm::world::targeting

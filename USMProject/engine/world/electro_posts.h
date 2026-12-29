#pragma once
// Electro's way to a point in V08 (graph electro_goto_point, inode
// electro_light_pole): straight through the air or, without the suit, into one
// lamp post and out of another. Addresses are USM.exe's, image base 0x400000.
#include <array>
#include <cstddef>
#include <optional>
#include <vector>

#include "world/combo_system.h"

namespace openusm::world::ai {

// The 24 posts his inode looks up by name (0x72ABF0: KG_INT_A_STREETLAMPA_N..).
inline constexpr std::array<const char*, 24> kElectroPosts{
    "KG_INT_A_STREETLAMPA_N02", "KG_INT_A_STREETLAMPA_N03", "KG_INT_A_STREETLAMPA_N04", "KG_INT_A_STREETLAMPA_N06",
    "KG_INT_A_STREETLAMPA_N08", "KG_INT_A_STREETLAMPA_N10", "KG_INT_A_STREETLAMPA_N12", "KG_INT_A_STREETLAMPA_N13",
    "KG_INT_A_STREETLAMPA_N14", "KG_INT_A_STREETLAMPA_N16", "KG_INT_A_STREETLAMPA_N17", "KG_INT_A_STREETLAMPA_N19",
    "KG_INT_A_STREETLAMPA_N20", "KG_INT_A_STREETLAMPA_N22", "KG_INT_A_STREETLAMPA_N24", "KG_INT_A_STREETLAMPA_N25",
    "KG_INT_A_STREETLAMPA_N27", "KG_INT_A_STREETLAMPA_N28", "KG_INT_A_STREETLAMPA_N29", "KG_INT_A_STREETLAMPA_N30",
    "KG_INT_A_STREETLAMPA_N32", "KG_INT_A_STREETLAMPA_N33", "KG_INT_A_STREETLAMPA_N34", "KG_INT_A_STREETLAMPA_N35"};
// The point of a post he takes, in its own axes (0x6E6790).
inline constexpr std::array<float, 3> kElectroPostPoint{0.0f, -2.0f, 4.0f};

struct ElectroPost {
    std::array<float, 3> at{};  // where his feet go
    bool clear = false;         // +0x10: within 75 m of his target and seen from there (0x7212B0)
};

// The signs he feeds on without the suit (inode electro_power_drainage, the
// eight KG_INT_A_POWERSOURCE of 0x8A820C).
inline constexpr std::array<const char*, 8> kElectroSigns{
    "KG_INT_A_POWERSOURCE01", "KG_INT_A_POWERSOURCE02", "KG_INT_A_POWERSOURCE03", "KG_INT_A_POWERSOURCE04",
    "KG_INT_A_POWERSOURCE06", "KG_INT_A_POWERSOURCE07", "KG_INT_A_POWERSOURCE08", "KG_INT_A_POWERSOURCE09"};
inline constexpr float kElectroSignGap = 3.0f;  // in front of it (0x6E6910)

struct ElectroSign {
    std::array<float, 3> at{};      // where he drinks from it, his feet
    std::array<float, 3> facing{};  // of the sign
    bool lit = true;
};

struct ElectroPosts {
    using Vec3 = std::array<float, 3>;
    enum class Leg { kNone = 0, kStraight = 1, kToPost = 2, kFromPost = 3 };  // electro inode +0x64
    // ---- 0x6E7F90: the errand ----
    Vec3 goal{};                                               // +0x68
    float arrival = 1.0f;                                      // +0x74
    float x0 = 0.0f, v0 = 2.0f, x1 = 30.0f, v1 = 30.0f;        // +0x78..+0x84
    Leg leg = Leg::kNone;
    // NATIVE: something solid can stand between him and the front of a sign; a
    // straight leg that brings him no nearer for 1.5 s counts as flown.
    float leg_best = 1e9f, leg_held = 0.0f;
    [[nodiscard]] bool leg_blocked(float gap, float dt) noexcept;
    int in_post = -1, out_post = -1;                           // electro_light_pole +0x30, +0x34
    int phase = 0;                                             // +0x2C, 2 to 5 inside state 0x7E

    void to_ally(const Vec3& ally) noexcept;    // 0x722C20
    void to_target(const Vec3& target) noexcept;  // 0x722CE0
    void to_sign(const Vec3& front) noexcept;     // 0x722EE7
    // ---- state 0x71 ----
    void leg_start(const std::vector<ElectroPost>& posts, const Vec3& self, bool suited) noexcept;  // 0x72B230
    void leg_end() noexcept { leg = leg == Leg::kToPost ? Leg::kFromPost : Leg::kNone; }              // 0x6E7850
    [[nodiscard]] Vec3 leg_goal(const std::vector<ElectroPost>& posts) const noexcept;
    [[nodiscard]] float leg_speed(float gap) const noexcept;                                          // 0x709B10
    // 0x722140: the post to come out of when posts are the shorter way, or -1.
    [[nodiscard]] static int way_by_posts(const std::vector<ElectroPost>& posts, const Vec3& self, const Vec3& goal) noexcept;
    [[nodiscard]] static int nearest(const std::vector<ElectroPost>& posts, const Vec3& to, int except = -1) noexcept;  // 0x7216E0
    // 0x7099E0: does he take the posts to the target, `gap_min` to `gap_max` away?
    [[nodiscard]] static bool worth_it(const std::vector<ElectroPost>& posts, const Vec3& self, const Vec3& target, float gap_min,
                                       float gap_max) noexcept;
    // 0x721500: where he comes out of when nobody chose it.
    [[nodiscard]] static int pick_exit(const std::vector<ElectroPost>& posts, const Vec3& self, const Vec3& target, int except,
                                       float desired, combo::RetailRand& rand) noexcept;
};

}  // namespace openusm::world::ai

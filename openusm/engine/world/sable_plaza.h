// Silver Sable at the start of V09: the graph silver_sable_v09, whose idle
// 0xEF keeps her on seventeen boxes of the place where the chapter begins.
//
// VERIFIED: the boxes and their links are built by 0x70E5F0, the way from one
// to another by 0x6F0030 (next hop, read by 0x6F03E0).
// While the hero holds or throws something (`ai_thrown_entity`, 0x7249EE) she
// does not stay to shoot: she kicks off and leaves (0x726720, 0x726007).
#pragma once

#include <array>
#include <optional>

#include "world/boss_graph.h"

namespace openusm::world::ai {

struct PlazaBox {
    float min_x, min_z, max_x, max_z;
    bool single;  // one place to stand, its middle; else one each 10 m along its longer side (0x7303A0)
    [[nodiscard]] bool holds(float x, float z) const noexcept { return x >= min_x && x <= max_x && z >= min_z && z <= max_z; }
    [[nodiscard]] int places() const noexcept;
    [[nodiscard]] std::array<float, 3> place(int i) const noexcept;
};
[[nodiscard]] const std::array<PlazaBox, 17>& plaza_boxes() noexcept;
[[nodiscard]] bool plaza_linked(int a, int b) noexcept;
// The box to go through next on the way from one box to another.
[[nodiscard]] int plaza_next(int from, int to) noexcept;

struct SablePlaza {
    using Vec3 = BossSenses::Vec3;
    float close = 5.0f, flee = 10.0f, medium = 20.0f, ideal = 35.0f;  // range_*_extent, 0x70F550..0x70F8E0
    float shoot_wait = 0.0f;                                          // inode +0x30
    float stunned = 0.0f;                                             // 0x96DABC
    float unseen = 0.0f;                                              // idle +0x54
    bool alarmed = false;                                             // inode +0x61: something may come flying at her
    float alarm_wait = 0.0f;                                          // +0x64: looked at again below 0, 2 s after she saw it
    float footing = 1.0f;                                             // combat_inode +0x33C, back in 10 s (0x711E10)
    int own_box = 0, hero_box = 0;                                    // 0x96DAC0 (the last one that held her), 0x96DAB8 (-1: none)
    Vec3 hero_seen{};                                                 // 0x96DDA0, the last place of his inside a box
    Vec3 destination{};                                               // inode +0x4C
    bool leaving = false;                                             // inode +0x1C bit 3
    bool here = false;  // NATIVE: near those boxes; a fight anywhere else has none

    // `thrown`: BeetleInode::thrown_kind, 1 in the hero's hands and 2 in the air.
    void tick(const BossSenses& in, int thrown = 0) noexcept;
    void idle_enter(combo::RetailRand& rand) noexcept;                                                 // 0x713890
    [[nodiscard]] std::optional<int> idle_check(const BossSenses& in, int blows, combo::RetailRand& rand) noexcept;  // 0x726600
    void leave_enter() noexcept { leaving = true; }                                                    // 0x7130AF
    [[nodiscard]] std::optional<int> leave_check(const BossSenses& in, float too_close, float too_far, combo::RetailRand& rand) noexcept;  // 0x725FB0
    [[nodiscard]] std::optional<int> chase_check(const BossSenses& in) noexcept;                       // 0x726290
    void strafe(const BossSenses& in, float least, float most, combo::RetailRand& rand) noexcept;      // 0x7130D0
    // 0x6F0CE0, 0x6F0E40: a blow that takes her off her feet.
    [[nodiscard]] bool falls(std::uint32_t category) noexcept;

private:
    [[nodiscard]] bool outside(const Vec3& at) const noexcept;               // 0x726674: in no box, or in one of the four ways out
    [[nodiscard]] Vec3 back_inside(const Vec3& from) const noexcept;         // 0x70EF80
    [[nodiscard]] static bool out_of_reach(const BossSenses& in) noexcept;   // 0x6F0420
    [[nodiscard]] int shoot_or_flee() const noexcept { return shoot_wait > 0.0f && !alarmed ? code::kRanged1 : code::kFleeNear; }  // 0x713940
};

}  // namespace openusm::world::ai

// S13: Venom on the roof between the hero and Trask's helicopter (the inode
// "venom" 0x71B760 with the AI parameter venom_s13, ticked by 0x71BB10).
//
// VERIFIED, the graph venom_s13 of PK_S13_FINAL_BATTLE and its states:
//  * combat_idle 0x1C1 (check 0x71D720) asks first whether he leaves for the
//    helicopter (0x71C100), then for a prop (0x6FB380), then for a leap
//    (0x6FB4E0), and only then attacks.
//  * jump_to_copter 0x1BA (0x728FD0) leaps to one fixed point of the roof;
//    combat_helicopter 0x1B5 makes the helicopter his target, walks to its
//    side and claws at it until he has been hurt (0x71C200).
//  * platform_combat 0x1C4 is the fight on the platform beside it, and
//    move_to_safety 0x1C3 the way back to the roof.
//  * the three phases are his hit points: over 66 %, over 33 %, the rest.
#pragma once

#include <array>
#include <functional>
#include <optional>

#include "world/boss_jump.h"

namespace openusm::world::ai {

// What only this fight reads. `hero` stays the hero while the helicopter is
// his target.
struct RoofSenses {
    using Vec3 = std::array<float, 3>;
    Vec3 copter{}, copter_side{1, 0, 0}, copter_front{0, 0, 1};  // its axes x and z
    Vec3 hero{};
    float root = 0.0f;  // his own origin over his feet: retail's places are origins, `self` here is his feet
    float health = 0.0f, hero_health = 0.0f;  // hit points, not ratios
    bool hero_in_arena = true;                // arena_trigger, S13_BOX_01
    bool hero_on_platform = false;            // platform_trigger, S13_PLATFORM
    bool self_on_platform = false;
    bool hero_reachable = true;               // COMBAT_TARGET vtable+0x6C
    std::function<bool(const Vec3&)> open;    // 0x6FBAC0: a point of the arena or the platform
};

class VenomRoof {
public:
    using Vec3 = RoofSenses::Vec3;
    static constexpr Vec3 kReturn{-134.0f, 182.3f, 1342.8f};  // 0x71BACE
    [[nodiscard]] static Vec3 return_place(const RoofSenses& in) noexcept { return {kReturn[0], kReturn[1] - in.root, kReturn[2]}; }
    // The AI parameters: damage_dealt_counter, damage_received_counter,
    // engage_timer, attack_trask_timeout, prop_throw_timeout (0x71B760).
    float dealt = 10.0f, received = 10.0f, engage_delay = 0.0f, copter_delay = 15.0f, prop_delay = 15.0f;

    void reset() noexcept;
    void tick(const RoofSenses& in, const Vec3& self, float dt) noexcept;  // 0x71BB2D, 0x71BEEF
    // combat_idle
    void idle_enter(const RoofSenses& in) noexcept;                        // 0x71C400
    [[nodiscard]] bool wants_copter(const RoofSenses& in, const Vec3& self, int phase) const noexcept;  // 0x71C100
    [[nodiscard]] bool wants_prop(const RoofSenses& in, const Vec3& self, int phase) noexcept;          // 0x6FB380
    [[nodiscard]] bool wants_leap(const RoofSenses& in, const Vec3& self, float next_height, int phase,
                                  int attacks) const noexcept;             // 0x6FB4E0
    void leave_for_copter(const RoofSenses& in) noexcept;                  // 0x71D780
    void grab(const RoofSenses& in) noexcept { grab_mark_ = in.hero_health; }  // 0x71C3B0
    void leap() noexcept { urged_ = false; }                               // 0x71D7C9
    // combat_helicopter
    [[nodiscard]] static Vec3 copter_place(const RoofSenses& in, const Vec3& self) noexcept;  // 0x6FB8B0
    [[nodiscard]] bool driven_off(const RoofSenses& in, int phase) const noexcept;            // 0x71C200
    void copter_exit() noexcept { copter_time_ = copter_delay; }           // 0x6FCBA0
    // platform_combat: a transition code, or the chain to use.
    enum class Platform { kStay, kBack, kCopter, kIdle, kAttack };
    void platform_enter() noexcept { patience_ = 2.0f; }                   // 0x71D990
    [[nodiscard]] bool platform_walks(const RoofSenses& in, const Vec3& self, float dt) noexcept;  // 0x6FD180
    [[nodiscard]] Platform platform_check(const RoofSenses& in, const Vec3& self, int phase, bool ready) noexcept;  // 0x71DB10
    [[nodiscard]] const char* platform_chain(int phase) noexcept;          // 0x96F5C8, 0x96F5CC
    // move_to_safety
    void safety_exit(const RoofSenses& in) noexcept;                       // 0x71DE60
    [[nodiscard]] std::optional<Vec3> leap_point(const RoofSenses& in, const Vec3& self, float ground) const;  // 0x7292E0

private:
    float engage_time_ = 0.0f, copter_time_ = 0.0f, prop_time_ = 0.0f;  // +0x58, +0x38, +0x3C
    float health_mark_ = 0.0f, hero_mark_ = 0.0f, grab_mark_ = 0.0f;    // +0x50, +0x5C, +0x6C
    float patience_ = 0.0f;                                             // platform_combat +0x30
    bool urged_ = false;                                                // +0x22: a grab has hurt the hero
    int pair_ = 0, pair_last_ = 0;                                      // 0x96F5C8, 0x96F5CC
};

[[nodiscard]] JumpPlan venom_copter_jump(const JumpPoint& self, const JumpPoint& to) noexcept;     // 0x728FD0, to the return place
[[nodiscard]] JumpPlan venom_roof_jump(const JumpPoint& self, const JumpPoint& landing) noexcept;  // 0x7292E0

}  // namespace openusm::world::ai

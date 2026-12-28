#pragma once

// The jump every boss leaps with: ai_std_jump_inode and its state (activate
// 0x6B1C90, frame 0x6B1FE0, check 0x6A9010, exit 0x6A8EC0). The state plays an
// ALS category whose clips and internal parameters (vertical velocity 119,
// altitude 121, time to the ground 122) carry it from the wind-up to the
// landing; each boss only computes his own arc (state vfunc +0x40).
//
// VERIFIED by reading unless a line says otherwise.

#include <array>
#include <cstdint>
#include <optional>

namespace openusm::world::ai {

using JumpPoint = std::array<float, 3>;

inline constexpr float kJumpGravity = 9.8f;     // 0x921E3C
inline constexpr float kJumpTimeLimit = 5.0f;   // inode +0x4C: past it the state fails
inline constexpr float kJumpSenseTime = 0.8f;   // 0x6EAE41: a goblin leap warns this long
// The state types this module carries.
[[nodiscard]] constexpr bool is_jump_state(std::uint32_t type) noexcept {
    return type == 0x49 || type == 0x4A || type == 0x1B9 || type == 0x1C6 || type == 0x1D0 || type == 0x1D1 || type == 0x1D3 ||
           type == 0x1D4 || type == 0x1D9 || type == 0x81 || type == 0x84 || type == 0x8B || type == 0x8D ||
           type == 0xE1 || type == 0xE2 || type == 0xE5 || type == 0xEC || type == 0x1BA || type == 0x1C2;
}

inline constexpr float kSenseRefresh = 0.1f;    // 0x697314: seconds the hero's sense gets each frame

// 0x48C560: linear between two points, clamped.
[[nodiscard]] float jump_ramp(float x0, float y0, float x1, float y1, float x) noexcept;

struct JumpArc {
    JumpPoint velocity{};   // inode +0x20
    float gravity = 1.0f;   // physical_interface +0xD0, multiplies 9.8
    float time = 0.0f;      // until he is over the landing point
};
// Goblin 0x70CCE0, Venom 0x728D60: a hop of `height` that takes `time` on
// level ground. The gravity follows from both.
[[nodiscard]] JumpArc arc_by_time(const JumpPoint& from, const JumpPoint& to, float height, float time) noexcept;
// 0x4BDCB0: over a point at the height `apex` with a given gravity.
[[nodiscard]] JumpArc arc_by_apex(const JumpPoint& from, const JumpPoint& to, float apex, float gravity) noexcept;
// Carnage 0x706460: a rise of `height` (0x4BDB60), then the later moment he
// is at the landing's height (0x4CA060).
[[nodiscard]] JumpArc arc_by_height(const JumpPoint& from, const JumpPoint& to, float height, float gravity) noexcept;
// Internal parameter 122 (0x49D049, 0x4BDC20): seconds until the ground, 0 on
// it, -1 when he never gets there.
[[nodiscard]] float time_to_ground(float altitude, float vertical_speed, float gravity) noexcept;

// Inode +0x3C..+0x48, set by vfunc +0x38 (0x68C540).
struct JumpHit {
    bool attack = false;      // also ALS parameter 52: picks the attack landing
    float radius = 1.0f, damage = 10.0f;
    std::uint32_t reaction = 0;
};
struct JumpPlan {
    JumpArc arc;
    JumpPoint landing{};      // inode +0x30; he faces it until he has landed
    JumpHit hit;
};

// Carnage's Attack_Jump 0x49 and jump_to_dest 0x4A.
[[nodiscard]] JumpPlan carnage_jump(const JumpPoint& self, const JumpPoint& aim) noexcept;
// Venom's jump_attack 0x1B9 (S01, S08, S11): he comes down on the ground under
// the target (0x6FBE90; `target` is that ground).
[[nodiscard]] JumpPlan venom_jump(const JumpPoint& self, const JumpPoint& target) noexcept;
// Venom's vertical_jump and air_attack_jump 0x1C6.
[[nodiscard]] JumpPlan venom_high_jump(const JumpPoint& self, const JumpPoint& target) noexcept;

// Wolverine's jumps, setup 0x71A2C0 with the state's own parameters.
struct WolverineJumpParams {
    float height_min = 3.0f, height_max = 3.0f, range_min = -1.0f, range_max = -1.0f, gravity = 8.0f;
};
[[nodiscard]] JumpPlan wolverine_jump(const JumpPoint& self, const JumpPoint& dest, const WolverineJumpParams& p) noexcept;
// 0x71A660: dodge_jump 0x1D1 comes down `offset` metres before the target, at
// least `start_min` metres from where he stood.
[[nodiscard]] JumpPoint dodge_jump_point(const JumpPoint& self, const JumpPoint& target, float offset, float start_min) noexcept;
// 0x6F9920: the flips 0x1D0 / 0x1D3 come down `offset` metres past the target,
// along the way he looked when he started.
[[nodiscard]] JumpPoint flip_over_point(const JumpPoint& self, const JumpPoint& target, const JumpPoint& forward, float offset) noexcept;

// Goblin's jump_attack 0x84 / 0x8B / 0x8D.
[[nodiscard]] JumpPlan goblin_jump(const JumpPoint& self, const JumpPoint& target, const JumpPoint& target_velocity) noexcept;
// Fire_jump_attack 0x81: height and time by the distance, from the state's own
// parameters (0x70D140, 0x70D1E0).
struct GoblinFireJump {
    float near_distance = 5.0f, far_distance = 15.0f, height_near = 6.5f, height_far = 7.5f, time_near = 0.5f, time_far = 0.75f;
    bool super = false;
};
[[nodiscard]] JumpPlan goblin_fire_jump(const JumpPoint& self, const JumpPoint& target, const JumpPoint& target_velocity,
                                        const GoblinFireJump& p) noexcept;
// 0x8D: from the farther of two spots of S07's hall (0x6EB1B0).
[[nodiscard]] JumpPlan goblin_hall_jump(const JumpPoint& self) noexcept;
// 0x8B: the hero is out of sight. Straight at him when the way to the point 8 m
// over him is `clear`, else to the nearest of three spots of S07's street
// (0x723350; the ones he can be seen from count first, here all do: INFERENCE).
[[nodiscard]] JumpPlan goblin_street_jump(const JumpPoint& self, const JumpPoint& target, bool clear) noexcept;
// Silver Sable. The kick 0xE5 flies at a set speed at where the hero will be
// when it arrives (0x725970), never over her own height.
[[nodiscard]] JumpPoint sable_kick_aim(const JumpPoint& self, float floor, const JumpPoint& target, const JumpPoint& velocity,
                                       float speed) noexcept;
[[nodiscard]] JumpPlan sable_kick(const JumpPoint& self, const JumpPoint& target, const JumpPoint& velocity, float speed,
                                  float gravity) noexcept;
// 0x70CFC0: the point he aims at, `lead` seconds ahead at most.
[[nodiscard]] JumpPoint goblin_aim(const JumpPoint& target, const JumpPoint& target_velocity, float lead) noexcept;

// The state's phases (+0x30) and the one contact hit (0x6A9160).
class JumpRun {
public:
    enum class Phase { kNone, kWindUp, kFlight, kLanded };

    void start(const JumpPlan& plan) noexcept;
    void stop() noexcept { phase_ = Phase::kNone; }
    [[nodiscard]] bool active() const noexcept { return phase_ != Phase::kNone; }
    [[nodiscard]] Phase phase() const noexcept { return phase_; }
    [[nodiscard]] float phase_time() const noexcept { return phase_time_; }  // +0x34
    [[nodiscard]] const JumpPlan& plan() const noexcept { return plan_; }
    [[nodiscard]] JumpPlan& plan() noexcept { return plan_; }

    void tick(float dt) noexcept { phase_time_ += dt; }
    // 0x6A94B0, the clip's ANIM_ACTION. `flying_state`: the machine is in
    // jump_fly_up_state or jump_fly_down_state, whose signals do not count.
    // Returns the arc when he leaves the ground.
    [[nodiscard]] std::optional<JumpArc> action(bool flying_state) noexcept;
    void attack_window(bool open) noexcept { window_ = open; }
    // Once per jump, inside the window.
    [[nodiscard]] std::optional<JumpHit> contact(float distance) noexcept;

private:
    JumpPlan plan_;
    Phase phase_ = Phase::kNone;
    float phase_time_ = 0.0f;
    bool window_ = false, hit_ = false;
};

}  // namespace openusm::world::ai

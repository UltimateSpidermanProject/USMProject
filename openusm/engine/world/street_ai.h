#pragma once
// What the people of a city event think with besides the fight itself: whom
// they choose to fight (combat target inodes, vtables 0x87C410 / 0x87C4B0 /
// 0x87C550), when they lose heart (std_fear_inode), where they run to (states
// 0x17C, 0x179, 0x17A, 0x148) and how one follows another (state 0x11B,
// ai_follow_inode). Pure logic: the caller moves the bodies and owns the world.
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include "world/combo_system.h"

namespace openusm::world::ai {

using StreetVec = std::array<float, 3>;
// True when nothing solid lies between two points (0x52EE20 finds no contact).
using ClearLine = std::function<bool(const StreetVec& from, const StreetVec& to)>;

// ---- the choice of a target -------------------------------------------------

// 0x693340, with its defaults (0x937CF8..0x937D18). Angles in degrees: the
// cosine is compared, so 45 sees 45 to each side.
struct Sight {
    float vision_angle = 45.0f, vision_range = 20.0f;
    float close_angle = 60.0f, close_range = 3.0f;
    float touch_range = 1.0f;     // sees him whatever the side
    float viable_radius = 8.0f;   // knows of him, sight or not
    float aware_radius = 20.0f;   // the same through walls
    float ellipse_length = 7.0f, ellipse_width = 4.0f;
    float selection_time = -1.0f;  // target_selection_time: choose again; < 0 never
    bool perfect = false;          // perfect_perception: just the nearest
};
struct SightTarget {
    std::uint32_t id = 0;
    StreetVec position{};
};
struct SightPick {
    std::uint32_t id = 0;
    int rank = 7;  // 0 right ahead, 1 close, 2 in view, 3 touching, 4 near by, 5 behind a wall
    float distance = 0.0f;
};
// 0x6984F0 with 0x697EF0 over the live hostile ones the caller lists: the lowest
// rank, then the nearest. `worst` is the inode's +0x20 (3 for the common one).
[[nodiscard]] std::optional<SightPick> pick_target(const Sight& sight, const StreetVec& self, const StreetVec& forward,
                                                   const std::vector<SightTarget>& targets, const ClearLine& clear, int worst = 3);
// 0x6894E0: the next choice, 0.9..1.1 of selection_time away.
[[nodiscard]] float next_selection(const Sight& sight, combo::RetailRand& rand) noexcept;

// ---- fear -------------------------------------------------------------------

enum class FearEvent : std::uint8_t {  // the order of 0x691010's table
    SelfDamage, Surprise, FriendDamage, FriendCower, FriendFlee, FriendSubdued,
    CommanderDamage, CommanderCower, CommanderFlee, CommanderSubdued, Separator, MoraleBoost,
};
// 0x691010, 0x48BF30: a value about the event's middle, each time drawn anew.
[[nodiscard]] float fear_value(FearEvent event, combo::RetailRand& rand) noexcept;

// std_fear_inode. Parameters and defaults from 0x692FF0.
struct FearInode {
    bool cowering_enabled = true, cowering_forced = false;
    bool fleeing_enabled = true, fleeing_forced = false;
    bool fleeing_entity_forced = false, fleeing_stop_forced = false, fleeing_stop_disabled = false;
    float fear_decrement_speed = 0.3f, internal_fear_mul = 1.0f;
    float bravado_increment_speed = 0.0f, internal_bravado_mul = 1.0f;
    float morale_break_value = -0.75f, morale_break_chance = 0.75f;
    float flee_chance_vs_cower = 0.1f;

    float courage = 0.0f;  // +0x6C, -1 terrified .. 1
    float wait = 0.0f;     // +0x74 to the next look at it
    float calm = 0.0f;     // +0x70 before it comes back to 0
    bool threat = false;   // +0x68 names somebody

    void feel(FearEvent event, float amount, combo::RetailRand& rand) noexcept;    // 0x6B0730
    void step(float seconds, bool fleeing, bool cowering, combo::RetailRand& rand) noexcept;  // 0x6A5110
    // 0x693100: he starts to run. 0x6A87C7: he runs on.
    [[nodiscard]] bool starts_to_flee() const noexcept;
    [[nodiscard]] bool keeps_fleeing() const noexcept;
    // INFERENCE: cowering_forced is read as fleeing_forced is.
    [[nodiscard]] bool starts_to_cower() const noexcept { return cowering_forced && cowering_enabled; }
    // follow_forces_flee, 0x4609B0: whoever follows him makes him run, or lets him.
    void chased(bool on) noexcept;
    // 0x6931D0: an order is spent once it has been obeyed.
    void obeyed() noexcept;
};

// ---- running away -----------------------------------------------------------

struct Contact {
    StreetVec point{}, normal{};
};
using Ray = std::function<std::optional<Contact>(const StreetVec& from, const StreetVec& to)>;

// State 0x17A (0x6B11E0): straight away from the threat to `desired` metres
// from it; a wall sends the way on, mirrored, up to `reflections` times while
// it is shorter than `reflect_within`. nullopt when it leads nowhere
// (`least` metres): he gives up and cowers.
struct FleeWay {
    float desired = 30.0f, least = 4.0f, reflect_within = 9.9f;
    int reflections = 1;
};
// As every flee_layer of the corpus sets them.
inline constexpr FleeWay kFleeLayer{40.0f, 5.0f, 30.0f, 2};
[[nodiscard]] std::optional<StreetVec> flee_point(const FleeWay& way, const StreetVec& self, const StreetVec& threat, const Ray& ray);

// The whole flight (flee_layer), state after state. It is over once he is out
// of the threat's sight, or after cowering where no way led on.
struct FleeInode {
    enum class State : std::uint8_t { Begin, Running, Cower, Done };
    State state = State::Begin;
    StreetVec goal{};
    float time = 0.0f;
    StreetVec held_at{};  // NATIVE: where he last got on, and since when he does not
    float held = 0.0f;
    // One frame: where to run, nullopt to stay. `speed` is the caller's
    // (goto_speed, 4 m/s without one: 0x6B18F8); a goal is reached at 2 m.
    [[nodiscard]] std::optional<StreetVec> step(float seconds, const StreetVec& self, const StreetVec& threat, const Ray& ray);
};

// ---- following --------------------------------------------------------------

// ai_follow_inode with state 0x11B (0x46D070): he goes to the target at
// follow_speed; his own target is told to run at follow_target_speed.
struct FollowInode {
    float speed = 0.0f, target_speed = 0.0f, exit_distance = 0.0f;
    bool forces_flee = false;
};
// 0x46D36B: caught when he is within exit_distance of the point two metres
// behind the target.
[[nodiscard]] bool follow_caught(const FollowInode& follow, const StreetVec& self, const StreetVec& target,
                                 const StreetVec& target_forward) noexcept;

// NATIVE: stands in for the retail goto's path search (0x6AE610), which walks
// the districts' quad paths. The corners of a way from `from` to `to` on a
// one-metre grid, none farther than `reach` from the start; the last one is
// `to`, or the nearest place to it that can be reached. Empty when no step
// brings him nearer. `clear` tells whether he fits between two points.
[[nodiscard]] std::vector<StreetVec> way_round(const StreetVec& from, const StreetVec& to, const ClearLine& clear,
                                               int reach = 12);

}  // namespace openusm::world::ai

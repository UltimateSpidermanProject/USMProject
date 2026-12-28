// ---------------------------------------------------------------------------
// openusm - the fight on top of a moving car (getaways, road rage, chases)
//
// VERIFIED in USM.exe unless tagged:
//   The script adds the interaction "carcombat" (carcombat.interact) to the
//   car with a box trigger and activation button 5. 0x479A24 tries button 5
//   every frame with no key at all, so the hero hooks on as soon as he is
//   inside the box (car frame, -2,1,-3 .. 2,3,3).
//   attach_state (init 0x6B2FF0, frame 0x6B6700): he is parented to the nearest
//   attach node (0x69AB40) and placed on it with no offset (0x695F00).
//     phase 1 (0x6B5E20) lands: the 0x91 record of key 8, raises
//       ATTACH_PRE_INTERACT_PHASE on the car; its slots start over (0x4667E0).
//     phase 2 (0x6B5FF0) waits: the 0x91 record of key 9, looping; reads the
//       controls every frame. Raises ATTACH_INTERACT_PHASE.
//     phase 3 runs the 0x0C record of the chosen key (0x6B66B0, by its +0xC):
//       0 leaves (0x6B36D0): unparented, 12 m/s up along the world's Y;
//       1 changes node to +0x14 (0x6B3580);
//       2 hits (0x6B60D0): on the clip's ATTACK the car loses +0x18 points,
//         on its CMBT_CHAIN the controls are read again;
//       3 dodges (0x6B6260), controls again from CMBT_CHAIN;
//       4 is thrown off by a hit (0x6AC660, Car_Combat_Damage_Physics).
//       Every one but 0 and 4 goes back to phase 2 when its clip is over.
//     A record's +0x10 names a signal of the owner that starts it (0x6B55C0:
//     rhinoattach.interact's key 13 is ANIM_ACTION, thrown off). And once Rhino
//     has come down on his back with him (ATTACK of Back_Body_Slam, +0x34) the
//     two attacks no longer answer.
//     phase 4 raises ATTACH_POST_INTERACT_PHASE and holds the interaction for
//       1 s (0x4BF480).
//   Controls 0x6B54D0, the first that applies: car destroyed 9, hit 10, jump 4,
//     attack 0, second attack 1, grab 3, web 2, stick forward > 0.8 6, back 5,
//     right 8, left 7. A key without a record on the node does nothing.
//   Gunmen (TRAFFIC inode, one slot per node; tick 0x4669F0 on the slot of the
//     node nearest to the hero, HOOD or ROOF, 0x470D80): set_car_combat_info
//     7.197 (0x466830) = node, hit points, seconds between shots, shots,
//     first delay, damage, dodge window, +0x1C (UNKNOWN use, kept doubled).
//     Reset 0x454230: first shot after delay + rand01, from the left when
//     rand01 < 0.45. 2 s before it CAR_COMBAT_LEFT / RIGHT_ATTACK is raised
//     once; inside the window spidey sense 0.1 and the stick away from it
//     (> 0.8 for a shot from the left, < -0.8 from the right) dodges it. A shot
//     that is dodged raises CAR_COMBAT_DODGED; the others take the damage.
//     Off the hood the first half of a magazine also misses when
//     rand01 > 2 / shots. The next one comes after 1.5 +- 0.25 intervals, an
//     empty magazine starts over.
//   Each hit makes the car swerve (0x6BCDA0) and at 0 points it is killed
//     (0x6C4240), see script_traffic.h.
// ---------------------------------------------------------------------------
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string_view>

#include "format/ai_interaction.h"

namespace openusm::world::car_combat {

// The three roaming scripts that push CITY_CAR_COMBAT_PACK and seat actors.
inline constexpr bool chase(std::string_view script) noexcept {
    return script == "pn11_car_chase" || script == "pn06_cop_chase" || script == "sh07_road_rage";
}

// GAME.PCPACK, GAB_DATABASE: these are expressions, not wave names.
inline constexpr bool dialogue(std::string_view script, std::string_view name) noexcept {
    if (script == "sh07_road_rage") return name == "SH07_SPIDEYENT" || name == "SH07_CIVREACT";
    if (script == "pn11_car_chase")
        return name == "PN11_SPIDEYENT" || name == "PN11_THUGSEES" || name == "PN11_THUGMISS" || name == "PN11_DODGE";
    if (script == "pn06_cop_chase")
        return name == "PN06_SPIDEYENT" || name == "PN06_THUGSEES" || name == "PN06_THUGMISS" || name == "PN06_DODGE" ||
               name == "PN06_COPRADIO";
    return false;
}

inline constexpr int kButtonNone = 5;            // set_activation_button value, 0x479A25
inline constexpr float kStick = 0.8f;            // 0x87E72C
inline constexpr float kLeaveSpeed = 12.0f;      // 0x87EA40
inline constexpr float kInteractionRest = 1.0f;  // 0x6B39F7
inline constexpr float kWarning = 2.0f;          // 0x87EB70
inline constexpr float kNodeReach = 4.0f;        // 0x871BDC, the height test of 0x470F1C
inline constexpr float kSpideySense = 0.1f;      // 0x3DCCCCCD at 0x466AE8

using Rand01 = std::function<float()>;

// One gunman: the slot of a car node.
struct Gun {
    int node = 0;
    float hit_points = 0, interval = 0;
    int shots = 0;
    float delay = 0, damage = 0, window = 0, extra = 0;
    // running
    float reload = 0, next = 0, sense = 0;
    int left = 0;
    bool dodged = false, from_left = false, warned = false;

    void set(int at, const std::array<float, 7>& values, const Rand01& rand01);  // 0x466830
    void reset(const Rand01& rand01);                                          // 0x454230

    struct Result {
        bool warned = false, sensing = false, hit = false, missed = false;
    };
    // `stick_x`: right is positive.
    Result step(float seconds, float stick_x, const Rand01& rand01);
};

enum class Phase { Land = 1, Wait = 2, Act = 3, Done = 4 };
enum class Act { Leave = 0, ChangeNode = 1, Attack = 2, Dodge = 3, Thrown = 4 };

struct Input {
    bool jump = false, attack = false, attack_secondary = false, grab = false, web = false;  // just pressed
    float stick_x = 0, stick_y = 0;  // right and forward are positive
    bool clip_over = false, attack_signal = false, chain_signal = false;
    std::uint32_t raised = 0;  // a signal of the owner, by its name's hash
    bool slammed = false;      // the owner fell on him
};

struct Output {
    std::uint32_t clip = 0;  // start this one (0 = keep the current)
    bool loop = false;
    bool physical_hit = false;  // start Car_Combat_Damage_Physics instead of a clip
    float car_damage = 0;
    bool jumped_off = false;    // unparent, kLeaveSpeed upwards
    const char* signal = nullptr;  // raised on the car
};

// One attach to one car.
class Attach {
public:
    // `node`: index into data.attach_nodes. The data must outlive this.
    Attach(const format::AiInteractionData& data, std::uint16_t node);

    [[nodiscard]] Phase phase() const noexcept { return phase_; }
    [[nodiscard]] std::uint16_t node() const noexcept { return node_; }
    // +0x24 of his node: the end of the car his blows dent (VehicleDents).
    [[nodiscard]] int node_side() const noexcept {
        return node_ < data_->attach_nodes.size() ? static_cast<int>(data_->attach_nodes[node_].words[9]) : 0;
    }
    [[nodiscard]] std::optional<Act> act() const noexcept {
        return phase_ == Phase::Act && record_ ? std::optional(static_cast<Act>(record_->extra[0])) : std::nullopt;
    }
    // Still held by the car's node (he jumps off when he leaves).
    [[nodiscard]] bool attached() const noexcept { return attached_; }
    [[nodiscard]] bool done() const noexcept { return phase_ == Phase::Done; }

    void car_destroyed() noexcept { destroyed_ = true; }  // DESTROYED, 0x68E230
    void hero_damaged() noexcept { damaged_ = true; }     // DAMAGED, 0x68E250

    Output step(const Input& input);

private:
    const format::AiAnimRecord* find(std::uint32_t type, std::uint32_t key) const noexcept;
    bool read_controls(const Input& input);
    bool start(std::uint32_t key);
    bool run(const format::AiAnimRecord* record);

    const format::AiInteractionData* data_;
    const format::AiAnimRecord* record_ = nullptr;
    std::uint16_t node_ = 0;
    Phase phase_ = Phase::Land;
    bool enter_ = true, chain_ = false, attached_ = true;
    bool destroyed_ = false, damaged_ = false, slammed_ = false;
};

// N11: a script's car runs somebody over (0x6CB3D0, every 0.2 s from 0x6D5D4B
// while +0x1C4 is set; ordinary traffic never does).
inline constexpr float kStrikeEvery = 0.2f;
inline constexpr float kStrikeAgain = 4.0f;    // 0x871BDC, after such a hit
inline constexpr float kStrikeAhead = 1.25f;   // car +0xF4, 0x6D8772
struct Strike {
    float damage = 0;
    bool thrown = false;  // Enter_Prop_Physics, else Wounded_Upper
};
// `to_victim` is measured from the car's origin; `facing` is a unit vector.
[[nodiscard]] std::optional<Strike> strike(const std::array<float, 3>& to_victim, const std::array<float, 3>& facing, float speed,
                                           int car_type) noexcept;

}  // namespace openusm::world::car_combat

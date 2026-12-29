// ---------------------------------------------------------------------------
// openusm - retail traffic-car appearance: type, colour, parts, damage, IFL
//
// A traffic car is one conglomerate entity (vcl_modcar, vcl_checkercab).
// When the vehicle controller attaches to it (PC 0x6D8F20 -> 0x6D88F0) the
// retail game picks a colour and a front/rear body group with rand(), shows
// one group, hides the others, tints the shown nodes, writes damage level 0
// and locks or unlocks each node's IFL frame. Nothing here is tuned: every
// rule cites its address and evidence tag.
//
// Per-node word at entity +0x96 (VERIFIED, PC 0x4C1650 / 0x4C1640 /
// 0x6BA43A / 0x4E34A1):
//   bits 0..13  locked IFL frame, 0x3FFF = unlocked (frame from the clock)
//   bits 14..15 (~damage_level) & 3; the render parameter is 3 - (word>>14)
//
// Pure logic module: no I/O, no retail process, no reference source.
// ---------------------------------------------------------------------------
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "format/entity_variant.h"

namespace openusm::world {

// car_colors, color32 table at PC 0x938190, 13 entries (VERIFIED: the
// index is ftol(rand * 0x39D00000 = 13/32768), PC 0x6D8A8C). Entry 0 is
// white, the colour every untinted node receives.
inline constexpr std::array<std::uint32_t, 13> kCarColors{{
    0xFFFFFFFFu, 0xFF323232u, 0xFF4B7BA8u, 0xFFD23C00u, 0xFF719B56u, 0xFFDCB469u, 0xFF73AF64u,
    0xFFC8FFBEu, 0xFF3250A0u, 0xFF64503Cu, 0xFFA00000u, 0xFF9B7D5Au, 0xFF874646u}};

// Traffic vehicle type registry (PC 0x6BA070 -> 0x6B9F60): slot 0
// "vehicles\Entities\vcl_checkercab" with weight [0x937FAC] = 1.0, slot 1
// "vehicles\Entities\vcl_modcar" with weight [0x937FB0] = 3.0 (VERIFIED).
inline constexpr std::array<float, 2> kTrafficTypeWeights{{1.0f, 3.0f}};
inline constexpr std::size_t kTrafficTypeCheckerCab = 0;
inline constexpr std::size_t kTrafficTypeModcar = 1;

// Weighted pick, PC 0x6BA1B0: r = rand * (1/32767) * total; first slot whose
// weight exceeds the remaining r. A total <= 1e-4 or no hit returns slot 0.
[[nodiscard]] std::size_t pick_traffic_vehicle_type(const std::vector<float>& weights,
                                                    const format::RandDraw& rand);

// vehicle_body_type (PC 0x6CFFD0): the entity parameter of that name, else
// the registry slot the spawn used ([0x937FCC]), else 9. For the two
// registry cars without that parameter the body type is the slot index.
inline constexpr int kBodyTaxi = 0;
inline constexpr int kBodyModcar = 1;
inline constexpr int kBodyType3 = 3;

// One retail operation on a named child, in call order.
struct VehiclePartCall {
    enum class Kind {
        kSetPart,    // PC 0x6BA3A0: visibility, tint (if shown), damage, ifl_lock(0)
        kHide,       // PC 0x6D8A62: set_visible(false) and hidden bit (POLICE_GEAR)
        kTint,       // set_render_color only (BODY)
        kIflUnlock,  // vtable +0x264 (PC 0x4D0940): IFL runs on the clock
        kDamage,     // PC 0x6D8ED5: damage bits only (BODY)
    };
    Kind kind = Kind::kSetPart;
    std::string name;
    bool visible = true;
    std::uint32_t color = kCarColors[0];
    unsigned damage_level = 0;
};

struct VehicleAppearance {
    int body_type = kBodyTaxi;
    std::size_t color_index = 0;   // into kCarColors
    int front = -1;                // 0..2 draw result, -1 when not drawn
    int rear = -1;
    std::vector<VehiclePartCall> calls;
};

// PC 0x6D88F0 at damage level 0 ([+0x68] = [+0x6C] = 0 just before).
// Draw order for body types 1 and 3: colour, front, rear.
[[nodiscard]] VehicleAppearance traffic_vehicle_appearance(int body_type, const format::RandDraw& rand);

// The front / rear group a body type shows for a draw (0..2): the table
// index into N1..N5 (0x96CAB8, 24-byte rows) or T1..T5 (0x96D208, 8-byte rows).
[[nodiscard]] int vehicle_front_group(int body_type, int draw);
[[nodiscard]] int vehicle_rear_group(int body_type, int draw);

// The state a child ends in after the calls (defaults: visible, white,
// damage 0, IFL locked at frame 0 by the attach-time lock, PC 0x6D88AC).
struct VehicleNodeState {
    bool visible = true;
    std::uint32_t color = kCarColors[0];
    unsigned damage_level = 0;
    std::optional<std::uint16_t> ifl_frame = std::uint16_t{0};  // nullopt = clock
};
[[nodiscard]] VehicleNodeState vehicle_node_state(const VehicleAppearance& appearance,
                                                  const std::string& name);

// +0x96 word helpers (VERIFIED addresses in the file header).
[[nodiscard]] std::uint16_t vehicle_damage_word(std::uint16_t word, unsigned level);   // 0x6BA43A
[[nodiscard]] std::uint16_t ifl_lock_word(std::uint16_t word, std::uint16_t frame);    // 0x4C1650
[[nodiscard]] std::uint16_t ifl_unlock_word(std::uint16_t word);                       // 0x4C1640
[[nodiscard]] unsigned damage_render_param(std::uint16_t word);                        // 0x4E34A1
// us_grunge damage map frame (PC 0x4146A9): param % frames, 0 when unset.
[[nodiscard]] std::size_t grunge_damage_frame(std::uint16_t word, std::size_t frames);

// The level a car shows once it took `taken` of its `whole` hit points, 0..3
// (0x6C41B4, clamped by 0x6C1330).
[[nodiscard]] unsigned vehicle_damage_level(float taken, float whole);

// A car keeps one level for its front (+0x68) and one for its rear (+0x6C).
// Any damage writes both (0x6C41B4, 0x6C41F3); a blow of a fight on it only
// that of the node he stands on (0x6AC8DD: +0x24 of the attach node, 0 for HOOD
// and 1 for ROOF in every .interact).
struct VehicleDents {
    unsigned front = 0, rear = 0;
    // `node_side`: nullopt for any other damage.
    void take(unsigned level, std::optional<int> node_side) noexcept;
    bool operator==(const VehicleDents& other) const noexcept { return front == other.front && rear == other.rear; }
};
// The level a child shows (0x6C1330). `body` of kBodyModcar and kBodyType3: the
// N parts the front's, the T parts the rear's, any other none. The rest of the
// cars show the rear's all over (0x6C16DF).
[[nodiscard]] unsigned vehicle_part_dent(const VehicleDents& dents, bool split, std::uint32_t child_hash) noexcept;
// Whether a child belongs to one of those rows, so its car is split.
[[nodiscard]] bool vehicle_part_is_split(std::uint32_t child_hash) noexcept;

}  // namespace openusm::world

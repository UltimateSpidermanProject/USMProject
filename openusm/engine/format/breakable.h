// U20: what the map can break. The furniture of the interiors (the bar of V02,
// the club, the lab), the street signs and lanterns of V07 and V08: every
// placed entity that carries a damage_interface.
//
// The in-place image of damage_interface inside the entity's own record
// (VERIFIED, USM.exe; un_mash 0x4D9E20):
//   +0x0D8 u32      string_hash of the entity that takes its place
//   +0x0DC float[3] the speed the pieces leave with, +0x0E8 its random spread,
//   +0x0EC float    the seconds their bodies are simulated
//   +0x1D4 float    1.0 (damage multiplier, set by un_mash), +0x1D8 1.0
//   +0x1F8 u32      flags, below
//   +0x1FC/200/204  hit points: value, minimum, maximum
//   +0x20C/210/214  armour: the same
// Read by 0x4FACA0 (the death), 0x4F7940 (what goes away) and 0x4F7D50 (the
// physics). PCPACK_DIRECTORY: 248 objects of the interiors and districts name
// a broken entity; every one leaves with (0,10,0) +-10 for 5 s but the
// lamp posts and traffic lights (0,0,0) +-4 (ZG_INT_D's generator, 3 s).
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace openusm::format {

struct Breakable {
    // 0x4F7940 leaves the entity visible, active, and with its collision.
    static constexpr std::uint32_t kStaysVisible = 1u << 6, kStaysActive = 1u << 7, kStaysSolid = 1u << 11;
    // 0x4FAD47 / 0x4FAED3: another entity takes its place.
    static constexpr std::uint32_t kReplaced = 1u << 16;

    float hit_points = 0, armor = 0, max_armor = 0;
    std::uint32_t flags = 0;
    std::uint32_t broken = 0;  // ENTITY resource; 0 = none
    std::array<float, 3> velocity{};
    float spread = 0;   // m/s, and rad/s for the turn
    float seconds = 0;

    [[nodiscard]] bool replaced() const noexcept { return (flags & kReplaced) && broken; }
    [[nodiscard]] bool hidden() const noexcept { return !(flags & kStaysVisible); }
    [[nodiscard]] bool loses_collision() const noexcept { return !(flags & kStaysSolid); }
};

// The damage_interface of one entity image. It must be the only place of the
// image that satisfies the whole layout; INFERENCE: located by that
// conjunction, not by parsing the actor's mash.
[[nodiscard]] std::optional<Breakable> find_breakable(const std::uint8_t* image, std::size_t size) noexcept;

// What the script of a broken entity does with its pieces once their physics
// stop (entity::PROP_PHYSICS_STOP: the seconds above ran out, or the slot was
// taken): `delay` seconds later they turn black over `fade` seconds and are
// destroyed. Read from the scripts (SOURCE: PCPACK script OBJECT_FADE_AWAY,
// DESTROY_PROP, CAR_PROP_PHYSICS_FX). PCPACK_DIRECTORY: 42 broken entities
// carry one of the three; without one (the machines of V02_JUKEBOXES) the
// pieces stay. In story 19 a car's wreck waits first until g_mission_status is
// no longer 7 (the viewer's step_city_debris).
struct PieceEnd {
    float delay = 0, fade = 0;
};
// INFERENCE: the script is told by its name's hash in the last 0x40 bytes of
// the entity's image, where all of them have it.
[[nodiscard]] std::optional<PieceEnd> find_piece_end(const std::uint8_t* image, std::size_t size) noexcept;

}  // namespace openusm::format

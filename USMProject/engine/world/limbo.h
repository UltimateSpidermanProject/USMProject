// ---------------------------------------------------------------------------
// openusm - entity limbo: actors next to a district that is not resident
//
// Port of the retail limbo pass (PC):
//   * limbo_area build 0x53B910: for every loaded region of the stream slots
//     (0x922310, 9 records of 0x1C) that is not an interior (+0x50 bit 0x100
//     or bit 18), each neighbour region (+0x6C u16 list) that is NOT loaded
//     (+0x50 bit 4 clear) and not an interior adds its OBB extents in X and Z
//     (0x52C580), widened by 20.0 m on every side ([0x889854] = 20.0f).
//     Each region is listed once. VERIFIED.
//   * limbo_area::sphere_intersects_unsafe_area 0x52EB60: the entity sphere's
//     X/Z square (centre +/- radius) against those boxes. VERIFIED (shape);
//     INFERENCE: the boxes' edges count as touching.
//   * The moved-entity pass of the world update (0x530371..0x5303B8): an
//     entity with no primary region enters limbo (0x4F3B20); one whose region
//     is an interior leaves it (0x4F3B80); otherwise it enters limbo exactly
//     when its sphere touches an unsafe area. VERIFIED.
//   * add_me_to_region 0x4F52C0: an entity is only linked into LOADED regions
//     (+0x50 bit 4); entering an unloaded one sends it to limbo. VERIFIED.
//   * enter_limbo 0x4F3B20 sets ext flag 0x2000 (EXTFLAG_UPDATE_VIA_REGIONLINK)
//     and raises ENTER_LIMBO; exit_limbo 0x4F3B80 clears it and raises
//     EXIT_LIMBO. Entities with ext flag 0x200 (district-owned, set at
//     0x55A8EE when a district creates them) never enter limbo. VERIFIED.
//   * A limbo entity is left out of the physics passes (0x4D1A30 skips it) and
//     of the animation update (is_in_limbo). INFERENCE: it is not simulated
//     at all until it leaves limbo - it keeps its place.
//
// The entity sphere is its visual sphere merged with its collision sphere
// (0x51E710); callers pass a radius.
// ---------------------------------------------------------------------------
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>
#include "format/pc_scene.h"

namespace openusm::world::limbo {

// [0x889854]: the margin around an unloaded region. VERIFIED.
inline constexpr float kUnsafeMargin = 20.0f;

struct Box {
    float min_x = 0, min_z = 0, max_x = 0, max_z = 0;
};

// The X/Z extents of a district OBB (0x52C580 over obb +0x64).
[[nodiscard]] Box district_extents(const format::PcDistrict& district) noexcept;

// 0x53B910. `loaded[i]` is region +0x50 bit 4; `interior[i]` its 0x100 /
// 0x40000 bits. Districts beyond either vector count as unloaded exteriors.
[[nodiscard]] std::vector<Box> unsafe_areas(const std::vector<format::PcDistrict>& districts,
                                            const std::vector<bool>& loaded,
                                            const std::vector<bool>& interior);

// 0x52EB60.
[[nodiscard]] bool sphere_intersects_unsafe_area(const std::vector<Box>& areas, float x, float z,
                                                 float radius) noexcept;

// The primary region: the first LOADED district containing the point
// (entities are only linked into loaded regions, 0x4F52C0). -1 = none.
[[nodiscard]] std::ptrdiff_t primary_region(const std::vector<format::PcDistrict>& districts,
                                            const std::vector<bool>& loaded,
                                            const format::PcWorldPoint& point) noexcept;

// 0x530371..0x5303B8 for one moved entity.
[[nodiscard]] bool in_limbo(const std::vector<format::PcDistrict>& districts, const std::vector<bool>& loaded,
                            const std::vector<bool>& interior, const std::vector<Box>& areas,
                            const format::PcWorldPoint& point, float radius) noexcept;

}  // namespace openusm::world::limbo

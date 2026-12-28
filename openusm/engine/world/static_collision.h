#pragma once

// U08: the static collision of a streamed district or interior, built only
// from the retail collision geometry of its scene (SCN, generic type 10):
//   * the region subdivision OBB leaves of scene tag 3 (node types 4..8,
//     decoded by format::parse_pc_scene_terrain). Every retail OBB query
//     rejects a leaf whose flags carry 0x101: line segment 0x52B880 and
//     0x538D60, sphere 0x52C180 and 0x52C440 (`test word [esi+0x14],0x101`);
//   * the COLL meshes of scene entities (cg_mesh, PC 0x53B100), placed by
//     each instance's entity pose, a conglomerate's (class 5) by the pose of
//     each member with a mesh.
// No render triangle enters this surface.

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

#include "format/colmesh.h"
#include "format/pc_scene.h"
#include "world/collision_surface.h"
#include "world/world_types.h"

namespace openusm::world {

[[nodiscard]] constexpr bool scene_box_collides(std::uint16_t flags) noexcept {
    return (flags & 0x101u) == 0;
}

// What nobody crawls on (0x68A9D0): an OBB leaf with 0x40 (0x68AA22), and an
// entity with bit 15 of its +0x08 (0x68AA00; bit 11 of +0x04, 0x68A9F5, is on
// in no entity of the packs). Census of the 618 packs: 24,599 of the 115,164
// solid boxes and 652 of 54,541 placed entities; lamp posts, awnings, signs,
// benches, phone booths, some of the bins. The mail boxes are not among them.
[[nodiscard]] constexpr bool scene_box_crawlable(std::uint16_t flags) noexcept { return (flags & 0x40u) == 0; }
// An entity's +0x08. Bit 19 (0x694A30): his narrow clips on its edges. 67 of
// the packs have it: the bridge girders of II and IJ, a flagpole of JE, a
// column of NE and a skylight of HG.
inline constexpr std::uint32_t kEntityNoCrawl = 0x8000, kEntityTightCrawl = 0x80000;
// The camera's own bits of a leaf: 0x20 (of 0x120, 0x4B9F08) it passes through,
// 3,169 boxes; 0x400 (0x4B9F0F) stops the eye where it goes, not what it sees,
// 36,052 boxes.
inline constexpr std::uint16_t kBoxNoCamera = 0x20, kBoxEyePath = 0x400;

struct StaticCollisionStats {
    std::size_t boxes = 0;              // OBB leaves added
    std::size_t rejected_boxes = 0;     // flags & 0x101
    std::size_t no_crawl = 0;           // boxes and entity instances nobody crawls on
    std::size_t mesh_entities = 0;      // entity groups with a resolved COLL
    std::size_t mesh_instances = 0;     // placed instances
    std::size_t mesh_triangles = 0;
    std::size_t unplaced_entities = 0;  // no pose in the scene (GM's 149A27D5)
    std::size_t missing_meshes = 0;     // key not resolved by the caller
};

using ColmeshResolver = std::function<const format::Colmesh*(std::uint32_t)>;

// The triangles one named entity owns in the surface. A script switches them
// with disable_collisions (0x668F10), enable_collisions (0x668F70) and
// enable_collisions(num) (0x66DE70), which write entity flag 0x4000
// (0x4DBA90), or by destroying the entity. Hiding one does not: set_visible
// 0x4CB8E0 only writes 0x200, and actor::un_mash starts every actor with a
// COLL solid (0x4FC47C..0x4FC48B).
struct SolidPiece {
    std::uint32_t name = 0;
    std::size_t first = 0, count = 0;  // in the surface; count 0 while it is off
    std::vector<Triangle> removed;     // its triangles while it is off
};

StaticCollisionStats append_static_collision(
    std::vector<Triangle>& surface, const std::vector<format::PcTerrainBox>& boxes,
    const std::vector<format::PcSceneCollisionEntity>& entities, const ColmeshResolver& resolve,
    std::vector<SolidPiece>* pieces = nullptr, FaceMarks* marks = nullptr);

// Does a segment from `start` reach `hit` from the inside of a box? The game's
// segment test 0x538D60 passes over a box that holds its start (0x5620D7, with
// the last argument 0 its callers give, 0x53F02D), so those faces are no hit.
[[nodiscard]] bool leaves_box(const std::vector<format::PcTerrainBox>& boxes, const std::array<float, 3>& start,
                              const std::array<float, 3>& hit) noexcept;

// 0x68A9D0: is the leaf whose face holds `point` one that cannot be crawled
// (flags & 0x40)? A crawlable leaf on the same spot wins.
[[nodiscard]] bool noncrawlable_at(const std::vector<format::PcTerrainBox>& boxes, const std::array<float, 3>& point) noexcept;

// True when a piece of that name changed; the caller rebuilds its grid.
bool set_piece_solid(std::vector<Triangle>& surface, std::vector<SolidPiece>& pieces,
                     std::uint32_t name, bool solid);

}  // namespace openusm::world

#include "world/static_collision.h"

#include <algorithm>
#include <cmath>

#include "world/walk_controller.h"

namespace openusm::world {

StaticCollisionStats append_static_collision(
    std::vector<Triangle>& surface, const std::vector<format::PcTerrainBox>& boxes,
    const std::vector<format::PcSceneCollisionEntity>& entities, const ColmeshResolver& resolve,
    std::vector<SolidPiece>* pieces, FaceMarks* marks) {
    StaticCollisionStats stats;
    const auto mark = [&](FaceSet FaceMarks::* set, std::size_t first) {
        for (; marks && first < surface.size(); ++first) (marks->*set).insert(face_key(surface[first]));
    };
    const auto slippery = [&](std::size_t first) {
        ++stats.no_crawl;
        mark(&FaceMarks::no_crawl,first);
    };
    for (const auto& box : boxes) {
        if (!scene_box_collides(box.flags)) {
            ++stats.rejected_boxes;
            continue;
        }
        const auto first = surface.size();
        append_box_surface(surface, box.center, box.half_axes);
        if (!scene_box_crawlable(box.flags)) slippery(first);
        if (box.flags & kBoxNoCamera) mark(&FaceMarks::no_camera,first);
        if (box.flags & kBoxEyePath) mark(&FaceMarks::eye_path,first);
        ++stats.boxes;
    }
    for (const auto& entity : entities) {
        if (entity.poses.empty()) {
            ++stats.unplaced_entities;
            continue;
        }
        bool resolved = false;
        for (const auto key : entity.collision_meshes) {
            const auto* mesh = resolve ? resolve(key) : nullptr;
            if (!mesh) {
                ++stats.missing_meshes;
                continue;
            }
            resolved = true;
            for (std::size_t i = 0; i < entity.poses.size(); ++i) {
                if (i < entity.pose_meshes.size() && entity.pose_meshes[i] && entity.pose_meshes[i] != key) continue;
                const auto triangles = format::colmesh_world_triangles(*mesh, entity.poses[i]);
                if (pieces)
                    pieces->push_back({i < entity.pose_names.size() ? entity.pose_names[i] : entity.name_hash,
                                       surface.size(), triangles.size(), {}});
                surface.insert(surface.end(), triangles.begin(), triangles.end());
                const auto first = surface.size() - triangles.size();
                const auto flags = i < entity.pose_flags.size() ? entity.pose_flags[i] : 0u;
                if (flags & kEntityNoCrawl) slippery(first);
                if (flags & kEntityTightCrawl) mark(&FaceMarks::tight,first);
                stats.mesh_triangles += triangles.size();
            }
        }
        if (resolved) {
            ++stats.mesh_entities;
            stats.mesh_instances += entity.poses.size();
        }
    }
    return stats;
}

namespace {
// How far a point is outside the box; negative inside.
float outside(const format::PcTerrainBox& box, const std::array<float, 3>& point) noexcept {
    float most = -1e9f;
    for (const auto& half : box.half_axes) {
        const float length = std::sqrt(half[0] * half[0] + half[1] * half[1] + half[2] * half[2]);
        if (!(length > 0)) return 1.0f;
        float along = 0;
        for (std::size_t i = 0; i < 3; ++i) along += (point[i] - box.center[i]) * half[i] / length;
        most = std::max(most, std::abs(along) - length);
    }
    return most;
}
}  // namespace

bool noncrawlable_at(const std::vector<format::PcTerrainBox>& boxes, const std::array<float, 3>& point) noexcept {
    bool found = false;
    for (const auto& box : boxes) {
        if (!scene_box_collides(box.flags) || !(std::abs(outside(box, point)) < 5e-3f)) continue;
        if (!(box.flags & 0x40u)) return false;
        found = true;
    }
    return found;
}

bool leaves_box(const std::vector<format::PcTerrainBox>& boxes, const std::array<float, 3>& start,
                const std::array<float, 3>& hit) noexcept {
    return std::any_of(boxes.begin(), boxes.end(), [&](const auto& box) {
        return scene_box_collides(box.flags) && outside(box, start) < 0 && std::abs(outside(box, hit)) < 2e-3f;
    });
}

bool set_piece_solid(std::vector<Triangle>& surface, std::vector<SolidPiece>& pieces,
                     std::uint32_t name, bool solid) {
    bool changed = false;
    for (auto& piece : pieces) {
        if (piece.name != name || solid == piece.removed.empty() || (!solid && !piece.count)) continue;
        const auto at = surface.begin() + static_cast<std::ptrdiff_t>(piece.first);
        if (solid) {
            piece.first = surface.size();
            piece.count = piece.removed.size();
            surface.insert(surface.end(), piece.removed.begin(), piece.removed.end());
            piece.removed.clear();
        } else {
            const auto end = at + static_cast<std::ptrdiff_t>(piece.count);
            piece.removed.assign(at, end);
            surface.erase(at, end);
            for (auto& other : pieces)
                if (other.first > piece.first) other.first -= piece.count;
            piece.count = 0;
        }
        changed = true;
    }
    return changed;
}

}  // namespace openusm::world

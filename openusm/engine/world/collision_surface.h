#pragma once

#include "world/world_types.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace openusm::world {

// Broad phase for the immutable part of a streamed collision surface. Bins
// contain original triangle indices, which preserve contact ties.
class CollisionGrid {
public:
    void rebuild(const std::vector<Triangle>& triangles);
    void invalidate() noexcept { source_ = nullptr; }

private:
    friend class CollisionSurface;
    static constexpr std::size_t kMaxQueryCells = 16;
    using Bucket = std::vector<std::size_t>;
    using Buckets = std::array<const Bucket*, kMaxQueryCells + 1>;

    bool select(float min_x, float max_x, float min_z, float max_z,
                Buckets& buckets, std::size_t& count) const noexcept;

    const Triangle* source_ = nullptr;
    std::size_t size_ = 0;
    std::unordered_map<std::uint64_t, Bucket> cells_;
    Bucket broad_;
};

// Faces by their bits, so that a surface can be merged, cut and streamed
// without carrying a mark per triangle.
using FaceSet = std::unordered_set<std::uint64_t>;
struct FaceMarks {
    FaceSet no_crawl;      // nobody crawls on them (0x68A9D0)
    FaceSet tight;         // crawled on with the narrow clips (0x694A30)
    FaceSet eye_path;      // stop the camera itself, not its sight (0x4B9F0F, 0x4B9F8F)
    FaceSet no_camera;     // never stop the camera (0x4B9F08)
    void merge(const FaceMarks& other) {
        no_crawl.insert(other.no_crawl.begin(),other.no_crawl.end());
        tight.insert(other.tight.begin(),other.tight.end());
        eye_path.insert(other.eye_path.begin(),other.eye_path.end());
        no_camera.insert(other.no_camera.begin(),other.no_camera.end());
    }
};
[[nodiscard]] std::uint64_t face_key(const Triangle& triangle) noexcept;

// A few solids that come and go over the resident surface, without rebuilding
// its grid: the things a script made (world/script_solids.h).
struct SolidSet {
    struct Piece {  // one thing's faces and how far they reach
        std::size_t first = 0, count = 0;
        float min_x = 0, max_x = 0, min_z = 0, max_z = 0;
    };
    std::vector<Triangle> faces;
    std::vector<Piece> pieces;
    FaceSet no_crawl;
    void add(const std::vector<Triangle>& more) {
        Piece piece{faces.size(),more.size(),1e9f,-1e9f,1e9f,-1e9f};
        for (const auto& t : more)
            for (const auto& p : t) {
                piece.min_x = std::min(piece.min_x,p[0]);
                piece.max_x = std::max(piece.max_x,p[0]);
                piece.min_z = std::min(piece.min_z,p[2]);
                piece.max_z = std::max(piece.max_z,p[2]);
            }
        faces.insert(faces.end(),more.begin(),more.end());
        pieces.push_back(piece);
    }
};

// Borrowed collision triangles, with an optional broad phase. Temporary or
// externally mutable surfaces can keep using the linear path.
class CollisionSurface {
public:
    CollisionSurface() noexcept = default;
    // Both vectors are borrowed through a synchronous query.
    // The small moving surface is never put into the immutable grid.
    CollisionSurface(const std::vector<Triangle>& triangles, const CollisionGrid* grid = nullptr,
                     const std::vector<Triangle>* moving = nullptr, const FaceMarks* marks = nullptr,
                     const SolidSet* solids = nullptr) noexcept
        : triangles_(&triangles), grid_(grid), moving_(moving), marks_(marks), solids_(solids) {}

    // hero_inode 0x68A9D0 the other way round.
    [[nodiscard]] bool crawlable(const Triangle& triangle) const noexcept {
        if (solids_ && !solids_->no_crawl.empty() && solids_->no_crawl.count(face_key(triangle))) return false;
        return !marks_ || marks_->no_crawl.empty() || !marks_->no_crawl.count(face_key(triangle));
    }
    [[nodiscard]] bool tight(const Triangle& triangle) const noexcept {
        return marks_ && !marks_->tight.empty() && marks_->tight.count(face_key(triangle));
    }
    [[nodiscard]] const FaceMarks* marks() const noexcept { return marks_; }

    // direct access is to the static (anchor) geometry only.
    const std::vector<Triangle>& triangles() const noexcept {
        static const std::vector<Triangle> empty;
        return triangles_ ? *triangles_ : empty;
    }

    // Keep the resident grid when a query must ignore moving and scripted solids.
    [[nodiscard]] CollisionSurface static_geometry() const noexcept {
        return {triangles(),grid_};
    }

    // Floor samples only. Camera, ceilings and other scene
    // contacts retain the static surface even during a race.
    template<class Visit>
    void visit_ground(float x, float z, const Visit& visit_triangle) const {
        visit(x,x,z,z,visit_triangle);
        if (moving_) for (const auto& t : *moving_) visit_triangle(t);
    }

    template<class Visit>
    void visit(float min_x, float max_x, float min_z, float max_z, const Visit& visit_triangle) const {
        if (solids_)
            for (const auto& piece : solids_->pieces)
                if (piece.max_x >= min_x && piece.min_x <= max_x && piece.max_z >= min_z && piece.min_z <= max_z)
                    for (std::size_t i = 0; i < piece.count; ++i) visit_triangle(solids_->faces[piece.first+i]);
        if (!triangles_) return;
        const auto& triangles = *triangles_;
        CollisionGrid::Buckets buckets{};
        std::size_t count = 0;
        if (!grid_ || grid_->source_ != triangles.data() || grid_->size_ != triangles.size() ||
            !grid_->select(min_x,max_x,min_z,max_z,buckets,count)) {
            for (const auto& triangle : triangles) visit_triangle(triangle);
            return;
        }
        if (count == 1) {
            for (const auto index : *buckets.front()) visit_triangle(triangles[index]);
            return;
        }
        std::array<std::size_t, CollisionGrid::kMaxQueryCells + 1> offsets{};
        for (;;) {
            auto next = triangles.size();
            for (std::size_t i = 0; i < count; ++i) {
                const auto& bucket = *buckets[i];
                if (offsets[i] < bucket.size() && bucket[offsets[i]] < next)
                    next = bucket[offsets[i]];
            }
            if (next == triangles.size()) break;
            visit_triangle(triangles[next]);
            // A triangle can touch several queried cells. Visit it once.
            for (std::size_t i = 0; i < count; ++i) {
                const auto& bucket = *buckets[i];
                if (offsets[i] < bucket.size() && bucket[offsets[i]] == next)
                    ++offsets[i];
            }
        }
    }

private:
    const std::vector<Triangle>* triangles_ = nullptr;
    const CollisionGrid* grid_ = nullptr;
    const std::vector<Triangle>* moving_ = nullptr;
    const FaceMarks* marks_ = nullptr;
    const SolidSet* solids_ = nullptr;
};

}  // namespace openusm::world

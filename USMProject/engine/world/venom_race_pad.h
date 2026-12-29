#pragma once

// VERIFIED: VENOM_TRICK_RACE_RES.PCPACK, fx_tmvenompad
// ENT +0x970 points to the type-24 COLL fx_tmvenompad000. The PC image
// has 12 upward, 24 vertical and 12 downward faces. The walker's ground
// scan accepts either winding, so never lend it the underside as a floor.
// INFERENCE: support the top only, with the pose of the rendered actor.
// This does not attach the hero or give him the actor's velocity.
#include "format/colmesh.h"
#include "world/world_types.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace openusm::world {

class VenomRacePad {
public:
    void load(const format::Colmesh& mesh) {
        clear();
        local_ = format::colmesh_world_triangles(mesh,{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1});
        local_.erase(std::remove_if(local_.begin(),local_.end(),[](const Triangle& t) {
            return !supports(t);
        }),local_.end());
        faces_.reserve(local_.size());
    }

    void clear() noexcept {
        faces_.clear();
        owner_ = 0;
        top_ = 0;
    }

    void place(std::uint32_t owner, const Point& at, const std::array<Point,3>& basis, const Point& scale) {
        clear();
        if (!owner || local_.empty()) return;
        for (const auto s : scale) if (!(s > 0)) return;
        for (const auto& src : local_) {
            Triangle t{};
            for (std::size_t i = 0; i < 3; ++i) {
                const Point p{src[i][0]*scale[0],src[i][1]*scale[1],src[i][2]*scale[2]};
                for (std::size_t j = 0; j < 3; ++j) {
                    t[i][j] = basis[0][j]*p[0]+basis[1][j]*p[1]+basis[2][j]*p[2]+at[j];
                    if (!std::isfinite(t[i][j])) { clear(); return; }
                }
            }
            if (!supports(t)) continue;
            if (faces_.empty()) top_ = t[0][1];
            for (const auto& p : t) top_ = std::max(top_,p[1]);
            faces_.push_back(t);
        }
        if (!faces_.empty()) owner_ = owner;
    }

    const std::vector<Triangle>& faces() const noexcept { return faces_; }
    std::size_t local_count() const noexcept { return local_.size(); }
    std::uint32_t owner() const noexcept { return owner_; }
    float top() const noexcept { return top_; }

private:
    static bool supports(const Triangle& t) noexcept {
        // The COLL has nearly vertical sides with tiny positive cross.y,
        // lost to rounding in world space. Use ground_height's slope rule
        // on both poses and require upward winding for this one-sided top.
        const auto& a = t[0];
        const Point u{t[1][0]-a[0],t[1][1]-a[1],t[1][2]-a[2]};
        const Point v{t[2][0]-a[0],t[2][1]-a[1],t[2][2]-a[2]};
        const float x = u[1]*v[2]-u[2]*v[1];
        const float y = u[2]*v[0]-u[0]*v[2];
        const float z = u[0]*v[1]-u[1]*v[0];
        return y > 0 && y*y >= 0.40f*(x*x+y*y+z*z);
    }

    std::vector<Triangle> local_, faces_;
    std::uint32_t owner_ = 0;
    float top_ = 0;
};

}  // namespace openusm::world

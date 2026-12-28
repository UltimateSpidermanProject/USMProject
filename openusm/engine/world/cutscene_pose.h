#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <optional>

#include "world/cut_scene_cast.h"
#include "world/interaction.h"
#include "world/mission_world.h"

namespace openusm::world::cut_cast {

// VERIFIED PC: 0x4E0120 checks the relative flag. 0x4E0145 takes the
// owner's matrix from +0x14. The call at 0x4E0151 to 0x5BD230 applies
// offset.x * row 0 + offset.y * row 1 + offset.z * row 2 + row 3.
// INFERENCE: a rigid object retained by a cut uses the last root pose
// of its track. A tilted object cannot be reconstructed from yaw alone.
[[nodiscard]] inline interaction::Pose retained_pose(const std::array<float,16>& root,
                                                      const std::optional<AnchorFrame>& anchor) noexcept {
    interaction::Pose pose;
    pose.right={root[0],root[1],root[2]};
    pose.up={root[4],root[5],root[6]};
    pose.forward={root[8],root[9],root[10]};
    pose.position={root[12],root[13],root[14]};
    if (anchor) {
        pose.right=anchor_vector(*anchor,pose.right);
        pose.up=anchor_vector(*anchor,pose.up);
        pose.forward=anchor_vector(*anchor,pose.forward);
        pose.position=anchor_point(*anchor,pose.position);
    }
    return pose;
}

// Scoped to the same ScriptFight as the interfaces. The map entity already
// retains its position and forward. Keep the two other rows without changing
// the representation of fighters, generic map pieces or their collisions.
class RetainedObjectPoses {
public:
    [[nodiscard]] EntityHandle place(MissionWorld& world,std::uint32_t name,const interaction::Pose& pose) {
        const auto& p=pose.position;
        const auto& f=pose.forward;
        const auto handle=world.map_entity(name,{p[0],p[1],p[2]},{f[0],f[1],f[2]});
        if (handle) poses_[handle]=pose;
        return handle;
    }

    void orient(EntityHandle handle,interaction::Pose& pose) const {
        const auto it=poses_.find(handle);
        // Respect any later rotation by the script and the live position.
        if (it==poses_.end() || it->second.forward!=pose.forward) return;
        pose.right=it->second.right;
        pose.up=it->second.up;
    }

private:
    std::map<EntityHandle,interaction::Pose> poses_;
};

}  // namespace openusm::world::cut_cast

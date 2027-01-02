#pragma once
// The retail pose blend. nal blends poses joint by joint, before it builds
// any bone matrix: every pose component's Blend slot (vt+0x38) runs the
// shortest-arc slerp 0x5FD0C0 on each joint rotation and a plain lerp on
// positions (torso and head 0x5F63C0, arms 0x5F6880 / 0x5F6A90, legs 0x5F7080,
// fingers 0x5EFFF0). A mix of posed vertices, by contrast, shortens every limb
// that turns.
//
// The previews keep the skin matrices, not the components, so the joints'
// parent-relative transforms are recovered from those. INFERENCE: a limb
// posed by inverse kinematics blends its joint rotations here, where retail
// blends the hand or foot target and solves the limb again.

#include <array>
#include <cstddef>
#include <vector>

#include "format/pcanim_preview.h"

namespace openusm::format {

struct JointPose {
    std::array<float, 4> rotation{0, 0, 0, 1};  // x, y, z, w
    std::array<float, 3> position{};
};

struct PoseRig {
    std::vector<int> parents;
    std::vector<std::size_t> order;  // parents before children
    std::vector<std::size_t> mirrored_joints;
    std::vector<std::array<float, 16>> bind, inverse_bind;
    [[nodiscard]] bool valid() const noexcept { return !order.empty(); }
};

// Empty when the joints do not form a forest.
[[nodiscard]] PoseRig make_pose_rig(const std::vector<PcrigJoint>& joints);

// 0x5FD0C0.
[[nodiscard]] std::array<float, 4> blend_rotation(const std::array<float, 4>& from, const std::array<float, 4>& to,
                                                  float weight) noexcept;

// The joints of a preview built with keep_skin, between two frames; past the
// last frame it goes back to the first, as a loop's cursor does. Empty when
// the preview keeps no skin for this rig.
[[nodiscard]] std::vector<JointPose> sample_pose(const PoseRig& rig, const PcanimPreview& clip, float cursor);

// Reflect animation across the mesh's sagittal plane and exchange paired
// joints. Skinning still uses the original mesh, weights and bind pose.
void mirror_pose(const PoseRig& rig, std::vector<JointPose>& pose);

// `weight` of `to` over `from`, joint by joint.
void blend_pose(std::vector<JointPose>& from, const std::vector<JointPose>& to, float weight) noexcept;

// Back to deformation matrices (inverse_bind * animated).
[[nodiscard]] std::vector<std::array<float, 16>> pose_deformation(const PoseRig& rig, const std::vector<JointPose>& pose);

struct SkinnedVertex {
    std::array<float, 3> position{}, normal{};
};
[[nodiscard]] SkinnedVertex skin_vertex(const PcanimPreview& clip, const std::vector<std::array<float, 16>>& deformation,
                                        std::size_t vertex) noexcept;

// The four clips of an aimed state (ALS meta anim 0x1E5: up left, up right,
// down left, down right) as one, the target straight ahead of the actor: the
// sides half and half, `up` of the raised pair. What the preview tells of the
// hands, the head and the weapon goes with the bone it hangs from. Its root
// motion is left out. No frames when the clips keep no skin for this rig.
[[nodiscard]] PcanimPreview blend_aim_clips(const PoseRig& rig, const std::array<const PcanimPreview*, 4>& clips, float up);

}  // namespace openusm::format

#pragma once
// The body of a hero in a state of class 0x1ED (begin_biped_physics): retail
// hands him to ten rigid bodies, whatever clip the state names ("usmidl" in
// Knocked_By_Shocker_Ragdoll). VERIFIED, PC_EXE: the bodies, their bones, masses
// and joint limits are the table 0x590B10 builds at 0x966068 (ten records of
// 0x138 bytes, bone names 0x966F48), and the impulse goes to the pelvis alone
// (0x4A48C0). INFERENCE: the solver. Retail's (0x7A0D70) is an iterative one with
// its own constants; this one keeps joints, limits and momentum by position.
//
// The actor itself moves as before (victim_reaction.h): the bodies turn about
// their common centre, which stays where the actor's own was when it began. In
// free fall the gravity, one for all ten, does not show between them.

#include <array>
#include <cstddef>
#include <vector>

#include "format/pose_blend.h"

namespace openusm::world::ragdoll {

using Vec3 = std::array<float, 3>;
using Quat = std::array<float, 4>;  // x, y, z, w

// 0x966F48, in its order.
inline constexpr std::array<const char*, 19> kBones{
    "BIP01 HEAD", "BIP01 SPINE", "BIP01 PELVIS", "BIP01 SPINE1", "BIP01 SPINE2",
    "BIP01 R UPPERARM", "BIP01 R FOREARM", "BIP01 R HAND", "BIP01 R THIGH", "BIP01 R CALF", "BIP01 R FOOT", "BIP01 R CLAVICLE",
    "BIP01 L UPPERARM", "BIP01 L FOREARM", "BIP01 L HAND", "BIP01 L THIGH", "BIP01 L CALF", "BIP01 L FOOT", "BIP01 L CLAVICLE"};

struct BodyRow {
    int bone, end;         // +0x00, +0x04: from this bone to that one
    float beyond;          // +0x0C: and this far along the bone's own -x
    float radius;          // +0x1C
    float mass;            // +0x74
    int parent;            // +0x94, -1 the pelvis
    bool hinge;            // +0xA0: 1 a hinge, 2 a ball
    float low, high;       // +0xA4, +0xA8: the turn about the axis
    Vec3 axis, own_axis;   // +0xC4 in the parent's bone, +0xD0 in this one
    Vec3 side, own_side;   // +0xDC, +0xE8: what the turn is measured between
    struct Cone { Vec3 axis; float angle; };
    int cones;             // +0xF4
    std::array<Cone, 2> cone;  // +0xF8, +0x128: how far the own axis leans from it
};
[[nodiscard]] const std::array<BodyRow, 10>& body_rows() noexcept;

// Where the bones of the table stand among the rig's joints; -1 for none.
using BoneMap = std::array<int, kBones.size()>;
// By name; export_classic_pc_rig says "L_UPPERARM" for "BIP01 L UPPERARM".
[[nodiscard]] BoneMap map_bones(const std::vector<format::PcrigJoint>& joints);

struct JointAngles {
    float turn = 0.0f;               // about the axis
    std::array<float, 2> lean{};     // from each cone's axis
};

class Ragdoll {
public:
    // `pose` in the parents' frames, as sample_pose gives it; `push` is the
    // velocity the actor takes from the impulse and `before` the one he had, in
    // the model's own frame. False when the rig lacks a bone of the table.
    bool start(const format::PoseRig& rig, const BoneMap& bones, std::vector<format::JointPose> pose,
               const Vec3& push, const Vec3& before);
    [[nodiscard]] bool active() const noexcept { return !bodies_.empty(); }
    void stop() noexcept { bodies_.clear(); }
    // `floor`: the height of the ground in the model's frame.
    void step(float seconds, float floor);
    [[nodiscard]] std::vector<format::JointPose> pose(const format::PoseRig& rig) const;
    [[nodiscard]] JointAngles angles(std::size_t body) const;
    // The largest gap of a joint, metres.
    [[nodiscard]] float slack() const;

private:
    struct Body {
        Vec3 at{}, speed{}, spin{};
        Quat turn{0, 0, 0, 1};
        Vec3 centre{};     // from the bone, in the bone's frame
        Vec3 joint{};      // the bone in the parent body's frame, from its centre
        std::array<Vec3, 2> tips{};  // ends of the capsule, from the centre
        float inverse_mass = 0.0f;
        Vec3 inverse_inertia{};
    };
    void solve(float floor);
    std::vector<Body> bodies_;
    std::vector<format::JointPose> held_;  // the pose it began in
    BoneMap bones_{};
    Vec3 centre_{};
};

}  // namespace openusm::world::ragdoll

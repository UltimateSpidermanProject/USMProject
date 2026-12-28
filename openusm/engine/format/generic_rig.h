// ---------------------------------------------------------------------------
// openusm - rest pose of a "generic" skeleton (TL type 11 of a rigid
// conglomerate: the cars)
//
// Layout, measured over the vehicles of the 618 packs (PCPACK_DIRECTORY):
//   the nodes are 0x30-byte rows from the one named "conglom" on:
//     +0x00 string_hash, +0x04 name[28], +0x20 kind (1 = fixed: its
//     position and rotation are stored, 0 = animated: in the default pose), +0x24 position offset, +0x28 rotation
//     offset, +0x2C parent row (-1 = the root; a parent may come later).
//   the component block "nal_entropyfloat1" holds the rotations (x, y, z, w),
//     the "nal_entropyfloat3" after it the positions: a node's rotation is at the block's
//     record + 0x20 + rotation offset, its position at + 0x30 + position offset
//     (the record starts 4 bytes before its name, at its hash).
//   the default pose of the animated ones starts where the last component row
//     ends (0x30 long: hash, name[28], 0, first, count, offset in the pose). Their
//     offsets count to the END of the value: position at offset - 12,
//     rotation at offset - 16, both of 28 bytes when the two go together.
// Evidence for the two bases: with them every stored rotation of the 15
// vehicles that have both blocks is a unit quaternion, the exits
// ai_door_df_node / ai_door_pf_node of vcl_modcar and vcl_hummer stand on the
// left and right of the car and look at it, and "hood" looks at
// the windscreen on the two cars the hero can fight on. For the pose: the doors
// of vcl_tam_suv hang 0.96 m left and right, its wheels stand 0.8 m out.
// ---------------------------------------------------------------------------
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "core/result.h"

namespace openusm::format {

struct RigRestNode {
    std::uint32_t name_hash = 0;
    std::string name;
    int parent = -1;
    bool animated = false;  // the place it has here is the default pose's: a clip may move it
    // In the frame of the model, parents applied.
    std::array<float, 3> position{};
    std::array<float, 4> rotation{0, 0, 0, 1};

    [[nodiscard]] std::array<float, 3> rotate(const std::array<float, 3>& v) const noexcept;
};

[[nodiscard]] Result<std::vector<RigRestNode>> parse_generic_rig(const std::uint8_t* data, std::size_t size);

[[nodiscard]] const RigRestNode* find_rig_node(const std::vector<RigRestNode>& rig, std::uint32_t name_hash) noexcept;

}  // namespace openusm::format

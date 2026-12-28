// The named, empty entities a district places on the map: the storefront
// markers of the robberies (GF_JEWEL_MARKER01 ...) and the like. They sit in
// the district pack's generic resource of key type 10, as the records of
// conglomerate_nodes.h do in an entity.
//
// Record (PCPACK_DIRECTORY, all 113 district packs: 1030 records, every one of
// them with a rigid matrix; 162 of the 166 markers pn17 names are among them):
//   +0x00 vtable placeholder 0x7ACE5BAD, +0x04 flags 0x200 (0x280 in 153
//   more, bit 7 UNKNOWN: QH_JEWEL_MARKER, DG_INT_A_MARKER_ARCADE01 ...),
//   +0x08 0x80000340 or 0x90000340 (bit 28 UNKNOWN), +0x10 string_hash name
//   +0x70 float[16] row-vector matrix (row 2 = facing, row 3 = position)
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace openusm::format {

inline constexpr std::uint32_t kPlacedEntityResource = 10;

struct PlacedEntity {
    std::uint32_t name_hash = 0;
    std::array<float, 16> matrix{};
    [[nodiscard]] std::array<float, 3> facing() const noexcept { return {matrix[8], matrix[9], matrix[10]}; }
    [[nodiscard]] std::array<float, 3> position() const noexcept { return {matrix[12], matrix[13], matrix[14]}; }
};

// Every such record of a payload, in its order; a record whose matrix is not
// rigid is skipped.
[[nodiscard]] std::vector<PlacedEntity> parse_placed_entities(const std::uint8_t* data, std::size_t size);

// Any entity the same resource places, by name: the walls, windows, boards and
// tanks the chapters look for (find_entity(str): JG_STORA_CLEAN, GN_GASTANK ...).
// The entities other than the empty ones hold the same matrix at +0xC0
// (PCPACK_DIRECTORY: GN_GASTANK stands in S04's first place; every class 3
// image of pc_scene.cpp). Flag 0x200 of +0x04 is on in the ones that show from
// the start (INFERENCE: HL_CRUSHEDWALL_CLEAN 0x340, HL_CRUSHEDWALL 0x140).
struct NamedPlacement {
    PlacedEntity entity;
    bool visible = true;
};
[[nodiscard]] std::optional<NamedPlacement> find_named_placement(const std::uint8_t* data, std::size_t size, std::uint32_t name_hash);

}  // namespace openusm::format

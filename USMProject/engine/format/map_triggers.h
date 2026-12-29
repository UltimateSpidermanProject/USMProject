// The named trigger volumes the map itself has, for find_trigger(str) and its
// kin: the places of S03, S04, S05, S06 and V10 (S04_CEMENT_00, V10_PIT03 ...).
//
// Generic resource of key type 14 (PCPACK_DIRECTORY; CITY_ARENA holds 68, every
// one with six unit planes), and section 6 of a district's scene (its "version" 6
// is the section number): u32 version 6, u32 count, then per record 0xA8
// bytes:
//   +0x00 char name[32]
//   +0x20 bit 0: nobody sinks inside it (0x54A29C -> 0x53CC90, the list that
//         0x52FE00 asks before WATER_TRIGGER drowns somebody). VERIFIED.
//   +0x24 6 planes (normal, distance) round the position
//   +0x84 min, +0x90 max of their box, +0x9C position
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "core/result.h"

namespace openusm::format {

inline constexpr std::uint32_t kMapTriggerResource = 14;

struct MapTrigger {
    std::string name;
    std::array<std::array<float, 4>, 6> planes{};
    std::array<float, 3> min{}, max{}, position{};
    bool dry = false;
    [[nodiscard]] bool contains(const std::array<float, 3>& point) const noexcept;
};

inline constexpr std::size_t kMapTriggerRecord = 0xA8;
// One record of kMapTriggerRecord bytes; false when its planes are not unit.
[[nodiscard]] bool read_map_trigger(const std::uint8_t* record, MapTrigger& out);
[[nodiscard]] Result<std::vector<MapTrigger>> parse_map_triggers(const std::uint8_t* data, std::size_t size);

}  // namespace openusm::format

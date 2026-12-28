#pragma once

// The ambient audio boxes of a district: generic resource type 12
// (audio_box_manager, SCN_AUDIO_BOX), read by PC 0x552610 and 0x54DC50.
//
// PCPACK_DIRECTORY, all 238 resources of the PC packs: 223 parse to their exact
// size and 15 are a bare 4-byte version word (no box). Layout, from the file
// start:
//   +0x00 u32 version; +0x40 collision tree; +0xA0 u32 size of the tree part
//   (relative to +4); +0xB0 one oriented box of 0x4C bytes per audio box:
//   u32 kind 8, center, three axis rows (+0x18), half extents (+0x3C).
//   After the tree: u32 n, n ambients of 0x44 bytes {kind, start, end, 0,
//   sound hash, ...}, u32 m, m records of 0x40 bytes {name[32], flags (bit 0:
//   exterior), count, pointer, first ambient index}.

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "core/result.h"
#include "core/retail_string_hash.h"

namespace openusm::format {

inline constexpr std::uint32_t kAudioBoxResource = 12;

// 0x510060 keeps the narrowest interval that holds the clock. Every one of the
// 559 shipped ambients is 43200..43200: the whole day.
struct AudioBoxAmbient {
    std::uint32_t start_seconds = 0, end_seconds = 0;
    RetailStringHash sound = 0;
};

struct AudioBox {
    std::string name;
    std::array<float, 3> center{};
    std::array<std::array<float, 3>, 3> axes{};
    std::array<float, 3> half_extents{};
    bool exterior = false;
    std::vector<AudioBoxAmbient> ambients;  // empty for 73 of the 632 boxes

    [[nodiscard]] bool contains(const std::array<float, 3>& point) const noexcept;
};

[[nodiscard]] Result<std::vector<AudioBox>> parse_audio_boxes(const std::uint8_t* data, std::size_t size);

}  // namespace openusm::format

#pragma once

// Scene-animation streams (PCPACK TL10 rows and SCNANIMS_PC.PAK): the
// PCANIM banks a real-time cutscene (IGC) plays. A stream has a rig table of
// 32-byte rows (first word: the rig identity, e.g. "camera", "panel",
// "page_camera", "morph", or a character skeleton) and a chain of packets,
// each a run of clips; every clip names the rig it drives.
//
// Layout recovered from the S01 IGC streams (rebased by PC 0x78D8D0) and
// checked on every stream of the PC corpus (tests/test_scene_stream.cpp).
// The rig-kind names below are the observed values; their meaning is the
// decoder that accepts them (pcanim_preview), not a retail enum.

#include <cstddef>
#include <cstdint>
#include <vector>

#include "core/result.h"

namespace openusm::format {

// Clip +0x2C values seen on the corpus, by the decoder that reads them.
inline constexpr std::uint32_t kSceneClipCamera = 0x10000u;     // decode_pcanim_camera
inline constexpr std::uint32_t kSceneClipPanel = 0x300u;        // decode_pcanim_panel
inline constexpr std::uint32_t kSceneClipRigid = 0x10200u;      // decode_pcanim_rigid_track / page
inline constexpr std::uint32_t kSceneClipCharacter = 0x10003u;  // character skeleton clip

struct SceneClip {
    std::size_t offset = 0;      // stream-relative start of the clip
    std::size_t size = 0;        // up to the next clip, or the packet end
    std::uint32_t instance = 0;  // +0x08: instance name hash (camera, prop, actor)
    std::size_t rig_index = 0;   // +0x28: row of the rig table
    std::uint32_t rig = 0;       // first word of that row
    std::uint32_t kind = 0;      // +0x2C
    std::uint32_t frames = 0;    // +0x50 for character clips (30 Hz samples), else 0
};

struct ScenePacket {
    std::size_t offset = 0;
    std::vector<SceneClip> clips;
    // Longest character clip of the packet (0 when it has none).
    [[nodiscard]] std::uint32_t character_frames() const noexcept;
};

struct SceneStream {
    std::vector<std::uint32_t> rigs;  // rig table, first word of each 32-byte row
    std::vector<ScenePacket> packets;
};

// Walks the header, the rig table and the packet chain with bounds checks.
// Clip payloads are not decoded here; pass {data+clip.offset, clip.size} to
// the pcanim_preview decoder for the clip's kind.
[[nodiscard]] Result<SceneStream> parse_scene_stream(const std::uint8_t* data, std::size_t size) noexcept;

}  // namespace openusm::format

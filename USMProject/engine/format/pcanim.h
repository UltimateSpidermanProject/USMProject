// PCANIM container metadata. Compressed animation data remains opaque.
// SOURCE_CODE: mod_pcanim_source.h; PCANIM_REAL_CORPUS: the read-only
// pcanim_hunt / pcanim_structure walkers. No retail code is linked.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "core/result.h"

namespace openusm::format {

inline constexpr std::uint32_t kPcanimMagic = 0x00010101u;

// Every offset is relative to the beginning of the supplied bank payload.
struct PcanimRange {
    std::size_t offset = 0;
    std::size_t size = 0;
};

struct PcanimName {
    std::uint32_t hash = 0;
    std::array<std::uint8_t, 28> raw_text{};
    // Bounded by raw_text, with no view into the parser's input image.
    [[nodiscard]] std::string_view text() const noexcept;
};

struct PcanimComponent {
    std::uint32_t relative_offset = 0;  // Relative to its directory.
    // First equivalent position in the sorted array, including aliases.
    std::size_t address_rank = 0;
    // Conservative bound: next strictly greater start IN THIS DIRECTORY,
    // or clip end. This is NOT a decoded bitstream length. Bounds from the
    // animation and pose directories can overlap. Aliases share a bound.
    PcanimRange bounds;
};

struct PcanimComponentDirectory {
    std::uint32_t relative_offset = 0;  // Relative to its clip.
    PcanimRange table;                 // Count word plus serialized offsets.
    // Serialized table order, not address order; duplicate starts survive.
    std::vector<PcanimComponent> components;
};

enum class PcanimClipForm { kCharacter, kGeneric, kPedestrian };

struct PcanimClip {
    PcanimRange range;           // Last clip ends at the exact supplied size.
    PcanimRange opaque_payload;  // Complete bytes after the common 0x40 header.
    std::array<std::uint32_t, 16> header_words{};
    PcanimName name;
    std::uint32_t next_relative = 0;
    std::uint32_t skeleton_index = 0;
    std::uint32_t version = 0;
    float duration = 0;
    PcanimClipForm form = PcanimClipForm::kCharacter;
    std::uint32_t frame_count = 0;  // Raw count, including serialized sentinels.
    // Character only. These are offset metadata, not component flag meanings.
    std::uint32_t flags_relative_offset = 0;
    // Character: animation, then pose. Generic/pedestrian expose the raw
    // frame count and leave their version-specific stream data opaque.
    std::array<PcanimComponentDirectory, 2> directories{};

    [[nodiscard]] bool has_no_pose_samples() const noexcept {
        return form == PcanimClipForm::kCharacter && frame_count == 0xffffffffu &&
            directories[0].components.empty() && directories[1].components.empty();
    }
};

struct PcanimBank {
    std::size_t payload_size = 0;
    std::array<std::uint32_t, 18> header_words{};
    PcanimName name;
    std::vector<PcanimName> skeletons;
    std::vector<PcanimClip> clips;
};

// Input is ONE explicitly selected, exactly bounded pristine TL ANIM_FILE=8
// payload, not a whole PCPACK or an arbitrary signature scan. The bank has no
// independent size word: passing a larger containing buffer changes the final
// clip's bound and cannot be detected from this format alone.
//
// Supports the three observed clip versions: 0x10003, 0x10200 and 0x500.
// Generic/pedestrian get common metadata, frame count and opaque payload bounds;
// their channel/block grammar is not validated. Unobserved 0x10002 is refused.
// Names must have nonzero hashes and printable ASCII text of 1..27 bytes plus
// NUL. Their raw tails survive; hash/text agreement is not imposed. Skeleton
// hashes must be unique; clip hash/name duplicates are retained.
//
// Reader resource limits (not universal format claims) match the evidence
// walkers: <=512 MiB, <=128 skeletons, <=65536 clips, <=4096 offsets/directory.
// No pointers into data survive. No codec, playback, parent lookup or winner.
[[nodiscard]] Result<PcanimBank> parse_pcanim(
    const std::uint8_t* data, std::size_t size) noexcept;

// Independent owning index over one metadata snapshot, preserving every clip
// position in chain order. Rebuild after changing/reordering the bank's clips.
// Text lookup is exact/case-sensitive; it does not assert retail name policy.
class PcanimClipIndex {
public:
    using Matches = std::vector<std::size_t>;
    PcanimClipIndex() = default;
    explicit PcanimClipIndex(const PcanimBank& bank);
    [[nodiscard]] const Matches& by_hash(std::uint32_t hash) const;
    [[nodiscard]] const Matches& by_name(std::string_view name) const;

private:
    std::unordered_map<std::uint32_t, Matches> hashes_;
    std::unordered_map<std::string, Matches> names_;
};

}  // namespace openusm::format

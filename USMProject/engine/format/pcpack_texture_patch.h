// Conservative texture editing shared by host tools and USMProject.
// SOURCE_CODE: uses the serialized-vector reader, never the heuristic scanner.
// No I/O or retail runtime dependency. A successful plan is NOT proof that a
// modified asset has been exercised in the original game.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "core/result.h"
#include "format/dds.h"

namespace openusm::format {

struct PcPackTexturePatch {
    std::size_t texture_row = 0;  // Ordinal in the TL type-1 vector, not a hash.
    std::uint32_t name_hash = 0;
    std::size_t payload_offset = 0;
    std::size_t payload_size = 0;
    std::size_t image_offset = 0;  // File-absolute; the only writable interval.
    std::size_t image_size = 0;
    std::size_t generic_texture_aliases = 0;
    ParsedDds dds{};
};

// Rejects directory/header overlap and overlaps with other resources. An exact
// generic type-6 view with the SAME name/offset/size is the same texture, not a
// separate resource; the plan reports its alias count. All TL aliases and other
// generic overlaps are refused. Duplicate names at disjoint extents
// are permitted, because selection is by explicit type-1 vector ordinal.
// V1 accepts power-of-two, legacy 2D DXT1/3/5 with exactly bounded image bytes;
// it deliberately rejects palettes, raw RGB, unknown tails and resized images.
[[nodiscard]] Result<PcPackTexturePatch> inspect_pcpack_texture_patch(
    const std::uint8_t* pack, std::size_t pack_size, std::size_t texture_row,
    std::string* reason = nullptr);

// Replacement must have matching dimensions, effective mip count and FOURCC.
// DDS editor flags/caps/reserved words are not installed: the ORIGINAL 128-byte
// header is preserved. Caller owns a writable COPY of the pack. Validation
// completes before any write; overlapping caller storage is supported.
[[nodiscard]] Result<PcPackTexturePatch> replace_pcpack_texture(
    std::uint8_t* pack_copy, std::size_t pack_size, std::size_t texture_row,
    const std::uint8_t* replacement, std::size_t replacement_size,
    std::string* reason = nullptr);

// Full byte comparison: same file size and identical bytes outside the planned
// image interval. Also validates the modified DDS with the USMProject reader.
// Returns the actual changed-byte count (zero is reported, never a visual pass).
[[nodiscard]] Result<std::size_t> verify_pcpack_texture_patch(
    const std::uint8_t* original, std::size_t original_size,
    const std::uint8_t* modified, std::size_t modified_size,
    std::size_t texture_row, std::string* reason = nullptr);

// Experimental growth path: append a normalized DDS at a 2048-byte boundary,
// keep the old payload intact and redirect only the selected TL row and exact
// same-name generic type-6 views. Compression and mip count stay unchanged;
// dimensions may change. Output is sector-padded for the PC streamer's read.
// No claim of a retail slot-budget or executable-version compatibility test.
[[nodiscard]] Result<std::vector<std::uint8_t>> relocate_pcpack_texture(
    const std::uint8_t* original, std::size_t original_size, std::size_t texture_row,
    const std::uint8_t* replacement, std::size_t replacement_size,
    std::string* reason = nullptr);

// Revalidates the redirected DDS and recomposes the permitted append/row edits
// from the original. Rejects any other byte or extent change. Returns appended
// DDS byte count; pixel decoding is the caller's separate compatibility check.
[[nodiscard]] Result<std::size_t> verify_pcpack_texture_relocation(
    const std::uint8_t* original, std::size_t original_size,
    const std::uint8_t* modified, std::size_t modified_size,
    std::size_t texture_row, std::string* reason = nullptr);

}  // namespace openusm::format

#include "format/pcpack_texture_patch.h"

#include <algorithm>
#include <cstring>
#include <limits>
#include <new>
#include <stdexcept>

#include "format/pcpack_directory.h"

namespace openusm::format {
namespace {

Error reject(std::string* reason, const char* text) {
    if (reason != nullptr) *reason = text;
    return Error::ValidationFailed;
}

std::uint32_t word(const std::uint8_t* p) {
    return std::uint32_t{p[0]} | (std::uint32_t{p[1]} << 8) |
           (std::uint32_t{p[2]} << 16) | (std::uint32_t{p[3]} << 24);
}

Result<ParsedDds> bounded_block_dds(const std::uint8_t* data, std::size_t size,
                                   std::string* reason) {
    if (data == nullptr || size < kDdsHeaderTotal) {
        return reject(reason, "DDS header is missing or truncated");
    }
    // Bound the loop before invoking the metadata parser, and require plain
    // legacy 2D caps for this editing path.
    if (word(data + 0x1C) > 33 || word(data + 0x70) != 0) {
        return reject(reason, "only a bounded legacy 2D mip chain is supported");
    }
    const auto parsed = parse_dds(data, size, size);
    if (!parsed) {
        if (reason != nullptr) *reason = std::string("DDS parse: ") + to_string(parsed.error());
        return parsed.error();
    }
    const auto& h = parsed->header;
    if (dds_bytes_per_block(h.block_format()) == 0 ||
        !is_power_of_two(h.dwWidth) || !is_power_of_two(h.dwHeight)) {
        return reject(reason, "v1 replacement supports power-of-two DXT1/DXT3/DXT5 only");
    }
    std::uint32_t max_levels = 1;
    for (auto dimension = std::max(h.dwWidth, h.dwHeight); dimension > 1; dimension /= 2) {
        ++max_levels;
    }
    if (h.mip_levels() > max_levels || parsed->validation.residual != 0) {
        return reject(reason, "DDS has an excessive mip count, a truncated image or an unknown tail");
    }
    return *parsed;
}

bool overlaps(std::uint64_t begin, std::uint64_t length,
              std::uint64_t other_begin, std::uint64_t other_length) {
    // The directory parser has already bounded every nonempty extent to size_t.
    return length != 0 && other_length != 0 &&
           begin < other_begin + other_length && other_begin < begin + length;
}

void put_word(std::vector<std::uint8_t>& bytes, std::size_t at, std::uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) bytes[at + i] = static_cast<std::uint8_t>(value >> (i * 8u));
}

}  // namespace

Result<PcPackTexturePatch> inspect_pcpack_texture_patch(
    const std::uint8_t* pack, std::size_t pack_size, std::size_t texture_row,
    std::string* reason) {
    if (reason != nullptr) reason->clear();
    const auto directory = parse_pcpack_directory(pack, pack_size);
    if (!directory) {
        if (reason != nullptr) *reason = std::string("PCPACK directory: ") + to_string(directory.error());
        return directory.error();
    }
    const TlDirectoryEntry* selected = nullptr;
    for (const auto& row : directory->tl_entries) {
        if (row.tl_type == 1 && row.vector_index == texture_row) selected = &row;
    }
    if (selected == nullptr) return reject(reason, "texture row not found in the declared type-1 vector");
    if (selected->payload_size == 0 || selected->payload_offset < directory->directory_end) {
        return reject(reason, "texture is empty or intersects pack/directory bytes");
    }
    std::size_t aliases = 0;
    for (const auto& other : directory->generic_entries) {
        if (overlaps(selected->payload_offset, selected->payload_size,
                     other.payload_offset, other.payload_size)) {
            // SOURCE_CODE: resource_key.h RESOURCE_KEY_TYPE_TEXTURE = 6.
            // PCPACK_DIRECTORY: independent vector audit measured 10,888 exact
            // same-name/type-6 texture views across 618 packs on 2026-11-13.
            // The enum domains remain distinct: this is an explicit adapter.
            if (other.key_type == 6 && other.name_hash == selected->name_hash &&
                other.payload_offset == selected->payload_offset &&
                other.payload_size == selected->payload_size) {
                ++aliases;
                continue;
            }
            return reject(reason, "texture overlaps a declared generic resource");
        }
    }
    for (const auto& other : directory->tl_entries) {
        if (other.record_offset != selected->record_offset &&
            overlaps(selected->payload_offset, selected->payload_size,
                     other.payload_offset, other.payload_size)) {
            return reject(reason, "texture aliases or overlaps another declared TL resource");
        }
    }
    const auto offset = static_cast<std::size_t>(selected->payload_offset);
    const auto dds = bounded_block_dds(pack + offset, selected->payload_size, reason);
    if (!dds) return dds.error();
    return PcPackTexturePatch{texture_row, selected->name_hash, offset,
        selected->payload_size, offset + kDdsHeaderTotal,
        dds->validation.expected_image_bytes, aliases, *dds};
}

Result<PcPackTexturePatch> replace_pcpack_texture(
    std::uint8_t* pack_copy, std::size_t pack_size, std::size_t texture_row,
    const std::uint8_t* replacement, std::size_t replacement_size, std::string* reason) {
    const auto target = inspect_pcpack_texture_patch(pack_copy, pack_size, texture_row, reason);
    if (!target) return target.error();
    const auto incoming = bounded_block_dds(replacement, replacement_size, reason);
    if (!incoming) return incoming.error();
    const auto& a = target->dds.header;
    const auto& b = incoming->header;
    if (a.dwWidth != b.dwWidth || a.dwHeight != b.dwHeight ||
        a.mip_levels() != b.mip_levels() || a.block_format() != b.block_format() ||
        target->image_size != incoming->validation.expected_image_bytes) {
        return reject(reason, "replacement dimensions, mip count or compression differ from the original");
    }
    // memmove also makes overlapping caller storage safe after validation.
    std::memmove(pack_copy + target->image_offset,
                 replacement + kDdsHeaderTotal, target->image_size);
    return *target;
}

Result<std::size_t> verify_pcpack_texture_patch(
    const std::uint8_t* original, std::size_t original_size,
    const std::uint8_t* modified, std::size_t modified_size,
    std::size_t texture_row, std::string* reason) {
    if (modified == nullptr || modified_size != original_size) {
        return reject(reason, "modified pack has a different size or missing bytes");
    }
    const auto target = inspect_pcpack_texture_patch(original, original_size, texture_row, reason);
    if (!target) return target.error();
    std::size_t changed = 0;
    for (std::size_t i = 0; i < original_size; ++i) {
        if (original[i] == modified[i]) continue;
        if (i < target->image_offset || i - target->image_offset >= target->image_size) {
            return reject(reason, "bytes outside the selected DDS image were changed");
        }
        ++changed;
    }
    const auto checked = inspect_pcpack_texture_patch(modified, modified_size, texture_row, reason);
    if (!checked) return checked.error();
    return changed;
}

Result<std::vector<std::uint8_t>> relocate_pcpack_texture(
    const std::uint8_t* original, std::size_t original_size, std::size_t texture_row,
    const std::uint8_t* replacement, std::size_t replacement_size, std::string* reason) {
    const auto target = inspect_pcpack_texture_patch(original, original_size, texture_row, reason);
    if (!target) return target.error();
    const auto incoming = bounded_block_dds(replacement, replacement_size, reason);
    if (!incoming) return incoming.error();
    if (target->dds.header.block_format() != incoming->header.block_format() ||
        target->dds.header.mip_levels() != incoming->header.mip_levels()) {
        return reject(reason, "relocation requires the original DXT format and mip count");
    }
    // TL size is 24 bits; signed PC stream lengths are at most INT32_MAX.
    constexpr std::uint64_t sector = 2048;
    constexpr std::uint64_t file_limit = 0x7FFFFFFFull;
    if (replacement_size > 0xFFFFFFu || original_size > file_limit) {
        return reject(reason, "DDS exceeds 24-bit TL size or pack exceeds signed PC read size");
    }
    const std::uint64_t begin = (static_cast<std::uint64_t>(original_size) + sector - 1) / sector * sector;
    const std::uint64_t end = (begin + replacement_size + sector - 1) / sector * sector;
    if (end > file_limit || end > std::numeric_limits<std::size_t>::max()) {
        return reject(reason, "relocated pack exceeds host or signed PC read bounds");
    }
    const auto directory = parse_pcpack_directory(original, original_size);
    if (!directory) return directory.error();
    if (begin < directory->directory_end || begin - directory->directory_end > 0xFFFFFFFFull) {
        return reject(reason, "relocated relative offset does not fit the directory field");
    }
    try {
        std::vector<std::uint8_t> output(static_cast<std::size_t>(end), 0);
        std::copy_n(original, original_size, output.data());
        const auto offset = static_cast<std::size_t>(begin);
        const auto relative = static_cast<std::uint32_t>(begin - directory->directory_end);
        // Preserve all original DDS header words except dimensions/top-mip
        // byte count. External editor flags/caps/reserved words stay excluded.
        std::copy_n(original + target->payload_offset, kDdsHeaderTotal, output.data() + offset);
        put_word(output, offset + 0x0C, incoming->header.dwHeight);
        put_word(output, offset + 0x10, incoming->header.dwWidth);
        const auto top_size = expected_block_image_bytes(incoming->header.dwWidth,
            incoming->header.dwHeight, 1, incoming->header.block_format());
        // The top mip fits within the already checked 24-bit DDS payload.
        put_word(output, offset + 0x14, static_cast<std::uint32_t>(top_size));
        std::copy_n(replacement + kDdsHeaderTotal, replacement_size - kDdsHeaderTotal,
                    output.data() + offset + kDdsHeaderTotal);
        for (const auto& row : directory->tl_entries) {
            if (row.tl_type != 1 || row.vector_index != texture_row) continue;
            put_word(output, row.record_offset + 4, (static_cast<std::uint32_t>(replacement_size) << 8) | 1u);
            put_word(output, row.record_offset + 8, relative);
        }
        for (const auto& row : directory->generic_entries) {
            if (row.key_type == 6 && row.name_hash == target->name_hash &&
                row.payload_offset == target->payload_offset && row.payload_size == target->payload_size) {
                put_word(output, row.record_offset + 8, relative);
                put_word(output, row.record_offset + 12, static_cast<std::uint32_t>(replacement_size));
            }
        }
        const auto checked = inspect_pcpack_texture_patch(output.data(), output.size(), texture_row, reason);
        if (!checked) return checked.error();
        return output;
    } catch (const std::bad_alloc&) { return Error::OutOfMemory; }
      catch (const std::length_error&) { return Error::OutOfMemory; }
}

Result<std::size_t> verify_pcpack_texture_relocation(
    const std::uint8_t* original, std::size_t original_size,
    const std::uint8_t* modified, std::size_t modified_size,
    std::size_t texture_row, std::string* reason) {
    const auto current = inspect_pcpack_texture_patch(modified, modified_size, texture_row, reason);
    if (!current) return current.error();
    const auto expected = relocate_pcpack_texture(original, original_size, texture_row,
        modified + current->payload_offset, current->payload_size, reason);
    if (!expected) return expected.error();
    if (expected->size() != modified_size || !std::equal(expected->begin(), expected->end(), modified)) {
        return reject(reason, "relocated pack differs outside permitted directory words, DDS or zero padding");
    }
    return current->payload_size;
}

}  // namespace openusm::format

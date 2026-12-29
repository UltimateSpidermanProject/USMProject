#include "format/pcpack_directory.h"

#include "format/resource_pack.h"

#include <new>

namespace openusm::format {
namespace {

struct VectorLayout {
    std::size_t stride;
    std::size_t alignment;
    std::uint8_t tl_type;  // Zero for the four non-TL vectors.
};

constexpr std::array<VectorLayout, kPcPackDirectoryVectorCount> kLayouts{{
    {4, 4, 0},    // parents
    {16, 8, 0},   // generic resource_locations
    {12, 8, 1},   // texture_locations
    {12, 8, 2},   // mesh_file_locations
    {12, 8, 3},   // mesh_locations
    {12, 8, 4},   // morph_file_locations
    {12, 8, 5},   // morph_locations
    {12, 8, 6},   // material_file_locations
    {12, 8, 7},   // material_locations
    {12, 8, 8},   // anim_file_locations
    {12, 8, 9},   // anim_locations
    {12, 8, 10},  // scene_anim_locations
    {12, 8, 11},  // skeleton_locations
    {32, 8, 0},   // groups; nonempty contents not implemented
    {12, 4, 0},   // field_70 pool
}};

// These accessors are used only inside the already bounded object/vector
// extents. Byte assembly makes host endianness and pointer alignment irrelevant.
std::uint16_t read_u16(const std::uint8_t* data) noexcept {
    return static_cast<std::uint16_t>(
        static_cast<std::uint16_t>(data[0]) |
        static_cast<std::uint16_t>(static_cast<std::uint16_t>(data[1]) << 8));
}

std::uint32_t read_u32(const std::uint8_t* data) noexcept {
    return static_cast<std::uint32_t>(data[0]) |
           (static_cast<std::uint32_t>(data[1]) << 8) |
           (static_cast<std::uint32_t>(data[2]) << 16) |
           (static_cast<std::uint32_t>(data[3]) << 24);
}

bool align_within(std::size_t value, std::size_t alignment,
                  std::size_t limit, std::size_t& aligned) noexcept {
    if (value > limit) return false;
    const std::size_t remainder = value % alignment;
    const std::size_t padding = remainder == 0 ? 0 : alignment - remainder;
    if (padding > limit - value) return false;
    aligned = value + padding;
    return true;
}

bool payload_in_file(std::uint64_t offset, std::uint32_t length,
                     std::size_t file_size) noexcept {
    // Both serialized summands were widened BEFORE rebasing. For zero-sized
    // identities no payload bytes are claimed and an invalid raw offset is
    // retained; do not conflate this with a nonempty out-of-file payload.
    if (length == 0) return true;
    const std::uint64_t limit = static_cast<std::uint64_t>(file_size);
    return offset <= limit && static_cast<std::uint64_t>(length) <= limit - offset;
}

}  // namespace

Result<PcPackDirectory> parse_pcpack_directory(
    const std::uint8_t* data, std::size_t size) noexcept {
    return parse_pcpack_directory_prefix(data,size,size);
}

Result<PcPackDirectory> parse_pcpack_directory_prefix(
    const std::uint8_t* data, std::size_t size, std::size_t file_size) noexcept {
    if (size > file_size) return Error::OffsetOutOfRange;
    const auto pack = parse_resource_pack_header(data, size);
    if (!pack) return pack.error();

    const std::size_t directory = pack->directory_offset;
    const std::size_t directory_end = pack->res_dir_mash_size;
    if (directory < kResourcePackHeaderSize || directory > size) {
        return Error::OffsetOutOfRange;
    }
    if (kGenericMashHeaderSize > size - directory) return Error::TruncatedInput;
    if (directory_end > size || directory_end < directory ||
        kGenericMashHeaderSize > directory_end - directory) {
        return Error::OffsetOutOfRange;
    }
    const auto mash = parse_resource_mash_header(data, size, directory);
    if (!mash) return mash.error();

    // All additions are preceded by subtraction bounds. This remains valid
    // when size_t is 32 bits and a serialized field approaches UINT32_MAX.
    const std::size_t object = directory + kGenericMashHeaderSize;
    if (kPcPackDirectoryObjectSize > size - object) return Error::TruncatedInput;
    if (kPcPackDirectoryObjectSize > directory_end - object) {
        return Error::OffsetOutOfRange;
    }
    const std::size_t object_end = object + kPcPackDirectoryObjectSize;
    if (mash->field_8 > directory_end - directory) return Error::OffsetOutOfRange;
    const std::size_t mash_end = directory + mash->field_8;
    if (mash_end < object_end) return Error::OffsetOutOfRange;
    if (!mash->safety_key_matches()) return Error::ValidationFailed;

    try {
        PcPackDirectory result;
        result.directory_offset = directory;
        result.directory_end = directory_end;
        result.mash_end = mash_end;
        // Initial padding, vector alignment/tails and two final tails are the
        // only ranges reported. Their bytes deliberately remain unclassified.
        result.unclassified_ranges.reserve(2 * kLayouts.size() + 3);
        std::size_t cursor = 0;
        if (!align_within(object_end, 8, mash_end, cursor)) {
            return Error::OffsetOutOfRange;
        }
        if (cursor > object_end) {
            result.unclassified_ranges.push_back({object_end, cursor});
        }

        for (std::size_t vector = 0; vector < kLayouts.size(); ++vector) {
            const auto& layout = kLayouts[vector];
            const std::size_t descriptor = object + vector * 8;
            const std::size_t count = read_u16(data + descriptor + 4);
            const auto shared = data[descriptor + 6];
            const auto from_mash = data[descriptor + 7];
            if (shared != 0 || from_mash != 1) return Error::ValidationFailed;

            std::size_t start = 0;
            if (!align_within(cursor, layout.alignment, mash_end, start) ||
                !align_within(start, 4, mash_end, start)) {
                return Error::OffsetOutOfRange;
            }
            if (count > (mash_end - start) / layout.stride) {
                return Error::OffsetOutOfRange;
            }
            const std::size_t end = start + count * layout.stride;
            if (start > cursor) result.unclassified_ranges.push_back({cursor, start});
            result.vectors[vector] = {start, end, count};

            if (vector == 1) {
                result.generic_entries.reserve(count);
                for (std::size_t index = 0; index < count; ++index) {
                    const std::size_t at = start + index * layout.stride;
                    const auto raw_size = read_u32(data + at + 12);
                    // Avoid an implementation-defined unsigned-to-signed cast.
                    if ((raw_size & 0x80000000u) != 0) return Error::NegativeSize;
                    const auto relative = read_u32(data + at + 8);
                    const std::uint64_t absolute =
                        static_cast<std::uint64_t>(pack->res_dir_mash_size) +
                        static_cast<std::uint64_t>(relative);
                    if (!payload_in_file(absolute, raw_size, file_size)) {
                        return Error::OffsetOutOfRange;
                    }
                    result.generic_entries.push_back({
                        read_u32(data + at), read_u32(data + at + 4), relative,
                        absolute, raw_size, at, index});
                }
            } else if (layout.tl_type != 0) {
                for (std::size_t index = 0; index < count; ++index) {
                    const std::size_t at = start + index * layout.stride;
                    const auto packed = read_u32(data + at + 4);
                    const auto type = static_cast<std::uint8_t>(packed & 0xFFu);
                    if (type != layout.tl_type) return Error::ValidationFailed;
                    const auto length = packed >> 8;
                    const auto relative = read_u32(data + at + 8);
                    const std::uint64_t absolute =
                        static_cast<std::uint64_t>(pack->res_dir_mash_size) +
                        static_cast<std::uint64_t>(relative);
                    if (!payload_in_file(absolute, length, file_size)) {
                        return Error::OffsetOutOfRange;
                    }
                    result.tl_entries.push_back({read_u32(data + at), type, relative,
                                                 absolute, length, at, index});
                }
            } else if (vector == 13 && count != 0) {
                // Nested group vectors and variable tails are not described by
                // this fixed cursor. Refuse them, as the evidence generator does.
                return Error::ValidationFailed;
            }

            if (!align_within(end, 4, mash_end, cursor)) {
                return Error::OffsetOutOfRange;
            }
            if (cursor > end) result.unclassified_ranges.push_back({end, cursor});
        }

        result.cursor_end = cursor;
        if (cursor < mash_end) result.unclassified_ranges.push_back({cursor, mash_end});
        if (mash_end < directory_end) {
            result.unclassified_ranges.push_back({mash_end, directory_end});
        }
        return result;
    } catch (const std::bad_alloc&) {
        return Error::OutOfMemory;
    }
}

}  // namespace openusm::format

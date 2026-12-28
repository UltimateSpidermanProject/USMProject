// DDS adapter for one explicitly selected serialized TL texture row.
// SOURCE_CODE: tlresource_location.h assigns TLRESOURCE_TYPE_TEXTURE = 1.
// The label selects this adapter; only parse_dds establishes DDS contents.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "format/pcpack_payload.h"
#include "resource/texture.h"

namespace openusm::resource {

enum class DirectoryTextureNameStatus {
    kNotProvided,
    kMissing,
    kResolved,
    // Global property only: the old dictionary API cannot identify which
    // requested hashes conflict. Never use its first candidate in this state.
    kDictionaryHasConflicts,
};

struct DirectoryTextureView {
    format::TlDirectoryEntry row{};  // Copied metadata, no invented ResourceId.
    format::ParsedDds dds{};
    format::PcPackPayloadView payload{};  // Borrowed from caller's image.
    std::string name;                     // Owned, independent of dictionary.
    DirectoryTextureNameStatus name_status = DirectoryTextureNameStatus::kNotProvided;

    [[nodiscard]] bool named() const noexcept { return !name.empty(); }
    [[nodiscard]] std::uint32_t width() const noexcept { return dds.header.dwWidth; }
    [[nodiscard]] std::uint32_t height() const noexcept { return dds.header.dwHeight; }
};

// No lookup or winner selection. Caller supplies the TL row from this image.
// GenericDirectoryEntry deliberately has no overload/conversion here.
// The payload stays valid only while its backing image remains alive at the
// same address. The row, DDS metadata, and resolved name are owned copies.
// Wrong TL type => ValidationFailed; size0 => TruncatedInput (valid metadata,
// no DDS bytes). Bounds and DDS errors propagate without fallback textures.
// Optional naming never invalidates successfully parsed DDS bytes: an absent
// name or a globally conflicting dictionary leaves it unnamed with a status.
[[nodiscard]] inline Result<DirectoryTextureView> parse_directory_texture(
    const std::uint8_t* image, std::size_t image_size,
    const format::TlDirectoryEntry& row, const TextureDictionary* dictionary = nullptr) {
    if (row.tl_type != 1) return Error::ValidationFailed;
    const auto payload = format::pcpack_payload_view(image, image_size, row);
    if (!payload) return payload.error();
    if (payload->empty()) return Error::TruncatedInput;
    const auto parsed = format::parse_dds(payload->data, payload->size, payload->size);
    if (!parsed) return parsed.error();

    DirectoryTextureView texture;
    texture.row = row;
    texture.payload = *payload;
    texture.dds = *parsed;
    if (dictionary != nullptr) {
        if (dictionary->conflict_count() != 0) {
            texture.name_status = DirectoryTextureNameStatus::kDictionaryHasConflicts;
        } else {
            const auto name = dictionary->name(row.name_hash);
            if (name.empty()) {
                texture.name_status = DirectoryTextureNameStatus::kMissing;
            } else {
                texture.name.assign(name);
                texture.name_status = DirectoryTextureNameStatus::kResolved;
            }
        }
    }
    return texture;
}

}  // namespace openusm::resource

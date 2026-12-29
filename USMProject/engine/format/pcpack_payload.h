// Borrowed access to payload bytes of vector-validated PCPACK rows.
// This checks memory bounds, not resource selection or payload semantics.
#pragma once

#include <cstddef>
#include <cstdint>

#include "format/pcpack_directory.h"

namespace openusm::format {

// Owns no bytes. The image's backing storage must remain alive at the same
// address while this view is used. Destruction or reallocation invalidates it.
// Empty rows always produce {nullptr, 0}, not an image-relative pointer.
struct PcPackPayloadView {
    const std::uint8_t* data = nullptr;
    std::size_t size = 0;

    [[nodiscard]] bool empty() const noexcept { return size == 0; }
};

namespace detail {

inline Result<PcPackPayloadView> pcpack_payload_span(
    const std::uint8_t* image, std::size_t image_size,
    std::uint64_t offset, std::uint32_t size) noexcept {
    // Zero-sized entries carry metadata only. Their raw offset need not name
    // storage: do not narrow it, add it to a pointer, or require an image.
    if (size == 0) return PcPackPayloadView{};
    if (image == nullptr) return Error::TruncatedInput;

    const std::uint64_t limit = image_size;
    if (offset > limit || std::uint64_t{size} > limit - offset) {
        return Error::OffsetOutOfRange;
    }
    // Both conversions are now bounded by the caller's size_t image extent.
    return PcPackPayloadView{image + static_cast<std::size_t>(offset),
                             static_cast<std::size_t>(size)};
}

}  // namespace detail

// The caller supplies a row from this same image, normally obtained through
// parse_pcpack_directory. Bounds are rechecked even for previously parsed rows
// (e.g. after the image was shortened). Image must really span image_size bytes.
// payload_offset is already file-absolute: payload_relative is never added.
// Identity, row ownership and payload format are not revalidated here.
[[nodiscard]] inline Result<PcPackPayloadView> pcpack_payload_view(
    const std::uint8_t* image, std::size_t image_size,
    const GenericDirectoryEntry& row) noexcept {
    return detail::pcpack_payload_span(image, image_size, row.payload_offset,
                                       row.payload_size);
}

[[nodiscard]] inline Result<PcPackPayloadView> pcpack_payload_view(
    const std::uint8_t* image, std::size_t image_size,
    const TlDirectoryEntry& row) noexcept {
    return detail::pcpack_payload_span(image, image_size, row.payload_offset,
                                       row.payload_size);
}

}  // namespace openusm::format

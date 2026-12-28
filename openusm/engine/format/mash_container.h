// ---------------------------------------------------------------------------
// openusm - MashContainer
//
// L1/L2 boundary over one generic mash container inside a loaded image.
//
// WHAT THIS IS. A NON-OWNING, BOUNDED VIEW: the header at `offset` has been
// parsed and validated (see parse_generic_mash_header), and the payload extent
// `[offset + 0x10, offset + field_8)` is known to lie inside the image. All
// reads go through ByteReader, so a caller cannot walk past the payload by
// arithmetic alone -- the boundary enforces itself.
//
// WHAT THIS IS NOT. It does not decode stream tokens. A mash STREAM is a
// sequence of records whose token vocabulary depends on the U7 substitution
// table (PS2* -> pc*), which has not been recovered. This class therefore stops
// at the last proven structural boundary: it hands out raw byte ranges and
// preserves raw token values, and records L3 as BLOCKED_BY_U7. There is no
// token enum, no guessed name and no frequency label anywhere in this file.
// A future decoder can consume payload() / slice() output without reparsing,
// because those views carry the exact bytes plus the offset they came from.
//
// OWNERSHIP. The container borrows `image`; the caller keeps the image alive
// (and unmodified) for as long as the container or any ByteReader obtained
// from it is in use. This mirrors ByteReader's own contract and avoids a
// second file/ownership abstraction: pack loading already owns the bytes.
//
// NO GPU DEPENDENCY. Pure byte arithmetic -- usable from tests with no D3D9,
// OpenGL or runtime.
// ---------------------------------------------------------------------------
#pragma once

#include <cstddef>
#include <cstdint>

#include "core/byte_reader.h"
#include "core/result.h"
#include "format/generic_mash_header.h"

namespace openusm::mash {

class MashContainer {
public:
    // Parses and validates the header at `offset`, then bounds the payload.
    // Returns the same Error taxonomy as parse_generic_mash_header; a container
    // is only ever constructed from a successful parse.
    [[nodiscard]] static Result<MashContainer> open(
        const std::uint8_t* image,
        std::size_t image_size,
        std::size_t offset) noexcept;

    // The validated header, by value.
    [[nodiscard]] const GenericMashHeader& header() const noexcept {
        return header_;
    }

    // Byte offset of this container's header inside the image.
    [[nodiscard]] std::size_t header_offset() const noexcept {
        return header_offset_;
    }

    // Byte offset of the first payload byte inside the image
    // (= header_offset + 0x10).
    [[nodiscard]] std::size_t payload_offset() const noexcept {
        return header_offset_ + kGenericMashHeaderSize;
    }

    // Payload length in bytes (= field_8 - 0x10, validated non-negative).
    [[nodiscard]] std::size_t payload_size() const noexcept {
        return payload_size_;
    }

    // One past the last byte of this container inside the image
    // (= header_offset + field_8).
    [[nodiscard]] std::size_t extent_end() const noexcept {
        return header_offset_ + payload_size_ + kGenericMashHeaderSize;
    }

    // Zero-copy view over the whole payload, positioned at its start. The
    // view is bounded to the payload; it cannot be advanced past it.
    [[nodiscard]] ByteReader payload() const noexcept {
        if (image_ == nullptr) return ByteReader();
        return ByteReader(image_ + payload_offset(), payload_size_);
    }

    // Exact-bounded sub-range of the payload: [rel_offset, rel_offset+length),
    // expressed RELATIVE TO THE PAYLOAD START so that a caller reasoning about
    // stream layout never has to add the header offset by hand.
    //   rel_offset > payload_size            -> OffsetOutOfRange
    //   rel_offset + length > payload_size   -> TruncatedInput
    //   image == nullptr (unreachable: construction is private and open()
    //     rejects a null image)               -> ReadFailed
    //   length == 0 at payload_size          -> Ok, empty reader (end==end)
    // The length check is `length > payload_size - rel_offset`, evaluated
    // only after the containment check above, so it cannot overflow at any
    // width -- `slice(1, SIZE_MAX)` is TruncatedInput, not a SIZE_MAX reader.
    [[nodiscard]] Result<ByteReader> slice(
        std::size_t rel_offset,
        std::size_t length) const noexcept;

    // Image size this container was bounded against, so a caller can measure
    // coverage (`extent_end() <= image_size()`) without keeping its own copy
    // of the number. Part of the raw information a future decoder needs.
    [[nodiscard]] std::size_t image_size() const noexcept {
        return image_size_;
    }

    // True when the image pointer was usable at open() time. Construction is
    // private and open() rejects a null image, so every container a caller can
    // hold reports true -- and a moved-from container still carries its image
    // pointer, so a moved-from object reports true as well. The check exists
    // so payload() and header_bytes() have a TOTAL answer (an empty reader /
    // nullptr) instead of undefined pointer arithmetic if that ever changes.
    [[nodiscard]] bool valid() const noexcept { return image_ != nullptr; }

    // Raw header bytes as they appear in the image, for callers that need to
    // hand the same 0x10 bytes to another decoder without reparsing.
    [[nodiscard]] const std::uint8_t* header_bytes() const noexcept {
        return image_ == nullptr ? nullptr : image_ + header_offset_;
    }

private:
    MashContainer() = default;

    const std::uint8_t* image_ = nullptr;
    std::size_t image_size_ = 0;
    std::size_t header_offset_ = 0;
    std::size_t payload_size_ = 0;
    GenericMashHeader header_{};
};

}  // namespace openusm::mash

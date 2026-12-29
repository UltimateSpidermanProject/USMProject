// ---------------------------------------------------------------------------
// openusm - MashContainer
//
// L1/L2 boundary over one generic mash container inside a loaded image.
//
// open() is a thin, deliberate composition: the validation order lives in ONE
// place (parse_generic_mash_header) and this file never re-states it. A
// container that fails to open therefore carries exactly the error the parse
// produced -- there is no second, slightly different error taxonomy to keep in
// sync and no path that accepts a header the parse would have rejected.
//
// No retail calls, no file I/O, no allocation: the container is a non-owning
// view of bytes somebody else already loaded (a pack image, a test fixture).
// No token decoding happens here either -- see mash_container.h: L3 is
// BLOCKED_BY_U7 and the raw token values travel untouched through slice().
// ---------------------------------------------------------------------------
#include "format/mash_container.h"

#include <utility>

namespace openusm::mash {

Result<MashContainer> MashContainer::open(const std::uint8_t* image,
                                          std::size_t image_size,
                                          std::size_t offset) noexcept {
    // Step 1: the bounded parse. Null image, offset containment, 0x10
    // truncation, negative payload size, extent beyond the image and the
    // safety-key compare are checked HERE and only here, in that order
    // (see generic_mash_header.h for the contract).
    auto parsed = parse_generic_mash_header(image, image_size, offset);
    if (!parsed) return parsed.error();

    const GenericMashHeader& header = parsed.value();

    // Step 2: re-derive the payload length from the validated header so the
    // field the container stores is the same value the extent invariant was
    // checked against, rather than a second figure computed its own way. It
    // cannot fail on a header that parsed -- the parse consulted payload_size()
    // before accepting it -- but reading it through its Result is the only
    // honest way to do so: silently ignoring the error would fork the contract.
    auto payload_size = header.payload_size();
    if (!payload_size) return payload_size.error();

    MashContainer c;
    c.image_ = image;
    c.image_size_ = image_size;
    c.header_offset_ = offset;
    c.payload_size_ = payload_size.value();
    c.header_ = header;
    return c;
}

Result<ByteReader> MashContainer::slice(std::size_t rel_offset,
                                        std::size_t length) const noexcept {
    // Bounds first, in the order documented in mash_container.h.
    //
    // The overflow check is a SUBTRACTION made after containment, never an
    // addition. `rel_offset > payload_size_` above makes
    // `payload_size_ - rel_offset` well defined, so comparing `length`
    // against it cannot wrap at any width. The obvious spelling
    // `rel_offset + length > payload_size_` CAN wrap: `length` is
    // caller-supplied, and on a 64-bit build `std::size_t` IS `std::uint64_t`
    // -- `slice(1, SIZE_MAX)` would compute end == 0 and hand back a reader
    // claiming SIZE_MAX bytes over a payload of a few hundred. A uint64_t
    // widening only protects the 32-bit case; this form protects both.
    if (rel_offset > payload_size_) return Error::OffsetOutOfRange;
    if (length > payload_size_ - rel_offset) return Error::TruncatedInput;

    // Total-answer guard: unreachable for any container a caller can hold
    // (construction is private and open() rejects a null image, and a
    // moved-from container still carries its image pointer), so the bounds
    // above are already sufficient. Kept so slice() can never perform pointer
    // arithmetic on a null base even if a future constructor path admits one.
    if (image_ == nullptr) return Error::ReadFailed;

    // Zero-copy: the reader aliases the image. No byte is copied, so a future
    // decoder can hand the same range to another consumer without reparsing.
    return ByteReader(image_ + payload_offset() + rel_offset, length);
}

}  // namespace openusm::mash

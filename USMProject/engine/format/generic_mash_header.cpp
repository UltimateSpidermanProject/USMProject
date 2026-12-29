#include "format/generic_mash_header.h"

#include <cstring>
#include <utility>

namespace openusm::mash {

Result<std::size_t> GenericMashHeader::payload_size() const noexcept {
    if (field_8 < static_cast<std::int32_t>(sizeof(*this))) {
        return Error::NegativeSize;
    }
    return static_cast<std::size_t>(field_8) - sizeof(*this);
}

const std::uint8_t* GenericMashHeader::get_mash_data() const noexcept {
    // A detached header can describe an address outside its own allocation.
    const auto base = reinterpret_cast<std::uintptr_t>(this);
    const auto displacement = static_cast<std::uintptr_t>(field_8);
    return reinterpret_cast<const std::uint8_t*>(base + displacement);
}

std::uint8_t* GenericMashHeader::get_mash_data() noexcept {
    return const_cast<std::uint8_t*>(std::as_const(*this).get_mash_data());
}

Result<GenericMashHeader> parse_generic_mash_header(
    const std::uint8_t* image, std::size_t image_size, std::size_t offset) noexcept {
    if (!image) return Error::ReadFailed;
    if (offset > image_size) return Error::OffsetOutOfRange;

    const auto available = image_size - offset;
    if (available < kGenericMashHeaderSize) return Error::TruncatedInput;

    GenericMashHeader header;
    std::memcpy(&header, image + offset, sizeof(header));
    const auto bytes = header.payload_size();
    if (!bytes) return bytes.error();
    if (*bytes > available - sizeof(header)) return Error::OffsetOutOfRange;
    if (header.safety_key != header.generate_safety_key()) return Error::ValidationFailed;
    return header;
}

}  // namespace openusm::mash

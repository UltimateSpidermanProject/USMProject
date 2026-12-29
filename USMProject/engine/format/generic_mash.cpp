#include "format/generic_mash.h"

#include <cstring>

namespace openusm::mash {

void rebase(std::uint8_t*& cursor, std::uint32_t alignment) noexcept {
    if (!cursor || !alignment) return;
    const auto residue = reinterpret_cast<std::uintptr_t>(cursor) % alignment;
    if (residue) cursor += alignment - residue;
}

Result<GenericMashParse> parse_generic_mash_init(
    GenericMashHeader*& header, void* image, std::uint32_t struct_size,
    const std::uint32_t* vtables, const std::uint32_t* sizes,
    std::uint32_t entries, std::uint32_t base_size,
    const GenericMashHeader* external) noexcept {
    const auto* record = external ? external : header;
    if (!image || !record) return Error::ReadFailed;

    const auto length = record->payload_size();
    if (!length) return length.error();

    // Validate every displacement before modifying caller-owned bytes.
    const bool classed = record->is_flagged(kFlagClassed);
    std::uint32_t prefix = struct_size;
    std::uint32_t tag = 0;
    if (classed) {
        if (!vtables || !sizes || !entries || base_size < sizeof(tag)) {
            return Error::ValidationFailed;
        }
        const auto id = record->get_class_id();
        if (id >= entries) return Error::UnknownClassId;
        if (*length < sizeof(tag)) return Error::TruncatedInput;
        tag = vtables[id];
        prefix = sizes[id];
    }
    if (prefix > *length) return Error::TruncatedInput;

    auto* object = static_cast<std::uint8_t*>(image);
    AlignedBuffer owner;
    const bool copy = !external && record->is_flagged(kFlagInUse);
    if (external) {
        // The output parameter is mutable for compatibility. Leave the record intact.
        header = const_cast<GenericMashHeader*>(external);
    } else if (copy) {
        auto block = AlignedBuffer::allocate(*length, 16);
        if (!block) return block.error();
        owner = std::move(block).value();
        if (*length) std::memcpy(owner.data(), object + sizeof(*record), *length);
        object = owner.data();
    } else {
        object += sizeof(*record);
        header->field_4 |= kFlagInUse;
    }

    if (classed) std::memcpy(object, &tag, sizeof(tag));
    // Even when the object was copied, shared data stays in the original image.
    GenericMashDataPtrs cursors{prefix ? object + prefix : object, header->get_mash_data()};
    return GenericMashParse{object, copy, cursors, std::move(owner)};
}

}  // namespace openusm::mash

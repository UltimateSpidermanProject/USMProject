#include "format/mash_info_struct.h"

#include <atomic>
#include <cstring>

namespace openusm::mash {
namespace {
std::atomic<bool> packer_enabled{false};
}

void MashInfoStruct::set_is_packer(bool enabled) noexcept {
    packer_enabled.store(enabled, std::memory_order_relaxed);
}

bool MashInfoStruct::is_packer() noexcept {
    return packer_enabled.load(std::memory_order_relaxed);
}

void MashInfoStruct::advance_buffer(std::int32_t count) noexcept {
    if (count > 0 && count <= bytes_remaining()) {
        offset_ += count;
    }
}

Result<std::int32_t> MashInfoStruct::padding(std::int32_t alignment) const noexcept {
    if (size_ < 0) return Error::NegativeSize;

    if (alignment == 0) {
        // A final partial word of fill remains part of the next read.
        auto end = offset_;
        while (end < size_ && data_[end] == kPackerFillByte) ++end;
        end -= end % 4;
        if (end < offset_) return Error::MisalignedOffset;
        return end - offset_;
    }

    if (alignment < 0 || (alignment & (alignment - 1)) != 0) {
        return Error::MisalignedOffset;
    }
    const auto address = reinterpret_cast<std::uintptr_t>(data_ + offset_);
    const auto mask = static_cast<std::uintptr_t>(alignment - 1);
    return static_cast<std::int32_t>((0u - address) & mask);
}

Result<std::uint8_t*> MashInfoStruct::read_from_buffer(std::int32_t count,
                                                       std::int32_t alignment) {
    if (!data_) return Error::ReadFailed;
    if (count < 0) return Error::NegativeSize;
    const auto gap = padding(alignment);
    if (!gap) return gap.error();
    if (count > bytes_remaining() - *gap) return Error::TruncatedInput;

    // Commit only after both the padding and the requested bytes fit.
    if (alignment && *gap && is_packer()) {
        std::memset(data_ + offset_, kPackerFillByte, static_cast<std::size_t>(*gap));
    }
    auto* first = data_ + offset_ + *gap;
    offset_ += *gap + count;
    return first;
}

Result<std::int32_t> MashInfoStruct::align_buffer(std::int32_t alignment) {
    if (!data_) return Error::ReadFailed;
    if (alignment == 0) return Error::MisalignedOffset;
    const auto before = offset_;
    const auto aligned = read_from_buffer(0, alignment);
    if (!aligned) return aligned.error();
    return offset_ - before;
}

Result<void> MashInfoStruct::deductive_align_buffer() {
    const auto aligned = read_from_buffer(0, 0);
    if (!aligned) return aligned.error();
    return Ok{};
}

}  // namespace openusm::mash

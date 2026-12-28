#include "aligned_buffer.h"

#include <cstdlib>
#include <new>

#include "core/log.h"

namespace openusm {

std::size_t next_power_of_two(std::size_t value) noexcept {
    if (value <= 1) return 1;
    if (value > (static_cast<std::size_t>(1) << (sizeof(std::size_t) * 8 - 1))) {
        return 0;  // would overflow
    }
    --value;
    for (std::size_t shift = 1; shift < sizeof(std::size_t) * 8; shift <<= 1) {
        value |= value >> shift;
    }
    return value + 1;
}

Result<AlignedBuffer> AlignedBuffer::allocate(std::size_t size,
                                              std::size_t alignment) {
    const std::size_t align = next_power_of_two(alignment);
    if (align == 0) return Error::BadSize;

    AlignedBuffer out;
    out.alignment_ = align;
    out.size_ = size;

    // size 0 -> null ptr, size_ stays 0: callers that asked for nothing get
    // nothing, and is_aligned() treats null as trivially aligned.
    if (size == 0) return out;

    // Over-allocate by `align` bytes so an aligned interior pointer always fits,
    // then align up. `origin_` is kept so release() can give the allocator back
    // exactly what it handed out.
    const std::size_t slack = align - 1;
    if (size > static_cast<std::size_t>(-1) - slack) {
        return Error::BadSize;  // would overflow
    }
    const std::size_t raw_size = size + slack;

    void* raw = ::operator new(raw_size, std::nothrow);
    if (raw == nullptr) {
        // %lu + unsigned long is lossless for std::size_t on both targets, and
        // unlike %zu it survives the MSVCRT printf dialect MinGW uses here.
        OPENUSM_ERROR("AlignedBuffer: operator new(%lu) failed",
                      static_cast<unsigned long>(raw_size));
        return Error::OutOfMemory;
    }

    const auto base = reinterpret_cast<std::uintptr_t>(raw);
    const auto aligned = (base + slack) & ~static_cast<std::uintptr_t>(slack);

    out.origin_ = raw;
    out.ptr_ = reinterpret_cast<std::uint8_t*>(aligned);
    out.size_ = size;
    out.alignment_ = align;
    return out;
}

void AlignedBuffer::release() noexcept {
    if (origin_ != nullptr) {
        ::operator delete(origin_);
        origin_ = nullptr;
    }
    ptr_ = nullptr;
    size_ = 0;
}

}  // namespace openusm
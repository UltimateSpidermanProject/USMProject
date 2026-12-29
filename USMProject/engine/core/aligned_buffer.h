// ---------------------------------------------------------------------------
// openusm - AlignedBuffer
//
// Owns a power-of-two-aligned byte block. Replaces the retail
// `arch_memalign(Alignment, Size)` / `mem_freealign(ptr)` pair, which in the
// decompiled tree is a call THROUGH to the retail executable's MSVCR71 heap:
//
//     src/memory.cpp:  return (void *) CDECL_CALL(0x005357B0, Alignment, Size);
//     src/memory.cpp:  CDECL_CALL(0x0058EC80, Memory);   // mem_freealign
//
// That is a hard dependency on retail memory and therefore cannot be carried
// into openusm. The *contract* is what matters and is preserved exactly:
// aligned allocation, and a matching free that must use the same allocator.
//
// The allocation failure policy differs from retail on purpose: retail asserts
// ("Out of memory?  Prepare to crash.\""), openusm returns Error::OutOfMemory.
// ---------------------------------------------------------------------------
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "core/result.h"

namespace openusm {

class AlignedBuffer {
public:
    AlignedBuffer() = default;

    // `alignment` is rounded up to the next power of two, minimum 1.
    static Result<AlignedBuffer> allocate(std::size_t size,
                                         std::size_t alignment = 16);

    [[nodiscard]] std::uint8_t* data() noexcept { return ptr_; }
    [[nodiscard]] const std::uint8_t* data() const noexcept { return ptr_; }
    [[nodiscard]] std::size_t size() const noexcept { return size_; }
    [[nodiscard]] std::size_t alignment() const noexcept { return alignment_; }
    [[nodiscard]] bool empty() const noexcept { return ptr_ == nullptr; }

    // True when `data()` actually satisfies the requested alignment. Useful as a
    // self-check in tests, since std::vector's allocator only honours
    // alignof(T) and we need explicit alignment.
    [[nodiscard]] bool is_aligned() const noexcept {
        return ptr_ == nullptr ||
               (reinterpret_cast<std::uintptr_t>(ptr_) &
                (alignment_ - 1)) == 0;
    }

    void release() noexcept;

    AlignedBuffer(AlignedBuffer&& other) noexcept { swap(other); }
    AlignedBuffer& operator=(AlignedBuffer&& other) noexcept {
        if (this != &other) {
            release();
            swap(other);
        }
        return *this;
    }
    AlignedBuffer(const AlignedBuffer&) = delete;
    AlignedBuffer& operator=(const AlignedBuffer&) = delete;

    ~AlignedBuffer() { release(); }

private:
    void swap(AlignedBuffer& other) noexcept {
        std::swap(ptr_, other.ptr_);
        std::swap(origin_, other.origin_);
        std::swap(size_, other.size_);
        std::swap(alignment_, other.alignment_);
    }

    // `origin_` is the pointer that came back from the allocator. `ptr_` is the
    // aligned interior pointer handed to callers, and is derived from it. They
    // are equal only when the allocator happened to satisfy the alignment.
    //
    // std::aligned_alloc is deliberately not used: it is absent from the
    // MinGW-w64 CRT that targets this project (GCC 10 / MSVCR71) and its
    // "size must be a multiple of alignment" requirement is a footgun. The
    // over-allocate-and-align-up scheme below works identically on MSVC, GCC,
    // Clang and MinGW, and release() always returns `origin_`, so the pairing is
    // correct by construction.
    void* origin_ = nullptr;
    std::uint8_t* ptr_ = nullptr;
    std::size_t size_ = 0;
    std::size_t alignment_ = 16;
};

// Rounds `value` up to the next power of two (1 for 0). Returns 0 on overflow.
[[nodiscard]] std::size_t next_power_of_two(std::size_t value) noexcept;

}  // namespace openusm
#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <utility>

#include "core/aligned_buffer.h"
#include "core/result.h"
#include "format/generic_mash_header.h"

namespace openusm::mash {

inline constexpr std::uint32_t kMashVTable = 0x7ACE5BADu;
inline constexpr std::uint8_t kMashVTableVal[] = {0xAD, 0x5B, 0xCE, 0x7A};

void rebase(std::uint8_t*& cursor, std::uint32_t alignment) noexcept;

// Both cursors are borrowed. The caller must check the extent of each span.
struct GenericMashDataPtrs {
    std::uint8_t* field_0 = nullptr;
    std::uint8_t* field_4 = nullptr;

    template <typename T>
    T* get(std::uint32_t count = 1) noexcept {
        return take<T>(field_0, count);
    }

    template <typename T>
    T* get_from_shared(std::uint32_t count = 1) noexcept {
        return take<T>(field_4, count);
    }

private:
    template <typename T>
    static T* take(std::uint8_t*& cursor, std::uint32_t count) noexcept {
        if (!cursor || count > (std::numeric_limits<std::size_t>::max)() / sizeof(T)) {
            return nullptr;
        }
        auto* start = std::exchange(cursor, cursor + count * sizeof(T));
        return reinterpret_cast<T*>(start);
    }
};

struct GenericMashParse {
    void* object = nullptr;
    bool allocated_mem = false;
    GenericMashDataPtrs ptrs{};
    AlignedBuffer owner;

    void release() noexcept { *this = GenericMashParse{}; }
};

// The caller supplies a writable image covering the declared extent. With an
// external header, image starts at the first payload byte.
[[nodiscard]] Result<GenericMashParse> parse_generic_mash_init(
    GenericMashHeader*& header, void* image, std::uint32_t struct_size,
    const std::uint32_t* vtables, const std::uint32_t* sizes,
    std::uint32_t entries, std::uint32_t base_size,
    const GenericMashHeader* external = nullptr) noexcept;

}  // namespace openusm::mash

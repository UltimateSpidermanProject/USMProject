#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>

#include "core/result.h"

namespace openusm::mash {

inline constexpr std::uint8_t kPackerFillByte = 0xA1;

class MashInfoStruct {
public:
    MashInfoStruct(std::uint8_t* data, std::int32_t size) noexcept
        : data_(data), size_(size) {}

    [[nodiscard]] std::uint8_t* mash_image_ptr() const noexcept { return data_; }
    [[nodiscard]] std::int32_t buffer_size_used() const noexcept { return offset_; }
    [[nodiscard]] std::int32_t m_size() const noexcept { return size_; }
    [[nodiscard]] std::int32_t field_C() const noexcept { return reserved_; }
    [[nodiscard]] std::int32_t bytes_remaining() const noexcept {
        return size_ > offset_ ? size_ - offset_ : 0;
    }

    void advance_buffer(std::int32_t count) noexcept;
    [[nodiscard]] Result<std::int32_t> align_buffer(std::int32_t alignment);
    [[nodiscard]] Result<void> deductive_align_buffer();
    [[nodiscard]] Result<std::uint8_t*> read_from_buffer(std::int32_t count,
                                                        std::int32_t alignment);

    // A typed view requires a live T in the backing storage. It does not
    // construct objects or execute code from the image.
    template <typename T>
    [[nodiscard]] Result<T*> unmash_class(T** out, void* /*context*/) {
        if (!out) return Error::ReadFailed;
        static_assert(sizeof(T) <= (std::numeric_limits<std::int32_t>::max)());
        auto bytes = read_from_buffer(static_cast<std::int32_t>(sizeof(T)),
                                      static_cast<std::int32_t>(alignof(T)));
        if (!bytes) return bytes.error();
        *out = reinterpret_cast<T*>(*bytes);
        return *out;
    }

    static void set_is_packer(bool enabled) noexcept;
    [[nodiscard]] static bool is_packer() noexcept;

    struct Layout {
        std::size_t image_ptr, buffer_size_used, m_size, field_C, total;
    };
    [[nodiscard]] static constexpr Layout layout() noexcept {
        return {offsetof(MashInfoStruct, data_), offsetof(MashInfoStruct, offset_),
                offsetof(MashInfoStruct, size_), offsetof(MashInfoStruct, reserved_),
                sizeof(MashInfoStruct)};
    }

private:
    [[nodiscard]] Result<std::int32_t> padding(std::int32_t alignment) const noexcept;

    std::uint8_t* data_;
    std::int32_t offset_ = 0;
    std::int32_t size_;
    std::int32_t reserved_ = 0;
};

inline constexpr std::size_t kExpectedFields = sizeof(void*) + 3 * sizeof(std::int32_t);
inline constexpr std::size_t kExpectedSize =
    (kExpectedFields + alignof(void*) - 1) / alignof(void*) * alignof(void*);
static_assert(sizeof(MashInfoStruct) == kExpectedSize);

}  // namespace openusm::mash

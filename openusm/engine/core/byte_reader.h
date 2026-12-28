// ---------------------------------------------------------------------------
// openusm - ByteReader
//
// Bounds-checked, non-owning cursor over a read-only byte range.
//
// Every parser in engine/format/ reads through this rather than raw pointer
// arithmetic, so that a truncated or hostile asset produces a typed Error
// instead of an out-of-bounds read. The retail parsers do the opposite (they
// index raw pointers and rely on an outer bounds check), which is one of the
// main robustness gaps openusm has to close.
//
// Endianness note: all retail containers examined so far (generic_mash_header,
// mash, PCPACK) are LITTLE-endian. Nothing in this file assumes a fixed width
// beyond uint8/16/32/64.
// ---------------------------------------------------------------------------
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <type_traits>
#include <vector>

#include "core/result.h"

namespace openusm {

class ByteReader {
public:
    ByteReader() = default;
    ByteReader(const std::uint8_t* data, std::size_t size) noexcept
        : data_(data), size_(size) {}
    explicit ByteReader(std::vector<std::uint8_t>& v) noexcept
        : data_(v.data()), size_(v.size()) {}

    [[nodiscard]] const std::uint8_t* data() const noexcept { return data_; }
    [[nodiscard]] std::size_t size() const noexcept { return size_; }
    [[nodiscard]] std::size_t offset() const noexcept { return offset_; }
    [[nodiscard]] std::size_t remaining() const noexcept {
        return offset_ <= size_ ? size_ - offset_ : 0;
    }
    [[nodiscard]] bool at_end() const noexcept { return offset_ >= size_; }
    [[nodiscard]] bool valid() const noexcept { return data_ != nullptr; }

    void seek(std::size_t pos) noexcept { offset_ = pos; }
    void skip(std::size_t count) noexcept { offset_ += count; }

    [[nodiscard]] Result<void> require(std::size_t count) const {
        if (data_ == nullptr) return Error::ReadFailed;
        if (count > remaining()) return Error::TruncatedInput;
        return Ok{};
    }

    // ---- fixed-width little-endian scalars -------------------------------
    [[nodiscard]] Result<std::uint8_t> u8() {
        if (auto r = require(1); !r) return r.error();
        return data_[offset_++];
    }

    [[nodiscard]] Result<std::uint16_t> u16() {
        if (auto r = require(2); !r) return r.error();
        const auto v = static_cast<std::uint16_t>(
            static_cast<std::uint16_t>(data_[offset_]) |
            (static_cast<std::uint16_t>(data_[offset_ + 1]) << 8));
        offset_ += 2;
        return v;
    }

    [[nodiscard]] Result<std::uint32_t> u32() {
        if (auto r = require(4); !r) return r.error();
        const auto v = static_cast<std::uint32_t>(
            static_cast<std::uint32_t>(data_[offset_]) |
            (static_cast<std::uint32_t>(data_[offset_ + 1]) << 8) |
            (static_cast<std::uint32_t>(data_[offset_ + 2]) << 16) |
            (static_cast<std::uint32_t>(data_[offset_ + 3]) << 24));
        offset_ += 4;
        return v;
    }

    [[nodiscard]] Result<std::uint32_t> u32_at(std::size_t pos) const {
        ByteReader tmp(data_, size_);
        tmp.seek(pos);
        return tmp.u32();
    }

    // ---- raw spans -------------------------------------------------------
    [[nodiscard]] Result<const std::uint8_t*> bytes(std::size_t count) {
        if (auto r = require(count); !r) return r.error();
        const std::uint8_t* p = data_ + offset_;
        offset_ += count;
        return p;
    }

    // NUL-terminated string starting at `count`-unbounded position; `max` bounds
    // the scan so a missing terminator cannot walk off the end.
    [[nodiscard]] Result<std::string> cstring(std::size_t max = 4096) {
        if (auto r = require(1); !r) return r.error();
        std::size_t end = offset_;
        const std::size_t limit = offset_ + (max < remaining() ? max : remaining());
        while (end < limit && data_[end] != 0) ++end;
        if (end >= limit && (end == size_ || data_[end] != 0)) {
            return Error::TruncatedInput;  // no terminator found in bounds
        }
        std::string out(reinterpret_cast<const char*>(data_ + offset_), end - offset_);
        offset_ = end + 1;  // consume the NUL
        return out;
    }

private:
    const std::uint8_t* data_ = nullptr;
    std::size_t size_ = 0;
    std::size_t offset_ = 0;
};

}  // namespace openusm
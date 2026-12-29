#include "string_hash.h"

namespace openusm {
namespace {

// FNV-1a 32-bit offset basis / prime.
constexpr std::uint32_t kFnvOffset32 = 0x811C9DC5u;
constexpr std::uint32_t kFnvPrime32 = 0x01000193u;

constexpr std::uint64_t kFnvOffset64 = 0xCBF29CE484222325ull;
constexpr std::uint64_t kFnvPrime64 = 0x100000001B3ull;

constexpr char ascii_lower(char c) noexcept {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

}  // namespace

StringHash hash_string_view(std::string_view text) noexcept {
    std::uint32_t h = kFnvOffset32;
    for (const char c : text) {
        h ^= static_cast<std::uint8_t>(c);
        h *= kFnvPrime32;
    }
    return h;
}

StringHash hash_string_view_ci(std::string_view text) noexcept {
    std::uint32_t h = kFnvOffset32;
    for (const char c : text) {
        h ^= static_cast<std::uint8_t>(ascii_lower(c));
        h *= kFnvPrime32;
    }
    return h;
}

WideStringHash hash_string_view_wide(std::string_view text) noexcept {
    std::uint64_t h = kFnvOffset64;
    for (const char c : text) {
        h ^= static_cast<std::uint8_t>(c);
        h *= kFnvPrime64;
    }
    return h;
}

}  // namespace openusm
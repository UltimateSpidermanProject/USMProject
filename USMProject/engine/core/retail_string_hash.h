// ---------------------------------------------------------------------------
// openusm - RETAIL string hash
//
// THIS IS THE RETAIL FUNCTION. P1.2 recovered it and VERIFIED it over
// string_hash_dictionary.bin: 142,235 / 142,235 pairs, 0 mismatches.
//
//     res = 0
//     for each ASCII character c:
//         fold 'A'..'Z' to 'a'..'z'   (and nothing else)
//         res = (c + 33 * res) mod 2^32
//
// It is deliberately a SEPARATE module from engine/core/string_hash.h, which
// provides an usmproject-internal FNV-1a. That FNV-1a is NOT the retail hash and
// its header now says so in terms. Keeping the two apart matters: a resource
// system that silently hashed with FNV-1a would produce keys that match nothing
// in a retail pack, and the failure would be invisible until a lookup missed.
//
// Confirmed independently in five places, each a separate cross-check:
//   bank names (188/188), skeleton names, clip names, PCPACK directory entry
//   names (188/188), and fixedName records inside component payloads (7,543).
//
// Provenance: the retail to_hash / to_hash2 pair in src/string_hash.h, which
// the decompiled tree attributes to retail 0x00501BE0. Only the ALGORITHM and
// its constants are carried over. No retail address, Var<T>, CDECL_CALL or
// VALIDATE_* appears here or anywhere else in USMProject/.
// ---------------------------------------------------------------------------
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace openusm {

/// The retail 32-bit resource/name hash. Distinct type from the internal
/// StringHash so the two can never be passed to one another by accident.
using RetailStringHash = std::uint32_t;

/// Folds ASCII 'A'..'Z' to lower case. Nothing else is touched: '@' (0x40) and
/// '[' (0x5B) are deliberately left alone, which is what the dictionary data
/// shows.
[[nodiscard]] constexpr char retail_ascii_lower(char c) noexcept {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

/// The retail hash. Length-explicit: a trailing NUL is a real byte and changes
/// the result, because the retail function folds over a character count rather
/// than a C string.
[[nodiscard]] constexpr RetailStringHash retail_hash_bytes(const char* data,
                                                          std::size_t size) noexcept {
    std::uint32_t res = 0;
    for (std::size_t i = 0; i < size; ++i) {
        const auto c = static_cast<std::uint32_t>(
            static_cast<unsigned char>(retail_ascii_lower(data[i])));
        res = c + 33u * res;  // unsigned wraparound IS mod 2^32
    }
    return res;
}

[[nodiscard]] inline RetailStringHash retail_hash(std::string_view text) noexcept {
    return retail_hash_bytes(text.data(), text.size());
}

[[nodiscard]] inline RetailStringHash retail_hash(const std::string& text) noexcept {
    return retail_hash_bytes(text.data(), text.size());
}

/// NUL-terminated convenience overload. constexpr for the same reason the byte
/// form is: a resource key should be writable as a compile-time constant, and
/// walking to the NUL is a loop over a character range, which C++14 onwards
/// permits in a constant expression. The std::string and std::string_view
/// overloads below are `inline` rather than `constexpr` for the ordinary
/// reason: their containers are not constexpr in C++17.
[[nodiscard]] constexpr RetailStringHash retail_hash(const char* text) noexcept {
    std::size_t n = 0;
    if (text != nullptr) {
        while (text[n] != '\0') {
            ++n;
        }
    }
    return retail_hash_bytes(text, n);
}

}  // namespace openusm

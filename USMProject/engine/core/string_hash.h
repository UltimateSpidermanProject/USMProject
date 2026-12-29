// ---------------------------------------------------------------------------
// openusm - INTERNAL StringHash (FNV-1a). NOT the retail hash.
//
// HISTORY, kept because the record matters: this module was written in P0, when
// the retail hash was genuinely UNKNOWN, and it said so. P1.2 then RECOVERED the
// retail function and VERIFIED it over 142,235 / 142,235 pairs of
// string_hash_dictionary.bin. The P0 comment was therefore true when written and
// is now superseded.
//
// >>> THIS IS NOT THE RETAIL HASH. <<<
//
// The retail function is res = (lower(c) + 33*res) mod 2^32 and lives in
// retail_string_hash.h. The two are separate types on purpose:
// `StringHash` and `RetailStringHash` cannot be passed to one another, so a
// resource system cannot silently key on FNV-1a and produce values that match
// nothing in a retail pack.
//
// If you are looking for the hash that appears in a .PCPACK directory entry, in a
// bank name, or in a PCANIM fixedName, you want retail_hash(). Use this module
// only for openusm's own tables, caches and tooling where a stable internal key
// is wanted and retail compatibility is explicitly not required.
// ---------------------------------------------------------------------------
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace openusm {

using StringHash = std::uint32_t;

// Stable sentinel for "no hash". Chosen because 0 is a legal hash value for
// several common 32-bit hashes, so callers must use the sentinel, not 0.
inline constexpr StringHash kInvalidStringHash = 0u;

// FNV-1a, 32-bit. usmproject-internal: it is NOT the retail function, which is
// in core/retail_string_hash.h.
[[nodiscard]] StringHash hash_string_view(std::string_view text) noexcept;

// Convenience overload. Note this hashes the *characters*, not a
// length-prefixed blob: "ab" and "ab\0" intentionally collide, matching how the
// retail engine treats fixed-width name fields.
[[nodiscard]] inline StringHash hash_string(const std::string& text) noexcept {
    return hash_string_view(text);
}

// Case-insensitive variant, ASCII only. Used for resource-key lookups where the
// retail build lower-cases names (see src/texture_resource_handler.cpp in the
// decompiled tree, which lower-cases a bounded name before storing it).
[[nodiscard]] StringHash hash_string_view_ci(std::string_view text) noexcept;

[[nodiscard]] inline StringHash hash_string_ci(const std::string& text) noexcept {
    return hash_string_view_ci(text);
}

// 64-bit variant, for openusm's own container keys. Same caveat.
using WideStringHash = std::uint64_t;
[[nodiscard]] WideStringHash hash_string_view_wide(std::string_view text) noexcept;

}  // namespace openusm
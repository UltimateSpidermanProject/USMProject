#include "format/token_def.h"

#include <cstring>

namespace openusm::format {

std::vector<TokenDef> parse_token_defs(const std::uint8_t* data, std::size_t size) {
    const auto word = [&](std::size_t at) {
        std::uint32_t v = 0;
        if (at + 4 <= size) std::memcpy(&v, data + at, 4);
        return v;
    };
    constexpr std::size_t kCounts = 0x14, kTypes = 9, kRecord = 0x30;
    constexpr std::uint32_t kStringGuard = 0x15BADBADu;
    const std::size_t count = word(4);
    if (count == 0 || count > size / kRecord) return {};
    // The records follow the pointer slots; the guard word marks the first.
    std::size_t at = kCounts + 4 * count;
    while (at + kRecord <= size && word(at + 8) != kStringGuard) at += 4;
    std::vector<TokenDef> out;
    std::array<std::uint32_t, kTypes> types{};
    for (std::size_t i = 0; i < count; ++i) {
        if (at + kRecord > size || word(at + 8) != kStringGuard) return {};
        TokenDef token;
        std::memcpy(token.position.data(), data + at + 0x10, 12);
        token.type = static_cast<std::int32_t>(word(at + 0x1C));
        token.number = static_cast<std::int32_t>(word(at + 0x20));
        std::memcpy(&token.id, data + at + 0x24, 2);
        const std::size_t length = word(at + 4);
        at += kRecord;
        if (length) {
            if (length >= size - at) return {};
            token.name.assign(reinterpret_cast<const char*>(data + at), length);
            at = (at + length + 4) & ~std::size_t{3};
        }
        if (token.type < 0 || token.type >= static_cast<std::int32_t>(kTypes)) return {};
        ++types[static_cast<std::size_t>(token.type)];
        out.push_back(std::move(token));
    }
    for (std::size_t i = 0; i < kTypes; ++i)
        if (types[i] != word(kCounts + 4 * i)) return {};
    return out;
}

}  // namespace openusm::format

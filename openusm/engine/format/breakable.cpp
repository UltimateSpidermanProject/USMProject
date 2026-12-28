#include "format/breakable.h"

#include <cmath>
#include <cstring>

#include "core/retail_string_hash.h"

namespace openusm::format {

std::optional<Breakable> find_breakable(const std::uint8_t* image, std::size_t size) noexcept {
    constexpr std::size_t kImage = 0x21C;
    if (!image || size < kImage) return std::nullopt;
    const auto number = [&](std::size_t at) {
        float value = 0;
        std::memcpy(&value, image + at, 4);
        return value;
    };
    const auto word = [&](std::size_t at) {
        std::uint32_t value = 0;
        std::memcpy(&value, image + at, 4);
        return value;
    };
    const auto whole = [](float v) { return v >= 0 && v < 1e6f && v == std::floor(v); };
    std::optional<Breakable> found;
    for (std::size_t at = 0; at + kImage <= size; at += 4) {
        // Exact words: both multipliers are 1.0, both minimums 0.
        if (word(at + 0x1D4) != 0x3F800000u || word(at + 0x1D8) != 0x3F800000u || word(at + 0x200) || word(at + 0x210)) continue;
        const float points = number(at + 0x1FC), armor = number(at + 0x20C), max_armor = number(at + 0x214);
        if (!whole(points) || points < 1 || word(at + 0x1FC) != word(at + 0x204)) continue;
        if (!whole(max_armor) || max_armor < 1 || !whole(armor) || armor > max_armor || word(at + 0x1F8) >> 21) continue;
        Breakable b;
        b.hit_points = points;
        b.armor = armor;
        b.max_armor = max_armor;
        b.flags = word(at + 0x1F8);
        b.broken = word(at + 0xD8);
        for (std::size_t axis = 0; axis < 3; ++axis) b.velocity[axis] = number(at + 0xDC + axis * 4);
        b.spread = number(at + 0xE8);
        b.seconds = number(at + 0xEC);
        bool sane = std::isfinite(b.spread) && std::isfinite(b.seconds) && b.spread >= 0 && b.spread < 1000 && b.seconds >= 0 && b.seconds < 1000;
        for (const float v : b.velocity) sane = sane && std::isfinite(v) && std::abs(v) < 1000;
        if (!sane) continue;
        if (found) return std::nullopt;
        found = b;
    }
    return found;
}

std::optional<PieceEnd> find_piece_end(const std::uint8_t* image, std::size_t size) noexcept {
    if (!image || size < 0x40) return std::nullopt;
    for (std::size_t at = (size - 0x40 + 3) / 4 * 4; at + 4 <= size; at += 4) {
        std::uint32_t name = 0;
        std::memcpy(&name, image + at, 4);
        if (name == retail_hash("OBJECT_FADE_AWAY")) return PieceEnd{0.5f, 1.5f};
        if (name == retail_hash("DESTROY_PROP")) return PieceEnd{};
        if (name == retail_hash("CAR_PROP_PHYSICS_FX")) return PieceEnd{0, 2};
    }
    return std::nullopt;
}

}  // namespace openusm::format

// The mesh a character's entity resource names.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string_view>

#include "core/string_hash.h"
#include "format/pcpack_directory.h"

namespace openusm::format {

// The mesh file the resource names: its hash, the resource type 2 (mesh), then
// the 32-byte name of the first mesh to show, hash first. VERIFIED on the data:
// the stored hash is the one of the stored text. VENOM_S13 names VENOM_SPIDER
// and GMU_BUSINESSMAN his own; the first name in the resource (type 3) is
// another one, VENOM and GMU_MAN. 0 when there is none.
[[nodiscard]] inline std::uint32_t entity_mesh_name(const std::uint8_t* entity, std::size_t bytes) {
    const auto word = [&](std::size_t at) {
        std::uint32_t value = 0;
        std::memcpy(&value, entity + at, 4);
        return value;
    };
    for (std::size_t at = 0; entity && at + 40 <= bytes; at += 4) {
        if (word(at + 4) != 2 || word(at) == 0) continue;
        const auto* text = reinterpret_cast<const char*>(entity + at + 12);
        const auto length = std::string_view(text, 28).find('\0');
        if (length == 0 || length == std::string_view::npos) continue;
        if (retail_hash(std::string_view(text, length)) == word(at + 8)) return word(at);
    }
    return 0;
}

// The one of `directory` it names. INFERENCE, when that is not there: the largest mesh of the pack whose name hash stands on a word of
// the resource; the field itself is not decoded. 0 when there is none.
[[nodiscard]] inline std::uint32_t entity_mesh(const std::uint8_t* entity, std::size_t bytes, const PcPackDirectory& directory) {
    if (const auto named = entity_mesh_name(entity, bytes))
        for (const auto& item : directory.tl_entries)
            if (item.tl_type == 2 && item.name_hash == named && item.payload_size) return named;
    std::uint32_t mesh = 0;
    std::size_t size = 0;
    for (const auto& item : directory.tl_entries) {
        if (item.tl_type != 2 || item.payload_size <= size) continue;
        for (std::size_t at = 0; at + 4 <= bytes; at += 4)
            if (std::memcmp(entity + at, &item.name_hash, 4) == 0) {
                mesh = item.name_hash;
                size = item.payload_size;
                break;
            }
    }
    return mesh;
}

}  // namespace openusm::format

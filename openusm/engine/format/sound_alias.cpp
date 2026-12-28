#include "format/sound_alias.h"
#include "core/byte_reader.h"
#include "format/pcpack_payload.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace openusm::format {

Result<SoundAliases> SoundAliases::from_pack(const std::uint8_t* data, std::size_t size) {
    const auto directory = parse_pcpack_directory(data,size);
    if (!directory) return directory.error();
    const GenericDirectoryEntry* selected = nullptr;
    for (const auto& row : directory->generic_entries) {
        if (row.key_type != 60 || row.name_hash != retail_hash("GLOBAL")) continue;
        if (selected) return Error::ValidationFailed;
        selected = &row;
    }
    if (!selected) return Error::ValidationFailed;
    const auto view = pcpack_payload_view(data,size,*selected);
    if (!view) return view.error();
    return parse(view->data,view->size);
}

Result<SoundAliases> SoundAliases::parse(const std::uint8_t* data, std::size_t size) {
    // 0x569011 -> 0x5DD5D0 -> 0x5E6E30. The 20-byte vector is followed
    // by N serialized pointer slots, then N 32-byte records, aligned to 4.
    if (!data || size < 20) return Error::TruncatedInput;
    const ByteReader bytes(data,size);
    const auto word = [&](std::size_t pos) { return *bytes.u32_at(pos); };
    const std::size_t count = word(4);
    if (count > (size-20)/36) return Error::TruncatedInput;
    if (!count || !word(8) || word(12) < count || size-20 != count*36)
        return Error::ValidationFailed;
    const auto number = [&](std::size_t pos) {
        const auto bits = word(pos);
        float value;
        static_assert(sizeof(value) == sizeof(bits));
        std::memcpy(&value,&bits,sizeof(value));
        return value;
    };
    SoundAliases aliases;
    aliases.rows_.reserve(count);
    for (std::size_t at = 20+count*4; at < size; at += 32) {
        // 0x55E820 reads the replacement wave. Gain 0x50F712, pitch
        // 0x54D7F6, distance pair 0x54D708 / 0x54D726.
        const SoundAlias row{word(at),word(at+4),number(at+8),number(at+12),
                             number(at+20),number(at+24)};
        if ((!aliases.rows_.empty() && row.key <= aliases.rows_.back().key) ||
            !std::isfinite(row.volume) || row.volume < 0 ||
            !std::isfinite(row.pitch) || row.pitch <= 0 ||
            !std::isfinite(row.near_distance) || !std::isfinite(row.far_distance))
            return Error::ValidationFailed;
        aliases.rows_.push_back(row);
    }
    return aliases;
}

const SoundAlias* SoundAliases::lookup(RetailStringHash key, bool direct_wave) const noexcept {
    if (direct_wave) return nullptr;
    // 0x5C9E50 / 0x5C2410 compare the first unsigned word.
    const auto it = std::lower_bound(rows_.begin(),rows_.end(),key,
        [](const SoundAlias& row, RetailStringHash hash) { return row.key < hash; });
    return it != rows_.end() && it->key == key ? &*it : nullptr;
}

}  // namespace openusm::format

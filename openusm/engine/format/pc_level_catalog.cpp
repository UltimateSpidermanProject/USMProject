#include "format/pc_level_catalog.h"

#include <algorithm>

#include "core/byte_reader.h"
#include "core/retail_string_hash.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"

namespace openusm::format {
namespace {

std::string fixed_text(const std::uint8_t* data, std::size_t size) {
    const auto* end = std::find(data, data + size, std::uint8_t{0});
    return std::string(reinterpret_cast<const char*>(data), static_cast<std::size_t>(end - data));
}

}  // namespace

Result<std::vector<PcLevelDescriptor>> read_pc_level_catalog(
    const std::uint8_t* pack, std::size_t size) noexcept {
    // SOURCE_CODE: game::level_load_stuff::look_up_level_descriptor
    // (PC 0x55A1C0) asks the startup slot for generic {hash("level"), 9}
    // and walks level_descriptor_t images of 0x90 bytes.
    constexpr std::uint32_t descriptor_type = 9;
    constexpr std::size_t record_size = 0x90;
    try {
        const auto directory = parse_pcpack_directory(pack, size);
        if (!directory) return directory.error();
        const GenericDirectoryEntry* entry = nullptr;
        for (const auto& row : directory->generic_entries) {
            if (row.name_hash != retail_hash("level") || row.key_type != descriptor_type) continue;
            if (entry) return Error::ValidationFailed;
            entry = &row;
        }
        if (!entry) return Error::FileNotFound;
        const auto payload = pcpack_payload_view(pack, size, *entry);
        if (!payload) return payload.error();
        const auto count = payload->size / record_size;
        if (payload->size % record_size != 0 || count == 0 || count > 4096) return Error::BadSize;

        std::vector<PcLevelDescriptor> levels;
        levels.reserve(count);
        for (std::size_t i = 0; i < count; ++i) {
            const auto* record = payload->data + i * record_size;
            PcLevelDescriptor level;
            level.name = fixed_text(record, 0x20);
            level.field_20 = fixed_text(record + 0x20, 0x40);
            level.field_60 = fixed_text(record + 0x60, 0x10);
            if (level.name.empty()) return Error::ValidationFailed;
            ByteReader words(record + 0x70, 0x20);
            level.memory_map_index = *words.u32();
            for (auto& value : level.remaining_words) value = *words.u32();
            levels.push_back(std::move(level));
        }
        return levels;
    } catch (const std::bad_alloc&) {
        return Error::OutOfMemory;
    }
}

}  // namespace openusm::format

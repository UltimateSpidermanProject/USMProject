#include "format/entity_sounds.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "core/byte_reader.h"

namespace openusm::format {
namespace {

constexpr std::uint32_t kTag = 0x0101;
constexpr std::size_t kCounts = 20, kGroupRow = 24, kWaveRow = 20, kSurfaceRow = 16, kWebRow = 32, kPrefix = 16;

}  // namespace

RetailStringHash EntitySounds::surface_group(RetailStringHash event, RetailStringHash terrain) const noexcept {
    if (terrain == retail_hash("INVALID")) return 0;
    RetailStringHash fallback = 0;
    for (const auto& row : surfaces) {
        if (row.event != event) continue;
        if (row.terrain == terrain) return row.group;
        if (row.terrain == retail_hash("DEFAULT")) fallback = row.group;
    }
    return fallback;
}

std::optional<EntitySounds> find_entity_sounds(const std::uint8_t* data, std::size_t size,
                                               RetailStringHash required_group) {
    const ByteReader reader(data, size);
    const auto word = [&](std::size_t at) { return reader.u32_at(at).value_or(0); };
    const auto real = [&](std::size_t at) {
        const auto bits = word(at);
        float value;
        std::memcpy(&value, &bits, sizeof(value));
        return value;
    };
    for (std::size_t at = 0; at + kCounts + kPrefix <= size; at += 4) {
        const std::size_t count = word(at) & 0xffffu;
        if (!count || count > 256 || word(at) >> 16 != kTag || word(at + 4) || word(at + 8) >> 16 != kTag ||
            word(at + 12) || word(at + 16) >> 16 != kTag) continue;
        // The rows' own prefix is aligned to 8 as every other block is.
        const auto start = ((at + kCounts + 7) & ~std::size_t{7}) + kPrefix;
        if (start > size || count > (size - start) / kGroupRow) continue;
        std::size_t cursor = start + count * kGroupRow;
        EntitySounds sounds;
        std::size_t i = 0;
        for (; i < count; ++i) {
            const auto row = start + i * kGroupRow;
            const auto name = word(row), flags = word(row + 16);
            const std::size_t waves = flags & 0xffffu;
            cursor = (cursor + 7) & ~std::size_t{7};
            if (!name || flags >> 16 != kTag || word(row + 20) != 0xcdcdcd01u || cursor + kPrefix > size ||
                waves > (size - cursor - kPrefix) / kWaveRow || word(cursor) || word(cursor + 4) != waves * kWaveRow)
                break;
            EntitySoundGroup group;
            group.no_repeat = static_cast<std::int32_t>(word(row + 4));
            for (std::size_t k = 0; k < waves; ++k) {
                const auto wave = cursor + kPrefix + k * kWaveRow;
                group.waves.push_back({word(wave), real(wave + 4), real(wave + 12)});
            }
            // Spider-Man's entity stores two identical Block descriptors.
            sounds.groups.try_emplace(name, std::move(group));
            cursor += kPrefix + kWaveRow * waves;
        }
        if (i != count || !sounds.groups.count(required_group)) continue;
        cursor = (cursor + 7) & ~std::size_t{7};
        const std::size_t rows = word(at + 8) & 0xffffu;
        // The block may hold the rows twice; the header counts one copy.
        if (rows && cursor + kPrefix <= size && !word(cursor) && word(cursor + 4) >= rows * kSurfaceRow &&
            rows <= (size - cursor - kPrefix) / kSurfaceRow) {
            for (std::size_t k = 0; k < rows; ++k) {
                const auto row = cursor + kPrefix + k * kSurfaceRow;
                sounds.surfaces.push_back({word(row), word(row + 4), word(row + 8)});
            }
            cursor = (cursor + kPrefix + word(cursor + 4) + 7) & ~std::size_t{7};
        }
        const std::size_t webs = word(at + 16) & 0xffffu;
        if (webs && cursor + kPrefix <= size && !word(cursor) && word(cursor + 4) >= webs * kWebRow &&
            webs <= (size - cursor - kPrefix) / kWebRow) {
            for (std::size_t k = 0; k < webs; ++k) {
                const auto row = cursor + kPrefix + k * kWebRow;
                sounds.webs.push_back({word(row), word(row + 4), word(row + 8), word(row + 12), real(row + 16)});
            }
        }
        return sounds;
    }
    return std::nullopt;
}

const EntityWebSound* EntitySounds::web(RetailStringHash name) const noexcept {
    for (const auto& one : webs)
        if (one.name == name) return &one;
    return nullptr;
}

std::optional<SoundGroupBag::Draw> SoundGroupBag::draw(const EntitySounds& sounds, RetailStringHash name,
                                                       const std::function<int()>& rand) {
    const auto found = sounds.groups.find(name);
    if (found == sounds.groups.end() || found->second.waves.empty()) return std::nullopt;
    const auto& group = found->second;
    auto& bag = remaining_[name];
    if (bag.empty() || (group.no_repeat > 0 &&
                        group.waves.size() - bag.size() > static_cast<std::size_t>(group.no_repeat))) {
        bag.resize(group.waves.size());
        for (std::size_t i = 0; i < bag.size(); ++i) bag[i] = i;
    }
    double sum = 0;
    for (const auto index : bag) sum += static_cast<double>(group.waves[index].weight);
    const auto pick = static_cast<double>(static_cast<float>(static_cast<double>(rand()) * (1.0 / 32767.0) * sum));
    double running = 0;
    for (auto it = bag.begin(); it != bag.end(); ++it) {
        const auto& wave = group.waves[*it];
        running += static_cast<double>(wave.weight);
        if (running < pick) continue;
        if (group.no_repeat != 0) bag.erase(it);
        const double unit = static_cast<double>(rand()) * (1.0 / 32767.0);
        return Draw{wave.wave, static_cast<float>(1.0 + (unit + unit - 1.0) * static_cast<double>(wave.pitch_variance))};
    }
    return std::nullopt;
}

std::vector<RetailStringHash> parse_terrain_types(const std::uint8_t* data, std::size_t size) {
    std::vector<RetailStringHash> types;
    const auto count = ByteReader(data, size).u32_at(0);
    if (!count || *count > 16 || size < 0x20 + *count * std::size_t{0x20}) return types;
    for (std::size_t i = 0; i < *count; ++i) {
        const auto* text = reinterpret_cast<const char*>(data + 0x20 + i * 0x20);
        types.push_back(retail_hash(std::string_view(text, static_cast<std::size_t>(
            std::find(text, text + 0x20, '\0') - text))));
    }
    return types;
}

std::uint8_t entity_terrain(const std::uint8_t* data, std::size_t size) noexcept {
    return data && size > 0x51 ? data[0x51] : std::uint8_t{0};
}

RetailStringHash footstep_event(bool left, float up_y, bool crawling) noexcept {
    if (up_y > 0.8f) return retail_hash(left ? "GROUND_FOOTSTEP_L" : "GROUND_FOOTSTEP_R");
    if (crawling) return retail_hash(left ? "WALL_CRAWLSTEP_L" : "WALL_CRAWLSTEP_R");
    return retail_hash(left ? "WALL_FOOTSTEP_L" : "WALL_FOOTSTEP_R");
}

}  // namespace openusm::format

#pragma once

// The sound part of an entity resource (type 4): its sound groups and the
// table that turns a surface event into a group.
//
// PCPACK_DIRECTORY. A header of three counted blocks {u16 count, 0x0101, 0};
// aligned to 8, a 16-byte prefix {0, bytes} and count groups of 24 bytes
// {hash, no_repeat, pointer, 0, u16 waves, 0x0101, 0xCDCDCD01}; per group, aligned to 8, a 16-byte prefix {0, bytes} and its
// 20-byte waves {hash, weight, f32, pitch variance, u32}. The surface rows
// follow, aligned to 8: a 16-byte prefix {0, bytes} and rows of 16 bytes
// {terrain type, event, group, pointer}. The second header count is the rows,
// the third the web sounds: the next aligned prefix and rows of 32 bytes
// {name, fire group, travel group, impact group, f32, ...} (0x564670). Only the
// heroes that shoot webs have them.

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <vector>

#include "core/retail_string_hash.h"

namespace openusm::format {

struct EntitySoundWave {
    RetailStringHash wave = 0;
    float weight = 0;
    float pitch_variance = 0;
};
struct EntitySoundGroup {
    std::int32_t no_repeat = 0;
    std::vector<EntitySoundWave> waves;
};
struct EntitySurfaceSound {
    RetailStringHash terrain = 0, event = 0, group = 0;
};
struct EntityWebSound {
    RetailStringHash name = 0;                    // SWING, ZIP
    RetailStringHash fire = 0, travel = 0, impact = 0;  // accessors 0x55E820, 0x55E830, 0x55E840
    float travel_constant = 0;                    // seconds of travel = this / metres
};
struct EntitySounds {
    std::map<RetailStringHash, EntitySoundGroup> groups;
    std::vector<EntitySurfaceSound> surfaces;
    std::vector<EntityWebSound> webs;

    [[nodiscard]] const EntityWebSound* web(RetailStringHash name) const noexcept;
    // 0x4CE840 / 0x4DE430: the row of this event for the terrain, else its
    // DEFAULT row. 0 when there is none, and always for terrain INVALID.
    [[nodiscard]] RetailStringHash surface_group(RetailStringHash event, RetailStringHash terrain) const noexcept;
};

// Scans one entity payload for the first complete table that holds
// `required_group`. Empty when it has none.
[[nodiscard]] std::optional<EntitySounds> find_entity_sounds(const std::uint8_t* data, std::size_t size,
                                                             RetailStringHash required_group);

// What an entity is made of, an index of TERRAIN_TYPES (entity +0x41, 0x501D70;
// its image starts at 0x10 of the payload). VERIFIED on the 835 entities of the
// packs: people of the gangs 7, Electro 8, cars 9, Rhino 10, Venom 11,
// Spider-Man 13, helicopters 14, everything else 0 (DEFAULT).
[[nodiscard]] std::uint8_t entity_terrain(const std::uint8_t* data, std::size_t size) noexcept;

// 0x540CF0: a weighted draw without repeats, one bag per group; 0x5296C0: the
// pitch 1 +- variance. `rand` is msvcrt rand (0..32767).
class SoundGroupBag {
public:
    struct Draw {
        RetailStringHash wave = 0;
        float pitch = 1;
    };
    [[nodiscard]] std::optional<Draw> draw(const EntitySounds& sounds, RetailStringHash group,
                                           const std::function<int()>& rand);

private:
    std::map<RetailStringHash, std::vector<std::size_t>> remaining_;
};

// GAME.PCPACK TERRAIN_TYPES (generic type 35, read by 0x5C54D0): u32 count,
// then names of 32 bytes from +0x20. The nibbles of a collision box index it.
inline constexpr std::uint32_t kTerrainTypesResource = 35;
[[nodiscard]] std::vector<RetailStringHash> parse_terrain_types(const std::uint8_t* data, std::size_t size);

// 0x4EEAA0: which surface event a FOOTSTEP_L / FOOTSTEP_R signal raises. The
// actor's up vector above 0.8 is the ground, else a wall. A player in
// locomotion state 2 raises the crawl events on a wall.
[[nodiscard]] RetailStringHash footstep_event(bool left, float up_y, bool crawling) noexcept;

}  // namespace openusm::format

#pragma once

#include "core/retail_string_hash.h"
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>

namespace openusm::render::electro {

// PCPACK_DIRECTORY: ELECTRO_NOSUIT_PACK and CH_VWR_ELECTRO_NOSUIT.
// These TL1 lists are paired states. Their first sphere maps are the shipped
// electro_ink14 and electro_ink13, including both blue RGB and ink alpha.
// The suited model has no such lists. "electro_naked" is a rig, not a skin.
constexpr bool sphere(std::uint32_t key) noexcept {
    return key == retail_hash("electro_powers_2") || key == retail_hash("electro_powers_4");
}
constexpr bool diffuse(std::uint32_t key) noexcept {
    return key == retail_hash("electro_powers_3") || key == retail_hash("electro_ns_pants");
}

constexpr bool nosuit(std::uint32_t model) noexcept {
    return model == retail_hash("electro_nosuit") || model == retail_hash("electro_nosuit_lite");
}

// V08 and S09 scripts call ifl_lock(1) before these CUTs. A detached CUT
// preview does not have a script world. The transformation stays at 0.
constexpr bool discharged_cut(std::uint32_t cut) noexcept {
    return cut == retail_hash("v08_electro_death") || cut == retail_hash("s09_riot_igc2_part2");
}

// The active slots remain the ordinary renderer's slots, shared by every
// drawing path. Other slots follow the actor through append and compaction.
struct PowerFrames {
    using Slot = std::optional<std::size_t>;
    Slot other_sphere, other_diffuse;
    bool discharged = false;

    bool select(bool off, Slot& active_sphere, Slot& active_diffuse) noexcept {
        if (off == discharged || (!other_sphere && !other_diffuse)) return false;
        if (other_sphere) std::swap(active_sphere, other_sphere);
        if (other_diffuse) std::swap(active_diffuse, other_diffuse);
        discharged = off;
        return true;
    }
};
}  // namespace openusm::render::electro

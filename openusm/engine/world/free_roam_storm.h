// free roam borrows the introductory race, not a victory in the save.
#pragma once

#include <array>
#include <map>
#include <string>
#include <string_view>
#include "world/open_city.h"

namespace openusm::world::storm {

inline constexpr char kIntro[] = "gv_torch_race_000_done";
inline constexpr char kTotal[] = "gv_total_storm_races_completed";
inline constexpr std::array<const char*,4> kDone{{
    "gv_torch_race_00_done", "gv_torch_race_01_done", "gv_torch_race_02_done", "gv_torch_race_03_done"}};

// VERIFIED: the JH conditions for storm_race00..03 require 000 and a prefix
// of these flags. LM_STORM_RACES uses the count instead to choose the opening
// (@3F33), award 000/00/01/02/03 (@49A8) and increment the count (@4A88).
// NATIVE: match only the one missing count when this port supplies 000.
// Leave aligned or inconsistent profiles, and actual story starts, alone.
inline void seed_count(OpenCity& city, std::map<std::string,float>& seeded) {
    const auto intro = seeded.find(kIntro);
    if (intro == seeded.end() || intro->second != 0 || city.gv(kIntro) != 1) return;
    float earned = 0;
    bool gap = false;
    for (const char* flag : kDone) {
        const float done = city.gv(flag);
        if (done == 0) gap = true;
        else if (gap || done != 1) return;
        else earned += 1;
    }
    if (city.gv(kTotal) == earned && seeded.emplace(kTotal,earned).second)
        city.set_gv(kTotal,earned+1);
}

// The profile keeps every subsequent win. Remove only the borrowed count
// alongside the borrowed 000 flag, including on saves made before the race.
inline float profile_value(std::string_view name, float original, float current) noexcept {
    return name == kTotal ? current-1 : original;
}

}  // namespace openusm::world::storm

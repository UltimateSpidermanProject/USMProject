#pragma once

// U20: which version of its wrecked blocks the open city shows. Rhino's
// rampage (S03) and Venom's fight (V03) put GK, HK, IL, HL, HM and GN on their
// version 2; the city script keeps them on 1, the damage half cleared, until
// the Sky Chase (S05) is over.
//
// VERIFIED (CITY_ARENA, class mission_handler):
//  * initialize_district_variants(story) @3A60, from handle_load_game: a city
//    that is loaded with gv_num_current_story at one of twenty numbers starts
//    with the six on 1; at any other it changes nothing, and the load has put
//    every district on 0 before (0x57EAB0, its loop at 0x57ED50).
//  * handle_district_variants(story) @3824, from mission_success with the story
//    that has just ended: 30 (the opening of V03) puts them on 1, 8 (S05) on 0.
// The two do not agree: reloading a save after S05 brings the damage back. It
// is what retail does.

#include <array>
#include <map>
#include <optional>
#include <string>

namespace openusm::world {

using DistrictVersions = std::map<std::string, int>;  // by district; a missing one is 0

inline constexpr std::array<const char*, 6> kWreckedDistricts{"GK", "HK", "IL", "HL", "HM", "GN"};

[[nodiscard]] std::optional<int> wreck_version_on_load(int story) noexcept;
[[nodiscard]] std::optional<int> wreck_version_after(int story) noexcept;

// The city of a save at `story`.
[[nodiscard]] DistrictVersions district_versions_on_load(int story);
// The city as a mission left it, once mission_success has seen to it.
[[nodiscard]] DistrictVersions district_versions_after(DistrictVersions left, int story);

}  // namespace openusm::world

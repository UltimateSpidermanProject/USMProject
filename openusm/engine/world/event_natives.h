#pragma once

// U25: the script functions the city events (PK_PN*, PK_SH*) and the ambient
// scripts (PK_CA*) call on top of those of the races: positions, attackers,
// collision and target flags, gabs, the mission key, and civilians' slots.
// Same rules as race_natives.h; only slots still unbound are filled.

#include "world/race_natives.h"

namespace openusm::world {

void bind_event_natives(chuck::Vm& vm, MissionWorld& world, CityScriptHost& host, CityScriptState& state);

// 0x48A720 after 0x64DDB0: the angle a posfacing3d keeps for a facing,
// -atan2(x, z) of its unit XZ direction; 0 when both are under 0.001.
[[nodiscard]] float posfacing_angle(const ScriptVector3& facing) noexcept;

}  // namespace openusm::world

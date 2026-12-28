// NATIVE: scope overlap and deterministic overrides.
#pragma once
#include "mod_library.h"
namespace openusm::mods {
bool overlap(const Change& a, const Change& b);
void detect_conflicts(Library& lib);
}

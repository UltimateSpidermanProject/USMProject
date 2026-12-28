#include "test_harness.h"
#include "render/electro_material.h"

namespace em = openusm::render::electro;

OPENUSM_TEST(ElectroMaterial, retail_sections_and_models) {
    CHECK(em::sphere(0x2bcb0cdeu));
    CHECK(em::sphere(0x2bcb0ce0u));
    CHECK(!em::sphere(0x2bcb0cdfu));
    CHECK(em::diffuse(0x2bcb0cdfu));
    CHECK(em::diffuse(0x4ff22fd3u));
    CHECK(!em::diffuse(openusm::retail_hash("venom_eye")));
    CHECK(em::nosuit(0x7d99c14fu));
    CHECK(em::nosuit(0xd816097cu));
    CHECK(!em::nosuit(openusm::retail_hash("electro_suit")));
    CHECK(!em::nosuit(0x689fc010u));  // rig only
    CHECK(!em::discharged_cut(0xc3bfe246u));  // transformation
    CHECK(em::discharged_cut(0x16c77f90u));  // V08 ending
    CHECK(em::discharged_cut(0x3c000ac5u));  // S09
}

OPENUSM_TEST(ElectroMaterial, frame_lock_is_per_actor_and_idempotent) {
    em::PowerFrames::Slot sphere = 0, diffuse = 1;
    em::PowerFrames frames{2, 3};
    auto other = frames;
    CHECK(!frames.select(false, sphere, diffuse));
    CHECK(frames.select(true, sphere, diffuse));
    CHECK(!frames.select(true, sphere, diffuse));
    CHECK(sphere == 2 && diffuse == 3 && !other.discharged);
    CHECK(frames.select(false, sphere, diffuse));
    CHECK(sphere == 0 && diffuse == 1);
    em::PowerFrames partial{4, std::nullopt};
    CHECK(partial.select(true, sphere, diffuse));
    CHECK(sphere == 4 && diffuse == 1);
    em::PowerFrames missing;
    CHECK(!missing.select(true, sphere, diffuse));
    CHECK(sphere == 4 && diffuse == 1);
}

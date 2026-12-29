// Tests for world/tracking_panel. The synthetic cases test the software; the
// corpus case (OPENUSM_CORPUS) reads the four cuts that have such a panel.

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

#include "core/file_system.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "test_harness.h"
#include "world/tracking_panel.h"

using namespace openusm;
namespace T = openusm::world::tracking;

namespace {
bool near(float a, float b, float by = 1e-3f) { return std::fabs(a - b) < by; }
T::Panel boss() {
    T::Panel p;
    p.open = p.close = 0.5f;
    p.hold = 4;
    p.ease = 0.4f;
    p.border = 10;
    p.center = {150, 400};
    p.size = {250, 250};
    p.first_size = {20, 20};
    return p;
}
}  // namespace

OPENUSM_TEST(TrackingPanel, opens_from_the_target_holds_and_goes_back) {
    T::Clock clock(boss());
    CHECK_TRUE(near(clock.factor(), 0));
    CHECK_TRUE(near(clock.size()[0], 20));
    CHECK_TRUE(near(clock.center({600, 100})[0], 600));
    float seconds = 0, held = 0;
    bool closing = false;
    while (clock.active() && seconds < 20) {
        clock.step(1.0f / 60);
        seconds += 1.0f / 60;
        if (clock.factor() >= 1 && clock.active()) held += 1.0f / 60;
        if (held > 1 && clock.factor() < 1) closing = true;
    }
    CHECK_TRUE(closing);
    CHECK_TRUE(near(held, 4, 0.12f));
    CHECK_TRUE(seconds > 4 && seconds < 5);
}

OPENUSM_TEST(TrackingPanel, without_opening_it_is_in_place_at_once) {
    auto p = boss();
    p.open = p.close = 0;
    T::Clock clock(p);
    CHECK_TRUE(near(clock.factor(), 1));
    CHECK_TRUE(near(clock.center({600, 100})[1], 400));
    clock.step(3.9f);
    CHECK_TRUE(clock.active());
    clock.step(0.2f);
    CHECK_TRUE(!clock.active());
}

OPENUSM_TEST(TrackingPanel, the_camera_looks_at_the_target_from_its_distance) {
    T::Panel p;
    p.distance = 5;
    T::Target target;
    target.position = {1, 2, 3};
    auto c = T::glamour_camera(p, target);
    CHECK_TRUE(near(c.position[2], -2));
    CHECK_TRUE(near(c.forward[2], 1));
    // About +X a quarter turn takes -Z to +Y (the matrix 0x597D50 builds).
    p.angle_x = 1.5707963f;
    c = T::glamour_camera(p, target);
    CHECK_TRUE(near(c.position[1], 7));
    CHECK_TRUE(near(c.forward[1], -1));
}

OPENUSM_TEST(TrackingPanelCorpus, the_four_cuts_are_only_panels) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root) return;
    struct Row { const char* pack; std::uint32_t hash; const char* entity; float hold, width, distance; };
    const Row rows[] = {{"PK_V01_FEEDING_TIME", 0x1421FFD2, "HERO", 3, 180, 5},
                        {"PK_S07_GG_VS_SPIDEY", 0x20133BEE, "GREENGOBLIN", 4, 120, 20},
                        {"PK_BOSS_ENCOUNTER", 0x9AAC930C, "LIST_0", 4, 250, 10},
                        {"PK_V09_GREAT_ESCAPE", 0xD2D9EE4C, "ENT_SABLE", 3.2f, 160, 8}};
    for (const auto& row : rows) {
        const auto bytes = fs::read_file((std::string(root) + "/" + row.pack + ".PCPACK").c_str());
        CHECK_TRUE(bytes.has_value());
        if (!bytes) continue;
        const auto directory = format::parse_pcpack_directory(bytes->data(), bytes->size());
        CHECK_TRUE(directory.has_value());
        std::size_t found = 0;
        for (const auto& entry : directory->generic_entries) {
            if (entry.name_hash != row.hash || !entry.payload_size) continue;
            const auto view = format::pcpack_payload_view(bytes->data(), bytes->size(), entry);
            if (!view) continue;
            const auto cut = format::parse_cut_scene(view->data, view->size);
            if (!cut) continue;
            ++found;
            CHECK_TRUE(T::only_panels(*cut));
            const auto& record = cut->segments.front().panels.front();
            const auto panel = T::panel_from_record(record);
            CHECK_MSG(record.entity == row.entity, record.entity.c_str());
            CHECK_TRUE(near(panel.hold, row.hold));
            CHECK_TRUE(near(panel.size[0], row.width));
            CHECK_TRUE(near(panel.distance, row.distance));
            CHECK_TRUE(near(panel.ease, 0.4f));
        }
        std::printf("  %s cuts=%zu\n", row.pack, found);
        CHECK_TRUE(found == 1);
    }
}

OPENUSM_TEST(TrackingPanel, ink_line_is_the_retail_one) {
    // 0x73B3F0 run over the box 100, 200, 300, 400.
    const auto line = T::ink_line({100, 200, 300, 400}, 1);
    using Point = std::array<float, 4>;
    CHECK_TRUE((line[0].points == std::array<Point, 4>{{{100, 198, 0, 0.75f}, {100, 200, 0, 1}, {300, 198, 1, 0.75f}, {300, 200, 1, 1}}}));
    CHECK_TRUE((line[2].points == std::array<Point, 4>{{{300, 200, 1, 1}, {300, 400, 0, 1}, {302, 200, 1, 0.75f}, {302, 400, 0, 0.75f}}}));
    CHECK_TRUE((line[6].points == std::array<Point, 4>{{{98, 400, 0.75f, 1}, {98, 402, 0.75f, 0.75f}, {100, 400, 1, 1}, {100, 402, 1, 0.75f}}}));
    CHECK_TRUE(!line[3].corner && line[4].corner);
    CHECK_TRUE(T::ink_line({100, 200, 300, 400}, 2.25f)[3].points[0][0] == 95.5f);
}

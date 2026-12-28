#include "world/glass_house.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "core/file_system.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "test_harness.h"
#include "world/walk_controller.h"

using namespace openusm;
namespace gh = openusm::world::glass_house;

namespace {
gh::House box_at(float x, float half) {
    gh::Box b;
    b.center = {x, 0, 0};
    b.rows = {{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};
    b.half = {half, half, half};
    return {b};
}
}  // namespace

OPENUSM_TEST(GlassHouse, only_the_first_list_counts) {
    gh::Lists lists;
    CHECK_TRUE(lists.active().empty());
    lists.add("city_ghouse", 2);
    CHECK_TRUE(lists.active() == std::vector<std::string>{"city_ghouse"});
    lists.add("s01_field_fight", 0);
    lists.add("s01_street_fight", 0);
    CHECK_TRUE((lists.active() == std::vector<std::string>{"s01_field_fight", "s01_street_fight"}));
    lists.remove("s01_field_fight");
    lists.remove("s01_street_fight");
    lists.remove("unknown");
    CHECK_TRUE(lists.active() == std::vector<std::string>{"city_ghouse"});
}

OPENUSM_TEST(GlassHouse, a_turned_box) {
    auto house = box_at(10, 2);
    CHECK_TRUE(gh::contains(house, {11.9f, 0, 0}) && !gh::contains(house, {12.1f, 0, 0}));
    const float s = std::sqrt(0.5f);
    house[0].rows = {{{s, 0, s}, {0, 1, 0}, {-s, 0, s}}};
    CHECK_TRUE(gh::contains(house, {12.7f, 0, 0}));        // now a corner points along x
    CHECK_TRUE(!gh::contains(house, {11.9f, 0, 1.9f}));
}

OPENUSM_TEST(GlassHouse, the_hero_is_jumped_back) {
    gh::Watch watch;
    watch.step(true, {1, 2, 3}, 0.1f);
    CHECK_TRUE(!watch.jump_back(false));
    watch.step(false, {5, 2, 3}, 0.1f);
    CHECK_TRUE(watch.jump_back(false) && !watch.jump_back(true));
    CHECK_EQ(watch.last_inside[0], 1.0f);

    world::WalkController body;
    body.position = {5, 0, 0};
    body.grounded = true;
    body.momentum = {6, 0, 0};
    world::JumpProfile profile{};
    profile.type_height[14] = 2;
    profile.type_distance[14] = 6;
    const auto facing = body.leave_glass_wall(profile, {1, 0, 0});
    CHECK_TRUE(facing[0] < -0.99f);
    CHECK_TRUE(!body.grounded && body.momentum[0] < 0 && body.vertical_speed > 0 && body.jump_type == 14);
    watch.jumped();
    CHECK_TRUE(!watch.outside && watch.message == gh::kMessageSeconds);
    watch.step(true, {1, 2, 3}, 3);
    CHECK_EQ(watch.message, 0.0f);
}

OPENUSM_TEST(GlassHouseCorpus, every_house_of_the_game) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the glass houses");
    const auto files = fs::list_directory(root);
    CHECK_OK(files, "corpus directory");
    std::size_t houses = 0, boxes = 0, rotated = 0;
    bool city = false;
    for (const auto& f : *files) {
        if (f.is_directory || fs::extension_of(f.path) != ".PCPACK") continue;
        const auto bytes = fs::read_file(f.path);
        if (!bytes) continue;
        const auto dir = format::parse_pcpack_directory(bytes->data(), bytes->size());
        if (!dir) continue;
        for (const auto& row : dir->generic_entries) {
            if (row.key_type != gh::kKeyType) continue;
            const auto view = format::pcpack_payload_view(bytes->data(), bytes->size(), row);
            CHECK_OK(view, "glass house payload");
            const auto house = gh::parse_house(view->data, view->size);
            CHECK_OK(house, "glass house");
            CHECK_EQ(view->size, std::size_t{0x14} + house->size() * 0x48);
            ++houses;
            for (const auto& b : *house) {
                ++boxes;
                CHECK_TRUE(gh::contains(*house, b.center));
                for (const auto& r : b.rows)
                    CHECK_TRUE(std::fabs(r[0] * r[0] + r[1] * r[1] + r[2] * r[2] - 1) < 1e-2f);
                rotated += std::fabs(b.rows[0][0]) < 0.999f;
            }
            if (row.name_hash == 0x37692943u) {  // city_ghouse: the Daily Bugle is inside, the open sea is not
                city = true;
                CHECK_TRUE(gh::contains(*house, {-300, 50, -300}));
                CHECK_TRUE(!gh::contains(*house, {4000, 0, 4000}));
            }
        }
    }
    std::printf("GLASS_HOUSE houses=%zu boxes=%zu rotated=%zu\n", houses, boxes, rotated);
    CHECK_EQ(houses, std::size_t{53});
    CHECK_TRUE(city);
}

#include "test_harness.h"
#include "world/debris.h"

#include <cmath>
#include <cstring>
#include <vector>

#include "core/retail_string_hash.h"
#include "format/breakable.h"

using namespace openusm::world::debris;

namespace {

Shape box(float x, float y, float z, float half = 0.25f) {
    Shape s;
    s.pose = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, x, y, z, 1};
    s.half = {half, half, half};
    return s;
}
// A floor at y = 0.
std::optional<Contact> floor_trace(const Vec3& from, const Vec3& to) {
    if (from[1] < 0 || to[1] >= 0) return std::nullopt;
    const float t = from[1] / (from[1] - to[1]);
    return Contact{{from[0] + (to[0] - from[0]) * t, 0, from[2] + (to[2] - from[2]) * t}, {0, 1, 0}};
}
std::optional<Contact> nothing(const Vec3&, const Vec3&) { return std::nullopt; }

}  // namespace

OPENUSM_TEST(Debris, leaves_with_the_speed_and_spread_of_its_object) {
    Debris d;
    std::vector<int> draws{0, 0x7FFF, 0x4000, 0, 0x4000, 0x7FFF};
    std::size_t next = 0;
    CHECK_TRUE(d.start(1, {box(0, 1, 0)}, {0, 10, 0}, 10, 5, 0, [&] { return draws[next++]; }));
    const auto& b = d.props()[0].bodies[0];
    // The order of 0x59BE52: z, y, x for the speed, then for the turn.
    CHECK_TRUE(std::abs(b.velocity[2] + 10) < 0.01f && std::abs(b.velocity[1] - 20) < 0.01f && std::abs(b.velocity[0]) < 0.01f);
    CHECK_TRUE(std::abs(b.spin[2] + 10) < 0.01f && std::abs(b.spin[1]) < 0.01f && std::abs(b.spin[0] - 10) < 0.01f);
}

OPENUSM_TEST(Debris, falls_at_the_gravity_of_the_solver) {
    Debris d;
    d.start(1, {box(0, 100, 0)}, {0, 0, 0}, 0, 5, 0, [] { return 0x4000; });
    for (int i = 0; i < 60; ++i) d.step(1 / 60.0f, nothing);
    CHECK_TRUE(std::abs(d.props()[0].bodies[0].velocity[1] + 9.8f) < 0.01f);
}

OPENUSM_TEST(Debris, comes_to_rest_on_the_floor_and_stays) {
    Debris d;
    int seed = 7;
    const auto draw = [&] { return seed = (seed * 1103 + 12345) & 0x7FFF; };
    d.start(1, {box(0, 1, 0), box(0.5f, 1, 0), box(0, 1.5f, 0)}, {0, 10, 0}, 10, 20, 0, draw);
    for (int i = 0; i < 60 * 19; ++i) d.step(1 / 60.0f, floor_trace);
    for (const auto& b : d.props()[0].bodies) {
        CHECK_TRUE(b.resting);
        CHECK_TRUE(b.position[1] > 0.2f && b.position[1] < 0.5f);
        CHECK_TRUE(std::abs(b.position[0]) < 60 && std::abs(b.position[2]) < 60);
        const auto p = b.pose();
        CHECK_TRUE(std::abs(p[0] * p[0] + p[1] * p[1] + p[2] * p[2] - 1) < 1e-3f);
    }
    for (int i = 0; i < 120; ++i) d.step(1 / 60.0f, floor_trace);
    CHECK_TRUE(!d.props()[0].moving);
}

OPENUSM_TEST(Debris, ten_props_and_thirty_two_bodies) {
    Debris d;
    const auto still = [] { return 0x4000; };
    for (std::uint32_t i = 0; i < 10; ++i) CHECK_TRUE(d.start(i, {box(0, 1, 0)}, {}, 0, 5 + float(i), 0, still));
    CHECK_TRUE(d.start(10, {box(0, 1, 0)}, {}, 0, 5, 0, still));
    CHECK_TRUE(!d.find(0)->moving && d.find(1)->moving);  // the one with least time left
    Debris busy;
    CHECK_TRUE(busy.start(1, std::vector<Shape>(30, box(0, 1, 0)), {}, 0, 5, 3, still));
    CHECK_TRUE(!busy.start(2, std::vector<Shape>(3, box(0, 1, 0)), {}, 0, 5, 0, still));
    CHECK_EQ(busy.find(2)->bodies.size(), std::size_t(3));  // standing where they were
    CHECK_TRUE(busy.start(3, std::vector<Shape>(2, box(0, 1, 0)), {}, 0, -1, 0, still));
    CHECK_TRUE(busy.find(3)->seconds == kDefaultSeconds);
}

OPENUSM_TEST(Breakable, only_one_whole_damage_interface_counts) {
    std::vector<std::uint8_t> image(0x400);
    const auto put = [&](std::size_t at, float v) { std::memcpy(image.data() + 0x40 + at, &v, 4); };
    const auto word = [&](std::size_t at, std::uint32_t v) { std::memcpy(image.data() + 0x40 + at, &v, 4); };
    CHECK_TRUE(!openusm::format::find_breakable(image.data(), image.size()));
    put(0x1D4, 1);
    put(0x1D8, 1);
    put(0x1FC, 5);
    put(0x204, 5);
    put(0x214, 1000);
    put(0xE0, 10);
    put(0xE8, 10);
    put(0xEC, 5);
    word(0xD8, 0x1234);
    word(0x1F8, 0x30000);
    const auto found = openusm::format::find_breakable(image.data(), image.size());
    CHECK_TRUE(found.has_value());
    if (!found) return;
    CHECK_TRUE(found->replaced() && found->hidden() && found->loses_collision());
    CHECK_TRUE(found->hit_points == 5 && found->velocity[1] == 10 && found->spread == 10 && found->seconds == 5);
    put(0x204, 6);  // value and maximum differ
    CHECK_TRUE(!openusm::format::find_breakable(image.data(), image.size()));
}

OPENUSM_TEST(Breakable, the_script_of_the_pieces_says_when_they_go) {
    using openusm::format::find_piece_end;
    std::vector<std::uint8_t> image(1972);
    const auto script = [&](std::size_t at, const char* name) {
        const std::uint32_t hash = name ? openusm::retail_hash(name) : 0;
        std::memcpy(image.data() + at, &hash, 4);
    };
    CHECK_TRUE(!find_piece_end(image.data(), image.size()));
    CHECK_TRUE(!find_piece_end(nullptr, 0));
    script(0x100, "DESTROY_PROP");  // not where an entity has its script
    CHECK_TRUE(!find_piece_end(image.data(), image.size()));
    script(0x788, "DESTROY_PROP");
    auto end = find_piece_end(image.data(), image.size());
    CHECK_TRUE(end && end->delay == 0 && end->fade == 0);
    script(0x788, "OBJECT_FADE_AWAY");
    end = find_piece_end(image.data(), image.size());
    CHECK_TRUE(end && end->delay == 0.5f && end->fade == 1.5f);
    script(0x788, "CAR_PROP_PHYSICS_FX");
    end = find_piece_end(image.data(), image.size());
    CHECK_TRUE(end && end->delay == 0 && end->fade == 2);
}

OPENUSM_TEST(Debris, a_shape_is_the_box_of_its_vertices) {
    struct V { Vec3 position; };
    const auto shape = shape_of(Pose{}, std::vector<V>{{{-1, 0, 2}}, {{3, 1, 2}}, {{0, -1, 4}}});
    CHECK_TRUE((shape.center == Vec3{1, 0, 3}) && (shape.half == Vec3{2, 1, 1}));
}

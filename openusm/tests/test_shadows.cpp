// Tests for engine/world/shadows and engine/world/atmosphere. Expected values
// come from the arithmetic recovered from USM.exe (see the headers); the
// volume tests check the geometry itself: closed, and enclosing exactly the
// points the box hides from the light.

#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <vector>

#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "test_harness.h"
#include "world/aeps_sim.h"
#include "world/atmosphere.h"
#include "world/city_gradients.h"
#include "world/rain_system.h"
#include "world/shadows.h"

namespace {

using namespace openusm::world::shadows;
namespace atmosphere = openusm::world::atmosphere;

bool near(float a, float b, float eps = 1e-4f) { return std::fabs(a - b) <= eps; }
#define CHECK_FLOAT(a, b) CHECK_MSG(near((a), (b)), std::to_string(a) + " vs " + std::to_string(b))

// Signed crossings of a ray from `from` along `direction`: non-zero inside.
int crossings(const std::vector<Vec3>& triangles, const Vec3& from, const Vec3& direction) {
    int total = 0;
    for (std::size_t i = 0; i + 2 < triangles.size(); i += 3) {
        const auto &a = triangles[i], &b = triangles[i + 1], &c = triangles[i + 2];
        const auto sub = [](const Vec3& u, const Vec3& v) { return Vec3{u[0] - v[0], u[1] - v[1], u[2] - v[2]}; };
        const auto cross = [](const Vec3& u, const Vec3& v) {
            return Vec3{u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]};
        };
        const auto dot = [](const Vec3& u, const Vec3& v) { return u[0] * v[0] + u[1] * v[1] + u[2] * v[2]; };
        const auto e1 = sub(b, a), e2 = sub(c, a), h = cross(direction, e2);
        const float det = dot(e1, h);
        if (std::fabs(det) < 1e-9f) continue;
        const auto s = sub(from, a);
        const float u = dot(s, h) / det;
        const auto q = cross(s, e1);
        const float v = dot(direction, q) / det, t = dot(e2, q) / det;
        if (u < 0 || v < 0 || u + v > 1 || t <= 0) continue;
        total += det > 0 ? 1 : -1;
    }
    return total;
}

OPENUSM_TEST(Shadows, caster_view_test) {
    const Vec3 eye{0, 0, 0}, ahead{0, 0, 1};
    CHECK(caster_in_view(eye, ahead, {0, 0, 49}, 1));
    CHECK_FALSE(caster_in_view(eye, ahead, {0, 0, 50.5f}, 1));
    CHECK_FALSE(caster_in_view(eye, ahead, {0, 0, -1.5f}, 1));
    CHECK(caster_in_view(eye, ahead, {0, 0, -0.5f}, 1));
    CHECK(caster_in_view(eye, ahead, {10, 0, 10}, 1));       // 45 degrees
    CHECK_FALSE(caster_in_view(eye, ahead, {20, 0, 10}, 1));  // 63 degrees
}

OPENUSM_TEST(Shadows, simple_alpha_time_and_height) {
    CHECK_FLOAT(*simple_alpha(1, 0, 1), 0.8f);
    CHECK_FLOAT(*simple_alpha(0.4f, 1, 1), 0.64f);  // night doubles, capped at 1
    CHECK_FLOAT(*simple_alpha(1, 1, 1), 0.8f);
    CHECK_FLOAT(*simple_alpha(1, 2, 0), 0.5f);
    CHECK_FLOAT(*simple_alpha(1, 0, -0.3f), 1.0f);
    CHECK(simple_alpha(1, 0, 4.9f).has_value());
    CHECK_FALSE(simple_alpha(1, 0, 5.0f).has_value());
}

OPENUSM_TEST(Shadows, projected_radius_alpha_axis) {
    CHECK_FLOAT(projected_radius(1.0f), 1.1f);
    CHECK_FLOAT(projected_radius(3.5f), 2.0f);
    CHECK_FLOAT(projected_radius(20.0f), 3.75f);
    CHECK_FLOAT(*projected_alpha(0, 0), 0.4f);
    CHECK_FLOAT(*projected_alpha(1, 3.5f), 0.4f);
    CHECK_FLOAT(*projected_alpha(2, 0), 0.2f);
    CHECK_FALSE(projected_alpha(0, 7.0f).has_value());
    const auto straight = projected_axis({0, -1, 0});
    CHECK_FLOAT(straight[1], 1.0f);
    const auto leaning = projected_axis({0.6f, -0.8f, 0});
    CHECK_FLOAT(leaning[0] / leaning[1], -0.6f / 2.8f);
}

OPENUSM_TEST(Shadows, projected_slots_keep_two) {
    ProjectedSlots slots;
    auto first = slots.offer(10, 1.0f);
    CHECK(first.outcome == ProjectedSlots::Outcome::Taken);
    CHECK_EQ(first.slot, std::size_t{1});
    // A weaker second caster fills slot 0; a third weaker one gets nothing.
    auto second = slots.offer(11, 0.5f);
    CHECK(second.outcome == ProjectedSlots::Outcome::Taken);
    CHECK_EQ(second.slot, std::size_t{0});
    CHECK(slots.offer(12, 0.2f).outcome == ProjectedSlots::Outcome::Refused);
    // A stronger one evicts the weakest.
    const auto third = slots.offer(13, 2.0f);
    CHECK_EQ(third.slot, std::size_t{0});
    CHECK(third.evicted && *third.evicted == 11);
}

OPENUSM_TEST(Shadows, projected_slots_stronger_second_evicts) {
    // 0x59B1A7 compares slot 1 with the 9e9 an empty slot 0 still holds.
    ProjectedSlots slots;
    CHECK_EQ(slots.offer(1, 1.0f).slot, std::size_t{1});
    const auto next = slots.offer(2, 3.0f);
    CHECK_EQ(next.slot, std::size_t{1});
    CHECK(next.evicted && *next.evicted == 1);
    CHECK_FALSE(slots.occupant(0).has_value());
}

OPENUSM_TEST(Shadows, projector_maps_the_box) {
    const Vec3 origin{5, 2, -3}, axis = projected_axis({0.5f, -0.7f, 0.5f});
    const auto projector = make_projector(origin, axis, 2.0f);
    const auto centre = projector.map(origin);
    CHECK_FLOAT(centre[0], 0);
    CHECK_FLOAT(centre[1], 0);
    CHECK_FLOAT(centre[2], 0);
    const auto below = projector.map({origin[0] - 3 * axis[0], origin[1] - 3 * axis[1], origin[2] - 3 * axis[2]});
    CHECK_FLOAT(below[0], 0);
    CHECK_FLOAT(below[1], 0);
    CHECK_FLOAT(below[2], 3);
    // A step of one radius across the axis reaches the edge of the map.
    const auto& u = projector.rows[0];
    const auto edge = projector.map({origin[0] + 4 * u[0], origin[1] + 4 * u[1], origin[2] + 4 * u[2]});
    CHECK_FLOAT(edge[0], 1);
    CHECK_FLOAT(edge[1], 0);
}

OPENUSM_TEST(Shadows, floor_plane_follows_the_normal) {
    const auto flat = floor_plane({0, 0, 1}, {0, 1, 0}, {1, 2, 3});
    const auto corner = flat.at({1, 0, 1}, 2);
    CHECK_FLOAT(corner[1], 2.01f);
    CHECK_FLOAT(corner[2], 5);
    CHECK_FLOAT(std::fabs(corner[0] - 1), 2);
    const float r = std::sqrt(0.5f);
    const auto slope = floor_plane({0, 0, 1}, {0, r, -r}, {0, 0, 0});
    const auto ahead = slope.at({0, 0, 1}, 1);
    CHECK_FLOAT(ahead[1], r + 0.01f * r);
    CHECK_FLOAT(ahead[2], r - 0.01f * r);
}

OPENUSM_TEST(Shadows, building_light_is_steep_and_unit) {
    const auto low = building_light({0.9f, -0.3f, 0.316228f});
    CHECK_FLOAT(low[1], -0.7f);
    CHECK_FLOAT(low[0] * low[0] + low[1] * low[1] + low[2] * low[2], 1.0f);
    CHECK_FLOAT(low[0] / low[2], 0.9f / 0.316228f);
    const auto high = building_light({0, -1, 0});
    CHECK_FLOAT(high[1], -1.0f);
}

OPENUSM_TEST(Shadows, building_volume_is_closed_and_encloses_the_shadow) {
    const Vec3 light = building_light({0.5f, -0.7f, 0.5f});
    const std::array<Vec3, 3> axes{{{5, 0, 0}, {0, 10, 0}, {0, 0, 5}}};
    for (const float turn : {0.0f, 0.6f, 2.1f}) {
        for (const float mirror : {1.0f, -1.0f}) {
            auto turned = axes;
            turned[0] = {5 * std::cos(turn) * mirror, 0, 5 * std::sin(turn) * mirror};
            turned[2] = {-5 * std::sin(turn), 0, 5 * std::cos(turn)};
            std::vector<Vec3> volume;
            append_building_volume(volume, {0, 10, 0}, turned, light);
            CHECK_EQ(volume.size(), kVolumeVertices);
            // Every directed edge has its opposite: the surface is closed.
            std::map<std::tuple<int, int, int, int, int, int>, int> edges;
            const auto key = [](float v) { return static_cast<int>(std::lround(v * 100)); };
            for (std::size_t i = 0; i < volume.size(); i += 3)
                for (std::size_t k = 0; k < 3; ++k) {
                    const auto &a = volume[i + k], &b = volume[i + (k + 1) % 3];
                    ++edges[{key(a[0]), key(a[1]), key(a[2]), key(b[0]), key(b[1]), key(b[2])}];
                    --edges[{key(b[0]), key(b[1]), key(b[2]), key(a[0]), key(a[1]), key(a[2])}];
                }
            bool closed = true;
            for (const auto& edge : edges) closed = closed && edge.second == 0;
            CHECK(closed);
            const Vec3 ray{0.123f, 0.913f, 0.0871f};
            const float reach = 12 / 0.7f;  // from 12 m high down to the street
            const Vec3 shaded{light[0] * reach, 0.05f, light[2] * reach};
            CHECK(crossings(volume, shaded, ray) != 0);
            CHECK_EQ(crossings(volume, {-shaded[0], 0.05f, -shaded[2]}, ray), 0);
            CHECK_EQ(crossings(volume, {0.1f, 20.5f, 0.2f}, ray), 0);  // the roof stays lit
        }
    }
}

OPENUSM_TEST(Shadows, building_range_depends_on_size) {
    const std::array<Vec3, 3> small{{{1, 0, 0}, {0, 2, 0}, {0, 0, 1}}}, big{{{8, 0, 0}, {0, 20, 0}, {0, 0, 8}}};
    CHECK(building_in_range({0, 0, 0}, {59, 500, 0}, small));
    CHECK_FALSE(building_in_range({0, 0, 0}, {61, 0, 0}, small));
    CHECK(building_in_range({0, 0, 0}, {250, 0, 0}, big));
    CHECK_FALSE(building_in_range({0, 0, 0}, {251, 0, 0}, big));
}

OPENUSM_TEST(Atmosphere, remaster_fog) {
    constexpr float weather = 0.00035f;
    CHECK_FLOAT(atmosphere::remaster_haze_density(weather, 0), weather);
    const float close = atmosphere::remaster_haze_density(weather, 20);
    const float far = atmosphere::remaster_haze_density(weather, 100);
    CHECK(far > weather);
    CHECK(close > far);
    CHECK_FLOAT((close - weather) * (480.0f - 35.0f), 2.3025851f);
}

OPENUSM_TEST(Atmosphere, distance_fog) {
    CHECK_FLOAT(atmosphere::clip_distance(50), 1050);
    CHECK_FLOAT(atmosphere::clip_distance(1), 119);
    CHECK_FLOAT(atmosphere::clip_distance(100), 2000);
    const auto near_fog = atmosphere::distance_fog(1, 0);
    CHECK_FLOAT(near_fog.start, 100);
    CHECK_EQ(near_fog.colour, 0xffade1ffu);
    const auto night = atmosphere::distance_fog(50, 1);
    CHECK_FLOAT(night.start, 850);
    CHECK_EQ(night.colour, 0xff1a223cu);
    CHECK_FLOAT(atmosphere::fog_factor(night, 800), 1);
    CHECK_FLOAT(atmosphere::fog_factor(night, 950), 0.5f);
    CHECK_FLOAT(atmosphere::fog_factor(night, 2000), 0);
}

OPENUSM_TEST(Atmosphere, ambient_per_time_of_day) {
    CHECK_FLOAT(atmosphere::ambient(0)[0], 0.313726f * 0.68f);
    CHECK_FLOAT(atmosphere::ambient(1)[2], 0.313726f * 0.392157f);
    CHECK_FLOAT(atmosphere::ambient(3)[1], 0.313726f * 0.68f * 0.65098f);
}

OPENUSM_TEST(Atmosphere, hero_change_cycles_the_time) {
    using openusm::world::atmosphere::cycle_time_of_day;
    CHECK_EQ(cycle_time_of_day(0), std::size_t{1});
    CHECK_EQ(cycle_time_of_day(2), std::size_t{3});
    CHECK_EQ(cycle_time_of_day(3), std::size_t{0});
}

OPENUSM_TEST(BuildingLight, ramps_and_lod_steps) {
    namespace light = openusm::world::city_gradients;
    CHECK(std::string(light::wall_ramp(1)) == "us_night_light");
    CHECK(std::string(light::window_ramp(3)) == "us_sunset_light_window");
    CHECK(light::uses_ramps("usbuildingsimple") && light::uses_ramps("usm_building"));
    CHECK_FALSE(light::uses_ramps("usstreet"));
    // Night: warm at the street, almost black blue on the roofs.
    CHECK(light::lod_steps(1)[0][0] > 0.8f);
    CHECK_EQ(light::lod_steps(1)[3][0], 0.0f);
    CHECK_EQ(light::lod_step(-4), std::size_t{0});
    CHECK_EQ(light::lod_step(12.4f), std::size_t{0});
    CHECK_EQ(light::lod_step(12.6f), std::size_t{1});
    CHECK_EQ(light::lod_step(500), std::size_t{3});
    CHECK(light::lod_hidden({0, 10, 0}, {166, 0, 0}));
    CHECK_FALSE(light::lod_hidden({0, 10, 0}, {168, 0, 0}));
    CHECK_FALSE(light::lod_hidden({0, 301, 0}, {10, 0, 0}));
}

// The position jitter and its clamp work in the system's space: the same
// system far from the world origin gives the same shape there.
OPENUSM_TEST(Rain, drops_follow_their_emitter) {
    namespace fx = openusm::world::aeps;
    openusm::format::aeps::System system;
    auto& emitter = system.emitters.emplace_back();
    emitter.shader_class = 7;
    emitter.has_particle_shader = true;
    auto& shader = emitter.particle;
    shader.jitter = 1;
    shader.copies = 1;
    shader.time_scale = 1;
    shader.jitter_block[1] = {0, -30, 0, 0};
    shader.jitter_block[4] = {-100, -100, -100, 0};
    shader.jitter_block[5] = {100, 100, 100, 0};
    fx::Instance near, far;
    fx::start(near, &system, {0, 0, 0}, 1);
    fx::start(far, &system, {900, 20, -400}, 1);
    fx::Particle drop;
    drop.age = 0.5f;
    drop.position = {1, 7, 2};
    near.emitters[0].particles.push_back(drop);
    drop.position = {901, 27, -398};
    far.emitters[0].particles.push_back(drop);
    std::vector<fx::Billboard> a, b;
    fx::build_billboards(near, {1, 0, 0}, {0, 1, 0}, a);
    fx::build_billboards(far, {1, 0, 0}, {0, 1, 0}, b);
    CHECK_EQ(a.size(), std::size_t{1});
    CHECK_EQ(b.size(), std::size_t{1});
    CHECK(std::fabs(a[0].corner[0].y - (7 - 15)) < 1e-3f);
    CHECK(std::fabs(b[0].corner[0].x - 901) < 1e-3f);
    CHECK(std::fabs(b[0].corner[0].y - (27 - 15)) < 1e-3f);
    CHECK(std::fabs(b[0].corner[0].z + 398) < 1e-3f);
}

OPENUSM_TEST(Rain, only_three_scripts) {
    using openusm::world::rain::script_has_rain;
    CHECK(script_has_rain("S01_FATHERS_PRIDE"));
    CHECK(script_has_rain("s13_final_battle"));
    CHECK_FALSE(script_has_rain("s02_workout"));
    CHECK_FALSE(script_has_rain("s13"));
}

OPENUSM_TEST(Rain, splashes_and_puddles_follow_the_camera) {
    namespace rain = openusm::world::rain;
    rain::View view;
    view.camera = {100, 3, 0};
    view.hero = {100, 0, 5};
    // Flat street at 0 with a 5 m roof over x > 110.
    view.cast = [](const rain::Vec3& from, const rain::Vec3& to) -> std::optional<rain::Floor> {
        const float y = from[0] > 110 ? 5.0f : 0.0f;
        if (from[1] < y || to[1] > y) return std::nullopt;
        return rain::Floor{{from[0], y, from[2]}, {0, 1, 0}};
    };
    rain::RainSystem system(7);
    system.advance(4, view);
    for (int i = 0; i < 20; ++i) system.advance(4, view);
    std::size_t splashes = 0, puddles = 0;
    bool roof = false, near_hero = false;
    for (const auto& splash : system.splashes()) {
        splashes += splash.visible;
        roof = roof || splash.position[1] > 4;
        near_hero = near_hero || std::hypot(splash.position[0] - 100, splash.position[2] - 5) <= 1;
        CHECK(std::fabs(splash.position[0] - 100) <= 20.01f);
        CHECK(std::fabs(splash.position[2] - 20.0f / 3) <= 20.01f);
    }
    CHECK_EQ(splashes, rain::kSplashes);
    CHECK(roof);
    CHECK_FALSE(near_hero);
    for (const auto& puddle : system.puddles()) {
        if (!puddle.visible) continue;
        ++puddles;
        CHECK(puddle.position[1] < 1);  // never on the roof
        CHECK(puddle.scale >= 0.75f && puddle.scale <= 2.25f);
        CHECK(puddle.alpha <= rain::kPuddleAlpha + 1e-5f);
        CHECK(puddle.frame >= 0 && puddle.frame < rain::kPuddleFrames);
    }
    CHECK_EQ(puddles, rain::kPuddles);
    // Moving away recycles the puddles left behind.
    view.camera[0] = view.hero[0] = 0;
    for (int i = 0; i < 40; ++i) system.advance(4, view);
    std::size_t behind = 0;
    for (const auto& puddle : system.puddles()) behind += puddle.visible && puddle.position[0] > 60;
    CHECK_EQ(behind, std::size_t{0});
}

OPENUSM_TEST(Shadows, corpus_hires_entities) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the entity shadow flags");
    using namespace openusm;
    constexpr std::uint32_t kEntity = 4, kCasts = 0x40000u, kHires = 0x8000000u;
    std::set<std::uint32_t> hires, simple;
    for (const auto& item : std::filesystem::directory_iterator(root)) {
        if (item.path().extension() != ".PCPACK") continue;
        const auto bytes = fs::read_file(item.path().string());
        if (!bytes) continue;
        const auto directory = format::parse_pcpack_directory(bytes->data(), bytes->size());
        if (!directory) continue;
        for (const auto& row : directory->generic_entries) {
            if (row.key_type != kEntity || row.payload_size < 0x40) continue;
            const auto view = format::pcpack_payload_view(bytes->data(), bytes->size(), row);
            if (!view) continue;
            // 16-byte mash header, vtable word, then the entity flags (+4).
            std::uint32_t flags = 0;
            std::memcpy(&flags, view->data + 0x14, 4);
            if ((flags & (kCasts | kHires)) == (kCasts | kHires)) hires.insert(row.name_hash);
            else if (flags & kCasts) simple.insert(row.name_hash);
        }
    }
    CHECK(simple.count(retail_hash("vcl_modcar")) == 1);  // control: simple casters exist
    CHECK(simple.count(retail_hash("ped_male")) == 1);
    for (const auto name : hires_entities())
        CHECK_MSG(hires.count(retail_hash(name)) == 1, std::string(name));
    for (const auto hash : hires) CHECK_MSG(is_hires_entity(hash), std::to_string(hash));
}

}  // namespace

// The things a script makes stop people: world/script_solids.h.
#include <cmath>
#include <memory>
#include <string>
#include <vector>

#include "test_harness.h"
#include "world/script_effects.h"
#include "world/script_solids.h"
#include "world/walk_controller.h"

using namespace openusm::world;

namespace {
// A wall of 4 m by 3 across the local z axis.
ScriptSolids::Mesh wall() {
    auto mesh = std::make_shared<openusm::format::Colmesh>();
    mesh->nodes.push_back({{0, 1.5f, 0}, 2.5f, true, 0, 0, 0});
    mesh->leaves.push_back({0, {{-2, 0, 0}, {2, 0, 0}, {2, 3, 0}, {-2, 3, 0}}, {{0, 1, 2}, {0, 2, 3}}});
    return mesh;
}
std::size_t faces_at(const CollisionSurface& surface, float x, float z) {
    std::size_t count = 0;
    surface.visit(x - 0.5f, x + 0.5f, z - 0.5f, z + 0.5f, [&](const Triangle&) { ++count; });
    return count;
}
}  // namespace

OPENUSM_TEST(ScriptSolids, stationary_rescue_television_uses_its_small_collider) {
    MissionWorld world;
    const auto tv = world.create_entity({}, "cutscenes\\shared\\entities\\tvbox", std::nullopt);
    auto& entity = *world.entity(tv);
    entity.position = {10, 0, 20};
    auto small = *wall();
    small.nodes.front().radius = 0.4f;
    CHECK_TRUE(ScriptSolids::stands(entity, small));
    const auto enabled = script_string_hash("ENABLED");
    const auto suspended = script_string_hash("SUSPENDED");
    entity.ifc[enabled] = 1;
    CHECK_FALSE(ScriptSolids::stands(entity, small));
    entity.ifc[suspended] = 1;
    CHECK_TRUE(ScriptSolids::stands(entity, small));
    entity.solid = false;
    CHECK_FALSE(ScriptSolids::stands(entity, small));
}

OPENUSM_TEST(ScriptSolids, a_wall_of_a_script_stands_where_its_entity_does) {
    MissionWorld world;
    const auto handle = world.create_entity({}, "effects\\entities\\fx_bbarrier_30", std::string("barrier"));
    auto& entity = *world.entity(handle);
    const auto mesh = wall();
    CHECK_FALSE(ScriptSolids::stands(entity, *mesh));  // still at (-999,-999,-999)
    entity.position = {10, 0, 20};
    entity.facing = {1, 0, 0};
    CHECK_TRUE(ScriptSolids::stands(entity, *mesh));
    ScriptSolids solids;
    CHECK_TRUE(solids.update({{handle, mesh, ScriptSolids::pose_of(entity), entity.crawlable}}));
    CHECK_FALSE(solids.update({{handle, mesh, ScriptSolids::pose_of(entity), entity.crawlable}}));
    CHECK_EQ(solids.set().faces.size(), std::size_t{2});
    for (const auto& face : solids.set().faces)
        for (const auto& p : face) CHECK_TRUE(std::fabs(p[0] - 10.0f) < 1e-4f && p[2] > 17.9f && p[2] < 22.1f);
    const std::vector<Triangle> floor;
    const CollisionSurface surface(floor, nullptr, nullptr, nullptr, &solids.set());
    CHECK_EQ(faces_at(surface, 10, 20), std::size_t{2});
    CHECK_EQ(faces_at(surface, 14, 20), std::size_t{0});
    CHECK_TRUE(surface.crawlable(solids.set().faces.front()));
    CHECK_TRUE(solids.update({}));
    CHECK_EQ(faces_at(surface, 10, 20), std::size_t{0});
}

// He walks at it for three seconds: with it he stays on his side, without it he is past.
OPENUSM_TEST(ScriptSolids, the_folder_of_a_type_says_nothing) {
    CHECK_EQ(script_prop_name("Levels\\City\\GN\\entities\\GN_wreckingball"), std::string("gn_wreckingball"));
    CHECK_EQ(script_prop_name("cutscenes\\shared\\entities\\tvbox"), std::string("tvbox"));
    CHECK_EQ(script_prop_name("items\\entities\\barrier_lg"), std::string("barrier_lg"));
    CHECK_EQ(resource_name("a/B.c\\Dd_Ee.ent"), std::string("dd_ee"));
    CHECK_EQ(resource_name("x\\abcdefghijabcdefghijabcdefghijKLM"), std::string("abcdefghijabcdefghijabcdefghij"));
    CHECK_TRUE(script_prop_name("characters\\venom\\venom").empty() && script_prop_name("vehicles\\entities\\vcl_suv").empty());
    CHECK_TRUE(script_prop_name("effect\\aeps\\fx_sparks").empty() && script_prop_name("map").empty());
    CHECK_EQ(ParticleEntities::effect_name("effect\\aeps\\fx_sparks"), std::string("fx_sparks"));
    CHECK_EQ(ParticleEntities::effect_name("effects\\entites\\fx_shock"), std::string("fx_shock"));
    CHECK_TRUE(ParticleEntities::effect_name("items\\entities\\barrier_lg").empty());
}

OPENUSM_TEST(ScriptSolids, a_walking_hero_is_stopped_by_it) {
    MissionWorld world;
    const auto handle = world.create_entity({}, "levels\\city\\zg_int_d\\entities\\zgd_server", std::string("server"));
    world.entity(handle)->position = {0, 0, 5};
    ScriptSolids solids;
    CHECK_TRUE(solids.update({{handle, wall(), ScriptSolids::pose_of(*world.entity(handle)), true}}));
    const std::vector<Triangle> floor{{{{-50, 0, -50}, {-50, 0, 50}, {50, 0, 50}}}, {{{-50, 0, -50}, {50, 0, 50}, {50, 0, -50}}}};
    const auto walked = [&](const SolidSet* set) {
        WalkController body;
        body.grounded = true;
        TraversalInput input;
        input.forward = input.movement = {0, 0, 1};
        for (int i = 0; i < 180; ++i) body.step_traversal(CollisionSurface(floor, nullptr, nullptr, nullptr, set), input, 1.0f / 60);
        return body.position[2];
    };
    CHECK_TRUE(walked(nullptr) > 6.0f);
    CHECK_TRUE(walked(&solids.set()) > 3.5f && walked(&solids.set()) < 5.0f);
}

OPENUSM_TEST(ScriptSolids, nobody_climbs_what_its_script_forbids_and_a_loose_body_stops_nobody) {
    MissionWorld world;
    const auto handle = world.create_entity({}, "effects\\entities\\fx_bplas_contain", std::string("cage"));
    auto& entity = *world.entity(handle);
    entity.position = {0, 0, 0};
    const auto mesh = wall();
    entity.crawlable = false;
    ScriptSolids solids;
    CHECK_TRUE(solids.update({{handle, mesh, ScriptSolids::pose_of(entity), entity.crawlable}}));
    const std::vector<Triangle> floor;
    const CollisionSurface surface(floor, nullptr, nullptr, nullptr, &solids.set());
    CHECK_FALSE(surface.crawlable(solids.set().faces.front()));
    entity.solid = false;
    CHECK_FALSE(ScriptSolids::stands(entity, *mesh));
    entity.solid = true;
    entity.ifc[script_string_hash(std::string("ENABLED"))] = 1;
    CHECK_FALSE(ScriptSolids::stands(entity, *mesh));
    entity.ifc[script_string_hash(std::string("SUSPENDED"))] = 1;
    CHECK_TRUE(ScriptSolids::stands(entity, *mesh));
}

// sh09: the policeman and the thief fall from their roots while they run.
OPENUSM_TEST(ScriptSolids, who_falls_running_lands_on_a_low_thing_and_not_in_it) {
    std::vector<Triangle> faces;
    append_box_surface(faces, {0, -0.5f, 0}, {{{50, 0, 0}, {0, 0.5f, 0}, {0, 0, 50}}});       // the pavement
    append_box_surface(faces, {0, 0.42f, 0}, {{{0.84f, 0, 0}, {0, 0.42f, 0}, {0, 0, 0.84f}}});  // the bags
    // A hollow rock whose side can be walked on: 1 m of rise over 1.25.
    const Point low{10, 0, -3}, far_low{10, 0, 3}, top{11.25f, 1, 3}, top2{11.25f, 1, -3}, end{14, 1, -3}, far_end{14, 1, 3};
    faces.push_back({low, far_low, top});
    faces.push_back({low, top, top2});
    faces.push_back({top2, top, far_end});
    faces.push_back({top2, far_end, end});
    const CollisionSurface surface{faces};
    for (const auto& [start, metres] : {std::pair{-2.0f, 3.0f}, std::pair{9.5f, 3.0f}})
        for (float height = 0.5f; height < 2.4f; height += 0.05f) {
            WalkController body;
            body.position = {start, height, 0};
            body.grounded = false;
            for (float gone = 0; gone < metres; gone += 0.1f) {
                body.step(surface, {1, 0, 0}, false, 1.0f / 60, 6.0f);
                const auto& at = body.position;
                const bool in_bags = std::abs(at[0]) < 0.83f && at[1] < 0.8f;
                const float slope = std::min(1.0f, (at[0] - 10) / 1.25f);
                const bool in_rock = at[0] > 10.05f && at[1] < slope - 0.05f;
                CHECK_FALSE(in_bags || in_rock);
            }
        }
}

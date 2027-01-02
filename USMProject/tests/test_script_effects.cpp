// Tests for world/polytube and world/script_effects. The synthetic cases test
// the software; the corpus case (OPENUSM_CORPUS) runs the storm, the pole and
// the cables of the shipped S01 script and prints what it saw first.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/pc_mission_table.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "test_harness.h"
#include "world/progress_display.h"
#include "world/progression.h"
#include "world/script_effects.h"

using namespace openusm::world;
namespace P = openusm::world::polytube;

namespace {
bool near(float a, float b, float by = 1e-4f) { return std::fabs(a - b) < by; }
}  // namespace

OPENUSM_TEST(Polytube, curves_follow_their_type) {
    const std::vector<P::Point> line{{0, 0, 0}, {1, 0, 0}, {2, 0, 0}, {3, 0, 0}};
    CHECK_EQ(P::curve(line, 8, 1).size(), line.size());  // type 1 is the points
    CHECK_EQ(P::curve(line, 1, 3).size(), line.size());  // and so is one subdivision
    const auto spline = P::curve(line, 3, 3);
    CHECK_EQ(spline.size(), std::size_t{9});
    // Even points on a line stay even with both cubics.
    CHECK_TRUE(near(spline[0][0], 0.0f) && near(spline[1][0], 0.5f) && near(spline.back()[0], 3.0f));
    const std::vector<P::Point> corner{{0, 0, 0}, {1, 1, 0}, {2, 0, 0}};
    const auto through = P::curve(corner, 2, 2), smooth = P::curve(corner, 2, 3);
    CHECK_TRUE(near(through[1][1], 1.0f));       // type 2 goes through its points
    CHECK_TRUE(near(smooth[1][1], 4.0f / 6.0f));  // type 3 rounds them off
}

OPENUSM_TEST(Polytube, a_ribbon_faces_the_camera_and_tiles_along_its_length) {
    P::Look look;
    look.radius = 0.5f;
    look.tiles_per_meter = 2.0f;
    const std::vector<P::Point> line{{0, 0, 0}, {0, 2, 0}, {0, 2, 0}, {0, 3, 0}};
    const auto strips = P::skin(line, look, {0, 1, -10});
    CHECK_EQ(strips.size(), std::size_t{2});  // the repeated point has no stretch
    CHECK_EQ(strips[0].size(), std::size_t{4});
    const auto &a = strips[0][0], &c = strips[0][2];
    CHECK_TRUE(near(std::fabs(a.position[0] - c.position[0]), 0.5f));  // `radius` is its width
    CHECK_TRUE(near(a.position[2], 0.0f));
    CHECK_TRUE(near(a.u, 0.0f) && near(c.u, 1.0f));
    CHECK_TRUE(near(strips[1].back().v, -6.0f));
    look.max_length = 1.0f;
    const auto cut = P::skin(line, look, {0, 1, -10});
    CHECK_EQ(cut.size(), std::size_t{1});
    CHECK_TRUE(near(cut[0][1].position[1], 1.0f));
    look.max_length = -1.0f;
    look.sides = 4;
    const auto tube = P::skin(line, look, {0, 1, -10});
    CHECK_EQ(tube[0].size(), std::size_t{10});  // a closed ring: five points a side
    CHECK_TRUE(near(tube[0][0].position[0], tube[0][8].position[0], 1e-3f));
}

OPENUSM_TEST(Polytube, points_swing_and_wander_round_where_they_were) {
    P::Look look;
    std::vector<P::Point> points{{0, 0, 0}, {5, 0, 0}};
    std::int32_t seed = 0;
    const auto rand = [&seed] { return seed = (seed * 7919 + 104729) % 32768; };
    P::animate_point(look, points.size(), 1, points[1], {1, 0, 0}, 0.2f, P::PointAnim::Swings, rand);
    CHECK_EQ(look.anims.size(), std::size_t{2});
    float low = 5, high = 5;
    for (int i = 0; i < 200; ++i) {
        P::advance(look, points, 0.01f, rand);
        low = std::min(low, points[1][0]);
        high = std::max(high, points[1][0]);
    }
    CHECK_TRUE(near(high, 6.0f, 0.06f) && near(low, 4.0f, 0.06f));
    CHECK_TRUE(near(points[0][0], 0.0f));
    P::animate_point(look, points.size(), 0, {0, 0, 0}, {0.5f, 0, 0}, 0.1f, P::PointAnim::Swings | P::PointAnim::Random, rand);
    float far = 0;
    for (int i = 0; i < 300; ++i) {
        P::advance(look, points, 0.01f, rand);
        for (const auto v : points[0]) far = std::max(far, std::fabs(v));
    }
    CHECK_TRUE(far > 0.1f && far <= 0.51f);
}

OPENUSM_TEST(ScriptEffects, particle_entities_are_the_ones_under_effects) {
    CHECK_EQ(ParticleEntities::effect_name("effects\\aeps\\fx_sparks"), std::string("fx_sparks"));
    CHECK_EQ(ParticleEntities::effect_name("Effects/entites/FX_SHOCK"), std::string("fx_shock"));
    CHECK_EQ(ParticleEntities::effect_name("fx\\entities\\fx_cam_flash"), std::string());
    CHECK_EQ(ParticleEntities::effect_name("polytube"), std::string());
}

OPENUSM_TEST(ScriptEffects, short_script_burst_survives_a_slow_first_frame) {
    using namespace openusm::format::aeps;
    System system;
    auto& emitter = system.emitters.emplace_back();
    emitter.end = 0.05f;
    auto& source = emitter.ops.emplace_back();
    source.cls = kSrcA;
    source.keys = {0.0f, 0.04f};

    MissionWorld world;
    const auto handle = world.create_entity({}, "effects\\aeps\\fx_burst", std::nullopt);
    world.entity(handle)->visible = false;
    ParticleEntities particles;
    const std::vector<std::size_t> effects{0};
    const auto step = [&](float elapsed) {
        particles.step(world, elapsed, [&](const std::string&) { return &effects; },
                       [&](std::size_t) { return &system; });
    };
    step(0.01f);
    CHECK_TRUE(particles.entities().at(handle).playing.empty());

    // Visibility starts the burst even if the previous frame took 100 ms.
    auto& entity = *world.entity(handle);
    entity.visible = true;
    ++entity.shown;
    step(0.1f);
    const auto& playing = particles.entities().at(handle).playing;
    CHECK_EQ(playing.size(), std::size_t{1});
    CHECK_TRUE(playing.empty() || near(playing.front().live.time, 1.0f / 60.0f));

    step(0.1f);
    CHECK_TRUE(playing.empty());

    // Scripts also restart a currently visible emitter through set_visible.
    ++entity.shown;
    step(0.1f);
    CHECK_EQ(playing.size(), std::size_t{1});

    entity.visible = false;
    ++entity.shown;  // show and hide before the next renderer sample
    step(0.1f);
    CHECK_EQ(playing.size(), std::size_t{1});
    CHECK_TRUE(playing.empty() || near(playing.front().live.time, 1.0f / 60.0f));
    step(0.1f);
    CHECK_TRUE(playing.empty());
}

OPENUSM_TEST(ScriptEffects, pre_roll_is_applied_to_restarted_emitters) {
    using namespace openusm::format::aeps;
    const auto handle_type = "effects\\aeps\\fx_smoke";
    MissionWorld world;
    const auto handle = world.create_entity({},handle_type,std::nullopt);
    auto& entity = *world.entity(handle);
    entity.pre_roll = 0.5f;
    System system;
    auto& emitter = system.emitters.emplace_back();
    emitter.end = 1.0f;
    auto& source = emitter.ops.emplace_back();
    source.cls = kSrcA;
    source.keys = {0.0f, 0.9f};
    const std::vector<std::size_t> effects{0};
    ParticleEntities particles;
    const auto sample = [&] {
        particles.step(world,0,[&](const std::string&) { return &effects; },
                       [&](std::size_t) { return &system; });
    };
    sample();
    CHECK_EQ(particles.entities().at(handle).playing.size(),std::size_t{1});
    CHECK_TRUE(near(particles.entities().at(handle).playing.front().live.time,0.5f));
    ++entity.shown;
    sample();
    CHECK_EQ(particles.entities().at(handle).playing.size(),std::size_t{1});
    CHECK_TRUE(near(particles.entities().at(handle).playing.front().live.time,0.5f));
}

OPENUSM_TEST(ScriptEffects, camera_flashes_follow_each_entity_instead_of_their_total) {
    MissionWorld world;
    CameraFlashes flashes;
    const auto first = world.create_entity({},"fx\\entities\\fx_cam_flash",std::nullopt);
    world.entity(first)->visible = false;
    CHECK_FALSE(flashes.step(world));
    world.entity(first)->shown = 1;  // pulse between two render frames
    CHECK_TRUE(flashes.step(world));
    CHECK_FALSE(flashes.step(world));

    world.destroy_entity({},first);
    const auto second = world.create_entity({},"effects/FX_CAM_FLASH",std::nullopt);
    world.entity(second)->visible = false;
    world.entity(second)->shown = 1;
    CHECK_TRUE(flashes.step(world));  // the sum is again one
    world.destroy_entity({},second);
    CHECK_FALSE(flashes.step(world));  // deleting a finished flash cannot start one
}

OPENUSM_TEST(ScriptEffects, comic_effects_use_their_own_or_the_owners_layer) {
    MissionWorld world;
    const auto owner = world.create_entity({},"person",std::string("actor_a"));
    const auto member = world.create_entity({},"part",std::nullopt);
    const auto fx = world.create_entity({},"effects\\aeps\\fx_sparks",std::string("sparks"));
    world.entity(member)->parent = owner;
    world.entity(fx)->parent = member;
    const std::vector<std::vector<std::string>> groups{{"actor_a"},{"sparks"}};
    CHECK_EQ(effect_cast_list(world,*world.entity(fx),groups),std::uint8_t{3});
    CHECK_EQ(effect_cast_list(world,*world.entity(fx),{{"actor_a"}}),std::uint8_t{2});
    CHECK_EQ(effect_cast_list(world,*world.entity(fx),{{}}),std::uint8_t{0});
    world.entity(owner)->parent = fx;
    CHECK_EQ(effect_cast_list(world,*world.entity(fx),{}),std::uint8_t{0});
}

OPENUSM_TEST(ScriptEffectsCorpus, s01_runs_its_storm_its_sparks_and_its_cables) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root) { std::printf("    SKIP_AT: OPENUSM_CORPUS not set\n"); return; }
    std::vector<std::vector<std::uint8_t>> kept;
    kept.reserve(8);
    const auto resource = [&](const char* pack, const std::string& name, std::uint32_t type) {
        EffectScript::Bytes out;
        auto bytes = openusm::fs::read_file(std::string(root) + "/" + pack + ".PCPACK");
        if (!bytes) return out;
        kept.push_back(std::move(*bytes));
        const auto& image = kept.back();
        const auto dir = openusm::format::parse_pcpack_directory(image.data(), image.size());
        if (!dir) return out;
        for (const auto& row : dir->generic_entries) {
            if (row.name_hash != openusm::retail_hash(name.c_str()) || !row.payload_size || (type && row.key_type != type)) continue;
            const auto view = openusm::format::pcpack_payload_view(image.data(), image.size(), row);
            if (view) out = {view->data, view->size};
        }
        return out;
    };
    EffectScript::Source source;
    source.program = resource("PK_S01_FATHERS_PRIDE", "s01_fathers_pride", 15);
    source.library = resource("CITY_ARENA", "all_slc_functions_mac", 0);
    source.game_vars = resource("GAME", "master", 42);
    source.shared_vars = resource("GAME", "master", 43);
    source.data_object = "fathers_pride_data";
    const auto info = resource("CITY_ARENA", "s01_fathers_pride00", 16);
    CHECK_TRUE(source.program.size && source.library.size && info.size);
    if (!source.program.size || !info.size) return;
    source.info.emplace();
    source.info->bytes.assign(info.data, info.data + info.size);
    auto loaded = EffectScript::load(source);
    CHECK_TRUE(static_cast<bool>(loaded));
    if (!loaded) return;
    auto& script = **loaded;
    auto& world = script.world();
    world.map_place = [](const std::string& name) -> std::optional<MissionWorld::MapPlace> {
        if (name != "fk_powerpole_low00") return std::nullopt;
        return MissionWorld::MapPlace{{-900, 0, -700}, {0, 0, 1}, true};
    };
    world.set_hero_position({-1030, 1, -839});
    CHECK_TRUE(script.start("start_effects()"));
    CHECK_TRUE(script.start("lightning_storm_on()", "fx_lightning"));
    CHECK_TRUE(!script.start("no_such_function()"));

    std::size_t thunder = 0, bolts = 0, hidden_after = 0;
    std::set<EntityHandle> seen;
    unsigned flashes = 0;
    float highest = 0;
    for (int frame = 0; frame < 60 * 40; ++frame) {
        world.set_chase_camera({-1030, 5, -845}, {0, 0, 1});
        script.step(EffectScript::kFrame);
        for (const auto& sound : world.take_sounds()) thunder += sound.name.rfind("sfx_lightning_", 0) == 0;
        for (const auto& [handle, tube] : world.polytubes()) {
            if (tube.material != "fx_bolt_core" || !world.entity(handle)->visible) continue;
            if (seen.insert(handle).second) ++bolts;
            const auto* points = world.polytube_control(handle);
            CHECK_TRUE(points && points->size() == 16);
            if (points) for (const auto& p : *points) highest = std::max(highest, p[1]);
        }
        for (const auto& [handle, entity] : world.entities()) {
            (void)handle;
            if (entity.type_name.find("fx_cam_flash") != std::string::npos) flashes = std::max(flashes, entity.shown);
        }
    }
    std::map<std::string, std::size_t> kinds;
    for (const auto& [handle, entity] : world.entities()) {
        ++kinds[entity.type_name];
        hidden_after += seen.count(handle);
    }
    std::size_t cables = 0, white = 0;
    float sway = 0;
    for (const auto& [handle, tube] : world.polytubes()) {
        cables += tube.material == "obj_cable" && tube.sides == 4 && near(tube.radius, 0.065f) && !tube.anims.empty();
        white += tube.additive && tube.sides == 3 && world.entity(handle)->visible;
        if (tube.material == "obj_cable")
            if (const auto* points = world.polytube_control(handle)) sway = std::max(sway, (*points)[0][1] - (*points)[2][1]);
    }
    std::printf("    thunder=%zu bolts=%zu flashes=%u cables=%zu sparks=%zu fx_sparks=%zu faults=%zu unbound=%zu\n", thunder,
                bolts, flashes, cables, white, kinds["effects\\aeps\\fx_sparks"], script.vm().faults().size(),
                script.vm().unbound_natives().size());
    for (const auto& [name, count] : world.unmodelled()) std::printf("    unmodelled %s %zu\n", name.c_str(), count);
    CHECK_TRUE(script.vm().faults().empty());
    CHECK_TRUE(script.vm().unbound_natives().empty());
    CHECK_TRUE(thunder >= 3 && bolts >= 3 && flashes >= 6);
    CHECK_TRUE(near(highest, 81.0f, 5.0f));  // eighty metres over the hero
    CHECK_EQ(hidden_after, std::size_t{0});  // every bolt ends destroyed or is over
    CHECK_EQ(cables, std::size_t{4});
    CHECK_EQ(kinds["effects\\aeps\\fx_sparks"], std::size_t{6});
    CHECK_EQ(kinds["effects\\aeps\\fx_cloudglow"], std::size_t{4});
    CHECK_TRUE(white >= 1);
    CHECK_TRUE(sway > 15.0f);  // the loose ends hang to the street
}

// U24: the city goals of a new game, by the city's own script.
OPENUSM_TEST(ScriptEffectsCorpus, city_goals_of_a_new_game) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root) { std::printf("    SKIP_AT: OPENUSM_CORPUS not set\n"); return; }
    std::vector<std::vector<std::uint8_t>> kept;
    kept.reserve(4);
    const auto resource = [&](const char* pack, const char* name, std::uint32_t type) {
        EffectScript::Bytes out;
        auto bytes = openusm::fs::read_file(std::string(root) + "/" + pack + ".PCPACK");
        if (!bytes) return out;
        kept.push_back(std::move(*bytes));
        const auto& image = kept.back();
        const auto dir = openusm::format::parse_pcpack_directory(image.data(), image.size());
        if (!dir) return out;
        for (const auto& row : dir->generic_entries) {
            if (row.name_hash != openusm::retail_hash(name) || !row.payload_size || (type && row.key_type != type)) continue;
            const auto view = openusm::format::pcpack_payload_view(image.data(), image.size(), row);
            if (view) out = {view->data, view->size};
        }
        return out;
    };
    EffectScript::Source source;
    source.program = resource("CITY_ARENA", "city_arena", 15);
    source.library = resource("CITY_ARENA", "all_slc_functions_mac", 0);
    source.game_vars = resource("GAME", "master", 42);
    source.shared_vars = resource("GAME", "master", 43);
    CHECK_TRUE(source.program.size && source.game_vars.size);
    if (!source.program.size || !source.game_vars.size) return;
    const auto block = openusm::chuck::parse_global_variable_block(source.game_vars.data, source.game_vars.size);
    CHECK_TRUE(static_cast<bool>(block));
    if (!block) return;
    const auto vars = openusm::world::progression::new_game_vars(block->initial).bytes();
    const auto values = openusm::world::progression_display_values(source, vars);
    for (const auto& [name, value] : values) std::printf("    %s = %g\n", name.c_str(), static_cast<double>(value));
    CHECK_TRUE(values.size() >= 16);  // the sixteen counters (and SWING_SPEED)
    CHECK_TRUE(values.count("TOKENS_COLLECTED_TOT_MAX") && values.at("TOKENS_COLLECTED_TOT_MAX") == 190.0f);
    CHECK_TRUE(values.count("TOKENS_COLLECTED_TOT_COUNT") && values.at("TOKENS_COLLECTED_TOT_COUNT") == 0.0f);
}

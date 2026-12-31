// The city's own life on the shipped packs: the hero and the hour change with
// toggle_hero(), the ambient scenes come and go, Venom is hunted, and the
// scripts nothing in the game can start stay out. With the small rules the
// scripts' actors rest on.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/entity_mesh.h"
#include "format/generic_rig.h"
#include "format/map_triggers.h"
#include "format/pc_scene.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "test_harness.h"
#include "world/city_settings.h"
#include "world/parked_cars.h"
#include "world/npc_interactions.h"
#include "world/open_city.h"

namespace {

using namespace openusm;
using namespace openusm::world;

constexpr float kFrame = 1.0f / 30.0f;

std::uint32_t cell(float value) {
    std::uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof bits);
    return bits;
}
LibraryCall call(const char* signature, std::vector<std::uint32_t> args, std::vector<std::optional<std::string>> strings = {}) {
    LibraryCall c;
    c.signature = signature;
    c.args = std::move(args);
    c.strings = std::move(strings);
    c.strings.resize(c.args.size());
    return c;
}

struct Packs {
    struct Pack {
        std::vector<std::uint8_t> bytes;
        std::optional<format::PcPackDirectory> directory;
    };
    std::string root;
    std::map<std::string, Pack> held;

    std::optional<OpenCity::Bytes> get(const std::string& name, std::uint32_t hash, std::uint32_t type) {
        auto [it, fresh] = held.try_emplace(name);
        auto& pack = it->second;
        if (fresh)
            if (auto bytes = fs::read_file(root + "/" + name + ".PCPACK")) {
                pack.bytes = std::move(*bytes);
                if (auto directory = format::parse_pcpack_directory(pack.bytes.data(), pack.bytes.size()))
                    pack.directory = std::move(*directory);
            }
        if (!pack.directory) return std::nullopt;
        for (const auto& row : pack.directory->generic_entries) {
            if (row.name_hash != hash || row.key_type != type || !row.payload_size) continue;
            if (const auto view = format::pcpack_payload_view(pack.bytes.data(), pack.bytes.size(), row))
                return OpenCity::Bytes(view->data, view->data + view->size);
        }
        return std::nullopt;
    }
};

// A free roam after the story, with only `scripts` allowed to start.
struct City {
    MissionWorld world;
    std::unique_ptr<OpenCity> city;
    std::set<std::string> started;
    std::size_t created = 0;
    int frames_ = 0;

    City(Packs& packs, std::set<std::string> scripts, ScriptHero hero, bool everything = false,
         std::vector<std::string> districts = {"FF"}, std::function<bool(const ScriptVector3&)> under_water = {}) {
        OpenCity::Game game;
        game.resource = [&packs](const std::string& pack, std::uint32_t hash, std::uint32_t key) { return packs.get(pack, hash, key); };
        game.supports = [scripts, everything](const std::string& script) { return everything || scripts.count(script) != 0; };
        game.under_water = std::move(under_water);
        world.set_auto_close_dialogs(true);
        city = std::make_unique<OpenCity>(world, game, std::move(districts));
        for (const char* name : {"gv_story_finished", "gv_story_unlocked", "gv_torch_race_000_done", "gv_torch_race_00_done",
                                 "gv_torch_race_01_done", "gv_torch_race_02_done", "gv_torch_race_03_done"})
            city->set_gv(name, 1);  // the torch races open the others
        city->set_gv("gv_num_current_story", 24);
        city->set_hero(hero);
        world.set_hero_position({0, 500, 0});
        world.set_hero_hit_points(100, 100);
        city->start();
    }
    void run(int frames) {
        for (int i = 0; i < frames; ++i) {
            city->set_accept(frames_++ % 20 == 0);
            city->step(kFrame, false);
            world.screen().advance(kFrame);
            if (const auto to = world.take_hero_teleport()) world.set_hero_position(*to);
            if (city->mission()) started.insert(city->mission()->script);
            created = std::max(created, world.entities().size());
        }
    }
};

const char* corpus() {
    const char* root = std::getenv("OPENUSM_CORPUS");
    return root && *root ? root : nullptr;
}

// Rides one race: at every marker in turn, on a wall and on the floor at once,
// and the trick of a wall jump when `tricks`. Venom's victims (cops, helicopters)
// get a blow each half second.
struct Ride {
    bool finished = false, medal = false;
    std::size_t markers = 0, blows = 0;
};
Ride ride(Packs& packs, format::TokenType type, int number, bool tricks, std::function<bool(const ScriptVector3&)> under_water = {}) {
    const auto is = [](const WorldEntity& e, const char* name) { return e.type_name.find(name) != std::string::npos; };
    const auto race = [](const std::string& script) { return script.find("race") != std::string::npos; };
    std::vector<std::string> districts;  // the whole map, BC..PN: a race starts anywhere
    for (char row = 'B'; row <= 'P'; ++row)
        for (char column = 'C'; column <= 'N'; ++column) districts.push_back({row, column});
    City run(packs, {"trick_race", "venom_trick_race"}, type == format::TokenType::RaceVenom ? ScriptHero::Venom : ScriptHero::SpiderMan,
             false, std::move(districts), std::move(under_water));
    auto& city = *run.city;
    Ride result;
    ScriptVector3 aim{};
    bool aimed = false, started = false;
    for (int frame = 0; frame < 6000 && !result.finished; ++frame) {
        if (frame == 100)  // TEST ONLY: open it, whatever the ones before
            for (const auto& token : city.tokens())
                if (token.type == static_cast<int>(type) && token.number == number) {
                    city.set_gv("gv_token_collected", 0, static_cast<std::size_t>(token.id));
                    run.world.set_hero_position({token.position[0], token.position[1], token.position[2]});
                }
        if (frame >= 200 && !started)
            for (const auto& live : city.live_tokens()) {
                const auto& token = city.tokens()[live.index];
                if (token.type != static_cast<int>(type) || token.number != number) continue;
                run.world.set_hero_position({token.position[0], token.position[1], token.position[2]});
                if (frame % 60 == 0) city.press("script_controller::SQUARE_PRESSED");
            }
        const bool free = city.mission() && !run.world.hero_frozen() && city.sv("g_trick_race_controls_locked") == 0;
        if (free && frame % 45 == 0)
            for (const auto& [handle, entity] : run.world.entities()) {
                const bool plane = is(entity, "marktrick_hoopa") || is(entity, "tmvenomhoop");
                if ((entity.kind != WorldEntity::Kind::Trigger && !plane) || entity.hero_inside) continue;
                const auto* led = entity.trigger_follows ? run.world.entity(entity.trigger_follows) : &entity;
                if (!led || (entity.trigger_follows && !is(*led, "fx_tm") && !is(*led, "marktrick"))) continue;
                aim = led->position;
                aimed = true;
                ++result.markers;
                break;
            }
        if (free && frame % 30 == 0) {
            std::vector<EntityHandle> victims;
            for (const auto& [handle, entity] : run.world.entities())
                if (is(entity, "gmu_cop_thin_vm") || is(entity, "vcl_sablecopter")) victims.push_back(handle);
            for (const auto victim : victims) run.world.damage(victim, 10.0f, MissionWorld::kHero), ++result.blows;
        }
        if (free && aimed) {
            const float by = frame % 2 ? 0.4f : -0.4f;  // through the plane, whichever way it looks
            const int axis = frame / 2 % 3;
            run.world.set_hero_position({aim.x + (axis == 0 ? by : 0), aim.y + (axis == 1 ? by : 0), aim.z + (axis == 2 ? by : 0)});
            MissionWorld::Locomotion both;
            both.on_wall = true;
            run.world.set_hero_locomotion(both);
            run.world.set_hero_on_ground(true);
            if (tricks) run.world.raise("entity::TRICK_WALL_JUMP", MissionWorld::kHero);
        }
        run.run(1);
        result.medal |= city.state().hud.medal.visible();
        if (city.mission() && race(city.mission()->script)) started = true;
        else if (started) result.finished = true;
    }
    CHECK_TRUE(city.vm().faults().empty());
    return result;
}

}  // namespace

OPENUSM_TEST(CityLife, a_race_is_won_marker_by_marker) {
    if (!corpus()) SKIP_AT("set OPENUSM_CORPUS for the city packs");
    Packs packs{corpus(), {}};
    using Type = format::TokenType;
    const auto plain = ride(packs, Type::RaceSpiderMan, 9, false);
    const auto walls = ride(packs, Type::RaceSpiderMan, 1, true);   // the fourth marker is a wall jump
    const auto lame = ride(packs, Type::RaceSpiderMan, 1, false);   // who never jumps off a wall
    const auto venom = ride(packs, Type::RaceVenom, 3, false);
    std::printf("    [life] races: plain %zu/%d walls %zu/%d without the jump %zu/%d venom %zu/%d\n", plain.markers, plain.medal,
                walls.markers, walls.medal, lame.markers, lame.medal, venom.markers, venom.medal);
    CHECK_TRUE(plain.medal && walls.medal && venom.medal);
    CHECK_FALSE(lame.medal);
}

// The sixth ring of race 4 hangs at -12, in a volume the map marks dry
// (HI_EXCLUDE_HI_WATER02): 0x52FE00 lets nobody drown there.
OPENUSM_TEST(CityLife, the_race_under_the_sea_level_is_won_in_its_dry_place) {
    if (!corpus()) SKIP_AT("set OPENUSM_CORPUS for the city packs");
    Packs packs{corpus(), {}};
    std::vector<format::MapTrigger> dry;
    if (const auto scene = packs.get("HI", retail_hash("hi"), 10))
        if (auto parsed = format::parse_pc_scene_terrain(scene->data(), scene->size()))
            for (auto& place : parsed->triggers)
                if (place.dry) dry.push_back(std::move(place));
    const auto wet = [&dry](const ScriptVector3& p) {
        return p.y < kSeaLevel &&
               std::none_of(dry.begin(), dry.end(), [&p](const auto& place) { return place.contains({p.x, p.y, p.z}); });
    };
    const auto sea = ride(packs, format::TokenType::RaceSpiderMan, 4, true);
    const auto own = ride(packs, format::TokenType::RaceSpiderMan, 4, true, wet);
    std::printf("    [life] race 4: dry places=%zu sea level alone %zu/%d with them %zu/%d\n", dry.size(), sea.markers, sea.medal,
                own.markers, own.medal);
    CHECK_FALSE(wet({-446.4f, -12.0f, -378.6f}));
    CHECK_FALSE(sea.medal);
    CHECK_TRUE(own.medal);
}

// 0x67AF98: attached, it stands at the origin of its parent.
OPENUSM_TEST(CityLife, a_thing_given_to_another_goes_where_it_is) {
    MissionWorld world;
    std::vector<std::uint32_t> out;
    const auto torch = world.create_entity({}, "characters\\johnny_storm\\johnny_storm", std::string("torch"));
    const auto copter = world.create_entity({}, "vehicles\\entities\\vcl_sablecopter", std::string("copter"));
    const auto put = [&](EntityHandle entity, float x) { world.entity_set_rel_position({}, entity, {x, 0, 0}); };
    const auto give = [&](std::uint32_t to) {
        auto parent = call("set_parent(entity)", {copter, to});
        parent.library_class = 7;
        out.clear();
        CHECK_TRUE(world.library_call({}, parent, out));
    };
    put(torch, 50);
    put(copter, 7);
    give(torch);
    CHECK_EQ(world.entity(copter)->position.x, 50.0f);
    put(torch, 60);
    CHECK_EQ(world.entity(copter)->position.x, 60.0f);
    give(0);  // let go: it stays
    put(torch, 90);
    CHECK_EQ(world.entity(copter)->position.x, 60.0f);
}

// setup_tether / cancel_tether, and 0x68B3F0 on every destination.
OPENUSM_TEST(CityLife, a_leash_holds_where_he_may_go) {
    const Tether none;
    CHECK_EQ(none.hold({50, 0, 0})[0], 50.0f);
    const Tether tied{{10, 0, 0}, 0.0f};
    CHECK_EQ(tied.hold({50, 3, 0})[0], 10.0f);
    MissionWorld world;
    std::vector<std::uint32_t> out;
    const auto cop = world.create_entity({}, "characters\\gmu_cop_thin\\gmu_cop_thin", std::string("cop"));
    auto setup = call("setup_tether(vector3d,num)", {cop, cell(10), cell(1), cell(0), cell(5)});
    setup.library_class = 7;
    CHECK_TRUE(world.library_call({}, setup, out));
    const auto& tether = world.entity(cop)->tether;
    CHECK_EQ(tether.metres, 5.0f);
    CHECK_EQ(tether.hold({13, 1, 0})[0], 13.0f);
    CHECK_EQ(tether.hold({50, 1, 0})[0], 15.0f);
    CHECK_EQ(tether.hold({10, 1, -9})[2], -5.0f);
    auto off = call("disable_collisions()", {cop});
    off.library_class = 7;
    CHECK_TRUE(world.library_call({}, off, out));
    CHECK_FALSE(world.entity(cop)->solid);
}

// 0x66EB00: Beetle keeps flying where S05 has no district loaded.
OPENUSM_TEST(CityLife, a_script_may_keep_somebody_out_of_limbo) {
    MissionWorld world;
    std::vector<std::uint32_t> out;
    const auto beetle = world.create_entity({}, "characters\\beetle\\beetle_s05", std::string("beetle"));
    CHECK_FALSE(world.entity(beetle)->ignores_limbo);
    for (const float on : {1.0f, 0.0f}) {
        auto ask = call("set_ignore_limbo(num)", {beetle, cell(on)});
        ask.library_class = 7;
        CHECK_TRUE(world.library_call({}, ask, out));
        CHECK_EQ(world.entity(beetle)->ignores_limbo, on != 0.0f);
    }
    CHECK_TRUE(world.unmodelled().empty());
}

OPENUSM_TEST(CityLife, switching_the_hero_changes_the_hour_too) {
    if (!corpus()) SKIP_AT("set OPENUSM_CORPUS for the city packs");
    Packs packs{corpus(), {}};
    City run(packs, {}, ScriptHero::SpiderMan);
    run.run(200);
    CHECK_FALSE(run.city->take_hero_swap().has_value());  // the loaded game's own hero
    const auto hour = [&](const char* name) { return static_cast<int>(run.city->gv(name)); };
    const int spider = hour("gv_current_city_tod"), venom = hour("gv_current_venom_city_tod");
    CHECK_TRUE(run.city->toggle_hero());
    run.run(200);
    const auto first = run.city->take_hero_swap();
    CHECK_TRUE(first && first->rfind("venom", 0) == 0);
    CHECK_FALSE(run.city->take_hero_swap().has_value());
    const int spider_after = hour("gv_current_city_tod"), venom_after = hour("gv_current_venom_city_tod");
    std::printf("    [life] hero=%s hours %d,%d -> %d,%d\n", first ? first->c_str() : "-", spider, venom, spider_after, venom_after);
    CHECK_TRUE(spider != spider_after || venom != venom_after);
    run.city->set_hero(ScriptHero::Venom);
    CHECK_TRUE(run.city->toggle_hero());
    run.run(200);
    const auto back = run.city->take_hero_swap();
    CHECK_TRUE(back && back->rfind("venom", 0) != 0);
    CHECK_TRUE(run.city->vm().faults().empty());
}

OPENUSM_TEST(CityLife, ambient_scenes_come_by_themselves_and_the_cut_ones_never) {
    if (!corpus()) SKIP_AT("set OPENUSM_CORPUS for the city packs");
    Packs packs{corpus(), {}};
    City run(packs, {"ca01_moving_civs", "ca03_vehicles", "ca05_venders", "boss_encounter"}, ScriptHero::SpiderMan);
    run.run(100);
    std::set<std::string> forced;
    const char* const switches[] = {"g_force_can_moving_civs", "g_force_can_vehicles", "g_force_can_venders",
                                    "g_force_can_stationary", "g_force_can_rooftop", "g_force_boss_encounter", "g_enable_be"};
    for (const char* script : {"ca01_moving_civs", "ca03_vehicles"}) {
        const auto places = run.city->places(script);
        std::printf("    [life] %s places=%zu\n", script, places.size());
        CHECK_FALSE(places.empty());
        for (int i = 0; i < 240; ++i) {
            if (!run.city->mission() && !places.empty() && i % 8 == 0) {
                const auto& at = places[static_cast<std::size_t>(i / 8) % places.size()];
                run.world.set_hero_position({at.x + 15, at.y + 1, at.z});
            }
            // A scene that is on lasts until he goes away.
            if (run.city->mission() && run.city->mission()->script != script) run.world.set_hero_position({0, 500, 0});
            for (int k = 0; k < 15; ++k) {
                run.run(1);
                for (const char* name : switches)
                    if (run.city->sv(name) != 0) forced.insert(name);
            }
            if (run.started.count(script)) break;
        }
    }
    for (const auto& name : forced) std::printf("    [life] switched on: %s\n", name.c_str());
    for (const auto& name : run.started) std::printf("    [life] started: %s\n", name.c_str());
    CHECK_TRUE(run.started.count("ca01_moving_civs") != 0);
    CHECK_TRUE(run.started.count("ca03_vehicles") != 0);
    CHECK_TRUE(forced.count("g_force_can_moving_civs") && forced.count("g_force_can_vehicles"));  // the control
    CHECK_EQ(forced.size(), std::size_t{2});
    CHECK_FALSE(run.started.count("ca05_venders") || run.started.count("boss_encounter"));
    CHECK_TRUE(run.city->vm().faults().empty());
}

OPENUSM_TEST(CityLife, an_exploded_car_sets_the_police_on_venom) {
    if (!corpus()) SKIP_AT("set OPENUSM_CORPUS for the city packs");
    Packs packs{corpus(), {}};
    City run(packs, {"vmg_hot_pursuit"}, ScriptHero::SpiderMan);
    run.run(200);
    CHECK_TRUE(run.city->toggle_hero());  // spawns hot_pursuit_checker()
    run.run(200);
    run.city->set_hero(ScriptHero::Venom);
    run.run(30);
    CHECK_TRUE(run.started.empty());
    run.city->car_exploded();
    for (int i = 0; i < 100 && !run.city->mission(); ++i) run.run(15);
    CHECK_TRUE(run.started.count("vmg_hot_pursuit") != 0);
    const auto before = run.world.entities().size();
    run.run(900);
    std::printf("    [life] pursuit entities %zu -> %zu\n", before, run.created);
    CHECK_TRUE(run.city->state().hud.score.visible());  // its first call: show_score_widget(1)
    CHECK_TRUE(run.created > before);
    CHECK_TRUE(run.city->vm().faults().empty());
}

// The mission manager's unload: the scene goes and the manager can start it
// again (a retry).
OPENUSM_TEST(CityLife, an_unloaded_script_leaves_nothing_and_starts_again) {
    if (!corpus()) SKIP_AT("set OPENUSM_CORPUS for the city packs");
    Packs packs{corpus(), {}};
    City run(packs, {"ca03_vehicles"}, ScriptHero::SpiderMan);
    run.run(100);
    const auto places = run.city->places("ca03_vehicles");
    CHECK_FALSE(places.empty());
    if (places.empty()) return;
    const auto start = [&] {
        for (int i = 0; i < 300 && !run.city->mission(); ++i) {
            run.city->set_sv("g_enable_sh", 0);  // its events come before the ambient scenes
            const auto& at = places[static_cast<std::size_t>(i / 8) % places.size()];
            run.world.set_hero_position({at.x + 15, at.y + 1, at.z});
            run.run(15);
        }
        return run.city->mission().has_value();
    };
    CHECK_TRUE(start());
    run.run(30);
    static_cast<CityScriptHost&>(*run.city).unload_script();
    run.run(5);
    CHECK_FALSE(run.city->mission().has_value());
    for (const auto& [handle, e] : run.world.entities())
        CHECK_MSG(e.owner.find("ca03") == std::string::npos, "no entity of the script is left");
    std::printf("    [life] status=%.0f clock=%.1f next=%.1f can=%.0f\n", static_cast<double>(run.city->sv("g_mission_status")),
                static_cast<double>(run.city->gv("game_clock_timer")), static_cast<double>(run.city->sv("g_next_can_time")),
                static_cast<double>(run.city->sv("g_enable_can")));
    CHECK_TRUE(start());
    CHECK_TRUE(run.city->vm().faults().empty());
}

OPENUSM_TEST(CityLife, settings_follow_the_scripts_orders) {
    CitySettings s;
    CHECK_TRUE(city_settings_call(s, call("enable_civilians(num)", {cell(0)})));
    CHECK_FALSE(s.civilians);
    CHECK_TRUE(city_settings_call(s, call("set_traffic_model_usage(num,num)", {cell(0), cell(0)})));
    CHECK_TRUE(city_settings_call(s, call("set_traffic_model_usage(num,num)", {cell(1), cell(15)})));
    CHECK_TRUE(city_settings_call(s, call("set_traffic_model_usage(num,num)", {cell(8), cell(4)})));  // no such slot
    CHECK_EQ(s.model_usage[0], 0.0f);
    CHECK_EQ(s.model_usage[1], 15.0f);
    CHECK_TRUE(city_settings_call(s, call("set_parking_density(num)", {cell(0.25f)})));
    CHECK_EQ(s.parking_density, 0.25f);
    CHECK_TRUE(city_settings_call(s, call("set_traffic_density(num)", {cell(0)})));
    CHECK_FALSE(city_settings_call(s, call("no_such_native(num)", {cell(0)})));
    CHECK_TRUE(traffic_may_spawn(29, 14, 1.0f));
    CHECK_FALSE(traffic_may_spawn(30, 0, 1.0f));
    CHECK_FALSE(traffic_may_spawn(20, 15, 1.0f));
    CHECK_FALSE(traffic_must_cull(30, 1.0f));
    CHECK_TRUE(traffic_must_cull(7, 0.2f));
}

OPENUSM_TEST(CityLife, spare_cars_park_near_him_and_out_of_his_sight) {
    CHECK_TRUE(traffic_may_park(14, 0.5f, 1.0f));
    CHECK_FALSE(traffic_may_park(15, 0.5f, 1.0f));
    CHECK_FALSE(traffic_may_park(3, 0.5f, 0.2f));
    CHECK_FALSE(traffic_may_park(0, 0.0f, 1.0f));  // S07
    CHECK_TRUE(parking_leaves_drivers(0.5f));
    CHECK_FALSE(parking_leaves_drivers(1.0f));  // S04's fight with the Rhino

    const std::array<float, 3> hero{0, 1, 0}, north{0, 0, 1}, south{0, 0, -1};
    std::vector<ParkingSpot> spots{{{0, 1, 30}, 0, false}, {{0, 1, -40}, 0, false}, {{0, 1, 89}, 0, false}, {{0, 1, 91}, 0, false}};
    CHECK_FALSE(parking_spot(spots, hero, north).has_value());  // he looks at the nearest: no other is tried
    CHECK_EQ(parking_spot(spots, hero, south).value_or(9), std::size_t{0});
    spots[0].taken = true;
    CHECK_EQ(parking_spot(spots, hero, north).value_or(9), std::size_t{1});
    spots[1].taken = true;
    CHECK_EQ(parking_spot(spots, hero, north).value_or(9), std::size_t{2});  // ahead, but past 50 m
    spots[2].taken = true;
    CHECK_FALSE(parking_spot(spots, hero, north).has_value());
    CHECK_FALSE(parking_left({94, 60, 0}, hero));  // the height does not count
    CHECK_TRUE(parking_left({95, 1, 0}, hero));
}

OPENUSM_TEST(CityLife, arena_parking_still_obeys_occupancy_and_range) {
    const std::array<float, 3> hero{0, 0, 0}, north{0, 0, 1};
    std::vector<ParkingSpot> spots{{{0, 1, 10}, 0, true}, {{0, 1, 20}}, {{0, 1, 90}}};
    CHECK_FALSE(parking_spot(spots, hero, north).has_value());
    CHECK_EQ(parking_spot(spots, hero, north, ParkingPass::PrepareArena).value_or(9), std::size_t{1});
    spots[1].taken = true;
    CHECK_FALSE(parking_spot(spots, hero, north, ParkingPass::PrepareArena).has_value());
    spots[0].taken = false;  // a car has been lifted during the fight
    CHECK_FALSE(parking_spot(spots, hero, north).has_value());
}

// add_civilian_info(_entity): the crowd flees from a point or from someone.
OPENUSM_TEST(CityLife, scripts_tell_the_crowd_where_to_flee) {
    MissionWorld world;
    const auto rhino = world.create_entity({}, "characters\\rhino\\rhino", std::string("rhino"));
    world.entity(rhino)->position = {100, 0, 0};
    std::vector<std::uint32_t> out(1);
    const auto slot = [&] {
        float value = 0;
        std::memcpy(&value, &out[0], sizeof value);
        return static_cast<int>(value);
    };
    const auto follow = call("add_civilian_info_entity(entity,num,num,num)", {rhino, cell(1), cell(50), cell(1)});
    CHECK_TRUE(world.library_call({}, follow, out));
    CHECK_EQ(slot(), 0);
    CHECK_TRUE(world.library_call({}, follow, out));
    CHECK_EQ(slot(), -1);  // he has that type already
    CHECK_TRUE(world.library_call({}, call("add_civilian_info(vector3d,num,num,num)",
                                           {cell(0), cell(0), cell(0), cell(5), cell(40), cell(0.5f)}), out));
    CHECK_EQ(slot(), 1);
    CHECK_TRUE(world.civilian_zones().contains({130, 0, 0}, 1));
    CHECK_FALSE(world.civilian_zones().contains({200, 0, 0}, 1));
    CHECK_TRUE(world.civilian_zones().contains({30, 0, 0}, 5));
    world.entity(rhino)->position = {200, 0, 0};
    world.step(kFrame);
    CHECK_TRUE(world.civilian_zones().contains({200, 0, 0}, 1));
    CHECK_EQ(world.remove_civilian_slot(1), 1);
    CHECK_EQ(world.remove_civilian_slot(1), -1);
    world.destroy_entity({}, rhino);
    world.step(kFrame);
    CHECK_EQ(world.civilian_zones().size(), std::size_t{0});
}

OPENUSM_TEST(CityLife, a_type_name_loses_its_pack) {
    CHECK_EQ(MissionWorld::without_pack("v09_chase_pack:characters\\GMU_sable_merc\\merc"), std::string("characters\\GMU_sable_merc\\merc"));
    CHECK_EQ(MissionWorld::without_pack("characters\\civ\\civ"), std::string("characters\\civ\\civ"));
    CHECK_EQ(MissionWorld::without_pack("pack:"), std::string());
}

OPENUSM_TEST(CityLife, a_function_the_program_lacks_does_not_start) {
    MissionWorld bare;
    CHECK_FALSE(bare.run_script_function("anything", "city_arena"));  // no VM yet
    if (!corpus()) SKIP_AT("set OPENUSM_CORPUS for the city packs");
    Packs packs{corpus(), {}};
    City run(packs, {}, ScriptHero::SpiderMan);
    run.run(100);
    CHECK_FALSE(run.world.run_script_function("no_such_function", "city_arena"));
    // toggle_hero() is the city's own: found under another program's name too.
    static_cast<void>(run.city->take_hero_swap());
    CHECK_TRUE(run.world.run_script_function("toggle_hero", "somebody_else"));
    run.run(200);
    CHECK_TRUE(run.city->take_hero_swap().has_value());
}

OPENUSM_TEST(CityLife, an_entity_names_the_largest_mesh_it_holds) {
    format::PcPackDirectory pack;
    const auto add = [&](std::uint8_t type, std::uint32_t hash, std::uint32_t size) {
        format::TlDirectoryEntry row{};
        row.tl_type = type;
        row.name_hash = hash;
        row.payload_size = size;
        pack.tl_entries.push_back(row);
    };
    add(2, 0x11111111, 100);
    add(2, 0x22222222, 900);
    add(2, 0x33333333, 5000);  // not in the entity
    add(1, 0x44444444, 9000);  // a texture
    const std::array<std::uint32_t, 4> words{0x44444444, 0x22222222, 7, 0x11111111};
    std::array<std::uint8_t, 17> bytes{};
    std::memcpy(bytes.data(), words.data(), sizeof words);
    CHECK_EQ(format::entity_mesh(bytes.data(), bytes.size(), pack), 0x22222222u);
    CHECK_EQ(format::entity_mesh(bytes.data(), 4, pack), 0u);
    CHECK_EQ(format::entity_mesh(nullptr, 0, pack), 0u);
}

// V12: a scripted character uses a door. The door has no animation of its own,
// so his decides when the phases end.
OPENUSM_TEST(CityLife, a_character_works_a_door_with_his_own_animation) {
    MissionWorld world;
    ScriptActors actors;
    NpcInteractions npc;
    NpcInteractions::Interfaces interfaces;
    const auto man = world.create_entity({}, "characters\\carnage\\carnage", std::string("man"));
    const auto door = world.create_entity({}, "props\\door", std::string("door"));
    world.entity(man)->position = {0, 0, 0};
    world.entity(man)->facing = {0, 0, 1};
    world.entity(door)->position = {0, 0, 1};
    auto data = std::make_shared<format::AiInteractionData>();
    for (std::uint32_t key = 1; key <= 5; ++key) {
        format::AiAnimRecord r;
        r.type = 0x92;
        r.anim_hash = 0x100 + key;
        r.extra[0] = 0x200 + key;
        r.has_key = true;
        r.key.type = 0x93;
        r.key.value = key;
        data->anims.push_back(r);
    }
    auto& use = interfaces[door].create(retail_hash("use_door"), 0, data);
    use.button = 4;
    use.nondirectional = true;
    use.triggers.push_back({9.0f, {0, 0, 0}, true});
    std::set<EntityHandle> asked;
    npc.anim_done = [&](EntityHandle who) {
        asked.insert(who);
        return true;
    };
    npc.step(world, actors, interfaces, kFrame);
    CHECK_FALSE(npc.running(man));  // no order yet
    world.entity(man)->base_machines.push_back("puppet_interact");
    auto order = call("set_inode_param_hash(str,str,str)", {man, 0, 0, 0}, {std::nullopt, "puppet_inode", "switch_state", "interact_go"});
    order.library_class = 7;
    std::vector<std::uint32_t> none;
    CHECK_TRUE(world.library_call({}, order, none));
    actors.step(world, kFrame, {});
    CHECK_TRUE(actors.wants_interaction(man));
    bool his = false;
    for (int i = 0; i < 60 && (i == 0 || npc.running(man)); ++i) {
        if (i == 10) world.raise("entity::FORCE_INTERACTION_SUCCESS", door);
        for (const auto& play : npc.step(world, actors, interfaces, kFrame)) his |= play.entity == man && play.anim != 0;
        CHECK_TRUE(i > 0 || npc.running(man));
    }
    CHECK_TRUE(his);
    CHECK_FALSE(npc.running(man));
    CHECK_TRUE(asked.count(man) == 1 && asked.count(door) == 0);
}

// The graph civilian_generic_base of V12: he sees an enemy, runs 2.5 s, cowers.
OPENUSM_TEST(CityLife, the_civilians_of_the_corridor_run_from_an_enemy_and_cower) {
    MissionWorld world;
    ScriptActors actors;
    const auto civilian = world.create_entity({}, "characters\\gmu_lab_fem\\gmu_lab_fem", std::string("civilian"));
    const auto beast = world.create_entity({}, "characters\\carnage\\carnage", std::string("beast"));
    const auto life = script_string_hash(std::string("HIT_POINTS"));
    for (const auto who : {civilian, beast}) world.entity(who)->ifc[life] = 75.0f;
    world.entity(civilian)->team = static_cast<int>(ai_team::Team::Civilian);
    world.entity(beast)->team = static_cast<int>(ai_team::Team::Civilian);
    world.entity(civilian)->position = {0, 0, 0};
    world.entity(civilian)->facing = {0, 0, 1};
    world.entity(beast)->position = {0, 0, 8};
    world.entity(civilian)->base_machines.push_back("civilian_generic_base");
    for (int i = 0; i < 60; ++i) actors.step(world, kFrame, {});
    CHECK_TRUE(actors.category_of(civilian).empty() && std::fabs(world.entity(civilian)->position.z) < 0.01f);  // no enemy
    world.entity(beast)->team = static_cast<int>(ai_team::Team::Boss);
    actors.step(world, kFrame, {});
    CHECK_TRUE(actors.way_of(civilian) && actors.way_of(civilian)->speed > 0.0f);
    for (float t = 0; t < 2.6f; t += kFrame) actors.step(world, kFrame, {});
    CHECK_TRUE(world.entity(civilian)->position.z < -5.0f);
    CHECK_EQ(actors.category_of(civilian), std::string("cower"));
}

// 0x682F10: the marker list of the running mission; 0x661F20: the PC is 1.
OPENUSM_TEST(CityLife, a_script_reads_the_markers_of_its_mission_and_the_platform) {
    MissionWorld world;
    world.set_mission_markers({{1, 2, 3}, {4, 5, 6}});
    const auto cell = [](float value) {
        std::uint32_t bits;
        std::memcpy(&bits, &value, sizeof bits);
        return bits;
    };
    auto ask = call("get_mission_marker(num)", {cell(1.0f)}, {std::nullopt});
    ask.library_class = 0;
    std::vector<std::uint32_t> at(3);
    CHECK_TRUE(world.library_call({}, ask, at));
    CHECK_TRUE(at[0] == cell(4.0f) && at[1] == cell(5.0f) && at[2] == cell(6.0f));
    auto platform = call("get_platform()", {}, {});
    platform.library_class = 0;
    std::vector<std::uint32_t> one(1);
    CHECK_TRUE(world.library_call({}, platform, one));
    CHECK_TRUE(one[0] == cell(1.0f));
}

// reset_ai() 0x669B30 of the hero, told once; ifl_play() 0x6696B0 undoes ifl_lock.
OPENUSM_TEST(CityLife, a_script_resets_the_hero_and_starts_a_texture_again) {
    MissionWorld world;
    const auto other = world.create_entity({}, "characters\\venom\\venom", std::string("venom"));
    const auto ask = [&](const char* name, std::uint32_t who) {
        auto one = call(name, {who}, {});
        one.library_class = 7;
        std::vector<std::uint32_t> none;
        CHECK_TRUE(world.library_call({}, one, none));
    };
    ask("reset_ai()", other);
    CHECK_FALSE(world.take_hero_ai_reset());
    ask("reset_ai()", MissionWorld::kHero);
    CHECK_TRUE(world.take_hero_ai_reset());
    CHECK_FALSE(world.take_hero_ai_reset());
    world.entity(other)->ifl_frame = 3;
    ask("ifl_play()", other);
    CHECK_EQ(world.entity(other)->ifl_frame, -1);
    auto crawl = call("set_crawlable(num)", {other, 0}, {});  // 0x666AF0
    crawl.library_class = 7;
    std::vector<std::uint32_t> none;
    CHECK_TRUE(world.library_call({}, crawl, none));
    CHECK_FALSE(world.entity(other)->crawlable);
}

// The seats of 0x9583D8: 3 is behind the one beside the driver, 4 behind him.
OPENUSM_TEST(CityLife, who_rides_hangs_from_the_node_of_his_seat) {
    MissionWorld world;
    ScriptActors actors;
    const auto car = world.create_entity({}, "vehicles\\entities\\vcl_suv", std::string("car"));
    world.entity(car)->position = {10, 0, 0};
    world.entity(car)->facing = {0, 0, 1};
    std::string asked;
    world.set_bone_place([&](EntityHandle, const std::string& name) -> std::optional<MissionWorld::Bone> {
        asked = name;
        if (name == "trunk") return std::nullopt;
        MissionWorld::Bone out;
        out.at = {name == "pass_dr_node" ? 9.5f : 10.5f, 0.6f, -1.0f};
        return out;
    });
    const auto ride = [&](float seat) {
        const auto man = world.create_entity({}, "characters\\gmu_man\\gmu_man", std::string("man"));
        auto set = call("set_inode_param_entity(str,str,entity)", {man, 0, 0, car}, {std::nullopt, "AI_CAR_INODE", "assigned_car"});
        set.library_class = 7;
        std::vector<std::uint32_t> none;
        CHECK_TRUE(world.library_call({}, set, none));
        world.entity(man)->inode_float["AI_CAR_INODE/assigned_seat"] = seat;
        world.entity(man)->root_height = 1.0f;
        world.entity(man)->base_machines.push_back("start_in_car");
        actors.step(world, kFrame, {});
        return world.entity(man)->position;
    };
    const auto behind_driver = ride(4);
    CHECK_EQ(asked, std::string("pass_dr_node"));
    CHECK_TRUE(std::fabs(behind_driver.x - 9.5f) < 1e-4f && std::fabs(behind_driver.y + 0.4f) < 1e-4f);
    const auto other_side = ride(3);
    CHECK_TRUE(std::fabs(other_side.x - 10.5f) < 1e-4f);
}

OPENUSM_TEST(CityLife, a_passenger_waits_for_the_selected_exit_clip) {
    for (const float duration : {0.0f, 0.5f, 1.5f}) {
        MissionWorld world;
        ScriptActors actors;
        const auto car = world.create_entity({}, "vehicles\\entities\\vcl_modcar", std::string("car"));
        const auto man = world.create_entity({}, "characters\\gmu_man\\gmu_man_ct", std::string("man"));
        auto set = call("set_inode_param_entity(str,str,entity)", {man, 0, 0, car}, {std::nullopt, "AI_CAR_INODE", "assigned_car"});
        set.library_class = 7;
        std::vector<std::uint32_t> none;
        CHECK_TRUE(world.library_call({}, set, none));
        actors.set_clip_length([=](EntityHandle handle, const std::string& category) {
            return handle == man && category == "exit_car" ? duration : 0.0f;
        });
        world.entity(man)->base_machines.push_back("start_in_car");
        actors.step(world, kFrame, {});
        CHECK_EQ(actors.car_of(man), car);
        CHECK_EQ(actors.category_of(man), std::string("Inside_Car"));
        world.entity(man)->inode_float["AI_CAR_INODE/get_out_now"] = 1;
        actors.step(world, kFrame, {});
        actors.step(world, (duration > 0 ? duration : 1.0f) - 0.125f, {});
        CHECK_EQ(actors.category_of(man), std::string("exit_car"));
        actors.step(world, 0.125f, {});
        CHECK_TRUE(actors.category_of(man).empty());
        CHECK_TRUE(world.entity(man)->base_machines.empty());
    }
}

// change_ai_base_machine 0x66AA20 takes the place of the machine that runs.
OPENUSM_TEST(CityLife, a_changed_machine_leaves_what_lies_below) {
    MissionWorld world;
    const auto man = world.create_entity({}, "characters\\gmu_man\\gmu_man", std::string("man"));
    std::vector<std::uint32_t> out(1);
    const auto native = [&](const char* sig, const char* name) {
        auto c = name ? call(sig, {man, 0}, {std::nullopt, name}) : call(sig, {man}, {});
        c.library_class = 7;
        CHECK_TRUE(world.library_call({}, c, out));
    };
    native("push_ai_base_machine(str)", "idle_base");
    native("push_ai_base_machine(str)", "puppet_generic");
    native("change_ai_base_machine(str)", "ped_base_fake");
    CHECK_EQ(world.entity(man)->base_machines.back(), std::string("ped_base_fake"));
    native("pop_ai_base_machine()", nullptr);
    CHECK_EQ(world.entity(man)->base_machines.back(), std::string("idle_base"));
}

// 0x45FB70, 0x46CA30, 0x46CAF0, 0x4601E0: the policeman without an enemy goes to
// the thug who lies knocked out, and the thug stays down.
OPENUSM_TEST(CityLife, a_policeman_arrests_who_lies_knocked_out) {
    MissionWorld world;
    ScriptActors actors;
    NpcInteractions npc;
    NpcInteractions::Interfaces interfaces;
    const auto born = [&](const char* name, ai_team::Team team, float z, float hit_points) {
        const auto handle = world.create_entity({}, "characters\\x\\x", std::string(name));
        auto& e = *world.entity(handle);
        e.team = static_cast<int>(team);
        e.position = {0, 0, z};
        e.facing = {0, 0, 1};
        e.ifc[script_string_hash("HIT_POINTS")] = hit_points;
        return handle;
    };
    world.set_hero_position({0, 0, 500});
    const auto cop = born("cop", ai_team::Team::Police, 0, 60);
    const auto thug = born("thug", ai_team::Team::GangSkulls, 20, 0);
    const auto far = born("far", ai_team::Team::GangSkulls, -90, 0);
    auto data = std::make_shared<format::AiInteractionData>();
    const std::array<float, 7> place{0, 0, 1.5f, 0, -1, 0, 0};  // half a turn about the vertical
    std::memcpy(data->header.data(), place.data(), sizeof place);
    format::AiAnimRecord r;
    r.type = 0x92;
    r.anim_hash = 0x101;
    r.extra[0] = 0x201;
    r.has_key = true;
    r.key.type = 0x93;
    r.key.value = 2;
    data->anims.push_back(r);
    bool lies = false;
    float subdual = 0;
    Arrests::Host host;
    host.data = [&](EntityHandle) { return data; };
    host.unconscious = [&](EntityHandle) { return lies; };
    host.interface_of = [&](EntityHandle who) -> interaction::Interface& { return interfaces[who]; };
    host.interacting = [&](EntityHandle who) { return npc.running(who); };
    host.subdue = [&](EntityHandle who, float amount) { if (who == thug) subdual += amount; };
    actors.set_arrests(host);
    actors.set_bodies({cop, thug, far});
    actors.step(world, kFrame, {});
    actors.step(world, kFrame, {});
    CHECK_EQ(actors.arrests().target_of(cop), 0u);  // he still stands
    lies = true;
    world.entity(cop)->inode_float["ai_arrest_inode/arrest_enabled"] = 0;  // pn06
    actors.step(world, kFrame, {});
    CHECK_EQ(actors.arrests().target_of(cop), 0u);
    world.entity(cop)->inode_float.clear();
    actors.step(world, kFrame, {});
    CHECK_EQ(actors.arrests().target_of(cop), thug);  // the other is over 75 m away
    CHECK_EQ(actors.arrests().arrester_of(thug), cop);
    CHECK_TRUE(actors.way_of(cop) && actors.way_of(cop)->speed == 3.5f);
    npc.step(world, actors, interfaces, kFrame);
    CHECK_FALSE(npc.running(cop));  // 20 m is not within the 5
    world.entity(cop)->position.z = 16;
    npc.anim_done = [&](EntityHandle) { return true; };
    bool his = false, the_thugs = false, placed = false;
    for (int i = 0; i < 90 && actors.arrests().target_of(cop); ++i) {
        actors.step(world, kFrame, {});
        for (const auto& play : npc.step(world, actors, interfaces, kFrame)) {
            his |= play.entity == cop && play.anim == 0x101;
            the_thugs |= play.entity == thug && play.anim == 0x201;
        }
        for (const auto& at : npc.placings())
            if (at.entity == cop && at.seconds == 0) {
                placed = true;
                CHECK_TRUE(std::fabs(at.at.position[2] - 21.5f) < 1e-4f);
                CHECK_TRUE(std::fabs(at.at.forward[2] + 1.0f) < 1e-4f);
            }
    }
    CHECK_TRUE(his);
    CHECK_TRUE(the_thugs);
    CHECK_TRUE(placed);
    CHECK_EQ(subdual, 0.5f);
    CHECK_EQ(actors.arrests().target_of(cop), 0u);
    CHECK_EQ(actors.arrests().arrester_of(thug), cop);  // for good
    const auto& raised = world.raised();
    CHECK_TRUE(std::any_of(raised.begin(), raised.end(), [&](const auto& s) {
        return s.first == retail_signal_hash("TGT_ARRESTED") && s.second == cop;
    }));
}

// chopper_follow: he keeps to the band round the hero that his resource and
// the script ask for, slows down as he arrives, and comes back when lost.
OPENUSM_TEST(CityLife, a_helicopter_flies_round_its_target) {
    MissionWorld world;
    world.set_hero_position({0, 1, 0});
    const auto copter = world.create_entity({}, "vehicles\\entities\\vcl_sablecopter", std::string("ENT_CHOPPER0"));
    auto& e = *world.entity(copter);
    e.position = {80, 30, 0};
    std::vector<std::uint32_t> out(1);
    const auto value = [&] {
        float v = 0;
        std::memcpy(&v, &out[0], sizeof v);
        return v;
    };
    const auto ask = [&](const char* name) {
        auto c = call("get_ai_param_float(str)", {copter, 0}, {std::nullopt, name});
        c.library_class = 7;
        CHECK_TRUE(world.library_call({}, c, out));
        return value();
    };
    CHECK_EQ(ask("chopper_min_y_dist_to_target"), 6.0f);
    CHECK_EQ(ask("chopper_max_xz_dist_to_target"), 30.0f);
    ScriptActors actors;
    actors.step(world, kFrame, {});
    CHECK_EQ(e.position.x, 80.0f);  // no machine yet
    auto machine = call("change_ai_base_machine(str)", {copter, 0}, {std::nullopt, "chopper_follow"});
    machine.library_class = 7;
    CHECK_TRUE(world.library_call({}, machine, out));
    int inside = 0, frames = 0, in_burst = 0;
    float fastest = 0, lowest = 1000, highest = 0;
    auto last = e.position;
    for (int i = 0; i < 30 * 60; ++i) {
        actors.step(world, kFrame, {});
        const float speed = std::hypot(e.position.x - last.x, e.position.z - last.z) / kFrame, away = std::hypot(e.position.x, e.position.z);
        last = e.position;
        in_burst += actors.flight_attacks(copter);
        if (i < 30 * 10) continue;
        ++frames;
        inside += away < 30.0f;
        fastest = std::max(fastest, speed);
        lowest = std::min(lowest, e.position.y);
        highest = std::max(highest, e.position.y);
    }
    std::printf("    [life] helicopter inside=%d/%d fastest=%.1f height=%.1f..%.1f\n", inside, frames, static_cast<double>(fastest),
                static_cast<double>(lowest), static_cast<double>(highest));
    CHECK_TRUE(inside == frames);
    // Nothing between them: one shot every 3.5 s or a little more.
    const auto shots = actors.take_flight_shots();
    CHECK_TRUE(shots.size() >= 12 && shots.size() <= 18 && shots.front() == copter);
    // Its muzzle burns while it attacks, not between two attacks.
    CHECK_TRUE(in_burst > 0 && in_burst < 30 * 60);
    const auto& his = *chopper_profile("vcl_sablecopter");
    CHECK_TRUE(chopper_may_attack(his, 3.5f, 20, 8) && !chopper_may_attack(his, 3.4f, 20, 8));
    CHECK_TRUE(!chopper_may_attack(his, 9, 4, 8) && !chopper_may_attack(his, 9, 41, 8) && !chopper_may_attack(his, 9, 20, 16));
    CHECK_TRUE(fastest <= 60.0f && fastest > 1.0f);
    CHECK_TRUE(lowest >= 6.5f && highest <= 13.5f);  // 7..13: the hero stands at 1
    const float to_hero = std::hypot(e.position.x, e.position.z);
    CHECK_TRUE(-(e.facing.x * e.position.x + e.facing.z * e.position.z) / to_hero > 0.9f);
    // The hero is far away at once: he returns.
    world.set_hero_position({900, 1, 0});
    for (int i = 0; i < 30 * 5; ++i) actors.step(world, kFrame, {});
    CHECK_TRUE(std::hypot(e.position.x - 900, e.position.z) < 60.0f);
    CHECK_EQ(chopper_speed_at(*chopper_profile("vcl_sablecopter"), 3.0f), 2.0f);
    CHECK_EQ(chopper_speed_at(*chopper_profile("vcl_sablecopter"), 100.0f), 60.0f);
    CHECK_TRUE(chopper_profile("vehicles\\entities\\vcl_modcar") == nullptr);
}

OPENUSM_TEST(CityLife, a_helicopter_has_its_minigun) {
    if (!corpus()) SKIP_AT("set OPENUSM_CORPUS for the city packs");
    for (const char* name : {"HOT_PURSUIT_SABLE_PACK", "V09_CHASE123_PACK"}) {
        const auto bytes = fs::read_file(std::string(corpus()) + "/" + name + ".PCPACK");
        CHECK_TRUE(bytes.has_value());
        const auto directory = format::parse_pcpack_directory(bytes->data(), bytes->size());
        CHECK_TRUE(directory.has_value());
        const auto gun = load_flight_weapon(bytes->data(), bytes->size(), *directory, retail_hash("vcl_sablecopter"));
        CHECK_TRUE(gun.has_value());
        CHECK_EQ(gun->weapon_records.front().entity, retail_hash("copter_minigun"));
        CHECK_EQ(gun->weapon_records.front().active_bone, retail_hash("gun"));
        CHECK_EQ(gun->weapons.front()->gun.damage, 2.0f);
        CHECK_TRUE(gun->weapons.front()->gun.fire_seconds > 0.0f);
        CHECK_EQ(gun->weapon_effects.front().muzzle, std::string("fx_muzrifle"));
        CHECK_EQ(gun->chains.front().moves.size(), std::size_t{1});
        CHECK_TRUE(gun->team.has_value());
        // Its skeleton: the muzzle hangs from the turret, under the nose.
        bool found = false;
        for (const auto& row : directory->tl_entries)
            if (row.tl_type == 11 && row.name_hash == retail_hash("vcl_sablecopter") && row.payload_size)
                if (const auto view = format::pcpack_payload_view(bytes->data(), bytes->size(), row)) {
                    const auto rig = format::parse_generic_rig(view->data, view->size);
                    CHECK_TRUE(static_cast<bool>(rig));
                    if (!rig) continue;
                    CHECK_EQ(rig->size(), std::size_t{13});
                    const auto* muzzle = format::find_rig_node(*rig, retail_hash("gun"));
                    CHECK_TRUE(muzzle && muzzle->position[1] < -0.9f && muzzle->position[2] > 5.0f);
                    found = true;
                }
        CHECK_TRUE(found);
        CHECK_TRUE(!load_flight_weapon(bytes->data(), bytes->size(), *directory, retail_hash("vcl_modcar")));
    }
}

OPENUSM_TEST(CityLife, scripts_hit_with_a_direction_and_a_reaction) {
    MissionWorld world;
    world.set_hero_position({10, 0, 0});
    std::vector<std::uint32_t> out;
    auto blast = call("apply_explosive_damage(num,vector3d)", {MissionWorld::kHero, cell(17), cell(4), cell(0), cell(0)});
    blast.library_class = 7;
    CHECK_TRUE(world.library_call({}, blast, out));
    auto plasma = call("apply_directed_damage_cat(num,vector3d,str,num)",
                       {MissionWorld::kHero, cell(10), cell(0), cell(0), cell(1), 0, cell(1)},
                       {std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, "Wounded_Upper", std::nullopt});
    plasma.library_class = 7;
    CHECK_TRUE(world.library_call({}, plasma, out));
    const auto blows = world.take_blows();
    CHECK_EQ(blows.size(), std::size_t{2});
    CHECK_EQ(blows[0].amount, 17.0f);
    CHECK_EQ(blows[0].direction.x, 6.0f);  // away from the mine
    CHECK_EQ(blows[0].category, std::string("Enter_Prop_Physics"));
    CHECK_EQ(blows[1].direction.z, 1.0f);
    CHECK_EQ(blows[1].category, std::string("Wounded_Upper"));
    CHECK_TRUE(world.take_blows().empty());
}

// apply_damage (0x666E20) on the hero: the game holds his hit points, so the
// next set_hero_hit_points must not undo it. V02 takes 40 for a lost struggle.
OPENUSM_TEST(CityLife, apply_damage_on_the_hero_reaches_the_host) {
    MissionWorld world;
    world.set_hero_hit_points(200, 200);
    world.damage(MissionWorld::kHero, 40);
    const auto blows = world.take_blows();
    CHECK_EQ(blows.size(), std::size_t{1});
    CHECK_EQ(blows[0].target, MissionWorld::kHero);
    CHECK_EQ(blows[0].amount, 40.0f);
    CHECK_TRUE(blows[0].category.empty());
    const auto thug = world.create_entity({}, "characters\\gang_skin_base\\gang_skin_base", std::string("THUG"));
    world.damage(thug, 5);
    world.damage(MissionWorld::kHero, 5, thug);  // a fighter's blow: already taken
    CHECK_TRUE(world.take_blows().empty());
}

// CF's third hanging man hangs from the "hang" of the fire escape CF_FIREESCA:
// find_entity, get_member, get_abs_position, set_parent (pn01_hanger).
OPENUSM_TEST(CityLife, a_man_hangs_from_the_fire_escape_of_the_map) {
    if (!corpus()) SKIP_AT("set OPENUSM_CORPUS for the district");
    Packs packs{corpus(), {}};
    std::optional<format::PcSceneEntity> escape;
    if (const auto scene = packs.get("CF", retail_hash("cf"), format::kPlacedEntityResource))
        if (const auto placed = format::parse_pc_scene_entities(scene->data(), scene->size()))
            for (const auto& entity : *placed)
                if (entity.name_hash == retail_hash("CF_FIREESCA")) escape = entity;
    CHECK_TRUE(escape && escape->composite_transform);
    MissionWorld world;
    world.map_place = [&](const std::string&) {
        const auto& m = *escape->composite_transform;
        MissionWorld::MapPlace place{{m[12], m[13], m[14]}, {m[8], m[9], m[10]}, true, 0.0f, {}, {}};
        for (const auto& member : escape->members)
            place.members[member.name_hash] = {member.transform[12], member.transform[13], member.transform[14]};
        return std::optional<MissionWorld::MapPlace>(place);
    };
    const auto found = world.find_named("CF_FIREESCA");
    std::vector<std::uint32_t> out(1);
    auto ask = call("get_member(str)", {found, 0}, {std::nullopt, std::string("hang")});
    ask.library_class = 7;
    CHECK_TRUE(world.library_call({}, ask, out));
    const auto hang = out.at(0);
    const auto man = world.create_entity({}, "characters\\gmu_man\\gmu_man_ct", std::string("man"));
    auto give = call("set_parent(entity)", {man, hang});
    give.library_class = 7;
    out.clear();
    CHECK_TRUE(world.library_call({}, give, out));
    world.step(kFrame);
    const auto at = world.entity(man)->position;
    std::printf("    [life] the man at %.2f,%.2f,%.2f\n", static_cast<double>(at.x), static_cast<double>(at.y), static_cast<double>(at.z));
    CHECK_TRUE(std::abs(at.y - 24.56f) < 0.1f && std::abs(at.x - 369.45f) < 4 && std::abs(at.z + 1401.36f) < 4);
}

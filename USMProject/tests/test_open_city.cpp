// The free roam's scripts (engine/world/open_city, race_natives,
// script_actors) on the shipped packs: a token offers its race, the race runs
// through every ring to its end, and the manager is free again.

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/pc_scene.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "test_harness.h"
#include "world/mission_natives.h"
#include "world/open_city.h"
#include "world/parked_cars.h"
#include "world/progression.h"

namespace {

using namespace openusm;
using namespace openusm::world;

constexpr float kFrame = 1.0f / 30.0f;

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
        if (fresh) {
            if (auto bytes = fs::read_file(root + "/" + name + ".PCPACK")) {
                pack.bytes = std::move(*bytes);
                if (auto directory = format::parse_pcpack_directory(pack.bytes.data(), pack.bytes.size()))
                    pack.directory = std::move(*directory);
            }
        }
        if (!pack.directory) return std::nullopt;
        for (const auto& row : pack.directory->generic_entries) {
            if (row.name_hash != hash || row.key_type != type || !row.payload_size) continue;
            const auto view = format::pcpack_payload_view(pack.bytes.data(), pack.bytes.size(), row);
            if (view) return OpenCity::Bytes(view->data, view->data + view->size);
        }
        return std::nullopt;
    }
};

struct Run {
    std::string script;
    std::size_t rings = 0, cuts = 0;
    std::size_t held = 0;  // frames its start waited for the streamer
    int torch_notices = 0;
    bool announced = false, medal = false, finished = false, torch_flew = false, timed = false;
    std::vector<std::string> faults;
};

// Plays the race of one token. `ride` = the hero enters every ring.
Run play(Packs& packs, format::TokenType type, int number, const std::string& district, bool ride, int limit,
         std::optional<int> prior_easy = {}) {
    Run run;
    MissionWorld world;
    OpenCity::Game game;
    game.resource = [&](const std::string& pack, std::uint32_t hash, std::uint32_t key) { return packs.get(pack, hash, key); };
    game.supports = [](const std::string& script) { return script.find("race") != std::string::npos; };
    int busy = 0;  // the streamer takes a few frames over the script's pack
    game.pack_changed = [&](const std::string&, bool loaded) { busy = loaded ? 6 : 0; };
    game.streamer_idle = [&] { return busy == 0 || --busy == 0; };
    world.set_auto_close_dialogs(true);
    OpenCity city(world, game, {district});
    if (prior_easy) {
        // A frontend profile from before the four INIT_GV requirements were saved.
        city.set_gv("gv_easy_trick_races_completed", static_cast<float>(*prior_easy));
        progression::GameVars saved(city.game_variables());
        for (const auto offset : progression::kGvTorchRaceRequirements) {
            CHECK_EQ(saved.get(offset), 5.0f);  // independently set by the retail script
            saved.set(offset, 0);
        }
        progression::restore_torch_race_requirements(saved);
        CHECK_TRUE(city.set_game_variables(saved.bytes()));
    }
    for (const char* name : {"gv_story_finished", "gv_story_unlocked", "gv_torch_race_000_done"}) city.set_gv(name, 1);
    city.set_gv("gv_num_current_story", 24);
    city.set_hero(type == format::TokenType::RaceVenom ? ScriptHero::Venom : ScriptHero::SpiderMan);
    world.set_hero_position({0, 500, 0});
    world.set_hero_hit_points(100, 100);
    city.start();
    const auto johnny = script_string_hash("JOHNNY_STORM");
    int cut = 0, after_finish = 0;
    for (int frame = 0; frame < limit; ++frame) {
        if (world.cut_scene_playing() && ++cut > 30) {
            world.finish_cut_scene();
            cut = 0;
        }
        if (frame >= 200 && !city.mission() && run.script.empty())
            for (const auto& live : city.live_tokens()) {
                const auto& token = city.tokens()[live.index];
                if (token.type != static_cast<int>(type) || token.number != number) continue;
                world.set_hero_position({token.position[0], token.position[1], token.position[2]});
                if (frame % 60 == 0) city.press("script_controller::SQUARE_PRESSED");
            }
        city.set_accept(frame % 20 == 0);
        if (ride && city.mission() && !world.hero_frozen() && city.sv("g_trick_race_controls_locked") == 0 && frame % 45 == 0)
            for (const auto& [handle, entity] : world.entities()) {
                if (entity.kind != WorldEntity::Kind::Trigger || entity.hero_inside || entity.trigger_follows) continue;
                world.set_hero_position(entity.position);
                ++run.rings;
                break;
            }
        city.step(kFrame, false);
        if (const auto& dialog = world.dialog(); dialog && !dialog->args.empty() && dialog->args.front() == 232)
            ++run.torch_notices;  // auto-close answers on the first poll
        if (city.loading() && city.loading()->pack.rfind("PK_", 0) == 0 && !city.mission()) ++run.held;
        world.screen().advance(kFrame);  // the scripts wait for their fades
        run.announced |= city.state().hud.announcer.running();
        run.medal |= city.state().hud.medal.visible();
        run.timed |= world.timer().visible();
        if (const auto handle = world.find_entity_by_name(johnny))
            run.torch_flew |= city.actors().flying().count(handle) != 0;
        if (city.mission()) run.script = city.mission()->script;
        else if (!run.script.empty()) {
            run.finished = true;
            if (!prior_easy || ++after_finish >= 60) break;  // let CITY_ARENA process MISSION_END
        }
    }
    run.cuts = world.cut_scene_names().size();
    for (const auto& fault : city.vm().faults()) run.faults.push_back(fault.executable + ": " + fault.reason);
    return run;
}

}  // namespace

OPENUSM_TEST(OpenCity, trick_race_runs_from_its_token_to_its_medal) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the city packs");
    Packs packs{root, {}};
    const auto run = play(packs, format::TokenType::RaceSpiderMan, 0, "FF", true, 6000);
    std::printf("    [open_city] trick race script=%s rings=%zu announced=%d medal=%d finished=%d\n", run.script.c_str(),
                run.rings, run.announced, run.medal, run.finished);
    CHECK_MSG(run.script == "trick_race", "the token starts the trick race");
    CHECK_MSG(run.rings >= 5, "the race arms its rings one after the other");
    CHECK_MSG(run.held >= 5, "it starts once the streamer has its pack");
    CHECK_MSG(run.finished, "the race ends and unloads");
    CHECK_MSG(run.faults.empty(), "no script fault");
}

OPENUSM_TEST(OpenCity, baxter_notice_only_when_the_trick_race_unlocks_johnny) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the city packs");
    Packs packs{root, {}};
    for (int prior : {0, 4}) {
        const auto run = play(packs, format::TokenType::RaceSpiderMan, 0, "FF", true, 6000, prior);
        CHECK_TRUE(run.finished && run.faults.empty());
        CHECK_EQ(run.torch_notices, prior == 4 ? 1 : 0);
    }
}

// N22: with gv_num_current_story 42 (left by s13_ending_igc) the city starts
// "credits" by itself; its end leaves the finished story, 24.
OPENUSM_TEST(OpenCity, credits_run_from_their_script_and_end_the_story) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the city packs");
    Packs packs{root, {}};
    MissionWorld world;
    OpenCity::Game game;
    game.resource = [&](const std::string& pack, std::uint32_t hash, std::uint32_t key) { return packs.get(pack, hash, key); };
    game.supports = [](const std::string& script) { return script == "credits"; };
    world.set_auto_close_dialogs(true);
    OpenCity city(world, game, {});
    city.set_gv("gv_num_current_story", 42);
    city.set_gv("gv_story_finished", 0);
    city.set_hero(ScriptHero::SpiderMan);
    world.set_hero_hit_points(100, 100);
    city.start();
    const auto run = [&](int frames, const auto& until) {
        for (int i = 0; i < frames && !until(); ++i) {
            city.step(kFrame, false);
            world.screen().advance(kFrame);
        }
        return until();
    };
    // The manager waits for the script to unlock it: before that nobody listens
    // to the end of a mission.
    CHECK_TRUE(city.locked());
    CHECK_TRUE(run(900, [&] { return !city.locked() || city.mission(); }));
    CHECK_FALSE(city.mission());
    CHECK_TRUE(run(900, [&] { return city.credits(); }));
    CHECK_TRUE(city.mission() && city.mission()->script == "credits");
    CHECK_FALSE(run(300, [&] { return !city.credits(); }));  // the text ends them, not the script
    city.finish_credits();
    CHECK_TRUE(run(900, [&] { return !city.credits() && !city.mission() && city.gv("gv_num_current_story") == 24; }));
    CHECK_EQ(city.gv("gv_story_finished"), 1.0f);
    CHECK_FALSE(run(900, [&] { return city.credits(); }));  // once
    CHECK_TRUE(city.vm().faults().empty());
}

OPENUSM_TEST(OpenCity, human_torch_race_is_won_and_lost) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the city packs");
    Packs packs{root, {}};
    for (const bool win : {true, false}) {
        const auto run = play(packs, format::TokenType::StormRace, 0, "JH", win, 6000);
        std::printf("    [open_city] torch race win=%d script=%s rings=%zu cuts=%zu flew=%d finished=%d\n", win,
                    run.script.c_str(), run.rings, run.cuts, run.torch_flew, run.finished);
        CHECK_MSG(run.script == "lm_storm_races", "the token starts the Human Torch's race");
        CHECK_MSG(run.torch_flew, "he flies his path");
        CHECK_MSG(run.cuts == 2, "one cut opens the race and one closes it");
        CHECK_MSG(run.finished, "the race ends and unloads");
        CHECK_MSG(run.faults.empty(), "no script fault");
    }
}

// U24: a comic and a landmark are taken by touching them: text, tally, unlock.
OPENUSM_TEST(OpenCity, collectibles_are_taken_once) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the city packs");
    Packs packs{root, {}};
    MissionWorld world;
    OpenCity::Game game;
    game.resource = [&](const std::string& pack, std::uint32_t hash, std::uint32_t key) { return packs.get(pack, hash, key); };
    game.supports = [](const std::string&) { return false; };
    world.set_auto_close_dialogs(true);
    OpenCity city(world, game, {"FF"});
    city.set_gv("gv_num_current_story", 24);
    city.set_gv("gv_story_finished", 1);
    city.set_hero(ScriptHero::SpiderMan);
    world.set_hero_position({0, 500, 0});
    world.set_hero_hit_points(100, 100);
    city.start();
    const auto wait = [&](int frames) {
        for (int i = 0; i < frames; ++i) {
            city.set_accept(i % 20 == 0);
            city.step(kFrame, false);
            world.screen().advance(kFrame);
        }
    };
    wait(200);
    std::array<int, 9> total{};
    for (const auto& token : city.tokens()) ++total[static_cast<std::size_t>(token.type)];
    std::printf("    [open_city] tokens by type: %d %d %d %d %d %d %d %d %d\n", total[0], total[1], total[2], total[3], total[4],
                total[5], total[6], total[7], total[8]);
    std::size_t taken = 0;
    for (const int type : {1, 0, 2}) {  // comic, landmark, secret
        const auto at = std::find_if(city.tokens().begin(), city.tokens().end(), [&](const format::TokenDef& t) {
            return t.type == type && city.token_available(t.id) && city.token_type_enabled(t.type);
        });
        if (at == city.tokens().end()) continue;
        const auto token = *at;
        world.set_hero_position({token.position[0] + 20, token.position[1], token.position[2]});
        wait(5);
        world.set_hero_position({token.position[0], token.position[1], token.position[2]});
        std::optional<int> text;
        for (int i = 0; i < 60 && !text; ++i) {
            wait(1);
            text = world.mission_text();
        }
        std::printf("    [open_city] token type=%d name=%s text=%d\n", type, token.name.c_str(), text.value_or(-1));
        CHECK_EQ(city.pickups(), ++taken);
        CHECK_MSG(!city.token_available(token.id), "it does not come back");
        CHECK_EQ(text.value_or(-1), type == 1 ? 11 : type == 0 ? 17 : 18);
        wait(200);
    }
    CHECK_TRUE(taken >= 2);
    CHECK_TRUE(city.vm().faults().empty());
}

// U25: road rage. The car comes with its driver in it, flees, is broken, and
// the driver gets out.
OPENUSM_TEST(OpenCity, road_rage_flees_until_the_car_is_broken) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the city packs");
    Packs packs{root, {}};
    const auto lanes = packs.get("CITY_ARENA", retail_hash("CITY_ARENA"), 11);
    CHECK_TRUE(lanes.has_value());
    const auto graph = format::parse_pc_traffic_graph(lanes->data(), lanes->size());
    CHECK_TRUE(static_cast<bool>(graph));
    MissionWorld world;
    OpenCity::Game game;
    game.resource = [&](const std::string& pack, std::uint32_t hash, std::uint32_t key) { return packs.get(pack, hash, key); };
    game.supports = [](const std::string& script) { return script == "sh07_road_rage"; };
    std::size_t cleared = 0;
    game.clear_traffic = [&cleared](const ScriptVector3&, float) { ++cleared; };
    world.set_auto_close_dialogs(true);
    OpenCity city(world, game, {"FF", "GF", "EF"});
    city.traffic().set_graph(&*graph);
    for (const char* name : {"gv_story_finished", "gv_story_unlocked", "gv_torch_race_000_done"}) city.set_gv(name, 1);
    city.set_gv("gv_num_current_story", 24);
    city.set_hero(ScriptHero::SpiderMan);
    world.set_hero_position({0, 500, 0});
    world.set_hero_hit_points(100, 100);
    city.start();
    int started = 0, moving = 0, broken = 0, ended = 0;
    float travelled = 0, fastest = 0;
    std::optional<ScriptVector3> last;
    std::set<std::string> shown;
    // He drops on the roof and hits the car until it breaks: 200 points, 20 a
    // punch on the hood and 10 on the roof.
    int hooked = 0, punches = 0, clip_frames = 0, engaged = 0, left = 0;
    std::uint32_t clip = 0;
    const auto successes = [&] { return city.gv("gv_shens_successfully_completed"); };
    for (int frame = 0; frame < 30 * 400 && !ended; ++frame) {
        city.set_accept(frame % 20 == 0);
        if (!city.mission() && !started && frame % 90 == 0) {
            const auto places = city.places("sh07_road_rage");
            if (!places.empty()) {
                const auto& at = places[static_cast<std::size_t>(frame / 90) % places.size()];
                world.set_hero_position({at.x + 45, at.y + 1, at.z});
            }
        }
        city.step(kFrame, false);
        world.screen().advance(kFrame);
        if (city.mission() && !started) started = frame;
        if (started && !city.mission()) ended = frame;
        for (const auto& [handle, car] : city.traffic().cars()) {
            if (last) travelled += std::hypot(car.position.x - last->x, car.position.z - last->z);
            last = car.position;
            fastest = std::max(fastest, car.speed);
            if (car.speed > 5 && !moving) moving = frame;
            // On its roof; and away once it is over, which the script waits for.
            const bool over = broken > 0 && frame > broken + 30 * 10;
            if (moving) world.set_hero_position({car.position.x + (over ? 300.0f : 0.0f), car.position.y + 2, car.position.z});
            if (moving && broken == 0 && frame > moving + 30 * 15) {
                for (const auto& [part, e] : world.entities())
                    if (e.kind == WorldEntity::Kind::Member && e.parent == handle && e.visible) shown.insert(e.member);
                broken = -1;
            }
        }
        if (broken == -1) {
            CarFights::Hero hero;
            const auto at = world.hero_position();
            hero.origin = {at.x, at.y + 1, at.z};
            const auto* fight = city.car_fights().attach();
            ++clip_frames;
            hero.input.clip_over = clip_frames >= 20;
            hero.input.attack_signal = clip == retail_hash("UsmCarCombatAttack") && clip_frames == 10;
            hero.input.attack = fight && fight->phase() == car_combat::Phase::Wait;
            const auto result = city.step_car_fight(kFrame, hero);
            if (result.clip) clip = result.clip, clip_frames = 0;
            if (result.attached && !hooked) {
                hooked = frame;
                const auto& car = city.traffic().cars().begin()->second;
                CHECK_TRUE(std::fabs(result.pose.position.y - car.position.y - 1.8f) < 0.05f);  // the roof
            }
            punches += hero.input.attack_signal;
            engaged += result.attached;
            if (result.finished) left = frame;
            if (left) broken = frame;
        }
    }
    std::string parts;
    for (const auto& name : shown) parts += name + " ";
    for (const auto& fault : city.vm().faults()) std::printf("    [open_city] fault %s: %s\n", fault.executable.c_str(), fault.reason.c_str());
    std::printf("    [open_city] road rage started=%d moving=%d broken=%d ended=%d travelled=%.0f fastest=%.1f cleared=%zu won=%.0f parts=%s\n",
                started, moving, broken, ended, static_cast<double>(travelled), static_cast<double>(fastest), cleared,
                static_cast<double>(successes()), parts.c_str());
    std::printf("    [open_city] car fight hooked=%d punches=%d held=%d left=%d\n", hooked, punches, engaged, left);
    CHECK_TRUE(hooked > 0 && left > hooked);
    CHECK_EQ(punches, 20);
    CHECK_TRUE(started > 0 && moving > 0 && broken > 0 && ended > 0);
    CHECK_TRUE(travelled > 100);
    CHECK_EQ(successes(), 1.0f);
    CHECK_TRUE(city.vm().faults().empty());
}

// U25: the chases with gunmen on board: a gang in a getaway car (pn11), the
// police after one (pn06). He breaks the car from its roof, then beats whoever
// gets out of it.
OPENUSM_TEST(OpenCity, car_chases_end_when_the_car_and_its_gang_are_beaten) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the city packs");
    Packs packs{root, {}};
    const auto lanes = packs.get("CITY_ARENA", retail_hash("CITY_ARENA"), 11);
    const auto graph = format::parse_pc_traffic_graph(lanes->data(), lanes->size());
    CHECK_TRUE(static_cast<bool>(graph));
    for (const std::string wanted : {"pn11_car_chase", "pn06_cop_chase"}) {
        MissionWorld world;
        OpenCity::Game game;
        game.resource = [&](const std::string& pack, std::uint32_t hash, std::uint32_t key) { return packs.get(pack, hash, key); };
        game.supports = [&](const std::string& script) { return script == wanted; };
        world.set_auto_close_dialogs(true);
        OpenCity city(world, game, {"FF", "GF", "EF", "CE", "BD"});
        city.traffic().set_graph(&*graph);
        for (const char* name : {"gv_story_finished", "gv_story_unlocked", "gv_torch_race_000_done"}) city.set_gv(name, 1);
        city.set_gv("gv_num_current_story", 24);
        city.set_hero(ScriptHero::SpiderMan);
        world.set_hero_position({0, 500, 0});
        world.set_hero_hit_points(100, 100);
        city.start();
        const auto places = city.places(wanted);
        std::printf("    [chase] %s places=%zu\n", wanted.c_str(), places.size());
        CHECK_FALSE(places.empty());
        if (places.empty()) continue;
        const auto hp = script_string_hash("HIT_POINTS"), most = script_string_hash("MAX_HIT_POINTS");
        int started = 0, moving = 0, hooked = 0, ended = 0, shots = 0, dodges = 0, clip_frames = 0;
        float travelled = 0;
        std::uint32_t clip = 0;
        EntityHandle fought = 0;
        std::map<EntityHandle, int> cars;
        std::map<EntityHandle, ScriptVector3> last;
        std::map<EntityHandle, int> people;
        const auto wins = [&] { return city.gv("gv_shens_successfully_completed"); };
        for (int frame = 0; frame < 30 * 500 && !ended; ++frame) {
            city.set_accept(frame % 20 == 0);
            if (!city.mission() && !started && frame % 90 == 0) {
                const auto& at = places[static_cast<std::size_t>(frame / 90) % places.size()];
                world.set_hero_position({at.x + 60, at.y + 1, at.z});
            }
            city.step(kFrame, false);
            world.screen().advance(kFrame);
            if (city.mission() && !started) started = frame;
            if (started && !city.mission()) ended = frame;
            for (const auto& [handle, car] : city.traffic().cars()) {
                cars.emplace(handle, frame);
                if (last.count(handle)) travelled += std::hypot(car.position.x - last[handle].x, car.position.z - last[handle].z);
                last[handle] = car.position;
                if (car.speed > 5 && !moving) moving = frame;
                if (car.type == 2 && car.hit_points > 0) fought = handle;
            }
            // The Hummer's own data: the fight on it is of its own script.
            for (const auto& [handle, entity] : world.entities())
                if (entity.type_name.find("vcl_hummer") != std::string::npos) world.set_ifc(handle, "SD_NUM_2", 1);
            for (const auto& [handle, entity] : world.entities()) {
                if (entity.type_name.rfind("characters", 0) != 0 || entity.kind != WorldEntity::Kind::Created) continue;
                if (!people.emplace(handle, frame).second) continue;
                auto& e = *world.entity(handle);
                if (!e.ifc.count(hp)) e.ifc[hp] = e.ifc[most] = 15;
                e.team = static_cast<int>(e.type_name.find("cop") != std::string::npos ? ai_team::Team::Police : ai_team::Team::GangFtb);
            }
            const auto* car = city.traffic().car(fought);
            CarFights::Hero hero;
            if (moving && car && car->hit_points > 0) {
                world.set_hero_position({car->position.x, car->position.y + 2, car->position.z});
                hero.origin = {car->position.x, car->position.y + 3, car->position.z};
            } else {
                hero.can_attach = false;
                const bool broken = car && car->hit_points <= 0 && hooked;
                std::vector<EntityHandle> live;
                for (const auto& [handle, first] : people)
                    if (const auto* e = world.entity(handle); e && e->team == static_cast<int>(ai_team::Team::GangFtb) &&
                                                             !city.actors().car_of(handle) && e->ifc.count(hp) && e->ifc.at(hp) > 0 &&
                                                             broken && frame % 40 == 0)
                        live.push_back(handle);
                for (const auto handle : live) {
                    world.set_hero_position(world.entity(handle)->position);
                    world.subdue(handle, MissionWorld::kHero);
                }
                if (wins() > 0) world.set_hero_position({places.front().x + 900, places.front().y, places.front().z});
            }
            ++clip_frames;
            const auto* fight = city.car_fights().attach();
            hero.input.clip_over = clip_frames >= 20;
            hero.input.attack_signal = clip == retail_hash("UsmCarCombatAttack") && clip_frames == 10;
            hero.input.attack = fight && fight->phase() == car_combat::Phase::Wait;
            const auto result = city.step_car_fight(kFrame, hero);
            if (result.clip) clip = result.clip, clip_frames = 0;
            if (result.attached && !hooked) hooked = frame;
            shots += result.hero_damage > 0;
            dodges += result.shot_missed;
        }
        std::string types;
        for (const auto& [handle, first] : cars)
            if (const auto* e = world.entity(handle)) types += e->type_name.substr(e->type_name.find_last_of('\\') + 1) + " ";
        for (const auto& fault : city.vm().faults()) std::printf("    [chase] fault %s: %s\n", fault.executable.c_str(), fault.reason.c_str());
        for (const auto& u : city.vm().unbound_natives())
            std::printf("    [chase] unbound %d.%d in %s hits=%zu\n", int(u.library_class), int(u.slot), u.executable.c_str(), u.hits);
        std::printf("    [chase] %s started=%d moving=%d hooked=%d ended=%d cars=%zu (%s) people=%zu travelled=%.0f shots=%d dodges=%d wins=%.0f mission=%d\n",
                    wanted.c_str(), started, moving, hooked, ended, cars.size(), types.c_str(), people.size(),
                    static_cast<double>(travelled), shots, dodges, static_cast<double>(wins()), city.mission().has_value());
        CHECK_MSG(started > 0 && moving > 0 && hooked > 0, wanted.c_str());
        CHECK_MSG(ended > 0 && wins() > 0, wanted.c_str());
        CHECK_TRUE(city.vm().faults().empty());
    }
}

// U25: the robbery of an armoured car (pn05): its doors open, the guards tied
// up beside it; and the shootout with the police (pn07). Beating the gang ends
// either.
// The storefront markers of pn17 (format/placed_entities.h), against the place
// of its event in the same district.
OPENUSM_TEST(OpenCity, districts_place_their_storefront_markers) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the city packs");
    Packs packs{root, {}};
    const auto bytes = packs.get("GF", retail_hash("GF"), format::kPlacedEntityResource);
    CHECK_TRUE(bytes.has_value());
    if (!bytes) return;
    const auto placed = format::parse_placed_entities(bytes->data(), bytes->size());
    const auto marker = std::find_if(placed.begin(), placed.end(), [](const auto& e) { return e.name_hash == retail_hash("GF_JEWEL_MARKER01"); });
    CHECK_TRUE(marker != placed.end());
    if (marker == placed.end()) return;
    CHECK_TRUE(std::abs(marker->position()[0] - 205.251f) < 0.01f && std::abs(marker->position()[2] + 611.264f) < 0.01f);
}

// What the chapters look for by name: the empty ones of flags 0x280 (two
// storefronts of QH, V02's arcade), V08's signs and S04's street lamps.
OPENUSM_TEST(OpenCity, every_kind_of_named_placement_is_found) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the city packs");
    Packs packs{root, {}};
    struct Known {
        const char *pack, *name;
        float x, y, z;
    };
    for (const auto& known : {Known{"DG_INT_A", "dg_int_a_marker_arcade01", -39.4f, 1.39f, -1181.16f},
                              Known{"DG_INT_A", "DG_INT_A_DG_A_DEBRIS_SEAL", -20.37f, 2.2f, -1175.0f},
                              Known{"KG_INT_A", "KG_INT_A_POWERSOURCE01", 99.42f, 77.62f, 124.29f},
                              Known{"KG_INT_A", "KG_INT_A_KG_BILLBOARDJC", 84.7f, 19.3f, 269.3f},
                              Known{"GM", "GM_STREETLAMPA01", -1045.4f, 6.8f, -665.5f}}) {
        const auto bytes = packs.get(known.pack, retail_hash(known.pack), format::kPlacedEntityResource);
        CHECK_MSG(bytes.has_value(), known.pack);
        if (!bytes) continue;
        const auto found = format::find_named_placement(bytes->data(), bytes->size(), retail_hash(known.name));
        CHECK_MSG(found.has_value(), known.name);
        if (!found) continue;
        const auto at = found->entity.position();
        CHECK_MSG(std::abs(at[0] - known.x) < 0.1f && std::abs(at[1] - known.y) < 0.1f && std::abs(at[2] - known.z) < 0.1f, known.name);
    }
    const auto quarter = packs.get("QH", retail_hash("QH"), format::kPlacedEntityResource);
    CHECK_TRUE(quarter.has_value());
    if (!quarter) return;
    const auto placed = format::parse_placed_entities(quarter->data(), quarter->size());
    CHECK_TRUE(std::any_of(placed.begin(), placed.end(), [](const auto& e) { return e.name_hash == retail_hash("QH_JEWEL_MARKER"); }));
}

OPENUSM_TEST(OpenCity, robbery_and_shootout_end_when_the_gang_is_down) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the city packs");
    Packs packs{root, {}};
    for (const std::string wanted : {"pn05_robbery_av", "pn07_cop_shootout", "pn17_robbery_sf",
                                     "pn04_beat_down_rooftop", "sh01_gang_war_rooftop"}) {
    MissionWorld world;
    OpenCity::Game game;
    game.resource = [&](const std::string& pack, std::uint32_t hash, std::uint32_t key) { return packs.get(pack, hash, key); };
    game.supports = [&](const std::string& script) { return script == wanted; };
    world.set_auto_close_dialogs(true);
    OpenCity city(world, game, {"FF", "GF", "EF", "CE", "BD"});
    const auto lanes = packs.get("CITY_ARENA", retail_hash("CITY_ARENA"), 11);
    const auto graph = format::parse_pc_traffic_graph(lanes->data(), lanes->size());
    CHECK_TRUE(static_cast<bool>(graph));
    city.traffic().set_graph(&*graph);
    for (const char* name : {"gv_story_finished", "gv_story_unlocked", "gv_torch_race_000_done"}) city.set_gv(name, 1);
    city.set_gv("gv_num_current_story", 24);
    city.set_hero(ScriptHero::SpiderMan);
    world.set_hero_position({0, 500, 0});
    world.set_hero_hit_points(100, 100);
    city.start();
    const auto places = city.places(wanted);
    CHECK_FALSE(places.empty());
    if (places.empty()) continue;
    const auto hp = script_string_hash("HIT_POINTS"), most = script_string_hash("MAX_HIT_POINTS");
    int started = 0, ended = 0;
    std::map<EntityHandle, std::string> people;
    std::optional<ScriptVector3> truck;
    bool drawn = false;
    for (int frame = 0; frame < 30 * 400 && !ended; ++frame) {
        city.set_accept(frame % 20 == 0);
        if (!city.mission() && !started && frame % 90 == 0) {
            const auto& at = places[static_cast<std::size_t>(frame / 90) % places.size()];
            world.set_hero_position({at.x + 60, at.y + 1, at.z});
        }
        city.step(kFrame, false);
        world.screen().advance(kFrame);
        if (city.mission() && !started) started = frame;
        if (started && !city.mission()) ended = frame;
        for (const auto& [handle, entity] : world.entities()) {
            if (entity.kind != WorldEntity::Kind::Created) continue;
            if (entity.type_name.find("vehicles") != std::string::npos && entity.position.x != -999.0f) {
                truck = entity.position;
                drawn = drawn || city.traffic().cars().count(handle);
            }
            if (entity.type_name.rfind("characters", 0) != 0 || !people.emplace(handle, entity.type_name).second) continue;
            auto& e = *world.entity(handle);
            if (!e.ifc.count(hp)) e.ifc[hp] = e.ifc[most] = 15;
        }
        if (started && frame > started + 30 * 12 && frame % 40 == 0 && city.gv("gv_shens_successfully_completed") <= 0)
            for (const auto& [handle, type] : people)
                if (const auto* e = world.entity(handle); e && type.find("gang") != std::string::npos && e->ifc.at(hp) > 0) {
                    world.set_hero_position(e->position);
                    world.subdue(handle, MissionWorld::kHero);
                    break;
                }
        if (city.gv("gv_shens_successfully_completed") > 0) world.set_hero_position({places.front().x + 900, places.front().y, places.front().z});
    }
    std::string types;
    for (const auto& [handle, type] : people) types += type.substr(type.find_last_of('\\') + 1) + " ";
    for (const auto& fault : city.vm().faults()) std::printf("    [robbery] fault %s: %s\n", fault.executable.c_str(), fault.reason.c_str());
    for (const auto& u : city.vm().unbound_natives())
        std::printf("    [robbery] unbound %d.%d in %s hits=%zu\n", int(u.library_class), int(u.slot), u.executable.c_str(), u.hits);
    std::printf("    [robbery] %s started=%d ended=%d people=%zu (%s) truck=%d drawn=%d wins=%.0f\n", wanted.c_str(), started, ended, people.size(), types.c_str(),
                truck.has_value(), drawn, static_cast<double>(city.gv("gv_shens_successfully_completed")));
    CHECK_MSG(started > 0 && ended > 0 && (truck.has_value() || (wanted != "pn05_robbery_av" && wanted != "pn07_cop_shootout")) && (drawn || wanted != "pn05_robbery_av"), wanted.c_str());
    CHECK_EQ(city.gv("gv_shens_successfully_completed"), 1.0f);
    CHECK_TRUE(city.vm().faults().empty());
    }
}

// U25: the events with a victim: a thug who tugs at a purse (sh03) and a gang
// that beats a civilian (pn04). The script starts an interaction between two
// characters and ends it when he comes near.
OPENUSM_TEST(OpenCity, victims_are_let_go_when_he_comes) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the city packs");
    Packs packs{root, {}};
    for (const std::string wanted : {"sh03_purse_snatch", "pn04_beat_down"}) {
        MissionWorld world;
        OpenCity::Game game;
        game.resource = [&](const std::string& pack, std::uint32_t hash, std::uint32_t key) { return packs.get(pack, hash, key); };
        game.supports = [&](const std::string& script) { return script == wanted; };
        game.interaction_data = [&](const std::string& name) -> std::shared_ptr<const format::AiInteractionData> {
            auto held = world.pushed_packs();
            held.insert("pk_" + wanted);  // the event's own pack holds them
            for (const auto& pack : held) {
                std::string upper;
                for (const char c : pack) upper += static_cast<char>(c >= 'a' && c <= 'z' ? c - 32 : c);
                const auto bytes = packs.get(upper, retail_hash(name.c_str()), format::kAiInteractionResourceType);
                if (!bytes) continue;
                auto parsed = format::parse_ai_interaction(bytes->data(), bytes->size());
                if (parsed) return std::make_shared<const format::AiInteractionData>(std::move(*parsed));
            }
            std::printf("    [victim] no data for %s\n", name.c_str());
            return nullptr;
        };
        world.set_auto_close_dialogs(true);
        OpenCity city(world, game, {"FF", "GF", "EF", "CE", "BD"});
        for (const char* name : {"gv_story_finished", "gv_story_unlocked", "gv_torch_race_000_done"}) city.set_gv(name, 1);
        city.set_gv("gv_num_current_story", 24);
        city.set_hero(ScriptHero::SpiderMan);
        world.set_hero_position({0, 500, 0});
        world.set_hero_hit_points(100, 100);
        city.start();
        city.npc_interactions().anim_done = [](EntityHandle) { return false; };  // looping ones
        const auto places = city.places(wanted);
        CHECK_MSG(!places.empty(), wanted.c_str());
        if (places.empty()) continue;
        const auto hp = script_string_hash("HIT_POINTS"), most = script_string_hash("MAX_HIT_POINTS");
        const auto won = [&] { return city.gv("gv_shens_successfully_completed") > 0; };
        int started = 0, ended = 0, grabbed = 0, let_go = 0, purse = 0;
        std::map<EntityHandle, std::string> people;
        for (int frame = 0; frame < 30 * 400 && !ended; ++frame) {
            city.set_accept(frame % 20 == 0);
            if (!city.mission() && !started && frame % 90 == 0) {
                const auto& at = places[static_cast<std::size_t>(frame / 90) % places.size()];
                world.set_hero_position({at.x + 60, at.y + 1, at.z});
            }
            city.step(kFrame, false);
            world.screen().advance(kFrame);
            if (city.mission() && !started) started = frame;
            if (started && !city.mission()) ended = frame;
            for (const auto& play : city.interaction_plays()) {
                if (play.anim && !grabbed) grabbed = frame;
                if (!play.anim && !let_go) let_go = frame;
            }
            for (const auto& [handle, entity] : world.entities()) {
                if (entity.kind != WorldEntity::Kind::Created || entity.type_name.rfind("characters", 0) != 0) continue;
                if (!people.emplace(handle, entity.type_name).second) continue;
                auto& e = *world.entity(handle);
                if (!e.ifc.count(hp)) e.ifc[hp] = e.ifc[most] = 15;
            }
            if (grabbed && frame == grabbed + 60) world.set_hero_position({places.front().x + 5, places.front().y + 1, places.front().z});
            if (grabbed && frame > grabbed + 60 && frame % 30 == 0 && !won()) {
                // He comes near (they let go), beats the thugs, then takes the
                // purse back to whoever it belongs to.
                EntityHandle thug = 0, victim = 0;
                for (const auto& [handle, type] : people)
                    if (const auto* e = world.entity(handle)) {
                        if (type.find("gang") != std::string::npos) { if (e->ifc.at(hp) > 0) thug = handle; }
                        else victim = handle;
                    }
                if (thug) {
                    world.set_hero_position(world.entity(thug)->position);
                    if (frame > grabbed + 150) world.subdue(thug, MissionWorld::kHero);
                } else {
                    // The purse lies where he fell; then her.
                    for (const auto& [handle, e] : world.entities())
                        if (e.type_name.find("purse") != std::string::npos || e.type_name.find("bag") != std::string::npos)
                            if ((frame / 30) % 2) { world.set_hero_position(e.position); ++purse; }
                    if ((frame / 30) % 2 == 0 && victim) world.set_hero_position(world.entity(victim)->position);
                }
            }
            if (won()) world.set_hero_position({places.front().x + 900, places.front().y, places.front().z});
        }
        std::string types;
        for (const auto& [handle, type] : people) types += type.substr(type.find_last_of('\\') + 1) + " ";
        for (const auto& fault : city.vm().faults()) std::printf("    [victim] fault %s: %s\n", fault.executable.c_str(), fault.reason.c_str());
        for (const auto& u : city.vm().unbound_natives())
            std::printf("    [victim] unbound %d.%d in %s hits=%zu\n", int(u.library_class), int(u.slot), u.executable.c_str(), u.hits);
        std::printf("    [victim] %s started=%d grabbed=%d let_go=%d ended=%d purse=%d people=%s wins=%.0f status=%.0f\n", wanted.c_str(), started,
                    grabbed, let_go, ended, purse, types.c_str(), static_cast<double>(city.gv("gv_shens_successfully_completed")),
                    static_cast<double>(city.sv("g_mission_status")));
        CHECK_MSG(started > 0 && grabbed > 0 && let_go > grabbed, wanted.c_str());
        CHECK_MSG(ended > 0 && won(), wanted.c_str());
        CHECK_TRUE(city.vm().faults().empty());
    }
}

// N11, U25: the civilian hanging from a roof (pn01). He takes them in his arms
// with the event's own interaction, brings them down and lets them go.
// pn12: a hurt one, carried to the nurse of the nearest hospital.
OPENUSM_TEST(OpenCity, civilians_are_carried_to_safety) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the city packs");
    Packs packs{root, {}};
    for (const std::string wanted : {"pn01_hanger", "pn12_med_emergency", "pn12_med_amb_emergency", "pn12_med_thug_emergency", "pn12_med_twociv_emergency"}) {
    const bool hurt = wanted != "pn01_hanger";
    std::string own_pack = "PK_" + wanted;
    for (char& c : own_pack) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    MissionWorld world;
    OpenCity::Game game;
    game.resource = [&](const std::string& pack, std::uint32_t hash, std::uint32_t key) { return packs.get(pack, hash, key); };
    game.supports = [&](const std::string& script) { return script == wanted; };
    game.interaction_data = [&](const std::string& name) -> std::shared_ptr<const format::AiInteractionData> {
        const auto bytes = packs.get(own_pack, retail_hash(name.c_str()), format::kAiInteractionResourceType);
        auto parsed = bytes ? format::parse_ai_interaction(bytes->data(), bytes->size()) : Result<format::AiInteractionData>(Error::ValidationFailed);
        return parsed ? std::make_shared<const format::AiInteractionData>(std::move(*parsed)) : nullptr;
    };
    world.set_auto_close_dialogs(true);
    OpenCity city(world, game, {"FF", "GF", "EF", "CE", "BD"});
    for (const char* name : {"gv_story_finished", "gv_story_unlocked", "gv_torch_race_000_done"}) city.set_gv(name, 1);
    city.set_gv("gv_num_current_story", 24);
    city.set_hero(ScriptHero::SpiderMan);
    world.set_hero_position({0, 500, 0});
    world.set_hero_hit_points(100, 100);
    city.start();
    const auto places = city.places(wanted);
    CHECK_FALSE(places.empty());
    if (places.empty()) continue;
    int started = 0, ended = 0, picked = 0, put = 0, anims = 0, cut = 0;
    std::optional<int> roof, street;
    world.set_hero_on_ground(true);
    std::set<EntityHandle> safe;  // the ones already with the nurse
    std::optional<interaction::Session> session;
    interaction::Carry carry;
    std::shared_ptr<const format::AiInteractionData> data;
    for (int frame = 0; frame < 30 * 400 && !ended; ++frame) {
        city.set_accept(frame % 20 == 0);
        if (!city.mission() && !started && frame % 90 == 0) {
            const auto& at = places[static_cast<std::size_t>(frame / 90) % places.size()];
            world.set_hero_position({at.x + 30, at.y + 1, at.z});
        }
        if (world.cut_scene_playing() && ++cut > 30) {
            world.finish_cut_scene();
            cut = 0;
        }
        city.step(kFrame, false);
        world.screen().advance(kFrame);
        if (city.mission() && !started) started = frame;
        if (started && !city.mission()) ended = frame;
        if (std::getenv("CARRY_TRACE") && started && frame < started + 60)
            std::printf("    [trace] %s %d status=%.0f owners=%zu\n", wanted.c_str(), frame, static_cast<double>(city.sv("g_mission_status")), city.interfaces().size());
        for (auto& [owner, ifc] : city.interfaces()) {
            const auto* e = world.entity(owner);
            if (!e || ifc.interactions.empty() || carry.target() || safe.count(owner) || session || !started || frame < started + 90) continue;
            world.set_hero_position(e->position);
            auto& i = ifc.interactions.front();
            if (!i.enabled) continue;
            CHECK_EQ(i.mode, interaction::kPickUpMode);
            if (!i.data) continue;
            data = i.data;
            session.emplace(i, owner);
        }
        if (session) {
            const auto target = session->target();
            const auto events = session->step(kFrame, frame % 30 == 0, std::nullopt, 0);
            anims += static_cast<int>(events.anims.size());
            for (const char* signal : events.target_signals) world.raise(signal, target);
            if (events.finished) {
                session.reset();
                picked = frame;
                const auto out = carry.begin(data, target);
                anims += static_cast<int>(out.anims.size());
                world.entity(MissionWorld::kHero)->carries = target;
                for (const char* signal : out.target_signals) world.raise(signal, target);
            }
        } else if (const auto target = carry.target()) {
            // Down to the street with them: the script lets him put nobody down
            // on a roof (safe_to_put_down).
            if (frame == picked + 45) roof = world.hero_ai_int("safe_to_put_down");
            const auto at = world.hero_position();
            if (!hurt && frame == picked + 60) world.set_hero_position({at.x + 10, 0.5f, at.z});
            if (hurt && frame > picked + 60 && frame % 60 == 0)
                for (const auto& [id, tracker] : world.trackers())
                    if (const auto* e = tracker.poi_active ? world.entity(tracker.entity) : nullptr) world.set_hero_position(e->position);
            if (hurt && world.hero_ai_int("safe_to_put_down") == 2 && put < picked) {
                put = frame;
                city.press("script_controller::CIRCLE_PRESSED");
            }
            if (auto* e = world.entity(target)) e->position = world.hero_position();
            if (const auto* e = world.entity(target); hurt && put > picked && (!e || !e->visible)) {
                safe.insert(target);  // the scene seated them in the wheelchair
                carry.drop();
                world.entity(MissionWorld::kHero)->carries = 0;
                continue;
            }
            if (frame == picked + 89) street = world.hero_ai_int("safe_to_put_down");
            const auto out = carry.step(frame % 30 == 0, !hurt && frame == picked + 90);
            anims += static_cast<int>(out.anims.size());
            if (out.released) put = frame;
            for (const char* signal : out.target_signals) world.raise(signal, target);
        }
        if (city.gv("gv_shens_successfully_completed") > 0) world.set_hero_position({6000 + static_cast<float>(frame), 1, 0});
    }
    for (const auto& fault : city.vm().faults()) std::printf("    [carry] fault %s: %s\n", fault.executable.c_str(), fault.reason.c_str());
    for (const auto& u : city.vm().unbound_natives())
        std::printf("    [carry] unbound %d.%d in %s hits=%zu\n", int(u.library_class), int(u.slot), u.executable.c_str(), u.hits);
    std::printf("    [carry] %s delivered=%zu safe roof=%d street=%d\n", wanted.c_str(), safe.size(), roof.value_or(-1), street.value_or(-1));
    std::printf("    [carry] started=%d picked=%d put=%d ended=%d anims=%d wins=%.0f status=%.0f\n", started, picked, put, ended, anims,
                static_cast<double>(city.gv("gv_shens_successfully_completed")), static_cast<double>(city.sv("g_mission_status")));
    CHECK_TRUE(picked > 0 && put > picked && ended > 0);
    CHECK_TRUE(hurt || (roof == 0 && street == 1));
    CHECK_EQ(city.gv("gv_shens_successfully_completed"), 1.0f);
    CHECK_TRUE(city.vm().faults().empty());
    }
}

// U25: a combat tour from its token to its end: the script spawns the gangs of
// each stop, and the tour goes on when they are beaten.
OPENUSM_TEST(OpenCity, combat_tour_runs_to_its_end) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the city packs");
    Packs packs{root, {}};
    MissionWorld world;
    OpenCity::Game game;
    game.resource = [&](const std::string& pack, std::uint32_t hash, std::uint32_t key) { return packs.get(pack, hash, key); };
    game.supports = [](const std::string& script) { return script.find("combat_tour") != std::string::npos; };
    world.set_auto_close_dialogs(true);
    OpenCity city(world, game, {"FF"});
    for (const char* name : {"gv_story_finished", "gv_story_unlocked", "gv_torch_race_000_done"}) city.set_gv(name, 1);
    city.set_gv("gv_num_current_story", 24);
    city.set_hero(ScriptHero::SpiderMan);
    world.set_hero_position({0, 500, 0});
    world.set_hero_hit_points(100, 100);
    city.start();
    const auto hp = script_string_hash("HIT_POINTS");
    std::string script;
    std::size_t beaten = 0, spawned = 0, stops = 0;
    bool finished = false;
    std::map<EntityHandle, int> seen;
    for (int frame = 0; frame < 40000; ++frame) {
        if (frame >= 200 && !city.mission() && script.empty())
            for (const auto& live : city.live_tokens()) {
                const auto& token = city.tokens()[live.index];
                if (token.type != 6) continue;
                if (frame == 200) std::printf("    [tour] token number=%d\n", token.number);
                world.set_hero_position({token.position[0], token.position[1], token.position[2]});
                if (frame % 60 == 0) city.press("script_controller::SQUARE_PRESSED");
                break;
            }
        city.set_accept(frame % 20 == 0);
        if (const auto teleport = world.take_hero_teleport()) world.set_hero_position(*teleport);
        if (city.mission()) {
            std::vector<EntityHandle> live, fresh;
            for (const auto& [handle, entity] : world.entities())
                if (entity.type_name.rfind("characters", 0) == 0 && !entity.ifc.count(hp)) fresh.push_back(handle);
            // The game reads them from the character's entity; not needed here.
            for (const auto handle : fresh) {
                world.entity(handle)->ifc[hp] = 15;
                world.entity(handle)->ifc[script_string_hash("MAX_HIT_POINTS")] = 15;
            }
            for (const auto& [handle, entity] : world.entities()) {
                if (entity.type_name.rfind("characters", 0) != 0) continue;
                const auto value = entity.ifc.find(hp);
                if (seen.emplace(handle, frame).second) {
                    ++spawned;
                    if (spawned < 12) std::printf("    [tour] frame=%d %s hp=%.0f\n", frame, entity.type_name.c_str(),
                                                  value == entity.ifc.end() ? -1.0 : static_cast<double>(value->second));
                }
                if (value != entity.ifc.end() && value->second > 0 && frame - seen[handle] > 60) live.push_back(handle);
            }
            for (const auto handle : live) {
                world.subdue(handle);
                ++beaten;
            }
            if (frame % 300 == 0)  // walk to the marked stop
                for (const auto& [id, tracker] : world.trackers())
                    if (const auto* entity = tracker.poi_active ? world.entity(tracker.entity) : nullptr) {
                        world.set_hero_position(entity->position);
                        ++stops;
                    }
        }
        city.step(kFrame, false);
        world.screen().advance(kFrame);
        if (city.mission()) script = city.mission()->script;
        else if (!script.empty()) {
            finished = true;
            std::printf("    [tour] ended at frame %d\n", frame);
            break;
        }
    }
    for (const auto& fault : city.vm().faults()) std::printf("    [tour] fault %s: %s\n", fault.executable.c_str(), fault.reason.c_str());
    for (const auto& u : city.vm().unbound_natives()) std::printf("    [tour] unbound %d.%d in %s hits=%zu\n", int(u.library_class), int(u.slot), u.executable.c_str(), u.hits);
    std::printf("    [open_city] combat tour script=%s spawned=%zu beaten=%zu stops=%zu success=%.0f finished=%d\n", script.c_str(),
                spawned, beaten, stops, static_cast<double>(city.sv("g_tour_success")), finished);
    CHECK_MSG(script.find("combat_tour") != std::string::npos, "the token starts the tour");
    CHECK_MSG(spawned > 0, "it spawns its gangs");
    CHECK_MSG(finished, "the tour ends and unloads");
    CHECK_MSG(city.vm().faults().empty(), "no script fault");
}

// U25: shenanigan_manager opens the events 35 game seconds after the last one
// (3 once gv_shen_speed_normal is clear), and the mission manager picks a place
// 30 to 150 m away. The gang war runs to its end once its gang is beaten.
OPENUSM_TEST(OpenCity, gang_war_starts_by_itself_and_ends) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the city packs");
    Packs packs{root, {}};
    MissionWorld world;
    OpenCity::Game game;
    game.resource = [&](const std::string& pack, std::uint32_t hash, std::uint32_t key) { return packs.get(pack, hash, key); };
    game.supports = [](const std::string& script) { return script == "sh01_gang_war"; };
    world.set_auto_close_dialogs(true);
    OpenCity city(world, game, {"CE"});
    for (const char* name : {"gv_story_finished", "gv_story_unlocked"}) city.set_gv(name, 1);
    city.set_gv("gv_num_current_story", 24);
    city.set_hero(ScriptHero::SpiderMan);
    const auto places = city.places("sh01_gang_war");
    CHECK_FALSE(places.empty());
    if (places.empty()) return;
    const auto place = places.front();
    world.set_hero_hit_points(100, 100);
    city.start();
    const auto hp = script_string_hash("HIT_POINTS"), most = script_string_hash("MAX_HIT_POINTS");
    int started = -1, ended = -1;
    std::set<EntityHandle> gang;
    for (int frame = 0; frame < 6000 && ended < 0; ++frame) {
        // handle_load_game() puts him on the Daily Bugle first.
        if (frame == 60) world.set_hero_position({place.x + 60, place.y, place.z});
        if (city.mission()) {
            if (started < 0) {
                started = frame;
                world.set_hero_position(place);  // inside their 15 m triggers
            }
            // The beaten stay until the hero is 60 m away (ai_wait_go_away).
            if (city.gv("gv_shens_successfully_completed") > 0) world.set_hero_position({place.x + 100, place.y, place.z});
            std::vector<EntityHandle> live;
            for (const auto& [handle, entity] : world.entities())
                if (entity.kind == WorldEntity::Kind::Created && entity.type_name.rfind("characters", 0) == 0) live.push_back(handle);
            for (const auto handle : live) {
                auto& e = *world.entity(handle);
                if (gang.insert(handle).second) e.ifc[hp] = e.ifc[most] = 15;
                else if (frame - started > 300 && e.ifc[hp] > 0) world.subdue(handle, MissionWorld::kHero);
            }
        } else if (started >= 0) {
            ended = frame;
        }
        city.step(kFrame, false);
        world.screen().advance(kFrame);
    }
    std::printf("    [open_city] gang war started=%d gang=%zu ended=%d completed=%.0f\n", started, gang.size(), ended,
                static_cast<double>(city.gv("gv_shens_successfully_completed")));
    CHECK_MSG(started > 30, "not before its time");
    CHECK_MSG(gang.size() >= 4, "a gang per difficulty: 4, 6 or 8");
    CHECK_MSG(ended > started, "it ends and unloads");
    CHECK_EQ(static_cast<int>(city.gv("gv_shens_successfully_completed")), 1);
    CHECK_TRUE(city.vm().faults().empty());
    CHECK_TRUE(city.vm().unbound_natives().empty());
}

// N07: sh09, a thug who runs from a cop (follow_layer) until the hero stops him.
OPENUSM_TEST(OpenCity, foot_chase_runs_until_the_thug_is_down) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the city packs");
    Packs packs{root, {}};
    MissionWorld world;
    OpenCity::Game game;
    game.resource = [&](const std::string& pack, std::uint32_t hash, std::uint32_t key) { return packs.get(pack, hash, key); };
    game.supports = [](const std::string& script) { return script == "sh09_foot_chase"; };
    // A flat street, which spreads them out (randomize_position) and stops nobody.
    float street = -1e9f;
    game.trace_line = [&](ScriptLine& line) {
        if ((line.start.y - street) * (line.end.y - street) >= 0) return false;
        const float t = (street - line.start.y) / (line.end.y - line.start.y);
        line.hit_pos = {line.start.x + (line.end.x - line.start.x) * t, street, line.start.z + (line.end.z - line.start.z) * t};
        line.hit_normal = {0, 1, 0};
        return true;
    };
    world.set_auto_close_dialogs(true);
    OpenCity city(world, game, {"CE"});
    for (const char* name : {"gv_story_finished", "gv_story_unlocked"}) city.set_gv(name, 1);
    city.set_gv("gv_num_current_story", 24);
    city.set_hero(ScriptHero::SpiderMan);
    const auto places = city.places("sh09_foot_chase");
    CHECK_FALSE(places.empty());
    if (places.empty()) return;
    const auto place = places.front();
    street = place.y;
    world.set_hero_hit_points(100, 100);
    city.start();
    EntityHandle cop = 0, thug = 0;
    float ran = 0, nearest = 1e9f, farthest = 0;
    int started = -1, ended = -1, followed = 0;
    bool caught = false;
    for (int frame = 0; frame < 9000 && ended < 0; ++frame) {
        if (frame == 60) world.set_hero_position({place.x + 60, place.y, place.z});
        if (city.mission()) {
            if (started < 0) started = frame;
            for (const auto& [handle, entity] : world.entities()) {
                if (entity.kind != WorldEntity::Kind::Created || entity.type_name.rfind("characters", 0) != 0 || handle == cop ||
                    handle == thug) continue;
                (entity.type_name.find("cop") != std::string::npos ? cop : thug) = handle;
            }
            for (const auto handle : {cop, thug})
                if (auto* e = world.entity(handle); e && e->team < 0 && handle) {
                    e->team = static_cast<int>(handle == cop ? ai_team::Team::Police : ai_team::Team::GangFtb);
                    world.set_ifc(handle, "HIT_POINTS", 20);
                    e->root_height = 0.9f;  // the host keeps them by their feet
                }
            const auto* runner = thug ? world.entity(thug) : nullptr;
            const auto* chaser = cop ? world.entity(cop) : nullptr;
            const auto hero = world.hero_position();
            if (runner && chaser && city.actors().mood_of(thug) == ScriptActors::Mood::Flees) {
                const float x = runner->position.x - place.x, z = runner->position.z - place.z;
                const float gap = std::hypot(runner->position.x - chaser->position.x, runner->position.z - chaser->position.z);
                ran = std::max(ran, std::hypot(x, z));
                nearest = std::min(nearest, gap);
                farthest = std::max(farthest, gap);
            }
            // He keeps up with them; once he is close the cop catches the thug
            // (wait_catch_thug) and gets his own machine back. Then he helps.
            const int now = frame - started;
            if (runner && now < 900)
                world.set_hero_position({runner->position.x + (now < 600 ? 40.0f : 12.0f), hero.y, runner->position.z});
            else if (runner) world.subdue(thug, MissionWorld::kHero);
            if (now < 600 && chaser && !chaser->base_machines.empty()) followed = now;
            if (now == 899) caught = chaser && chaser->base_machines.empty();
            if (city.gv("gv_shens_successfully_completed") > 0) world.set_hero_position({place.x + 900, place.y, place.z});
        } else if (started >= 0) {
            ended = frame;
        }
        city.step(kFrame, false);
        world.screen().advance(kFrame);
    }
    std::printf("    [open_city] foot chase started=%d ended=%d ran=%.1f gap=%.1f..%.1f completed=%.0f\n", started, ended,
                static_cast<double>(ran), static_cast<double>(nearest), static_cast<double>(farthest),
                static_cast<double>(city.gv("gv_shens_successfully_completed")));
    CHECK_MSG(cop && thug, "a cop and a thug");
    CHECK_MSG(ran > 60, "the thug runs");
    CHECK_MSG(followed == 599 && caught, "the cop follows him until the hero is near");
    CHECK_MSG(nearest > 1.5f && farthest < 20, "the cop stays behind him");
    CHECK_MSG(ended > started, "it ends and unloads");
    CHECK_EQ(static_cast<int>(city.gv("gv_shens_successfully_completed")), 1);
    CHECK_TRUE(city.vm().faults().empty());
    for (const auto& u : city.vm().unbound_natives())
        std::printf("    [open_city] unbound %d.%d hits=%zu\n", int(u.library_class), int(u.slot), u.hits);
    CHECK_TRUE(city.vm().unbound_natives().empty());
}

// N24: WATER_TRIGGER (0x54A430) runs entity_sinks(hero): splash, hidden and
// held at y -2, black screen, then exit_water and control again.
OPENUSM_TEST(OpenCity, falling_in_the_water_ends_at_the_exit) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the city packs");
    Packs packs{root, {}};
    MissionWorld world;
    OpenCity::Game game;
    game.resource = [&](const std::string& pack, std::uint32_t hash, std::uint32_t key) { return packs.get(pack, hash, key); };
    game.supports = [](const std::string&) { return false; };
    int exits = 0;
    game.exit_water = [&] {
        ++exits;
        world.set_hero_position({0, 5, 0});
    };
    world.set_auto_close_dialogs(true);
    OpenCity city(world, game, {"LF"});
    world.set_hero_position({0, 5, 0});
    world.set_hero_hit_points(100, 100);
    city.start();
    for (int i = 0; i < 200; ++i) {
        city.step(kFrame, false);
        world.screen().advance(kFrame);
    }
    CHECK_FALSE(city.hero_in_water());
    CHECK_FALSE(world.hero_frozen());
    world.set_hero_position({10, -3.5f, 20});
    bool splash = false, hidden = false;
    std::optional<ScriptVector3> held;
    for (int i = 0; i < 300; ++i) {
        city.step(kFrame, false);
        world.screen().advance(kFrame);
        if (const auto teleport = world.take_hero_teleport()) {
            held = *teleport;
            world.set_hero_position(*teleport);
        }
        hidden |= !world.entity(MissionWorld::kHero)->visible;
        for (const auto& [handle, entity] : world.entities()) {
            static_cast<void>(handle);
            splash |= entity.type_name == "effects\\aeps\\fx_charactersplash" && entity.position.y == -3.0f;
        }
    }
    CHECK_MSG(splash, "the splash stands on the sea");
    CHECK_MSG(hidden, "the hero is hidden under water");
    CHECK_MSG(held && held->y == -2.0f, "and held at y -2");
    CHECK_EQ(exits, 1);
    CHECK_TRUE(world.entity(MissionWorld::kHero)->visible);
    CHECK_FALSE(world.hero_frozen());
    CHECK_TRUE(city.vm().faults().empty());
}

// N24: in these two districts the named exit is the one entity of its class.
// The same trigger and script for a car: fx_carsplash and car_oceansplash
// (anybody_sinks @0044, @008d), once per fall, and the hero keeps control.
OPENUSM_TEST(OpenCity, a_car_in_the_water_has_its_own_splash) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the city packs");
    Packs packs{root, {}};
    MissionWorld world;
    OpenCity::Game game;
    game.resource = [&](const std::string& pack, std::uint32_t hash, std::uint32_t key) { return packs.get(pack, hash, key); };
    game.supports = [](const std::string&) { return false; };
    world.set_auto_close_dialogs(true);
    OpenCity city(world, game, {"LF"});
    world.set_hero_position({0, 5, 0});
    world.set_hero_hit_points(100, 100);
    city.start();
    for (int i = 0; i < 200; ++i) city.step(kFrame, false);
    const auto car = world.create_entity({}, "vehicles\\taxi", "SINKING_CAR");
    world.entity(car)->position = {10, 2, 20};
    city.traffic().add(car, {10, 2, 20}, {0, 0, 1});
    std::size_t splashes = 0, sounds = 0;
    std::set<EntityHandle> seen;
    const auto run = [&](int frames) {
        for (int i = 0; i < frames; ++i) {
            city.step(kFrame, false);
            for (const auto& [handle, entity] : world.entities())
                splashes += entity.type_name == "effects\\aeps\\fx_carsplash" && seen.insert(handle).second;
            for (const auto& sound : world.take_sounds()) sounds += sound.name == "car_oceansplash";
        }
    };
    run(30);
    CHECK_EQ(splashes, std::size_t{0});
    world.entity(car)->position.y = -3.5f;
    run(120);
    CHECK_EQ(splashes, std::size_t{1});
    CHECK_EQ(sounds, std::size_t{1});
    CHECK_FALSE(world.hero_frozen());
    CHECK_TRUE(city.vm().faults().empty());
}

// Its mesh is ch_dmgrepair_constr_dmpstr000 and the scene has 27 letters for it.
OPENUSM_TEST(OpenCity, a_mesh_name_cut_short_still_draws) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the city packs");
    Packs packs{root, {}};
    const auto scn = packs.get("CH", retail_hash("CH"), 10);
    CHECK_TRUE(scn.has_value());
    if (!scn) return;
    const auto entities = format::parse_pc_scene_entities(scn->data(), scn->size());
    CHECK_TRUE(entities.has_value());
    if (!entities) return;
    std::size_t found = 0;
    for (const auto& entity : *entities) {
        if (entity.name_hash != retail_hash("CH_DMGREPAIR_CONSTR_DMPSTR")) continue;
        ++found;
        CHECK_TRUE(entity.parts.size() == 1 && entity.parts[0].mesh == retail_hash("CH_DMGREPAIR_CONSTR_DMPSTR000"));
    }
    CHECK_EQ(found, std::size_t{1});
}

OPENUSM_TEST(OpenCity, districts_place_their_parking_markers) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the city packs");
    Packs packs{root, {}};
    const std::pair<const char*, std::size_t> districts[] = {{"NG", 35}, {"GH", 33}, {"FG", 28}, {"GG", 20}, {"CE", 0}};
    for (const auto& [name, expected] : districts) {
        const auto scn = packs.get(name, retail_hash(name), 10);
        CHECK_TRUE(scn.has_value());
        if (!scn) continue;
        const auto entities = format::parse_pc_scene_entities(scn->data(), scn->size());
        CHECK_TRUE(entities.has_value());
        if (!entities) continue;
        std::size_t markers = 0;
        for (const auto& entity : *entities) {
            if (entity.class_id != format::kParkingMarkerClass) continue;
            ++markers;
            CHECK_TRUE(entity.marker_transform.has_value());
            if (!entity.marker_transform) continue;
            const auto& m = *entity.marker_transform;
            CHECK_TRUE(m[5] > 0.9999f && std::abs(m[8] * m[8] + m[10] * m[10] - 1) < 1e-3f);
            CHECK_TRUE(m[13] > 0.8f && m[13] < 1.2f);  // a car's own frame over the road
        }
        CHECK_EQ(markers, expected);
    }
}

OPENUSM_TEST(OpenCity, rhino_parking_uses_the_lot_and_leaves_the_street_alone) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the city packs");
    Packs packs{root, {}};
    const auto map = packs.get("CITY_ARENA", retail_hash("CITY_ARENA"), format::kMapTriggerResource);
    const auto gm = packs.get("GM", retail_hash("GM"), 10);
    CHECK_TRUE(map && gm);
    if (!map || !gm) return;
    const auto zones = format::parse_map_triggers(map->data(), map->size());
    const auto entities = format::parse_pc_scene_entities(gm->data(), gm->size());
    CHECK_TRUE(zones && entities);
    if (!zones || !entities) return;
    const format::MapTrigger *main = nullptr, *side = nullptr;
    for (const auto& zone : *zones) {
        if (zone.name == "S04_PHASE2") main = &zone;
        if (zone.name == "S04_PHASE2A") side = &zone;
    }
    CHECK_TRUE(main && side);
    if (!main || !side) return;
    std::vector<ParkingSpot> spots;
    for (const auto& e : *entities) {
        if (e.class_id != format::kParkingMarkerClass || !e.marker_transform) continue;
        const auto& m = *e.marker_transform;
        spots.push_back({{m[12], m[13], m[14]}});
    }
    CHECK_EQ(spots.size(), std::size_t{19});
    const std::array<float, 3> hero{-1095, 0, -640}, boss{-1085, 0, -640};
    CHECK_TRUE(arena_parking(spots, *main, *side, {-1130, 0, -640}, boss).empty());
    auto lot = arena_parking(spots, *main, *side, hero, boss);
    CHECK_EQ(lot.size(), spots.size());
    std::size_t filled = 0;
    for (; filled < lot.size(); ++filled) {
        const auto i = parking_spot(lot, hero, {1, 0, 0}, ParkingPass::PrepareArena);
        if (!i) break;
        const auto& p = lot[*i].position;
        CHECK_TRUE(main->contains(p) || side->contains(p));
        lot[*i].taken = true;
    }
    CHECK_EQ(filled, std::size_t{17});
    if (spots.size() < 2) return;
    const auto late = arena_parking(spots, *main, *side, spots.front().position, spots[1].position);
    CHECK_TRUE(late.size() == spots.size() && late.front().taken && late[1].taken);
}

OPENUSM_TEST(OpenCity, water_exit_markers_have_their_own_class) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the city packs");
    Packs packs{root, {}};
    for (const char* name : {"CE", "BD"}) {
        const auto scn = packs.get(name, retail_hash(name), 10);
        CHECK_TRUE(scn.has_value());
        if (!scn) continue;
        const auto entities = format::parse_pc_scene_entities(scn->data(), scn->size());
        CHECK_TRUE(entities.has_value());
        if (!entities) continue;
        std::size_t exits = 0;
        for (const auto& entity : *entities) {
            const bool named = entity.name_hash == retail_hash(std::string(name) + "_WATER_EXIT_MARKER");
            const bool flagged = entity.marker_transform && entity.class_id == format::kWaterExitMarkerClass;
            CHECK_EQ(named, flagged);
            if (!flagged) continue;
            ++exits;
            CHECK_TRUE(std::abs((*entity.marker_transform)[13] - 0.2f) < 1e-4f);
        }
        CHECK_EQ(exits, std::size_t{1});
    }
}

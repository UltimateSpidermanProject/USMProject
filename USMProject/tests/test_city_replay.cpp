// NATIVE: integration controls on the user's read-only city data. Positions,
// damage and button intervals are test inputs, not reconstructed game rules.
// Pack lookup follows the OpenCity fixture in test_open_city.cpp.
#include <memory>
#include <algorithm>
#include <cctype>
#include "world/save_game.h"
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
#include "world/free_roam_storm.h"  // Johnny
#include "world/script_load_release.h"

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

OpenCity::Game probe_game(Packs& packs, const std::string& wanted) {
    OpenCity::Game game;
    game.resource = [&](const std::string& pack, std::uint32_t hash, std::uint32_t key) { return packs.get(pack, hash, key); };
    game.supports = [wanted](const std::string& script) {
        return wanted == "tokens" ? script.find("race")!=std::string::npos || script.find("combat_tour")!=std::string::npos : script==wanted;
    };
    return game;
}
void begin(OpenCity& city,MissionWorld& world) {
    world.set_auto_close_dialogs(true);
    for (const char* n : {"gv_story_finished","gv_story_unlocked","gv_torch_race_000_done"}) city.set_gv(n,1);
    city.set_gv("gv_num_current_story",24);
    city.set_hero(ScriptHero::SpiderMan);
    world.set_hero_position({0,500,0});
    world.set_hero_hit_points(100,100);
    city.start();
}
void advance_city(OpenCity& city,MissionWorld& world,int frame) {
    if (world.cut_scene_playing() && frame%35==0) world.finish_cut_scene();
    if (auto at=world.take_hero_teleport()) world.set_hero_position(*at);
    city.set_accept(frame%20==0);
    city.step(kFrame,false);
    world.screen().advance(kFrame);
}
} // namespace

OPENUSM_TEST(CityReplay, abandon_and_reoffer_events_without_success_credit) {
    const char* root=std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the city packs");
    Packs packs{root,{}};
    auto arena=packs.get("CITY_ARENA",retail_hash("CITY_ARENA"),11);
    CHECK_TRUE(arena.has_value());
    if (!arena) return;
    auto graph=format::parse_pc_traffic_graph(arena->data(),arena->size());
    CHECK_TRUE(static_cast<bool>(graph));
    if (!graph) return;
    for (const std::string wanted : {"pn05_robbery_av","pn07_cop_shootout","sh09_foot_chase","pn12_med_emergency","sh01_gang_war"}) {
        MissionWorld world;
        auto game=probe_game(packs,wanted);
        OpenCity city(world,game,{"FF","GF","EF","CE","BD"});
        city.traffic().set_graph(&*graph);
        begin(city,world);
        const auto places=city.places(wanted);
        CHECK_FALSE(places.empty());
        if (places.empty()) continue;
        const auto score=city.gv("gv_shens_successfully_completed");
        int visits=0;
        for (int turn=0;turn<2;++turn) {
            for (int frame=0;frame<12000 && !city.mission();++frame) {
                if (frame%90==0) {
                    auto at=places[static_cast<std::size_t>(frame/90)%places.size()];
                    world.set_hero_position({at.x+60,at.y+1,at.z});
                }
                advance_city(city,world,frame);
            }
            if (!city.mission()) break;
            CHECK_TRUE(city.mission()->script==wanted);
            for (int i=0;i<45 && city.mission();++i) advance_city(city,world,i);
            if (!city.mission()) break;
            city.leave_mission();
            // 0x5DBD00 unloads the script and releases the slot on successive ticks.
            world.set_hero_position({0,500,0});
            for (int i=0;i<180;++i) advance_city(city,world,i);
            CHECK_FALSE(city.mission().has_value());
            CHECK_TRUE(city.gv("gv_shens_successfully_completed")==score);
            ++visits;
        }
        std::printf("TEST_EVENT %s visits=%d faults=%zu\n",wanted.c_str(),visits,city.vm().faults().size());
        CHECK_TRUE(city.vm().faults().empty());
        CHECK_TRUE(visits==2);
    }
}

namespace {
enum class Route { Leave, Wait, Finish };
struct TokenRun {
    std::string script;
    bool available=true, ended=false, medal=false, flew=false, success=false;
    unsigned rings=0, beaten=0;
    float torch=0, tricks=0, tours=0;
    float storm_total=0, storm_saved=0;  // JH proofs use script state, not the number of placements
    unsigned storm_mask=0;
    bool hero_goal=false, rival_goal=false;
    OpenCity::Bytes saved;
};
TokenRun try_token(Packs& packs,format::TokenType kind,int number,Route mode,const OpenCity::Bytes& prior={}) {
    MissionWorld world;
    auto game=probe_game(packs,"tokens");
    OpenCity city(world,game,{"FF","JH"});
    if (!prior.empty()) {
        CHECK_TRUE(city.set_game_variables(prior));
        CHECK_TRUE(city.game_variables()==prior);
    }
    std::map<std::string,float> seeded;  // same temporary intro as load_free_roam
    if (kind==format::TokenType::StormRace) {
        seeded[storm::kIntro]=city.gv(storm::kIntro);
        city.set_gv(storm::kIntro,1);
        storm::seed_count(city,seeded);
    }
    begin(city,world);
    TokenRun r;
    const auto johnny=script_string_hash("JOHNNY_STORM");
    const auto hp=script_string_hash("HIT_POINTS");
    std::map<EntityHandle,int> seen;
    const bool tour=kind==format::TokenType::CombatTour;
    int start=-1;
    for (int i=0;i<9000;++i) {
        if (i>=200 && !city.mission() && start<0) {
            for (const auto& live:city.live_tokens()) {
                const auto& token=city.tokens()[live.index];
                if (token.type!=static_cast<int>(kind) || token.number!=number) continue;
                world.set_hero_position({token.position[0],token.position[1],token.position[2]});
                if (i%60==0) city.press("script_controller::SQUARE_PRESSED");
                break;
            }
        }
        if (city.mission() && start>=0) {
            if (mode==Route::Leave && i-start==80) city.leave_mission();
            if (tour && mode==Route::Wait && i-start>180) world.set_hero_position({0,500,0});
            if ((mode==Route::Finish || (mode==Route::Wait && kind==format::TokenType::RaceSpiderMan)) && !tour && !world.hero_frozen() && city.sv("g_trick_race_controls_locked")==0 && i%(mode==Route::Wait ? 540 : 24)==0) {
                for (const auto& item : world.entities()) {
                    const auto& e=item.second;
                    if (e.kind!=WorldEntity::Kind::Trigger || e.hero_inside || e.trigger_follows) continue;
                    world.set_hero_position(e.position);
                    ++r.rings;
                    break;
                }
            }
            if (tour && mode==Route::Finish) {
                std::vector<EntityHandle> defeat;
                for (const auto& [id,e]:world.entities()) {
                    if (e.type_name.rfind("characters",0)!=0) continue;
                    if (!e.ifc.count(hp)) {
                        world.entity(id)->ifc[hp]=15;
                        world.entity(id)->ifc[script_string_hash("MAX_HIT_POINTS")]=15;
                    }
                    const auto first=seen.emplace(id,i).first->second;
                    if (i-first>60 && e.ifc.at(hp)>0) defeat.push_back(id);
                }
                for (auto id:defeat) { world.subdue(id); ++r.beaten; }
                if (i%30==0) for (const auto& v:world.trackers()) {
                    const auto& mark=v.second;
                    if (mark.poi_active) if (const auto* at=world.entity(mark.entity)) world.set_hero_position(at->position);
                }
            }
        }
        advance_city(city,world,i);
        r.medal|=city.state().hud.medal.visible();
        if (auto id=world.find_entity_by_name(johnny)) r.flew|=city.actors().flying().count(id)!=0;
        r.success|=city.sv("g_tour_success")>0;
        if (kind==format::TokenType::StormRace && start>=0) {  // LM_STORM_RACES @2B68 / @2C17
            r.hero_goal|=city.sv("g_spidey_won")==1 && city.sv("g_total_spiderman_waypoints")==16;
            r.rival_goal|=city.sv("g_torch_won")==1 && city.sv("g_total_torch_waypoints")==16;
        }
        if (city.mission()) {
            if (start<0) {start=i;r.script=city.mission()->script;}
        } else if (start>=0) { r.ended=true;break; }
    }
    CHECK_TRUE(city.vm().faults().empty());
    r.torch=city.gv("gv_torch_race_00_done");
    r.tricks=city.gv("gv_easy_trick_races_completed")+city.gv("gv_medium_trick_races_completed")+
             city.gv("gv_hard_trick_races_completed")+city.gv("gv_insane_trick_races_completed");
    r.tours=city.gv("gv_combat_tours_completed");
    for (const auto& token:city.tokens())
        if (token.type==static_cast<int>(kind) && token.number==number) r.available=city.token_available(token.id);
    if (kind==format::TokenType::StormRace) {  // strip only the temporary intro for the next load
        r.storm_total=city.gv(storm::kTotal);
        for (std::size_t i=0;i<storm::kDone.size();++i)
            if (city.gv(storm::kDone[i])==1) r.storm_mask|=1u<<i;
        for (const auto& [key,original] : seeded)
            city.set_gv(key,storm::profile_value(key,original,city.gv(key)));
        r.storm_saved=city.gv(storm::kTotal);
        CHECK_TRUE(city.gv(storm::kIntro)==0);
    }
    r.saved=city.game_variables();
    std::printf("TEST_TOKEN kind=%d n=%d mode=%d script=%s ended=%d medal=%d flew=%d rings=%u beaten=%u success=%d torch=%.0f tricks=%.0f tours=%.0f\n",
        static_cast<int>(kind),number,static_cast<int>(mode),r.script.c_str(),r.ended,r.medal,r.flew,r.rings,r.beaten,r.success,
        static_cast<double>(r.torch),static_cast<double>(r.tricks),static_cast<double>(r.tours));
    return r;
}
} // namespace
OPENUSM_TEST(CityReplay, race_lifecycle_and_restored_record) {
    const char* root=std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the city packs");
    Packs packs{root,{}};
    for (auto kind:{format::TokenType::StormRace,format::TokenType::RaceSpiderMan}) {
        const auto abandoned=try_token(packs,kind,0,Route::Leave);
        const auto lost=try_token(packs,kind,0,Route::Wait,abandoned.saved);
        const auto first=try_token(packs,kind,0,Route::Finish,lost.saved);
        const auto won=try_token(packs,kind,0,Route::Finish,first.saved);
        const auto again=try_token(packs,kind,0,Route::Finish,won.saved);
        CHECK_TRUE(!again.saved.empty());
        CHECK_TRUE(first.ended && abandoned.ended && lost.ended && won.ended && again.ended);
        CHECK_TRUE(abandoned.script==lost.script && won.script==lost.script && again.script==won.script);
        if (kind==format::TokenType::StormRace) {
            CHECK_TRUE(won.script=="lm_storm_races" && lost.flew && won.flew && again.flew);
            CHECK_TRUE(lost.rings==0 && won.rings>0 && again.rings>0);
            CHECK_TRUE(abandoned.torch==0 && lost.torch==0 && won.torch==1 && again.torch==1);
            // repeat the first course from the same pre-win save, then advance on separate reloads.
            const auto repeat=try_token(packs,kind,0,Route::Finish,lost.saved);
            const auto last=try_token(packs,kind,0,Route::Finish,again.saved);
            const auto credit=[](const TokenRun& run,unsigned wins) {
                return run.storm_total==static_cast<float>(wins+1) && run.storm_saved==static_cast<float>(wins) &&
                       run.storm_mask==((1u<<wins)-1) && run.ended && run.hero_goal==(wins!=0);
            };
            CHECK_TRUE(credit(abandoned,0) && !abandoned.rival_goal);
            CHECK_TRUE(credit(lost,0) && lost.rival_goal);
            CHECK_TRUE(first.torch==1 && credit(first,1) && credit(repeat,1));
            CHECK_TRUE(credit(won,2) && credit(again,3) && credit(last,4));
        } else {
            CHECK_TRUE(won.script=="trick_race" && !lost.medal && first.medal);
            CHECK_TRUE(abandoned.tricks==0 && lost.tricks==0 && first.tricks==1 && won.tricks==1 && again.tricks==1);
        }
    }
}

OPENUSM_TEST(CityReplay, four_district_tours) {
    const char* root=std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the city packs");
    Packs packs{root,{}};
    std::set<std::string> played;
    for (int n : {0,1,2,3}) {
        const auto kind=format::TokenType::CombatTour;
        const auto leave=try_token(packs,kind,n,Route::Leave);
        const auto fail=try_token(packs,kind,n,Route::Wait,leave.saved);
        const auto finish=try_token(packs,kind,n,Route::Finish,fail.saved);
        const auto repeat=try_token(packs,kind,n,Route::Finish,finish.saved);
        CHECK_TRUE(leave.ended && leave.tours==0 && leave.available);
        CHECK_TRUE(fail.ended && !fail.success && fail.tours==0);
        CHECK_TRUE(finish.success && finish.ended && finish.beaten>0 && finish.tours==1);
        CHECK_TRUE(!finish.available && !repeat.available && repeat.script.empty() && repeat.tours==1);
        played.insert(finish.script);
    }
    CHECK_TRUE(played.size()==4);
}

OPENUSM_TEST(CityReplay, pursuit_can_unload_without_leftover_actors) {
    const char* root=std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the city packs");
    Packs packs{root,{}};
    MissionWorld world;
    auto game=probe_game(packs,"vmg_hot_pursuit");
    OpenCity city(world,game,{"FF","CE"});
    begin(city,world);
    const auto step=[&](int steps) { for (int i=0;i<steps;++i) advance_city(city,world,i); };
    step(200);
    CHECK_TRUE(city.toggle_hero());
    step(200);
    city.set_hero(ScriptHero::Venom);
    world.set_hero_position({0,1,0});
    step(30);
    const auto owned=[&] {
        return std::count_if(world.entities().begin(),world.entities().end(),[](const auto& pair) {
            return pair.second.owner=="VMG_HOT_PURSUIT";
        });
    };
    for (int round=0;round<2;++round) {
        CHECK_FALSE(city.mission().has_value());
        city.car_exploded();
        for (int i=0;i<3600 && !city.mission();++i) advance_city(city,world,i);
        CHECK_TRUE(city.mission() && city.mission()->script=="vmg_hot_pursuit");
        step(900);
        const auto before=owned();
        // Mirror the viewer's handle_respawn sequence, including the pursuit gate.
        city.set_sv("g_enable_hot_pursuit",0);
        city.leave_mission();
        step(5);
        std::printf("TEST_PURSUIT round=%d owned=%d after=%d\n",round+1,static_cast<int>(before),static_cast<int>(owned()));
        CHECK_TRUE(before>0 && owned()==0);
        CHECK_FALSE(city.mission().has_value());
        CHECK_TRUE(city.vm().faults().empty());
    }
}

OPENUSM_TEST(CityReplay, save_keeps_pickups_and_records_across_reentry) {
    const char* root=std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the city packs");
    Packs packs{root,{}};
    OpenCity::Bytes encoded;
    std::vector<format::TokenDef> collected;
    std::size_t count=0;
    for (int pass=0;pass<2;++pass) {
        MissionWorld world;
        auto game=probe_game(packs,"none");
        OpenCity city(world,game,{"FF"});
        if (pass==0) {
            // NATIVE fixture: a sentinel for the record; the pursuit test measures the real score.
            city.set_gv("gv_hot_pursuit_best_score",12345);
        } else {
            const auto parsed=save::SaveFile::parse(encoded.data(),encoded.size(),count);
            CHECK_TRUE(parsed.has_value());
            if (!parsed) return;
            CHECK_TRUE(parsed->game_vars==parsed->game_vars_soft);
            CHECK_TRUE(city.set_game_variables(parsed->game_vars));
        }
        begin(city,world);
        const auto step=[&](int steps) { for (int i=0;i<steps;++i) advance_city(city,world,i); };
        step(200);
        CHECK_TRUE(city.gv("gv_hot_pursuit_best_score")==12345);
        if (pass==0) {
            for (int kind:{1,0,2}) {
                const auto found=std::find_if(city.tokens().begin(),city.tokens().end(),[&](const auto& v) {
                    return v.type==kind && city.token_type_enabled(v.type) && city.token_available(v.id);
                });
                if (found!=city.tokens().end()) collected.push_back(*found);
            }
            CHECK_TRUE(collected.size()>=2);
        }
        std::size_t pickups=0;
        for (const auto& token:collected) {
            world.set_hero_position({token.position[0]+20,token.position[1],token.position[2]});
            step(5);
            world.set_hero_position({token.position[0],token.position[1],token.position[2]});
            step(210);
            if (!pass) ++pickups;
            CHECK_EQ(city.pickups(),pickups);
            CHECK_FALSE(city.token_available(token.id));
        }
        CHECK_TRUE(city.vm().faults().empty());
        if (!pass) {
            save::SaveFile slot;
            slot.game_vars=city.game_variables();
            count=slot.game_vars.size();
            CHECK_TRUE(count>0);
            slot.game_vars_soft=slot.game_vars;
            encoded=slot.serialize();
            CHECK_FALSE(encoded.empty());
        }
        std::printf("TEST_SAVED pass=%d tokens=%zu collected=%zu bytes=%zu\n",pass,collected.size(),city.pickups(),encoded.size());
    }
}

OPENUSM_TEST(CityReplay, s05_initial_load_releases_one_scripted_suspension) {
    openusm::world::MissionWorld host;
    openusm::world::ScriptLoadRelease load;
    host.freeze_hero(true);
    load.placed("s05_sky_chase",host,true);
    CHECK_TRUE(!load.advance(host,true,false) && host.hero_frozen());
    CHECK_TRUE(load.advance(host,false,false) && !host.hero_frozen());
    host.freeze_hero(true);
    CHECK_TRUE(!load.advance(host,false,false) && host.hero_frozen());
    load.placed("s05_sky_chase",host,false);
    CHECK_TRUE(!load.advance(host,false,false) && host.hero_frozen());
    load.placed("s03_rhino_rampage_enc",host,true);
    CHECK_TRUE(!load.advance(host,false,false) && host.hero_frozen());
    load.placed("s05_sky_chase",host,true);
    CHECK_TRUE(!load.advance(host,true,true));
    CHECK_TRUE(!load.advance(host,false,false) && host.hero_frozen());
    load.placed("s05_sky_chase",host,true);
    host.freeze_hero(false);
    CHECK_TRUE(!load.advance(host,true,false));
    host.freeze_hero(true);
    CHECK_TRUE(!load.advance(host,false,false) && host.hero_frozen());
}

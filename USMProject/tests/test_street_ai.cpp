#include "world/street_ai.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "test_harness.h"
#include "world/script_actors.h"

namespace ai = openusm::world::ai;
using Vec = ai::StreetVec;

namespace {

const ai::ClearLine kOpen = [](const Vec&, const Vec&) { return true; };

// One wall across x at `at`, seen from both sides.
ai::Ray wall_at(float at) {
    return [at](const Vec& a, const Vec& b) -> std::optional<ai::Contact> {
        if ((a[0] - at) * (b[0] - at) >= 0.0f) return std::nullopt;
        const float t = (at - a[0]) / (b[0] - a[0]);
        return ai::Contact{{at, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t}, {a[0] < at ? -1.0f : 1.0f, 0, 0}};
    };
}

}  // namespace

OPENUSM_TEST(StreetAi, picks_the_one_ahead_before_the_nearest) {
    const ai::Sight sight;
    // 7 m behind him, 15 m ahead, and one straight ahead at 5 m.
    const auto behind_and_ahead = ai::pick_target(sight, {0, 0, 0}, {0, 0, 1}, {{1, {0, 0, -7}}, {2, {0, 0, 15}}}, kOpen);
    CHECK_TRUE(behind_and_ahead && behind_and_ahead->id == 2 && behind_and_ahead->rank == 2);
    const auto front = ai::pick_target(sight, {0, 0, 0}, {0, 0, 1}, {{2, {0, 0, 15}}, {3, {0, 0, 5}}}, kOpen);
    CHECK_TRUE(front && front->id == 3 && front->rank == 0);
    // The one behind is known (8 m) but not seen: only a wider inode takes him.
    CHECK_TRUE(!ai::pick_target(sight, {0, 0, 0}, {0, 0, 1}, {{1, {0, 0, -7}}}, kOpen));
    CHECK_EQ(ai::pick_target(sight, {0, 0, 0}, {0, 0, 1}, {{1, {0, 0, -7}}}, kOpen, 4)->rank, 4);
    // 45 degrees to a side and no more, 20 m and no more.
    CHECK_TRUE(ai::pick_target(sight, {0, 0, 0}, {0, 0, 1}, {{1, {9, 0, 10}}}, kOpen).has_value());
    CHECK_TRUE(!ai::pick_target(sight, {0, 0, 0}, {0, 0, 1}, {{1, {11, 0, 10}}}, kOpen).has_value());
    CHECK_TRUE(!ai::pick_target(sight, {0, 0, 0}, {0, 0, 1}, {{1, {0, 0, 21}}}, kOpen).has_value());
}

OPENUSM_TEST(StreetAi, a_wall_hides_and_perfect_perception_does_not_care) {
    ai::Sight sight;
    const ai::ClearLine blind = [](const Vec&, const Vec&) { return false; };
    CHECK_TRUE(!ai::pick_target(sight, {0, 0, 0}, {0, 0, 1}, {{1, {0, 0, 5}}}, blind).has_value());
    CHECK_EQ(ai::pick_target(sight, {0, 0, 0}, {0, 0, 1}, {{1, {0, 0, 5}}}, blind, 5)->rank, 5);
    sight.perfect = true;
    CHECK_EQ(ai::pick_target(sight, {0, 0, 0}, {0, 0, 1}, {{1, {0, 0, 90}}, {2, {0, 0, -60}}}, blind)->id, 2u);
}

OPENUSM_TEST(StreetAi, courage_breaks_and_comes_back) {
    openusm::world::combo::RetailRand rand{7};
    ai::FearInode fear;
    fear.cowering_enabled = false;
    fear.threat = true;
    fear.feel(ai::FearEvent::SelfDamage, 1.0f, rand);
    CHECK_TRUE(fear.courage <= -0.1f && fear.courage >= -0.2f);
    // Half a second of nothing, then 0.3 a second back to calm.
    for (int i = 0; i < 90; ++i) fear.step(1.0f / 60, false, false, rand);
    CHECK_TRUE(fear.courage == 0.0f && !fear.starts_to_flee());
    for (int i = 0; i < 5; ++i) fear.feel(ai::FearEvent::CommanderSubdued, 1.0f, rand);
    CHECK_TRUE(fear.courage == -1.0f);
    for (int i = 0; i < 60 && !fear.starts_to_flee(); ++i) fear.step(1.0f / 60, false, false, rand);
    CHECK_TRUE(fear.starts_to_flee());
    fear.obeyed();
    CHECK_TRUE(!fear.starts_to_flee() && fear.keeps_fleeing());
    // set_flee_ai(thug, 0): he does not run whatever he feels.
    ai::FearInode brave;
    brave.fleeing_enabled = brave.cowering_enabled = false;
    brave.threat = true;
    brave.courage = -1.0f;
    for (int i = 0; i < 60; ++i) brave.step(1.0f / 600, false, false, rand);
    CHECK_TRUE(!brave.starts_to_flee() && !brave.starts_to_cower());
    brave.chased(true);
    CHECK_TRUE(brave.starts_to_flee());
    brave.chased(false);
    CHECK_TRUE(!brave.starts_to_flee() && !brave.keeps_fleeing());
}

OPENUSM_TEST(StreetAi, runs_forty_metres_from_the_threat) {
    const auto open = ai::flee_point(ai::kFleeLayer, {0, 0, 5}, {0, 0, 0}, {});
    CHECK_TRUE(open && std::abs((*open)[2] - 40.0f) < 1e-3f);
    // A wall 10 m ahead, met at 45 degrees: the way goes on mirrored.
    const auto bent = ai::flee_point(ai::kFleeLayer, {5, 0, 5}, {0, 0, 0}, wall_at(15.0f));
    CHECK_TRUE(bent && (*bent)[0] < 15.0f && (*bent)[2] > 30.0f);
    // Straight into it, close: back past the threat is where the mirror leads.
    const auto turned = ai::flee_point(ai::kFleeLayer, {13, 0, 0}, {11, 0, 0}, wall_at(15.0f));
    CHECK_TRUE(turned && (*turned)[0] < -20.0f);
    ai::FleeWay stuck = ai::kFleeLayer;
    stuck.reflections = 0;
    CHECK_TRUE(!ai::flee_point(stuck, {13, 0, 0}, {11, 0, 0}, wall_at(15.0f)).has_value());
}

OPENUSM_TEST(StreetAi, a_flight_ends_out_of_sight_or_cowering) {
    ai::FleeInode flee;
    Vec self{0, 0, 3};
    const Vec threat{0, 0, 0};
    for (int i = 0; i < 60 * 12; ++i)
        if (const auto to = flee.step(1.0f / 60, self, threat, {})) self[2] += ((*to)[2] > self[2] ? 4.0f : -4.0f) / 60;
    CHECK_TRUE(self[2] > 35.0f);
    ai::FleeInode hidden;
    CHECK_TRUE(!hidden.step(0.02f, {16, 0, 0}, threat, wall_at(15.0f)).has_value());
    CHECK_TRUE(hidden.state == ai::FleeInode::State::Done);
}

OPENUSM_TEST(StreetAi, caught_two_metres_behind) {
    ai::FollowInode follow;
    follow.exit_distance = 1.0f;
    CHECK_TRUE(ai::follow_caught(follow, {0, 0, 7.5f}, {0, 0, 10}, {0, 0, 1}));
    CHECK_TRUE(!ai::follow_caught(follow, {0, 0, 5}, {0, 0, 10}, {0, 0, 1}));
    follow.exit_distance = 0.0f;  // set_cop_to_chase: he never catches him
    CHECK_TRUE(!ai::follow_caught(follow, {0, 0, 8}, {0, 0, 10}, {0, 0, 1}));
}

namespace {

using namespace openusm::world;

// Somebody the script created, standing at `at`.
EntityHandle put(MissionWorld& world, const char* name, ai_team::Team team, const ScriptVector3& at, const ScriptVector3& facing) {
    const auto handle = world.create_entity({}, std::string("characters\\x\\") + name, name);
    auto& e = *world.entity(handle);
    e.team = static_cast<int>(team);
    e.position = at;
    e.facing = facing;
    world.set_ifc(handle, "HIT_POINTS", 20);
    return handle;
}

void order(MissionWorld& world, EntityHandle who, const char* state, const char* key = "switch_state") {
    LibraryCall call;
    call.library_class = 7;
    call.signature = "set_inode_param_hash(str,str,str)";
    call.args = {who, 0, 0, 0};
    call.strings = {std::nullopt, "puppet_inode", key, state};
    std::vector<std::uint32_t> out;
    world.library_call({}, call, out);
}

bool raised(const MissionWorld& world, const char* signal, EntityHandle who) {
    for (const auto& [name, source] : world.raised())
        if (name == retail_signal_hash(signal) && source == who) return true;
    return false;
}

}  // namespace

// sh09: the cop runs after a thug, who must run; the script turns the speeds
// about until the thug is caught.
OPENUSM_TEST(StreetAi, a_cop_chases_a_thug_until_he_is_caught) {
    MissionWorld world;
    world.set_hero_position({500, 0, 0});
    ScriptActors actors;
    const auto thug = put(world, "thug", ai_team::Team::GangFtb, {0, 0, 0}, {0, 0, 1});
    const auto cop = put(world, "cop", ai_team::Team::Police, {0, 0, -4}, {0, 0, 1});
    auto& e = *world.entity(cop);
    e.base_machines.push_back("follow_layer");
    e.inode_float["ai_follow_inode/follow_forces_flee"] = 1;
    e.inode_float["ai_follow_inode/follow_speed"] = 6;
    e.inode_float["ai_follow_inode/follow_target_speed"] = 7;
    LibraryCall call;
    call.library_class = 7;
    call.signature = "set_inode_param_entity(str,str,entity)";
    call.args = {cop, 0, 0, thug};
    call.strings = {std::nullopt, "ai_follow_inode", "follow_target", std::nullopt};
    std::vector<std::uint32_t> out;
    world.library_call({}, call, out);
    for (int i = 0; i < 60 * 5; ++i) actors.step(world, 1.0f / 60, {});
    CHECK_TRUE(actors.mood_of(thug) == ScriptActors::Mood::Flees);
    CHECK_TRUE(world.entity(thug)->position.z > 33.0f && world.entity(thug)->position.z < 36.0f);
    CHECK_TRUE(world.entity(cop)->position.z > 25.0f && !raised(world, "entity::TGT_FOLLOW_CAUGHT", cop));
    e.inode_float["ai_follow_inode/follow_exit_dist"] = 1;
    e.inode_float["ai_follow_inode/follow_speed"] = 9;
    for (int i = 0; i < 60 * 5 && !raised(world, "entity::TGT_FOLLOW_CAUGHT", cop); ++i) actors.step(world, 1.0f / 60, {});
    CHECK_TRUE(raised(world, "entity::TGT_FOLLOW_CAUGHT", cop));
    // Once the script pops the machine nobody runs: they are two enemies.
    e.base_machines.clear();
    for (int i = 0; i < 60; ++i) actors.step(world, 1.0f / 60, {});
    CHECK_TRUE(actors.mood_of(thug) == ScriptActors::Mood::Calm);
    CHECK_EQ(actors.target_of(cop), thug);
}

// The script puts them by the root, which the host then stands on the ground. An
// awning 0.9 m over that point is over their heads: the thug still runs (sh09
// near (324,-1300), where he fought the cop instead).
OPENUSM_TEST(StreetAi, an_awning_does_not_hide_the_one_chased) {
    for (const float awning : {2.8f, 1.7f}) {  // from that height up, between the two
        MissionWorld world;
        world.set_hero_position({500, 0, 0});
        ScriptActors actors;
        actors.set_ray([&](const ai::StreetVec& a, const ai::StreetVec& b) -> std::optional<ai::Contact> {
            if (std::min(a[1], b[1]) < awning || (a[2] + 2) * (b[2] + 2) >= 0) return std::nullopt;
            return ai::Contact{{0, a[1], -2}, {0, 0, 1}};
        });
        const auto thug = put(world, "thug", ai_team::Team::GangFtb, {0, 1.9f, 0}, {0, 0, 1});
        const auto cop = put(world, "cop", ai_team::Team::Police, {0, 1.9f, -4}, {0, 0, 1});
        auto& e = *world.entity(cop);
        e.base_machines.push_back("follow_layer");
        e.inode_float["ai_follow_inode/follow_forces_flee"] = 1;
        LibraryCall call;
        call.library_class = 7;
        call.signature = "set_inode_param_entity(str,str,entity)";
        call.args = {cop, 0, 0, thug};
        call.strings = {std::nullopt, "ai_follow_inode", "follow_target", std::nullopt};
        std::vector<std::uint32_t> out;
        world.library_call({}, call, out);
        actors.step(world, 1.0f / 60, {});
        for (const auto who : {thug, cop}) world.entity(who)->position.y = 0.4f, world.entity(who)->root_height = 0.95f;
        actors.step(world, 1.0f / 60, {});
        // Control: one low enough does hide him.
        CHECK_EQ(actors.mood_of(thug) == ScriptActors::Mood::Flees, awning > 2.0f);
    }
}

// THUG_RUNA when he starts to run; a friend near him calls him back
// (0x6B42B0, state 0x1AA) with THUG_CHLO, and one far away does not.
OPENUSM_TEST(StreetAi, a_thug_calls_back_a_friend_who_runs) {
    MissionWorld world;
    world.set_hero_position({500, 0, 0});
    std::vector<std::pair<EntityHandle, std::string>> said;
    world.set_line_speaker([&](EntityHandle who, const GabRequest& line) {
        said.emplace_back(who, line.text);
        return 1.0f;
    });
    ScriptActors actors;
    actors.set_clip_length([](EntityHandle, const std::string&) { return 2.0f; });
    const auto thug = put(world, "thug", ai_team::Team::GangFtb, {0, 0, 0}, {0, 0, 1});
    const auto near = put(world, "near", ai_team::Team::GangFtb, {10, 0, 0}, {0, 0, 1});
    const auto far = put(world, "far", ai_team::Team::GangFtb, {90, 0, 0}, {0, 0, 1});
    const auto cop = put(world, "cop", ai_team::Team::Police, {0, 0, -4}, {0, 0, 1});
    auto& e = *world.entity(cop);
    e.base_machines.push_back("follow_layer");
    e.inode_float["ai_follow_inode/follow_forces_flee"] = 1;
    LibraryCall call;
    call.library_class = 7;
    call.signature = "set_inode_param_entity(str,str,entity)";
    call.args = {cop, 0, 0, thug};
    call.strings = {std::nullopt, "ai_follow_inode", "follow_target", std::nullopt};
    std::vector<std::uint32_t> out;
    world.library_call({}, call, out);
    float held = 0.0f;
    for (int i = 0; i < 60 * 60; ++i) {
        world.entity(thug)->position = {0, 0, 0};
        world.step(1.0f / 60);  // the lines he says end
        actors.step(world, 1.0f / 60, {});
        if (actors.category_of(near) == "flee_reaction") held += 1.0f / 60;
    }
    const auto lines = [&](EntityHandle who, const char* line) {
        return std::count(said.begin(), said.end(), std::pair<EntityHandle, std::string>{who, line});
    };
    CHECK_TRUE(lines(thug, "THUG_RUNA") >= 1);
    const auto calls = lines(near, "THUG_CHLO");
    CHECK_TRUE(calls >= 1 && calls <= 8 && lines(far, "THUG_CHLO") == 0 && lines(cop, "THUG_CHLO") == 0);
    CHECK_TRUE(held > 1.8f * static_cast<float>(calls) - 2.0f && held < 2.1f * static_cast<float>(calls));
}

OPENUSM_TEST(StreetAi, two_gangs_choose_each_other_and_the_hero) {
    MissionWorld world;
    world.set_hero_hit_points(100, 100);
    world.set_hero_position({0, 0, 40});
    ScriptActors actors;
    const auto one = put(world, "one", ai_team::Team::GangFtb, {0, 0, 0}, {0, 0, 1});
    const auto friendly = put(world, "friend", ai_team::Team::GangFtb, {1, 0, 1}, {0, 0, 1});
    const auto two = put(world, "two", ai_team::Team::GangSkinhead, {0, 0, 6}, {0, 0, -1});
    actors.step(world, 0.1f, {});
    CHECK_TRUE(actors.target_of(one) == two && actors.target_of(friendly) == two);
    CHECK_TRUE(actors.target_of(two) != 0 && actors.target_of(two) != two);
    // He falls: the next one in sight, or nobody.
    world.set_ifc(two, "HIT_POINTS", 0);
    actors.step(world, 0.1f, {});
    CHECK_EQ(actors.target_of(one), EntityHandle{0});
    world.set_hero_position({0, 0, 10});
    actors.step(world, 0.1f, {});
    CHECK_EQ(actors.target_of(one), MissionWorld::kHero);
}

OPENUSM_TEST(StreetAi, puppets_hold_their_animation_and_signal_what_retail_does) {
    MissionWorld world;
    ScriptActors actors;
    const auto lady = put(world, "lady", ai_team::Team::Civilian, {0, 0, 0}, {0, 0, 1});
    world.entity(lady)->base_machines.push_back("purse_lady");
    order(world, lady, "lady_worry");
    actors.step(world, 0.1f, {});
    CHECK_EQ(actors.category_of(lady), std::string("worry"));
    CHECK_TRUE(!raised(world, "entity::AI_PUPPET_1", lady));
    const auto thug = put(world, "snatcher", ai_team::Team::GangFtb, {0, 0, 5}, {0, 0, 1});
    world.entity(thug)->base_machines.push_back("purse_snatcher");
    order(world, thug, "purse_tug");
    actors.step(world, 0.1f, {});
    CHECK_TRUE(actors.wants_interaction(thug) && !actors.wants_interaction(lady));
    world.entity(thug)->base_machines.clear();
    actors.step(world, 0.1f, {});
    CHECK_TRUE(!actors.wants_interaction(thug));
}

OPENUSM_TEST(StreetAi, rescue_waits_for_the_civilian_to_crawl_out) {
    MissionWorld world;
    ScriptActors actors;
    const auto man = put(world, "storeowner", ai_team::Team::Civilian, {0, 0, 0}, {0, 0, 1});
    auto& e = *world.entity(man);
    e.base_machines.push_back("puppet_generic");
    actors.set_puppet_length([man](EntityHandle who, const std::string& name) {
        return who == man && name == "Crawl_Out" ? 0.5f : 0.0f;
    });
    order(world, man, "Crawl_Out", "als_category");
    order(world, man, "generic_play_anim_once");
    actors.step(world, 0.1f, {});
    CHECK_EQ(actors.category_of(man), std::string("Crawl_Out"));
    CHECK_FALSE(raised(world, "entity::AI_PUPPET_1", man));
    e.suspended = true;
    actors.step(world, 1.0f, {});
    e.suspended = false;
    actors.step(world, 0.25f, {});
    CHECK_FALSE(raised(world, "entity::AI_PUPPET_1", man));
    actors.step(world, 0.25f, {});
    CHECK_TRUE(raised(world, "entity::AI_PUPPET_1", man));
}

OPENUSM_TEST(StreetAi, a_blocked_walker_goes_round) {
    // A wall across the way, open at its right end (x > 4).
    const auto wall = [](const ai::StreetVec& a, const ai::StreetVec& b) {
        if ((a[2] < 3.0f) == (b[2] < 3.0f)) return true;
        const float x = a[0] + (b[0] - a[0]) * (3.0f - a[2]) / (b[2] - a[2]);
        return x > 4.0f;
    };
    CHECK_EQ(ai::way_round({0, 0, 0}, {0, 0, 2}, wall).size(), std::size_t{1});
    const auto way = ai::way_round({0, 0, 0}, {0, 0, 6}, wall);
    CHECK_TRUE(way.size() >= 2);
    if (way.size() < 2) return;
    CHECK_TRUE(way.back() == (ai::StreetVec{0, 0, 6}));
    ai::StreetVec at{0, 0, 0};
    for (const auto& next : way) {
        CHECK_TRUE(wall(at, next));
        at = next;
    }
    // Shut everywhere: as near as he gets, on his side.
    const auto shut = ai::way_round({0, 0, 0}, {3, 0, 6}, [](const auto& a, const auto& b) { return (a[2] < 3.0f) == (b[2] < 3.0f); });
    CHECK_TRUE(!shut.empty() && shut.back()[2] < 3.0f && shut.back()[2] >= 2.0f);
    CHECK_TRUE(ai::way_round({0, 0, 0}, {0, 0, 6}, [](const auto&, const auto&) { return false; }).empty());
}

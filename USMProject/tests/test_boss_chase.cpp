// The bosses who fight while a path_graph carries them (N07) and what they
// throw (N10): the signals of state 0x18E, Rhino on the run, the goblin's
// fireball, Venom's legs and world/prop_throw.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/pcanim.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "test_harness.h"
#include "world/enemy_ai.h"
#include "world/prop_throw.h"
#include "world/rhino_impact.h"
#include "world/script_actors.h"

namespace {
using namespace openusm;
using namespace openusm::world;

OPENUSM_TEST(Rhino, punch_waits_for_attack_and_pushes_only_loose_props_once) {
    MissionWorld world;
    auto prop = [&](float x, float kind) {
        const auto id = world.create_entity({}, "loose", std::nullopt);
        world.entity(id)->position = {x, 1, 0};
        world.set_ifc(id, "SD_NUM_5", kind);
        return id;
    };
    const auto near = prop(3, 42), far = prop(-5, 42), outside = prop(8, 42), person = prop(2, 16);
    RhinoImpact hit;
    hit.activate("rhino_punch_pound");
    CHECK_TRUE(hit.advance(0.35f) == RhinoImpact::Effect::None);
    CHECK_TRUE(hit.advance(0.02f) == RhinoImpact::Effect::Punch);
    hit.step_props(world, 0.1f);
    CHECK_FALSE(world.entity(near)->prop_launch.has_value());
    hit.attack({0, 1, 0});
    hit.step_props(world, 0.1f);
    CHECK_TRUE(world.entity(near)->prop_physics && world.entity(near)->prop_launch && world.entity(near)->prop_launch->x == 25);
    CHECK_FALSE(world.entity(far)->prop_launch.has_value());
    world.entity(near)->prop_launch.reset();
    for (int n=0; n<60; ++n) hit.step_props(world, 1.0f/60);
    CHECK_FALSE(world.entity(near)->prop_launch.has_value());
    CHECK_TRUE(world.entity(far)->prop_launch && world.entity(far)->prop_launch->x == -25);
    CHECK_FALSE(world.entity(person)->prop_physics || world.entity(outside)->prop_physics);
    hit.activate("rhino_pre_pound_cement");
    hit.attack({});
    CHECK_TRUE(hit.radius == 0 && hit.advance(0.17f) == RhinoImpact::Effect::None);
    CHECK_TRUE(hit.advance(0.02f) == RhinoImpact::Effect::Cement);
    CHECK_TRUE(hit.advance(1) == RhinoImpact::Effect::None);
    hit.activate("rhino_unpound_cement");
    CHECK_TRUE(hit.advance(0) == RhinoImpact::Effect::Release);
}

// A boss of a pack with the lengths of its clips; every clip lets go at 40 %.
std::shared_ptr<ai::EnemyProfile> boss(const std::string& root, const char* pack, const char* actor) {
    const auto bytes = fs::read_file(root + "/" + pack + ".PCPACK");
    if (!bytes) return nullptr;
    const auto directory = format::parse_pcpack_directory(bytes->data(), bytes->size());
    if (!directory) return nullptr;
    auto profile = ai::load_enemy_profile(bytes->data(), bytes->size(), *directory, retail_hash(actor), 0);
    if (!profile) return nullptr;
    std::map<std::uint32_t, float> durations;
    for (const auto& row : directory->tl_entries) {
        if (row.tl_type != 8 || !row.payload_size) continue;
        const auto view = format::pcpack_payload_view(bytes->data(), bytes->size(), row);
        const auto bank = view ? format::parse_pcanim(view->data, view->size) : Result<format::PcanimBank>(Error::OffsetOutOfRange);
        if (!bank) continue;
        for (const auto& clip : bank->clips) durations[clip.name.hash] = clip.duration;
    }
    const auto length = [&](std::uint32_t anim) -> std::optional<float> {
        if (const auto aimed = ai::aimed_clip(*profile->als, anim)) anim = aimed->up[0];
        const auto at = durations.find(anim);
        return at == durations.end() ? std::nullopt : std::optional<float>(at->second);
    };
    for (const auto anim : ai::collect_chain_anims(*profile, length)) {
        ai::MoveClip clip;
        clip.duration = *length(anim);
        clip.signals = {{retail_hash("ATTACK"), clip.duration * 0.4f}};
        profile->clips.emplace(anim, clip);
    }
    ai::drop_harmless_boss_chains(*profile);
    return std::make_shared<ai::EnemyProfile>(std::move(*profile));
}

std::optional<format::PathGraph> path_of_pack(const std::string& root, const char* pack, const char* name) {
    const auto bytes = fs::read_file(root + "/" + pack + ".PCPACK");
    if (!bytes) return std::nullopt;
    const auto directory = format::parse_pcpack_directory(bytes->data(), bytes->size());
    if (!directory) return std::nullopt;
    for (const auto& row : directory->generic_entries)
        if (row.key_type == format::kPathGraphResource && row.name_hash == retail_hash(name))
            if (const auto view = format::pcpack_payload_view(bytes->data(), bytes->size(), row))
                if (auto graph = format::parse_path_graph(view->data, view->size)) return std::move(*graph);
    return std::nullopt;
}

struct Chase {
    int shots = 0, moves = 0, throws = 0, bowled = 0, facing = 0;
    std::vector<ai::BrainOutput::Throw> thrown;
    bool held = false;
};

struct Rig {
    ai::EnemyBrain brain;
    combat::TokenManager tokens;
    combo::RetailRand rand{3};
    ai::BrainInput in;
    explicit Rig(std::shared_ptr<const ai::EnemyProfile> profile) : brain(std::move(profile)) {
        in.dt = 1.0f / 60.0f;
        in.target_alive = in.alerted = in.on_path = true;
        in.target = {0, 0, 25};
    }
    Chase run(float seconds) {
        Chase out;
        for (float t = 0; t < seconds; t += in.dt) {
            tokens.tick(in.dt);
            const auto step = brain.step(in, tokens, rand);
            in.raised.clear();
            for (const auto& strike : step.strikes) out.shots += strike.weapon.has_value();
            out.moves += step.started.has_value();
            out.facing += step.face_target;
            out.bowled += step.bowled.has_value();
            for (const auto& t2 : step.throws) out.thrown.push_back(t2);
            out.held |= brain.holds_path();
        }
        out.throws = static_cast<int>(out.thrown.size());
        return out;
    }
    Chase signal(const char* name, float seconds) {
        in.raised = {retail_hash(name)};
        return run(seconds);
    }
};
}  // namespace

OPENUSM_TEST(BossChase, a_signal_picks_the_first_code_that_names_it) {
    ai::GraphState s;
    s.params = {{retail_hash("to_ranged_on_signal"), retail_hash("THROW_PROPS"), {}},
                {retail_hash("to_ranged_2_on_signal"), retail_hash("BOLT_2"), {}},
                {retail_hash("to_interrupt_on_signal"), retail_hash("CANCEL"), {}}};
    CHECK_EQ(ai::signal_code(s, {}), 0);
    CHECK_EQ(ai::signal_code(s, {retail_hash("NOBODY")}), 0);
    CHECK_EQ(ai::signal_code(s, {retail_hash("bolt_2")}), ai::code::kRanged2);
    CHECK_EQ(ai::signal_code(s, {retail_hash("BOLT_2"), retail_hash("THROW_PROPS")}), ai::code::kRanged);
    CHECK_EQ(ai::signal_code(s, {retail_hash("THROW_PROPS"), retail_hash("CANCEL")}), ai::code::kInterrupt);
}

OPENUSM_TEST(BossChase, rhino_bowls_over_who_runs_in_his_way) {
    ai::BossSenses s;
    s.target_alive = s.target_running = true;
    s.target = {0, 0, 2.5f};
    s.velocity = {0, 0, 4};
    CHECK_TRUE(ai::bowls_over(s, 3.0f));
    CHECK_TRUE(!ai::bowls_over(s, 2.0f));
    s.velocity = {0, 0, -4};  // away from him
    CHECK_TRUE(!ai::bowls_over(s, 3.0f));
    s.velocity = {0, 0, 0.9f};
    CHECK_TRUE(!ai::bowls_over(s, 3.0f));
    s.velocity = {0, 0, 4};
    s.target_running = false;  // in the air, on a wall, or already hit
    CHECK_TRUE(!ai::bowls_over(s, 3.0f));
    const auto hit = ai::bowl_over(s, 20.0f, 20.0f);
    CHECK_TRUE(std::abs(hit.velocity[2] - 20.0f) < 1e-3f && std::abs(hit.velocity[1] - 6.6667f) < 1e-3f && hit.damage == 20.0f);
}

OPENUSM_TEST(PropThrow, a_free_throw_goes_up_by_its_angle) {
    PropThrow data;
    data.y_angle = 60.0f;
    data.velocity = 30.0f;
    auto v = free_throw_velocity(data, {0, 0, 1});
    CHECK_TRUE(std::abs(v.y - 25.98f) < 0.01f && std::abs(v.z - 4.02f) < 0.01f && std::abs(v.x) < 1e-3f);
    data.xz_angle = 30.0f;
    v = free_throw_velocity(data, {0, 0, 1});
    CHECK_TRUE(v.x > 0.0f && std::abs(std::hypot(v.x, v.z) - 4.02f) < 0.01f);
}

OPENUSM_TEST(PropThrow, props_land_at_their_target) {
    MissionWorld world;
    world.map_place = [](const std::string& name) -> std::optional<MissionWorld::MapPlace> {
        if (name == "DEVICE") return MissionWorld::MapPlace{{0, 0, 0}, {0, 0, 1}, true};
        if (name == "target") return MissionWorld::MapPlace{{20, 0, 0}, {0, 0, 1}, true};
        return std::nullopt;
    };
    combo::RetailRand rand{1};
    ThrownProps props;
    PropThrow data;
    data.prop = "NOTHING";
    CHECK_TRUE(!props.start(world, data, 0, true, {}, {0, 0, 1}, rand));
    data.prop = "DEVICE";
    data.at_entity = "target";
    data.physics = true;
    data.radius = 1.0f;
    CHECK_TRUE(props.start(world, data, 0, true, {0, 15, 0}, {0, 0, 1}, rand));
    const auto device = world.find_named("DEVICE");
    CHECK_TRUE(world.entity(device)->position.y == 15.0f);
    const auto floor = [](const ScriptVector3&) { return std::optional<float>(0.0f); };
    float time = 0;
    for (; time < 5 && props.flying(); time += 1.0f / 60.0f) props.step(world, 1.0f / 60.0f, floor);
    const auto at = world.entity(device)->position;
    CHECK_TRUE(time < 2.0f && std::hypot(at.x - 20.0f, at.z) < 2.0f && at.y == 0.0f);
    CHECK_TRUE(!world.raised().empty() && world.raised().back().first == retail_signal_hash("PROP_PHYSICS_STOP"));
    // Without physics: to its place in half a second.
    data = {};
    data.prop = "DEVICE";
    data.place[1] = std::array<float, 3>{5, 1, 5};
    CHECK_TRUE(props.start(world, data, 1, true, {0, 15, 0}, {0, 0, 1}, rand));
    for (int i = 0; i < 29; ++i) props.step(world, 1.0f / 60.0f, floor);
    CHECK_TRUE(props.flying() == 1);
    for (int i = 0; i < 3; ++i) props.step(world, 1.0f / 60.0f, floor);
    CHECK_TRUE(props.flying() == 0 && world.entity(device)->position.x == 5.0f && world.entity(device)->position.y == 1.0f);
    // physical_ifc_start_prop_physics: a launch of the script's.
    auto& thrown = *world.entity(device);
    thrown.prop_launch = ScriptVector3{0, 9.8f, -3};
    thrown.prop_physics = true;
    props.step(world, 1.0f / 60.0f, floor);
    CHECK_TRUE(props.flying() == 1 && thrown.prop_physics && !thrown.prop_launch);
    for (time = 0; time < 5 && props.flying(); time += 1.0f / 60.0f) props.step(world, 1.0f / 60.0f, floor);
    CHECK_TRUE(time > 1.9f && time < 2.3f && thrown.position.y == 0.0f && thrown.position.z < 0.0f && !thrown.prop_physics);
}

OPENUSM_TEST(BossChaseCorpus, electro_shoots_when_the_script_says_so) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the boss graphs");
    const auto profile = boss(root, "ELECTRO_SUIT_PACK", "ELECTRO_SUIT");
    CHECK_TRUE(profile != nullptr);
    if (!profile) return;
    Rig rig(profile);
    rig.in.path_flies = true;
    CHECK_TRUE(rig.brain.set_graph(retail_hash("electro_chase")));
    const auto quiet = rig.run(3);
    CHECK_TRUE(quiet.moves == 0 && quiet.facing == 0);
    for (const auto* name : {"BOLT_1", "BOLT_2", "BOLT_3", "bubble_burst"}) {
        const auto shot = rig.signal(name, 5);
        std::printf("CHASE_ELECTRO %s moves=%d shots=%d facing=%d\n", name, shot.moves, shot.shots, shot.facing);
        CHECK_TRUE(shot.moves > 0 && shot.facing > 0);
        CHECK_EQ(rig.brain.graph_state(), retail_hash("wait_for_fire_signal"));
    }
    // One that comes in the middle of an attack is lost.
    const auto once = rig.signal("BOLT_1", 9);
    const auto begun = rig.signal("BOLT_1", 0.1f), busy = rig.signal("BOLT_1", 8.9f);
    std::printf("CHASE_ELECTRO once=%d begun=%d busy=%d\n", once.moves, begun.moves, busy.moves);
    CHECK_EQ(begun.moves + busy.moves, once.moves);
}

OPENUSM_TEST(BossChaseCorpus, beetle_fights_beside_his_flight) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the boss graphs");
    const auto profile = boss(root, "S06_BEETLE", "beetle");
    CHECK_TRUE(profile != nullptr);
    if (!profile) return;
    Rig rig(profile);
    rig.in.path_flies = true;
    CHECK_TRUE(rig.brain.set_graph(retail_hash("beetle_chase")));
    (void)rig.run(1);
    CHECK_EQ(rig.brain.graph_state(), retail_hash("check_to_attack"));
    for (const auto* name : {"FLYING_LASER_ATTACK_1", "FLYING_LASER_ATTACK_3", "FLYING_LASER_ATTACK_5", "FLYING_GRENADE_ATTACK",
                             "STOPPED_LASER_ATTACK", "STOPPED_GRENADE_ATTACK", "STOPPED_MISSILE_ATTACK"}) {
        const auto shot = rig.signal(name, 8);
        std::printf("CHASE_BEETLE %s moves=%d shots=%d facing=%d\n", name, shot.moves, shot.shots, shot.facing);
        CHECK_TRUE(shot.shots > 0 && !shot.held);
        CHECK_TRUE((shot.facing > 0) == (std::string(name).rfind("STOPPED", 0) == 0));
        CHECK_EQ(rig.brain.graph_state(), retail_hash("check_to_attack"));
    }
    const auto path = path_of_pack(root, "PK_S05_SKY_CHASE", "S05_TO_TAM1");
    CHECK_TRUE(path && path->nodes.size() == 4);
    if (!path) return;
    rig.in.path_action = &path->nodes[1];
    const auto bombs = rig.signal("THROW_PROPS", 6);
    CHECK_TRUE(bombs.throws == 2 && bombs.thrown[0].data.name(0) == "BTL_BOMB01" && bombs.thrown[1].data.name(1) == "BTL_BOMB02");
}

// 0x72CF50: 0.35 a blow from 1, back at an eighth a second.
OPENUSM_TEST(BossChase, wolverine_is_thrown_by_the_third_blow_and_then_blocks) {
    ai::WolverineInode inode;
    const auto claw = retail_hash("Claw_1");
    inode.phase = 2;
    CHECK_TRUE(!inode.blocks(claw, 0) && inode.blocks(retail_hash("Grab1"), 12) && !inode.blocks(retail_hash("Grab3"), 12));
    CHECK_TRUE(!inode.thrown_by(claw, 0));
    CHECK_TRUE(!inode.thrown_by(claw, 0));
    CHECK_TRUE(!inode.thrown_by(retail_hash("Grab3"), 12));  // a grab costs nothing
    CHECK_TRUE(inode.thrown_by(claw, 0));
    CHECK_TRUE(inode.blocks(claw, 0));
    inode.since_attack_seen = 0.05f;  // he sees it coming: his graph dodges
    CHECK_TRUE(!inode.blocks(claw, 0));
    inode.since_attack_seen = 1000.0f;
    inode.recover(1.6f);
    CHECK_TRUE(!inode.blocks(claw, 0));
    CHECK_TRUE(!inode.thrown_by(retail_hash("Claw_3"), 0) && inode.footing == 0.5f);
}

// 0x6E1E25: west of x = -1050 there is no square to charge across.
OPENUSM_TEST(BossGraph, rhino_does_not_charge_out_of_the_square) {
    ai::RhinoInode rhino;
    ai::BossSenses s;
    s.target_alive = false;
    s.self = {-1045, 0, -640};
    s.forward = {-1, 0, 0};
    CHECK_TRUE(rhino.charge_check(s) == std::optional<int>(ai::code::kLand));
    s.forward = {1, 0, 0};
    CHECK_FALSE(rhino.charge_check(s).has_value());
    s.self[0] = -1030;
    s.forward = {-1, 0, 0};
    CHECK_FALSE(rhino.charge_check(s).has_value());
}

// 0x728020: the time of a blow is stamped when it starts, not while it lasts,
// and not while he dodges.
OPENUSM_TEST(BossChase, wolverine_sees_each_blow_once) {
    ai::WolverineInode inode;
    ai::BossSenses s;
    s.dt = 0.05f;
    s.target_attacks = true;
    s.target_blow = 0;
    s.self = {1, 0, 1};  // to the right of a hero who looks along +z
    inode.tick(s);
    CHECK_TRUE(inode.since_attack_seen == 0.0f && inode.avoid_seen == retail_hash("Dodge_Roll_Left"));
    for (int i = 0; i < 4; ++i) inode.tick(s);
    CHECK_TRUE(inode.since_attack_seen > 0.15f);  // the same blow going on
    s.target_blow = 1;
    inode.avoids = 1;  // one in three is a roll (0x719D35)
    inode.tick(s);
    CHECK_TRUE(inode.since_attack_seen == 0.0f && inode.avoid_seen == retail_hash("Block"));
    inode.since_attack_seen = 1000.0f;
    inode.enter_mode(4);
    s.target_blow = 2;
    inode.tick(s);
    CHECK_TRUE(inode.since_attack_seen >= 1000.0f);
    inode.swap_mode();
    inode.tick(s);
    CHECK_TRUE(inode.since_attack_seen >= 1000.0f);  // the blow he dodged is over for him
}

// 0x727DE0, 0x719BE0, 0x6F88F0.
OPENUSM_TEST(BossChase, wolverine_has_his_guard_up_until_a_blow_opens_him) {
    ai::WolverineInode inode;
    ai::BossSenses s;
    s.dt = 0.1f;
    s.target_alive = true;
    s.target = {0, 0, 2};
    const auto claw = retail_hash("Claw_1"), kick = retail_hash("Kick_1");
    inode.tick(s);
    CHECK_TRUE(inode.guard && inode.blocks(claw, 0) == retail_hash("Block"));
    inode.enter_mode(3);  // an attack of his
    inode.tick(s);
    CHECK_TRUE(!inode.guard && !inode.blocks(claw, 0));
    inode.opens(claw, 0);
    inode.enter_mode(0);
    inode.tick(s);
    CHECK_TRUE(!inode.guard);
    inode.opens(claw, 0);  // the same blow again within half a second
    CHECK_TRUE(inode.opened == 0.0f);
    inode.opens(kick, 0);
    inode.opens(claw, 0);
    CHECK_TRUE(inode.opened == 2.0f && inode.opening == 1.0f);
    inode.tick(s);
    inode.opens(kick, 0);  // the fourth does not renew it
    CHECK_TRUE(inode.opened == 3.0f && inode.opening < 1.0f);
    for (int i = 0; i < 10; ++i) inode.tick(s);
    CHECK_TRUE(inode.guard && inode.opened == 0.0f);
    // Raging he guards only what comes from afar; healing, everything.
    inode.phase = 2;
    inode.enter_mode(3);
    inode.tick(s);
    CHECK_TRUE(!inode.guard);
    s.target = {0, 0, 6.5f};
    inode.tick(s);
    CHECK_TRUE(inode.guard);
    s.target = {0, 0, 2};
    inode.healing = true;
    inode.tick(s);
    CHECK_TRUE(inode.guard && inode.mode == 5 && inode.blocks(claw, 1) == retail_hash("Tentacle_Slash"));
    inode.healing = false;
    inode.tick(s);
    CHECK_TRUE(inode.mode == 3);
}

// 0x728A24.
OPENUSM_TEST(BossChase, venom_falls_towards_the_wire_beside_him) {
    ai::VenomInode inode;
    const ai::BossSenses::Vec3 self{0, 0, 0}, north{0, 0, 1};
    CHECK_TRUE(inode.falls_along(self, north) == north);  // no wire
    inode.spark = ai::BossSenses::Vec3{3, 0, 0.5f};
    CHECK_TRUE(inode.falls_along(self, north) == *inode.spark);
    inode.spark = ai::BossSenses::Vec3{3, 0, 1};
    CHECK_TRUE(inode.falls_along(self, north) == north);
}

// 0x72A120.
OPENUSM_TEST(BossChase, carnage_dodges_after_a_fall_and_shrugs_off_the_blow_he_answers) {
    ai::CarnageInode inode;
    openusm::world::combo::RetailRand rand{};
    ai::BossSenses s;
    s.dt = 0.1f;
    s.target_alive = s.target_attacks = true;
    s.target = {0, 0, 2};
    const auto claw = retail_hash("Claw_1"), last = retail_hash("Claw_3");
    for (int i = 0; i < 6; ++i) inode.tick(s, rand);
    CHECK_TRUE(!inode.dodges(claw, 0, rand));  // his graph gave him no odds
    CHECK_TRUE(!inode.floored_by(claw, 0) && !inode.floored_by(claw, 0) && inode.floored_by(claw, 0));
    s.reacting = true;
    for (int i = 0; i < 12; ++i) inode.tick(s, rand);
    CHECK_TRUE(inode.footing <= 0.0f && inode.since_whole == 0.0f);
    s.reacting = false;
    inode.tick(s, rand);
    CHECK_TRUE(inode.footing == 1.0f && inode.dodges(claw, 0, rand));
    CHECK_TRUE(!inode.dodges(retail_hash("Fd_Feed"), 12, rand));
    for (int i = 0; i < 16; ++i) inode.tick(s, rand);
    CHECK_TRUE(!inode.dodges(claw, 0, rand));
    CHECK_TRUE(!inode.floored_by(last, 0) && inode.floored_by(last, 0));  // 0.9 each
    inode.trigger[0] = 0.1f;
    s.health_ratio = 0.85f;
    inode.tick(s, rand);
    CHECK_TRUE(inode.shrugs_off(claw) && !inode.shrugs_off(last));
}

// 0x7082B0, 0x72B3E0, 0x7085D0.
OPENUSM_TEST(BossChase, electro_lies_stunned_and_only_then_can_be_hurt) {
    ai::ElectroInode inode;
    inode.stun_time = 6.0f;
    inode.stun_extra = 2.0f;
    inode.stun_loss = 40.0f;
    const auto fall = retail_hash("fall"), down = retail_hash("Reaction_Recover"), punch = retail_hash("Punch1");
    CHECK_TRUE(inode.shielded());
    CHECK_TRUE(!inode.reaction(true, fall, 0.0f, 200.0f, 0.1f) && !inode.shielded());
    CHECK_TRUE(!inode.reaction(true, down, 3.0f, 200.0f, 0.1f));
    CHECK_TRUE(!inode.reaction(true, fall, 0.0f, 190.0f, 0.1f) && inode.stun_limit > 2.0f && inode.stun_limit < 2.2f);
    CHECK_TRUE(!inode.reaction(true, down, 1.0f, 190.0f, 0.1f) && !inode.dodges(punch));
    CHECK_TRUE(inode.reaction(true, down, 2.5f, 190.0f, 0.1f));
    CHECK_TRUE(inode.reaction(true, down, 1.0f, 159.0f, 0.1f) && inode.dodges(punch));  // 41 lost
    CHECK_TRUE(!inode.reaction(false, 0, 0.0f, 159.0f, 0.1f) && inode.shielded() && !inode.dodges(punch));
    CHECK_TRUE(!inode.falls(punch, 0) && inode.falls(punch, 0) && !inode.falls(retail_hash("Grab1"), 0));
}

OPENUSM_TEST(BossChase, the_beetle_slips_out_of_grabs_and_loses_his_footing) {
    ai::BeetleInode beetle;
    const auto grab = retail_hash("Grab2"), by_venom = retail_hash("grab2_by_venom"), claw = retail_hash("Claw_1");
    CHECK_TRUE(ai::BeetleInode::dodges(grab, by_venom, 16.0f) && !ai::BeetleInode::dodges(grab, by_venom, 15.0f));
    CHECK_TRUE(ai::BeetleInode::dodges(retail_hash("Grab1"), 0, 1.0f) && !ai::BeetleInode::dodges(claw, 0, 1.0f));
    CHECK_TRUE(!beetle.falls(claw) && !beetle.falls(claw) && beetle.falls(claw));
    CHECK_TRUE(beetle.footing == 0.5f && beetle.falls(retail_hash("Claw_3")));
}

OPENUSM_TEST(BossChase, the_beetle_counts_his_sweeps) {
    ai::BeetleInode beetle;
    beetle.sweep_max = 4;
    ai::BossSenses s;
    s.target_alive = true;
    s.target = {0, 0, 20};
    s.state_time = 1.0f;
    CHECK_TRUE(beetle.sweep_check(s) == ai::code::kRanged1);
    CHECK_TRUE(beetle.sweep_check(s) == ai::code::kRanged2);
    CHECK_TRUE(beetle.sweep_check(s) == ai::code::kRanged3);
    s.target_reacting = true;
    s.state_time = 0.1f;
    CHECK_TRUE(!beetle.sweep_check(s));  // waits for him, 0.3 s at most
    s.state_time = 0.4f;
    CHECK_TRUE(beetle.sweep_check(s) == ai::code::kRanged3);
    CHECK_TRUE(beetle.sweep_check(s) == ai::code::kSuccess);
    beetle.sweeps = 2;
    s.target = {0, 0, 7.9f};
    CHECK_TRUE(beetle.sweep_check(s) == ai::code::kFailure);
    s.target_alive = false;
    CHECK_TRUE(beetle.sweep_check(s) == ai::code::kFailure);
}

OPENUSM_TEST(BossChaseCorpus, the_beetle_has_his_sweep_layer) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the boss graphs");
    const auto profile = boss(root, "PK_V10_BEETLE", "beetle");
    CHECK_TRUE(profile != nullptr);
    if (!profile) return;
    const auto* layer = profile->graph(retail_hash("beetle_smart_sweep_attack"));
    CHECK_TRUE(layer != nullptr);
    if (!layer) return;
    for (const auto& state : layer->states)
        std::printf("SWEEP_STATE type=%X name=%08X combo=%08X\n", state.type, state.name, state.hash("combo_to_use"));
    for (const auto* name : {"Program_Laser_Sweep", "laser_sweep"})
        CHECK_TRUE(std::any_of(profile->chains.begin(), profile->chains.end(),
                               [&](const auto& chain) { return chain.name_hash == retail_hash(name); }));
}

OPENUSM_TEST(BossChaseCorpus, rhino_throws_the_cars_of_the_barrier) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the boss graphs");
    const auto profile = boss(root, "S03_RHINO_PACK", "RHINO");
    const auto path = path_of_pack(root, "PK_S03_RHINO_RAMPAGE_ENC", "S03_RHINO_TO_THUGS");
    CHECK_TRUE(profile != nullptr && path && path->nodes.size() == 14);
    if (!profile || !path) return;
    Rig rig(profile);
    CHECK_TRUE(rig.brain.set_graph(retail_hash("rhino_chase")));
    const auto quiet = rig.run(2);
    CHECK_TRUE(quiet.moves == 0 && !quiet.held);
    CHECK_TRUE(!rig.brain.runs_node(path->nodes[2], 1));
    const auto& node = path->nodes[6];
    CHECK_TRUE(rig.brain.runs_node(node, 2));
    rig.in.path_action = &node;
    const auto cars = rig.run(8);
    CHECK_TRUE(cars.held && cars.throws == 2);
    if (cars.throws == 2) {
        CHECK_EQ(cars.thrown[0].data.name(cars.thrown[0].thrown), std::string("New_cop_car_00"));
        CHECK_EQ(cars.thrown[1].data.name(cars.thrown[1].thrown), std::string("New_cop_car_01"));
        CHECK_TRUE(!cars.thrown[0].snap && cars.thrown[1].data.xz_angle == 30.0f);
    }
    CHECK_TRUE(!rig.brain.runs_node(node, 2));  // over: he runs on
}

OPENUSM_TEST(BossChaseCorpus, the_goblin_stops_for_a_fireball) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the boss graphs");
    const auto profile = boss(root, "PK_S07_GG_VS_SPIDEY", "GREEN_GOBLIN");
    CHECK_TRUE(profile != nullptr);
    if (!profile) return;
    Rig rig(profile);
    CHECK_TRUE(rig.brain.set_graph(retail_hash("gg_phase_1")));
    CHECK_TRUE(rig.run(3.9f).moves == 0);
    const auto thrown = rig.run(3);
    CHECK_TRUE(thrown.moves > 0 && thrown.shots > 0 && thrown.held);
    rig.in.target = {0, 0, 5};  // nearer than the point 10 m ahead of him
    (void)rig.run(3);
    CHECK_TRUE(rig.run(6).moves == 0);
}

OPENUSM_TEST(BossChaseCorpus, venom_leaps_from_node_to_node) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the boss graphs");
    for (const auto* name : {"S11_VENOM_CHASE_1", "S11_VENOM_CHASE_2", "S11_VENOM_CHASE_5"}) {
        const auto graph = path_of_pack(root, "PK_S11_DEFEND_SABLE", name);
        CHECK_TRUE(graph.has_value());
        if (!graph) return;
        MissionWorld city;
        const auto venom = city.create_entity({}, "characters\\venom\\venom", std::string("VENOM"));
        auto* e = city.entity(venom);
        e->path_graph = name;
        e->path_start = 0;
        e->position = {graph->nodes[0].position[0], graph->nodes[0].position[1], graph->nodes[0].position[2]};
        e->base_machines = {"venom_chase"};
        const auto pack = fs::read_file(std::string(root) + "/PK_S11_DEFEND_SABLE.PCPACK");
        const auto directory = format::parse_pcpack_directory(pack->data(), pack->size());
        ScriptActors actors;
        const auto path = [&](const std::string& wanted) -> std::optional<std::vector<std::uint8_t>> {
            for (const auto& row : directory->generic_entries)
                if (row.key_type == format::kPathGraphResource && row.name_hash == retail_hash(wanted))
                    if (const auto view = format::pcpack_payload_view(pack->data(), pack->size(), row))
                        return std::vector<std::uint8_t>(view->data, view->data + view->size);
            return std::nullopt;
        };
        int leaps = 0;
        bool before = false;
        float time = 0, fastest = 0;
        for (; time < 120; time += 1.0f / 60.0f) {
            const auto from = e->position;
            actors.step(city, 1.0f / 60.0f, path);
            const auto* follower = actors.path_of(venom);
            if (!follower || follower->done()) break;
            if (follower->waiting()) e->ai_int[retail_hash("player_here")] = 1;
            const float x = e->position.x - from.x, y = e->position.y - from.y, z = e->position.z - from.z;
            fastest = std::max(fastest, std::sqrt(x * x + y * y + z * z) * 60.0f);
            leaps += follower->leaping() && !before;
            before = follower->leaping();
        }
        std::printf("CHASE_VENOM %s nodes=%zu leaps=%d time=%.1f fastest=%.1f\n", name, graph->nodes.size(), leaps,
                    static_cast<double>(time), static_cast<double>(fastest));
        CHECK_TRUE(leaps >= 3 && time < 119.0f);
    }
}

// V09, 0x70E5F0 and 0x6F0030: every box reaches every other through its street.
OPENUSM_TEST(BossChase, sable_finds_her_way_round_the_plaza) {
    for (int from = 0; from < 17; ++from)
        for (int to = 0; to < 17; ++to) {
            int at = from, steps = 0;
            for (; at != to && steps < 5; ++steps) {
                const int next = ai::plaza_next(at, to);
                CHECK_TRUE(ai::plaza_linked(at, next));
                at = next;
            }
            CHECK_TRUE(at == to && steps <= 4);
        }
    CHECK_EQ(ai::plaza_boxes()[1].places(), 8);
    CHECK_EQ(ai::plaza_boxes()[0].places(), 1);
    ai::SablePlaza plaza;
    openusm::world::combo::RetailRand draw{};
    ai::BossSenses in;
    in.dt = 1.0f / 30.0f;
    in.self = {-495.0f, 0.0f, 1035.0f};
    in.target = {-492.0f, 0.0f, 1035.0f};
    in.target_alive = in.target_visible = true;
    plaza.tick(in);
    CHECK_TRUE(plaza.here && plaza.own_box == 0 && plaza.hero_box == 0);
    plaza.idle_enter(draw);
    const auto near = plaza.idle_check(in, 0, draw);
    CHECK_TRUE(near && *near >= ai::code::kMelee1 && *near <= ai::code::kMelee7);
    CHECK_EQ(plaza.idle_check(in, 6, draw).value_or(0), ai::code::kMelee7);
    // Too near to leave him: 3.5 m. Farther, she takes a place 27 m away or more.
    plaza.leave_enter();
    CHECK_EQ(plaza.leave_check(in, 20.0f, 40.0f, draw).value_or(0), ai::code::kMelee);
    in.target = {-485.0f, 0.0f, 1035.0f};
    const auto off = plaza.leave_check(in, 20.0f, 40.0f, draw);
    CHECK_TRUE(off == ai::code::kFleeNear1 || off == ai::code::kFleeNear2);
    CHECK_TRUE(std::hypot(plaza.destination[0] - in.target[0], plaza.destination[2] - in.target[2]) > 22.0f);
    // Outside her boxes she jumps back in.
    in.self = {-495.0f, 0.0f, 1125.0f};
    plaza.tick(in);
    CHECK_EQ(plaza.idle_check(in, 0, draw).value_or(0), ai::code::kJump);
    // The hero picks something up: she stops shooting, kicks off and leaves.
    // She looks again two seconds after she saw it.
    in.self = {-495.0f, 0.0f, 1035.0f};
    in.target = {-485.5f, 0.0f, 1035.0f};
    plaza.idle_enter(draw);
    CHECK_EQ(plaza.idle_check(in, 0, draw).value_or(0), ai::code::kRanged1);
    plaza.tick(in, 1);
    plaza.tick(in, 1);
    CHECK_TRUE(plaza.alarmed);
    CHECK_EQ(plaza.idle_check(in, 0, draw).value_or(0), ai::code::kFleeNear);
    plaza.leave_enter();
    CHECK_EQ(plaza.leave_check(in, 20.0f, 40.0f, draw).value_or(0), ai::code::kMelee);
    CHECK_TRUE(plaza.leave_check(in, 20.0f, 40.0f, draw).value_or(0) != ai::code::kMelee);
    int frames = 0;
    for (; frames < 90 && !plaza.alarmed; ++frames) plaza.tick(in, 2);
    CHECK_TRUE(frames >= 60 && frames <= 62);
}

OPENUSM_TEST(Rhino, exposure_handles_exact_timer_ticks_and_keeps_the_back_reachable) {
    using namespace openusm::world::ai;
    RhinoInode rhino;
    BossSenses in;
    in.dt=0.125f;
    in.target_alive=true;
    in.target={4,0,0};
    rhino.window_delay=in.dt;
    CHECK_TRUE(rhino.tick(in));
    CHECK_TRUE(rhino.window);
    const auto open=rhino.idle_order(in);
    CHECK_TRUE(open.stop);
    CHECK_FALSE(open.face_target);
    rhino.window_left=in.dt;
    CHECK_TRUE(rhino.tick(in));
    CHECK_FALSE(rhino.window);
    const auto closed=rhino.idle_order(in);
    CHECK_TRUE(closed.face_target);
    CHECK_TRUE(closed.go.has_value());
}

#include "world/script_actors.h"

#include "core/retail_string_hash.h"

#include "world/boss_jump.h"

#include <algorithm>
#include <cmath>
#include <string_view>
#include <utility>

namespace openusm::world {

namespace {

ai::StreetVec at_eye(const ScriptVector3& p) { return {p.x, p.y + 1.0f, p.z}; }
// The root, where the retail sight lines go. A host that has stood him on his
// feet says how far over them it is; until then he is where the script put him,
// by the root already (0.9 m over the ground and more): one metre over that, an
// awning hid a thug from the cop beside him and he never ran. The hero's script
// position is his root.
ai::StreetVec at_eye(const WorldEntity& e) {
    return {e.position.x, e.position.y + e.root_height, e.position.z};
}

void face(WorldEntity& e, const ScriptVector3& at) {
    const float x = at.x - e.position.x, z = at.z - e.position.z, length = std::sqrt(x * x + z * z);
    if (length > 1e-4f) e.facing = {x / length, 0.0f, z / length};
}

float inode(const WorldEntity& e, const char* key, float otherwise) {
    const auto found = e.inode_float.find(key);
    return found == e.inode_float.end() ? otherwise : found->second;
}

// INFERENCE: the gangs, the cops and the agents, who share the
// universal_soldier states; bosses and civilians have none of this.
bool soldier(ai_team::Team team) {
    using ai_team::Team;
    return (team >= Team::GangSkulls && team <= Team::Trask) || team == Team::Shield || team == Team::Police;
}

// The machines that follow a path_graph, with the speed and the radius their
// characters' own data give (resource type 56, VERIFIED): johnny_storm 35 / 5,
// electro 16 / 2, beetle_s05 16 / 6. venom_s11 has 12 / 1.5 for his feet
// (INFERENCE: the second pair; the first, 16 / 2, is his flight layer's).
// Rhino has none, so the default of the code; his nodes name a speed. The
// goblin's are in his state 0x86 (0x938D18, 0x938D20).
struct ChaseMachine {
    const char* name;
    float speed, radius;
    bool air;
};
constexpr ChaseMachine kChases[]{{"electro_chase", 16.0f, 2.0f, true}, {"beetle_chase", 16.0f, 6.0f, true},
                                 {"rhino_chase", 4.0f, 1.5f, false}, {"venom_chase", 12.0f, 1.5f, false},
                                 {"gg_phase_1", 10.0f, 4.0f, false},
                                 // Carnage from fight to fight (safe_dist 2; the speed as Venom's, INFERENCE).
                                 {"carnage_patrol", 12.0f, 2.0f, false}};
std::optional<ChaseMachine> chase_machine(const WorldEntity& e) {
    if (e.base_machines.empty()) return std::nullopt;
    const auto& machine = e.base_machines.back();
    if (machine == "electro_fly") {
        const bool electro = e.type_name.find("electro") != std::string::npos;
        return ChaseMachine{"electro_fly", electro ? 16.0f : kFlightGotoSpeed, electro ? 2.0f : kFlightGotoRadius, true};
    }
    for (const auto& chase : kChases)
        if (machine == chase.name) return chase;
    return std::nullopt;
}

// How the Fly category of those two moves them (PCPACK_DIRECTORY: beetle_s05
// and beetle; Electro's of V07 keeps the numbers of the class). Johnny Storm
// uses 0x1FE in Fly_Forward and all six bank states (PK_LM_STORM_RACES).
std::optional<flight::Params> weight_of(const WorldEntity& e, const ChaseMachine& chase) {
    if (!chase.air) return std::nullopt;
    const std::string_view name = chase.name;
    // INFERENCE: use the forward state's parameters on the graph.
    // Fly_Idle has separate overrides, read by flight::state_params.
    if (name == "electro_fly" && e.name_hash == script_string_hash(std::string("JOHNNY_STORM")))
        return flight::class_params(0x1FE);
    if (name == "beetle_chase") return flight::Params{30.0f, 20.0f, 50.0f, 0.1f, 0.1f, 0.0f, false};
    if (name == "electro_chase" || e.type_name.find("electro") != std::string::npos) return flight::class_params(0x1FA);
    return std::nullopt;
}

// 0x71F330: wait_for_player, wait_for_tam and the like (state 0x35) hold him
// until his AI parameters equal the node's.
PathFollower::Verdict node_verdict(const WorldEntity& e, const format::PathGraph::Node& node) {
    using Verdict = PathFollower::Verdict;
    static const std::uint32_t kPlayer = script_string_hash(std::string("wait_for_player")),
                               kTam = script_string_hash(std::string("wait_for_tam")),
                               kEmpty = script_string_hash(std::string("EMPTY"));
    if (node.state == kEmpty) return Verdict::Leave;
    if (node.state != kPlayer && node.state != kTam) return Verdict::Go;
    for (const auto& param : node.params) {
        if (param.type != 1) continue;
        const auto own = e.ai_int.find(param.name);
        if ((own == e.ai_int.end() ? 0 : own->second) != static_cast<std::int32_t>(param.bits)) return Verdict::Stay;
    }
    return Verdict::Go;
}

// The goblin's leap along his path (state 0x85; asked by 0x6EA700 when the
// node is more than 30 m away). Its length goes from 120 m with the hero
// within 60 m to 30 m with him 200 m away (0x70CBE0), its height from 15 m
// for 120 m to 6 m for 30 m, and 5 m more when the hero is over 50 m away
// (0x70CCA0); gravity 14 with the hero at 10 m, 4 at 50 m (0x70CA20).
std::optional<PathFollower::Leap> goblin_leap(const ScriptVector3& from, const std::array<float, 3>& node,
                                              const ScriptVector3& hero) {
    const float x = node[0] - from.x, z = node[2] - from.z, flat = std::sqrt(x * x + z * z);
    if (flat <= 30.0f) return std::nullopt;
    const float hx = hero.x - from.x, hy = hero.y - from.y, hz = hero.z - from.z;
    const float away = std::sqrt(hx * hx + hy * hy + hz * hz);
    const float length = std::min(ai::jump_ramp(60.0f, 120.0f, 200.0f, 30.0f, away), flat);
    const float height = ai::jump_ramp(120.0f, 15.0f, 30.0f, 6.0f, length) + (away > 50.0f ? 5.0f : 0.0f);
    const float share = length / flat;
    // INFERENCE: he lands at the height of the way to the node, where retail
    // meets the ground.
    const ai::JumpPoint self{from.x, from.y, from.z}, to{from.x + x * share, from.y + (node[1] - from.y) * share, from.z + z * share};
    const auto arc = ai::arc_by_apex(self, to, std::max(from.y, to[1] + height), ai::jump_ramp(10.0f, 14.0f, 50.0f, 4.0f, away));
    return PathFollower::Leap{{arc.velocity[0], arc.velocity[1], arc.velocity[2]}, ai::kJumpGravity * arc.gravity, arc.time};
}

// S11, Venom ahead of the helicopter: the action of the node he leaves is the
// state that takes him to the next one.
// jump (0x1BB, activate 0x728BD0; Venom's gravity_mod is 5): with
// jump_prefer_height (0x71C480) the apex is 0.15 of the climb, 8 m at least,
// over the higher end; without it (0x71C5C0) over his own or the landing's
// height by 4 m for a leg of 10 m, 30 m for one of 300 m (0x71C770).
// WEB_ZIP (0x1C7, layer venom_webzip): straight at web_zip_speed, 30 m/s.
// INFERENCE: the wind-up of both is not waited for.
std::optional<PathFollower::Leap> venom_leg(const PathFollower& path, const ScriptVector3& from, const std::array<float, 3>& node) {
    static const std::uint32_t kJump = retail_hash("jump"), kZip = retail_hash("WEB_ZIP"), kHigh = retail_hash("jump_prefer_height");
    const auto* left = path.fresh_leg() ? path.left_node() : nullptr;
    if (!left || !left->action || (left->state != kJump && left->state != kZip)) return std::nullopt;
    const float x = node[0] - from.x, y = node[1] - from.y, z = node[2] - from.z, gap = std::sqrt(x * x + y * y + z * z);
    if (gap < 0.5f) return std::nullopt;
    if (left->state == kZip) {
        constexpr float kSpeed = 30.0f;
        return PathFollower::Leap{{x / gap * kSpeed, y / gap * kSpeed, z / gap * kSpeed}, 0.0f, gap / kSpeed};
    }
    const auto* high = left->find(kHigh);
    const float apex = std::max(from.y, node[1]) + (high && high->bits != 0 ? std::max(8.0f, 0.15f * std::abs(y))
                                                                              : ai::jump_ramp(10.0f, 4.0f, 300.0f, 30.0f, gap));
    const auto arc = ai::arc_by_apex({from.x, from.y, from.z}, node, apex, 5.0f);
    return PathFollower::Leap{{arc.velocity[0], arc.velocity[1], arc.velocity[2]}, ai::kJumpGravity * arc.gravity, arc.time};
}

}  // namespace

const PathFollower* ScriptActors::path_of(EntityHandle entity) const {
    const auto found = paths_.find(entity);
    return found == paths_.end() || !found->second.runs ? nullptr : found->second.follower.get();
}

const ScriptActors::Way* ScriptActors::way_of(EntityHandle entity) const {
    const auto found = ways_.find(entity);
    return found == ways_.end() ? nullptr : &found->second;
}

ScriptActors::Mood ScriptActors::mood_of(EntityHandle entity) const {
    const auto found = minds_.find(entity);
    return found == minds_.end() ? Mood::Calm : found->second.mood;
}

EntityHandle ScriptActors::target_of(EntityHandle entity) const {
    const auto found = minds_.find(entity);
    return found == minds_.end() ? 0 : found->second.target;
}

std::string ScriptActors::category_of(EntityHandle entity) const {
    const auto found = minds_.find(entity);
    if (found == minds_.end()) return {};
    const auto& mind = found->second;
    const bool cowers = mind.mood == Mood::Cowers ||
                        (mind.mood == Mood::Flees && mind.flight.state == ai::FleeInode::State::Cower);
    if (cowers) return "cower";
    return mind.calling > 0.0f && mind.category.empty() ? mind.call : mind.category;
}

bool ScriptActors::wants_interaction(EntityHandle entity) const {
    if (arrests_.ready(entity)) return true;
    const auto found = minds_.find(entity);
    return found != minds_.end() && found->second.interaction;
}

void ScriptActors::think(MissionWorld& world, float seconds, const PathResource& path) {
    const auto hit_points = script_string_hash(std::string("HIT_POINTS"));
    struct Live {
        EntityHandle handle;
        ai_team::Team team;
        const WorldEntity* entity;
        float hit_points;
    };
    std::vector<Live> live;
    for (const auto& [handle, e] : world.entities()) {
        const bool hero = e.kind == WorldEntity::Kind::Hero;
        if (!hero && (e.kind != WorldEntity::Kind::Created || e.team < 0 || e.position.x == -999.0f)) continue;
        const auto hp = e.ifc.find(hit_points);
        live.push_back({handle, hero ? hero_team_ : static_cast<ai_team::Team>(e.team), &e, hp == e.ifc.end() ? 0.0f : hp->second});
    }
    const auto friends = [&](const Live& me, ai::FearEvent event, float amount) {
        // 0x6A53F0 goes through every fear inode there is, near or far.
        for (const auto& other : live)
            if (other.handle != me.handle && other.hit_points > 0.0f && soldier(other.team) && ai_team::friendly(me.team, other.team))
                if (const auto mind = minds_.find(other.handle); mind != minds_.end()) mind->second.fear.feel(event, amount, rand_);
    };
    const ai::ClearLine clear = [this](const ai::StreetVec& from, const ai::StreetVec& to) { return !ray_ || !ray_(from, to); };
    std::vector<Arrests::Cop> cops;
    std::vector<EntityHandle> thugs;
    for (const auto& one : live) {
        if (one.entity->kind == WorldEntity::Kind::Hero) continue;
        if (one.team != ai_team::Team::Police) {
            if (soldier(one.team)) thugs.push_back(one.handle);
        } else if (one.hit_points > 0.0f) {
            const auto mind = minds_.find(one.handle);  // of the last step
            cops.push_back({one.handle, mind != minds_.end() && !mind->second.target && mind->second.mood == Mood::Calm &&
                                            mind->second.hit_points > 0.0f && one.entity->base_machines.empty()});
        }
    }
    for (const auto& order : arrests_.step(world, seconds, cops, thugs, clear)) ways_[order.cop] = {order.to, order.speed};
    for (const auto& me : live) {
        if (me.entity->kind == WorldEntity::Kind::Hero || !soldier(me.team)) continue;
        auto& mind = minds_[me.handle];
        auto& fear = mind.fear;
        // 0x4FDF70: a blow frightens by the part of his strength it took.
        if (mind.hit_points > 0.0f && me.hit_points < mind.hit_points) {
            const float lost = std::min(1.0f, (mind.hit_points - me.hit_points) / mind.hit_points);
            mind.provoked = true;
            if (me.hit_points > 0.0f) {
                fear.feel(ai::FearEvent::SelfDamage, lost, rand_);
                friends(me, ai::FearEvent::FriendDamage, lost);
            } else {
                friends(me, ai::FearEvent::FriendSubdued, 1.0f);
            }
        }
        mind.hit_points = me.hit_points;
        if (me.hit_points <= 0.0f) {
            mind.mood = Mood::Calm;
            mind.target = 0;
            continue;
        }
        const auto& e = *me.entity;
        // 0x693560: alive and on a hostile team (0x6BDB10).
        const auto valid = [&](const Live& other) {
            return other.handle != me.handle && other.hit_points > 0.0f && !other.entity->suspended &&
                   ai_team::hostile(me.team, other.team);
        };
        mind.select -= seconds;
        const auto held = std::find_if(live.begin(), live.end(), [&](const Live& other) { return other.handle == mind.target; });
        const bool lost_him = held == live.end() || !valid(*held);
        if (lost_him || mind.select <= 0.0f) {
            std::vector<ai::SightTarget> seen;
            for (const auto& other : live)
                if (valid(other)) seen.push_back({other.handle, at_eye(*other.entity)});
            // target_selection_time 4 in every gang AI of the corpus. INFERENCE:
            // rank 4 (near, unseen) counts, as it does for enemy_ai's sight.
            ai::Sight sight;
            sight.selection_time = 4.0f;
            const auto pick = ai::pick_target(sight, at_eye(e), {e.facing.x, e.facing.y, e.facing.z}, seen, clear, 4);
            if (pick) mind.target = pick->id;
            else if (lost_him) mind.target = 0;
            // Nobody in sight: he looks again at once (his idle does, each frame).
            mind.select = pick ? ai::next_selection(sight, rand_) : 0.0f;
        }
        fear.fleeing_enabled = inode(e, "std_fear_inode/fleeing_enabled", 1.0f) != 0.0f;
        if (!mind.chaser) {
            fear.cowering_enabled = inode(e, "std_fear_inode/cowering_enabled", 1.0f) != 0.0f;
            fear.threat = mind.target != 0;  // 0x44870A, the fight's own states
        }
        fear.step(seconds, mind.mood == Mood::Flees, mind.mood == Mood::Cowers, rand_);
        if (mind.mood == Mood::Calm) {
            if (fear.starts_to_flee()) {
                mind.mood = Mood::Flees;
                mind.flight = {};
                if (clip_length_) world.say_gab(me.handle, "THUG_RUNA", 0, 0);  // 0x6B089A
                friends(me, ai::FearEvent::FriendFlee, 1.0f);  // 0x6B1A20
            } else if (fear.starts_to_cower()) {
                mind.mood = Mood::Cowers;
                mind.cowered = 0.0f;
                friends(me, ai::FearEvent::FriendCower, 1.0f);  // 0x6B0940
            }
            fear.obeyed();
        } else if (mind.mood == Mood::Cowers) {
            mind.cowered += seconds;
            if (mind.cowered >= 5.0f) mind.mood = Mood::Calm;  // timeout_with_success
        }
        // 0x6B42B0, reaction_inode: every 10 s, give or take 5, half the times he
        // looks for the nearest friend within 30 m who cowers or runs (one of
        // the two kinds first, at random) and calls him back: state 0x1AA,
        // THUG_CHLO (0x6FF35D) and the clip of the category. Only a commander's
        // call gives the friend heart (0x6FF2BE), and no graph of the corpus
        // makes one. INFERENCE: whatever he does when he is calm gives way.
        const auto draw = [&] { return static_cast<float>(rand_.next()) * 3.05185e-05f; };
        const auto next_look = [&] { return 10.0f + 5.0f * (2.0f * draw() - 1.0f); };
        if (mind.calling > 0.0f && (mind.calling -= seconds) > 0.0f && mind.mood == Mood::Calm) continue;
        mind.calling = 0.0f;
        if (mind.look < 0.0f) mind.look = next_look();
        mind.look = std::max(0.0f, mind.look - seconds);
        if (clip_length_ && mind.look <= 0.0f && mind.mood == Mood::Calm && e.base_machines.empty() && me.team != ai_team::Team::Police) {
            mind.look = next_look();
            if (draw() < 0.5f) {
                const auto nearest = [&](Mood mood) {
                    float best = 30.0f * 30.0f;
                    bool found = false;
                    for (const auto& other : live) {
                        const auto his = minds_.find(other.handle);
                        if (other.handle == me.handle || his == minds_.end() || his->second.mood != mood || !ai_team::friendly(me.team, other.team)) continue;
                        const auto &a = other.entity->position, &b = e.position;
                        const float gap = (a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z);
                        if (gap <= best) best = gap, found = true;
                    }
                    return found;
                };
                const bool cowering = draw() < 0.5f;
                const Mood first = cowering ? Mood::Cowers : Mood::Flees, second = cowering ? Mood::Flees : Mood::Cowers;
                const auto mood = nearest(first) ? std::optional(first) : nearest(second) ? std::optional(second) : std::nullopt;
                if (mood) {
                    mind.call = *mood == Mood::Cowers ? "cower_reaction" : "flee_reaction";
                    mind.calling = clip_length_(me.handle, mind.call);
                    world.say_gab(me.handle, "THUG_CHLO", 0, 0);
                } else {
                    mind.look = 0.5f * draw();  // 0x6B44CC
                }
            }
        }
        if (mind.mood == Mood::Calm && !e.path_graph.empty() && e.base_machines.empty() && !e.suspended && !ways_.count(me.handle)) {
            // noncombat_idle 0x4484D7..0x4485D7, patrol 0x6CEF56: while he sees
            // nobody he goes round his path; an enemy ends it, and the next
            // round starts afresh (reset_patrol_on_encounter / _on_finish, 1 in
            // every gang graph). Without target_stops_patrol he would finish the
            // round first. INFERENCE: a blow counts as an enemy seen.
            const bool stops = e.ai_int.count(script_string_hash(std::string("target_stops_patrol"))) && e.ai_int.at(script_string_hash(std::string("target_stops_patrol"))) != 0;
            if ((mind.target || mind.provoked) && (stops || !paths_.count(me.handle))) paths_.erase(me.handle);
            else patrol(world, me.handle, path);
        }
        if (mind.mood != Mood::Flees) continue;
        const auto* threat = world.entity(mind.chaser ? mind.chaser : mind.target);
        if (!threat || !fear.keeps_fleeing()) {
            mind.mood = Mood::Calm;
            continue;
        }
        const auto to = mind.flight.step(seconds, at_eye(e), at_eye(*threat), ray_);
        if (mind.flight.state == ai::FleeInode::State::Done) mind.mood = Mood::Calm;
        else if (to) ways_[me.handle] = {{(*to)[0], (*to)[1] - 1.0f, (*to)[2]}, mind.goto_speed.value_or(4.0f)};
        else ways_[me.handle] = {e.position, 0.0f};
    }
}

// patrol_layer: select_patrol_node (0x191), going_to_patrol_node (0x18B).
void ScriptActors::patrol(MissionWorld& world, EntityHandle handle, const PathResource& path) {
    const auto& e = *world.entity(handle);
    auto& round = paths_[handle];
    if (!round.follower || round.graph != e.path_graph || round.follower->done()) {
        round.graph = e.path_graph;
        round.machine = "patrol";
        format::PathGraph graph;
        if (const auto bytes = path ? path(e.path_graph) : std::nullopt)
            if (auto parsed = format::parse_path_graph(bytes->data(), bytes->size())) graph = std::move(*parsed);
        round.follower = std::make_unique<PathFollower>(std::move(graph), e.path_start, [&world](std::size_t n) {
            return static_cast<std::size_t>(world.crt_rand()) * n / 32768u;
        });
        round.follower->radius = 1.5f;  // 0x937D48
    }
    auto at = e.position;
    // INFERENCE: on foot the height of a node does not count.
    if (const auto node = round.follower->place()) at.y = (*node)[1];
    if (!round.follower->step(at, 0.0f)) return;
    if (const auto node = round.follower->place())
        ways_[handle] = {{(*node)[0], (*node)[1], (*node)[2]}, inode(e, "biped_layer/default_goto_speed", 4.0f)};
}

void ScriptActors::stop_following(Mind& mind) {
    if (!mind.follows) return;
    if (const auto target = minds_.find(mind.follows); target != minds_.end()) {
        if (target->second.chaser) target->second.fear.chased(false);
        target->second.chaser = 0;
        target->second.goto_speed.reset();
    }
    mind.follows = 0;
}

// State 0x11B: act 0x460BD0, frame 0x46D070, deact 0x460D50.
void ScriptActors::follow(MissionWorld& world, EntityHandle handle, WorldEntity& e) {
    const auto to = world.inode_entity(handle, "ai_follow_inode/follow_target");
    const auto* target = to ? world.entity(to) : nullptr;
    if (!target) {
        stop_following(minds_[handle]);
        return;
    }
    if (minds_[handle].follows != to) {
        stop_following(minds_[handle]);
        minds_[handle].follows = to;
        if (inode(e, "ai_follow_inode/follow_forces_flee", 0.0f) != 0.0f) {
            minds_[to].chaser = handle;
            minds_[to].fear.chased(true);
        }
    }
    const ai::FollowInode follow{inode(e, "ai_follow_inode/follow_speed", 0.0f), inode(e, "ai_follow_inode/follow_target_speed", 0.0f),
                                 inode(e, "ai_follow_inode/follow_exit_dist", 0.0f), false};
    const auto vec = [](const ScriptVector3& v) { return ai::StreetVec{v.x, v.y, v.z}; };
    if (ai::follow_caught(follow, vec(e.position), vec(target->position), vec(target->facing))) {
        signals_.emplace_back("entity::TGT_FOLLOW_CAUGHT", handle);
        return;
    }
    minds_[to].goto_speed = follow.target_speed;
    // The goto's radius is 1: he stops there and starts again.
    const float x = target->position.x - e.position.x, z = target->position.z - e.position.z;
    ways_[handle] = {target->position, x * x + z * z > 1.0f ? follow.speed : 0.0f};
}

// False when no puppet machine drives him.
bool ScriptActors::puppet(MissionWorld& world, EntityHandle handle, WorldEntity& e, float seconds) {
    const auto& machine = e.base_machines.back();
    if (machine != "puppet_generic" && machine != "purse_lady" && machine != "purse_snatcher" && machine != "beat_down_civ" &&
        machine != "beat_down_thug" && machine != "puppet_interact") return false;
    auto& mind = minds_[handle];
    const auto order = world.inode_hashes().find({handle, "puppet_inode/switch_state"});
    if (order == world.inode_hashes().end()) {
        if (mind.play_once > 0 && !e.suspended) {
            mind.play_once -= seconds * e.time_dilation;
            if (mind.play_once <= 0) signals_.emplace_back("entity::AI_PUPPET_1", handle);
        }
        return true;
    }
    mind.play_once = 0;  // a replacement order cancels the old completion
    const std::string state = order->second;
    const auto has = [&state](const char* part) { return state.find(part) != std::string::npos; };
    const auto target = [&](const char* name) -> std::optional<ScriptVector3> {
        const auto found = world.inode_vectors().find({handle, std::string("puppet_inode/") + name});
        return found == world.inode_vectors().end() ? std::nullopt : std::optional(found->second);
    };
    mind.interaction = false;
    mind.category.clear();
    if (const auto to = has("goto") ? target("goto_destination") : std::nullopt) {
        const ScriptVector3 d{to->x - e.position.x, to->y - e.position.y, to->z - e.position.z};
        // A body stands on the ground, whatever height the script asked for.
        const float height = bodies_.count(handle) ? 0.0f : d.y;
        if (std::sqrt(d.x * d.x + height * height + d.z * d.z) > inode(e, "puppet_inode/goto_radius", 1.0f)) {
            ways_[handle] = {*to, inode(e, "puppet_inode/goto_speed", 4.0f)};
            return true;
        }
    }
    if (const auto at = has("face") ? target("facing_point") : std::nullopt) {
        face(e, *at);
        ways_[handle] = {*at, 0.0f};
    }
    // puppet_inode reads switch_state (0x46207B) and sets it back to the
    // empty hash (0x462096), so a script can repeat an order.
    world.clear_inode_hash(handle, "puppet_inode/switch_state");
    // States 0x133 hold idle_als_category and signal nothing; 0x134 is the
    // interaction itself.
    if (has("worry")) mind.category = "worry";
    else if (state == "lady_tug") mind.category = "purse_tug";
    else if (state == "purse_tug" || state == "beat_civ" || state == "interact_go") mind.interaction = true;
    else if (has("play_anim")) {
        const auto category = world.inode_hashes().find({handle, "puppet_inode/als_category"});
        if (category != world.inode_hashes().end()) mind.category = category->second;
        // A script waiting for the civilian to crawl out must not proceed
        // before the first frame. Hosts without a clip still complete at once.
        if (has("once")) {
            const auto& length = puppet_length_ ? puppet_length_ : clip_length_;
            if (length && !mind.category.empty()) mind.play_once = length(handle, mind.category);
            if (!(mind.play_once > 0)) signals_.emplace_back("entity::AI_PUPPET_1", handle);
        }
    } else if (!has("idle")) {
        signals_.emplace_back("entity::AI_PUPPET_1", handle);
    }
    return true;
}

EntityHandle ScriptActors::car_of(EntityHandle entity) const {
    const auto found = minds_.find(entity);
    return found != minds_.end() && found->second.ride == Mind::Ride::Inside ? found->second.car : 0;
}

// False when he has no car machine.
bool ScriptActors::passenger(MissionWorld& world, EntityHandle handle, WorldEntity& e, float seconds) {
    const bool starts_inside = e.base_machines.back() == "start_in_car";
    if (!starts_inside && e.base_machines.back() != "go_to_car") return false;
    auto& mind = minds_[handle];
    const auto car = world.inode_entity(handle, "AI_CAR_INODE/assigned_car");
    const auto* vehicle = car ? world.entity(car) : nullptr;
    if (!vehicle) {
        // INFERENCE: a car that vanished with him inside or at its door leaves
        // him on foot; a script that waits for him must not wait for ever.
        if (mind.ride != Mind::Ride::None) {
            mind.category.clear();
            e.inode_float.erase("AI_CAR_INODE/get_out_now");
            e.base_machines.pop_back();
            signals_.emplace_back("entity::AI_GET_OUT_OF_CAR_FINISHED", handle);
        }
        mind.ride = Mind::Ride::None;
        return true;
    }
    mind.ride_time += seconds;
    if (mind.ride == Mind::Ride::None) {
        const float x = vehicle->position.x - e.position.x, z = vehicle->position.z - e.position.z;
        // INFERENCE: 2.5 m from the car's middle stands for the door's node.
        if (!starts_inside && x * x + z * z > 6.25f) {
            ways_[handle] = {vehicle->position, inode(e, "AI_CAR_INODE/goto_speed", 4.0f)};
            return true;
        }
        mind.ride = Mind::Ride::Inside;
        mind.car = car;
        mind.ride_time = 0.0f;
        mind.category = "Inside_Car";
        signals_.emplace_back("entity::AI_GET_IN_CAR_FINISHED", handle);
    }
    if (mind.ride == Mind::Ride::Inside) {
        // The seats, 0x9583D8: he hangs from that node of the car (0x474A27).
        constexpr const char* kSeats[]{"driver_node", "trunk", "pass_pf_node", "pass_pr_node", "pass_dr_node"};
        const int seat = static_cast<int>(inode(e, "AI_CAR_INODE/assigned_seat", 0.0f));
        // NATIVE, for a car without its nodes here: half a metre to the side
        // and a metre behind.
        const float side = seat == 0 || seat == 4 ? -0.45f : seat == 1 ? 0.0f : 0.45f, back = seat >= 3 ? 1.0f : 0.0f;
        const auto& f = vehicle->facing;
        const auto node = seat >= 0 && seat < 5 ? world.bone_of(car, kSeats[seat]) : std::nullopt;
        if (node) e.position = {node->at.x, node->at.y - e.root_height, node->at.z};
        else e.position = {vehicle->position.x + f.z * side - f.x * back, vehicle->position.y, vehicle->position.z - f.x * side - f.z * back};
        e.facing = f;
        const bool stands = !car_speed_ || car_speed_(car) < 0.1f;
        if (inode(e, "AI_CAR_INODE/get_out_now", 0.0f) == 0.0f || !stands) return true;
        // sic_wait_for_car_stop -> sic_exit_car
        mind.ride = Mind::Ride::Out;
        mind.ride_time = 0.0f;
        mind.category = "exit_car";
        const float door = side < 0 ? -1.6f : 1.6f;
        e.position = {vehicle->position.x + f.z * door - f.x * back, vehicle->position.y, vehicle->position.z - f.x * door - f.z * back};
        return true;
    }
    // Wait for this passenger's selected exit. Without a host or clip keep
    // the one-second estimate so a missing pack cannot stall the event.
    const float duration = clip_length_ ? clip_length_(handle, mind.category) : 0.0f;
    if (mind.ride_time < (duration > 0 && std::isfinite(duration) ? duration : 1.0f)) return true;
    mind.ride = Mind::Ride::None;
    mind.category.clear();
    e.inode_float.erase("AI_CAR_INODE/get_out_now");
    e.base_machines.pop_back();
    signals_.emplace_back("entity::AI_GET_OUT_OF_CAR_FINISHED", handle);
    return true;
}

// The graph civilian_generic_base of V12: select_target, idle (0x5B, with
// must_have_target), flee for 2.5 s (timeout_with_success) and then cower, from
// which nothing leads away. INFERENCE: idle succeeds as soon as he sees him.
void ScriptActors::bystander(MissionWorld& world, EntityHandle handle, WorldEntity& e, float seconds) {
    auto& mind = minds_[handle];
    const auto life = script_string_hash(std::string("HIT_POINTS"));
    const auto alive = [&](const WorldEntity& who) {
        const auto left = who.ifc.find(life);
        return left != who.ifc.end() && left->second > 0.0f;
    };
    mind.category.clear();
    mind.interaction = false;
    if (!alive(e) || seconds <= 0.0f) return;
    if (mind.bolted < 0.0f) {
        const auto team = e.team < 0 ? ai_team::Team::Civilian : static_cast<ai_team::Team>(e.team);
        std::vector<ai::SightTarget> seen;
        for (const auto& [other, who] : world.entities()) {
            const bool hero = who.kind == WorldEntity::Kind::Hero;
            if (other == handle || who.suspended || (!hero && (who.kind != WorldEntity::Kind::Created || who.team < 0))) continue;
            if (alive(who) && ai_team::hostile(team, hero ? hero_team_ : static_cast<ai_team::Team>(who.team))) seen.push_back({other, at_eye(who)});
        }
        const ai::ClearLine clear = [this](const ai::StreetVec& from, const ai::StreetVec& to) { return !ray_ || !ray_(from, to); };
        const auto pick = ai::pick_target({}, at_eye(e), {e.facing.x, e.facing.y, e.facing.z}, seen, clear, 4);
        if (!pick) return;
        mind.target = pick->id;
        mind.flight = {};
        mind.bolted = 0.0f;
    }
    mind.bolted += seconds;
    const auto* threat = mind.bolted < 2.5f ? world.entity(mind.target) : nullptr;
    if (!threat) {
        mind.bolted = std::max(mind.bolted, 2.5f);
        mind.category = "cower";
        return;
    }
    if (const auto to = mind.flight.step(seconds, at_eye(e), at_eye(*threat), ray_)) ways_[handle] = {{(*to)[0], (*to)[1] - 1.0f, (*to)[2]}, 4.0f};
}

// Those without a body of the host's.
void ScriptActors::walk(MissionWorld& world, float seconds) {
    for (const auto& [handle, way] : ways_) {
        auto* e = world.entity(handle);
        if (!e || bodies_.count(handle) || way.speed <= 0.0f) continue;
        const float dt = e->suspended ? 0.0f : seconds * e->time_dilation;
        ScriptVector3 d{way.to.x - e->position.x, way.to.y - e->position.y, way.to.z - e->position.z};
        const float length = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z), move = std::min(length, way.speed * dt);
        if (!(length > 1e-4f) || !(move > 0.0f)) continue;
        for (float* v : {&d.x, &d.y, &d.z}) *v /= length;
        face(*e, way.to);
        const ScriptVector3 ahead{e->position.x + d.x * (move + 0.5f), e->position.y + d.y * move, e->position.z + d.z * (move + 0.5f)};
        if (const auto wall = ray_ ? ray_(at_eye(e->position), at_eye(ahead)) : std::nullopt) {
            const float into = d.x * wall->normal[0] + d.z * wall->normal[2];
            d.x -= into * wall->normal[0];
            d.z -= into * wall->normal[2];
        }
        e->position = {e->position.x + d.x * move, e->position.y + d.y * move, e->position.z + d.z * move};
    }
}

void ScriptActors::step(MissionWorld& world, float seconds, const PathResource& path) {
    flying_.clear();
    ways_.clear();
    signals_.clear();
    std::vector<EntityHandle> actors;
    for (const auto& [handle, e] : world.entities())
        if (e.kind == WorldEntity::Kind::Created && !e.base_machines.empty()) actors.push_back(handle);
    // The path_graph inode keeps his node while other machines run (a goblin
    // between two stretches). Johnny starts every race afresh.
    for (auto it = paths_.begin(); it != paths_.end();) {
        const auto* e = world.entity(it->first);
        const bool runs = e && chase_machine(*e);
        it->second.runs = runs;
        it = e && (runs || it->second.machine != "electro_fly") ? std::next(it) : paths_.erase(it);
    }
    for (auto& [handle, mind] : minds_) {
        const auto* e = world.entity(handle);
        if (!e || e->base_machines.empty() || e->base_machines.back() != "follow_layer") stop_following(mind);
        if (!e || e->base_machines.empty()) {
            mind.play_once = 0;
            mind.category.clear();
            mind.interaction = false;
        }
    }
    for (auto it = minds_.begin(); it != minds_.end();) it = world.entity(it->first) ? std::next(it) : minds_.erase(it);
    pilots_.step(world, seconds, flight_clear_, view_, rand_);
    for (const auto handle : actors) {
        auto& e = *world.entity(handle);
        if (ChopperPilots::flies(e)) continue;
        if (e.base_machines.back() == "follow_layer") {
            follow(world, handle, e);
            continue;
        }
        if (passenger(world, handle, e, seconds) || puppet(world, handle, e, seconds)) continue;
        if (e.base_machines.back() == "civilian_generic_base") {
            bystander(world, handle, e, e.suspended ? 0.0f : seconds * e.time_dilation);
            continue;
        }
        if (e.base_machines.back() == "ped_base_fake") {
            auto& mind = minds_[handle];
            mind.category.clear();
            mind.interaction = false;
            if (!e.suspended && stroll_)
                if (auto stroll = stroll_(handle, e, seconds * e.time_dilation)) {
                    ways_[handle] = stroll->way;
                    mind.category = std::move(stroll->category);
                }
            continue;
        }
        if (e.base_machines.back() == "carnage_heal") {
            // State 0x34 (0x7011D0 -> 0x4C9010): amount 300, rate_start 20 and
            // rate_end 1 hit points a second; `duration` only counts without a
            // rate. 0x4C9220: the rate falls with what is already given back.
            auto& healing = minds_[handle].healing;
            if (!e.suspended && healing < 300.0f) {
                auto& hp = e.ifc[script_string_hash(std::string("HIT_POINTS"))];
                const auto most = e.ifc.find(script_string_hash(std::string("MAX_HIT_POINTS")));
                const float given = (20.0f - 19.0f * healing / 300.0f) * seconds;
                hp = std::min(most == e.ifc.end() ? hp : most->second, hp + given);
                healing += given;
            }
            continue;
        }
        if (const auto mind = minds_.find(handle); mind != minds_.end()) mind->second.healing = 0.0f;
        // INFERENCE. A teleport between phases has precedence over
        // the previous leap. Suppress the stale root-space path for this
        // step only. Positioning and contact then use the normal world pose.
        if (std::exchange(e.path_placement, false)) {
            if (const auto old = paths_.find(handle); old != paths_.end()) old->second.runs = false;
            continue;
        }
        const auto chase = chase_machine(e);
        if (!chase) continue;
        const float dt = e.suspended ? 0.0f : seconds * e.time_dilation;
        auto& way = paths_[handle];
        auto& follower = way.follower;
        // 0x6CECD1: another graph starts at its own start node (else the
        // nearest one).
        if (!follower || way.graph != e.path_graph) {
            way.graph = e.path_graph;
            way.start = e.path_start;
            format::PathGraph graph;
            if (const auto bytes = e.path_graph.empty() || !path ? std::nullopt : path(e.path_graph))
                if (auto parsed = format::parse_path_graph(bytes->data(), bytes->size())) graph = std::move(*parsed);
            follower = std::make_unique<PathFollower>(std::move(graph), e.path_start, [&world](std::size_t n) {
                return static_cast<std::size_t>(world.crt_rand()) * n / 32768u;  // 0x5DB155
            });
        }
        if (std::exchange(way.changes, e.machine_changes) != e.machine_changes) {
            // Consume set_path_graph_start_node only on a new machine. A
            // stable start must not rewind an already running chase or race.
            const bool changed_start = std::exchange(way.start, e.path_start) != e.path_start;
            follower->resume(changed_start ? e.path_start : -1);
        }
        way.machine = chase->name;
        way.runs = true;
        if (std::exchange(e.halt, false)) follower->halt();
        follower->speed = chase->air ? inode(e, "flight_layer/default_goto_speed", chase->speed) : chase->speed;
        follower->radius = chase->radius;
        follower->weight = weight_of(e, *chase);
        if (held_.count(handle) && !follower->leaping()) {
            flying_[handle] = {};
            continue;
        }
        follower->at_node = [this, &e, &way, handle](const format::PathGraph::Node& node) {
            const auto verdict = node_verdict(e, node);
            return verdict == PathFollower::Verdict::Go && node_state_ && node_state_(handle, node, way.visits) ? PathFollower::Verdict::Stay
                                                                                                                 : verdict;
        };
        follower->on_arrival = [&world, &e, &way](const format::PathGraph::Node& node) {
            ++way.visits;
            if (!node.script.empty()) world.run_script_function(node.script, e.owner);
        };
        if (way.machine == "gg_phase_1")
            follower->leap = [&world](const ScriptVector3& from, const std::array<float, 3>& node) {
                return goblin_leap(from, node, world.hero_position());
            };
        else if (way.machine == "venom_chase")
            follower->leap = [path = follower.get()](const ScriptVector3& from, const std::array<float, 3>& node) {
                return venom_leg(*path, from, node);
            };
        if (const auto direction = follower->step(e.position, dt)) {
            flying_[handle] = *direction;
            const float flat = std::sqrt(direction->x * direction->x + direction->z * direction->z);
            if (flat > 0.0f) e.facing = {direction->x / flat, 0.0f, direction->z / flat};
        }
    }
    think(world, seconds, path);
    walk(world, seconds);
    for (const auto& [signal, source] : signals_) world.raise(signal, source);
}

}  // namespace openusm::world

// Tests for engine/world/victim_reaction (hit_react, subdued, unconscious on
// the victim's own ALS). Synthetic tests pin the ported rules; the corpus
// tests run the retail GANG_SKIN_BASE machine with its own clip lengths.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdint>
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
#include "world/als_machine.h"
#include "world/campaign.h"
#include "world/victim_reaction.h"
#include "world/walk_controller.h"

namespace als = openusm::world::als;
namespace vr = openusm::world::victim;
using openusm::retail_hash;

namespace {

bool near(float a, float b, float eps = 1e-4f) { return std::fabs(a - b) <= eps; }

vr::Vitals thug(float hp = 15.0f, float subdual = 0.0f) {
    vr::Vitals v;
    v.hit_points = hp;
    v.max_hit_points = 15.0f;
    v.subdual = subdual;
    v.max_subdual = 7.0f;
    v.subdual_rate = -1.0f;
    return v;
}

}  // namespace

OPENUSM_TEST(VictimReaction, stalled_reaction_requires_continuous_stationary_playback) {
    vr::ReactionStall stall;
    for (int i=0;i<200;++i) CHECK_FALSE(stall.update(true,true,1.0f/30));
    CHECK_FALSE(stall.update(true,false,0.4f));
    CHECK_FALSE(stall.update(false,false,1.0f));
    CHECK_FALSE(stall.update(true,false,0.4f));
    CHECK_FALSE(stall.update(true,true,0.2f));
    CHECK_FALSE(stall.update(true,false,0.3f));
    CHECK_TRUE(stall.update(true,false,0.25f));
}

OPENUSM_TEST(VictimReaction, vitals_drain_and_freeze) {
    auto v = thug(15.0f, 7.0f);
    vr::regenerate(v, 1.0f);
    CHECK_TRUE(near(v.subdual, 6.0f));
    vr::regenerate(v, 10.0f);
    CHECK_TRUE(near(v.subdual, 0.0f));
    // The pool freezes with the hit points at 0 (0x4EC572).
    v = thug(0.0f, 0.1f);
    vr::regenerate(v, 5.0f);
    CHECK_TRUE(near(v.subdual, 0.1f));
    CHECK_TRUE(vr::subdual_defeat(v));
    CHECK_FALSE(vr::subdual_defeat(thug(0.0f, 0.0f)));
    CHECK_FALSE(vr::subdual_defeat(thug(1.0f, 5.0f)));
    // 0x4C8AF0: a web tie asks for 10 and the pool holds 7.
    v = thug();
    vr::add_subdual(v, 10.0f);
    CHECK_TRUE(near(v.subdual, 7.0f));
    vr::add_subdual(v, -20.0f);
    CHECK_TRUE(near(v.subdual, 0.0f));
}

OPENUSM_TEST(VictimReaction, stand_off_places_the_victim) {
    // Attacker 5 m away on z, stand-off 1.3: the victim is pulled to 1.3 m.
    auto t = vr::stand_off_target({0, 0, 5}, {0, 0, 0}, 1.3f);
    CHECK_TRUE(near(t[0], 0) && near(t[1], 0) && near(t[2], 3.7f));
    // Closer than the stand-off: pushed back.
    t = vr::stand_off_target({1, 0, 0}, {0, 0, 0}, 1.3f);
    CHECK_TRUE(near(t[0], -0.3f));
}

OPENUSM_TEST(VictimReaction, an_empty_reaction_cannot_lock_or_restart_the_victim) {
    als::AlsResource resource;
    als::AnimationLogicSystem system(&resource);
    auto& layer = system.base();
    vr::VictimAi ai;
    auto v = thug();
    CHECK_FALSE(ai.hit(layer, {}));
    CHECK_FALSE(ai.active());

    // Damage without a reaction cannot replace one already in progress.
    vr::Hit hit;
    hit.category = retail_hash("Wounded_Right");
    CHECK_TRUE(ai.hit(layer, hit));
    ai.frame(layer, v, 0.15f);
    CHECK_FALSE(ai.hit(layer, {}));
    CHECK_EQ(ai.category(), hit.category);
    CHECK_TRUE(near(ai.state_time(), 0.15f));
    CHECK_TRUE(ai.frame(layer, v, 0.11f).reaction_ended);
    CHECK_FALSE(ai.active());
}

OPENUSM_TEST(VictimReaction, missing_category_only_costs_a_quarter_second) {
    als::AlsResource resource;
    als::AnimationLogicSystem system(&resource);
    vr::VictimAi ai;
    vr::Hit h;
    h.category = retail_hash("Wounded_Right");
    CHECK_TRUE(ai.hit(system.base(), h));
    vr::Vitals v = thug();
    int frames = 0;
    while (ai.active() && frames < 240) {
        ai.frame(system.base(), v, 1.0f / 120);
        CHECK_TRUE(system.base().current_state() == nullptr);
        ++frames;
    }
    CHECK_TRUE(frames >= 30 && frames <= 32);  // 0x6A3FE6: past 0.25 s
    // The blow that takes the last hit point still drops him when it ends.
    v.hit_points = 0;
    CHECK_TRUE(ai.hit(system.base(), h));
    for (int i = 0; i < 40; ++i) ai.frame(system.base(), v, 1.0f / 120);
    CHECK_TRUE(ai.down());
}

// ---------------------------------------------------------------------------
// Corpus.
// ---------------------------------------------------------------------------

namespace {

struct Actor {
    als::AlsResource resource;
    std::map<std::uint32_t, float> durations;
    std::map<std::uint32_t, std::string> clips;
    std::optional<vr::Vitals> vitals;
    std::unique_ptr<als::AnimationLogicSystem> machine;
};

std::unique_ptr<Actor> load_actor(const char* root, const char* pack, const char* name) {
    const auto bytes = openusm::fs::read_file(std::string(root) + "/" + pack);
    if (!bytes) return nullptr;
    const auto dir = openusm::format::parse_pcpack_directory(bytes->data(), bytes->size());
    if (!dir) return nullptr;
    auto a = std::make_unique<Actor>();
    for (const auto& row : dir->generic_entries) {
        if (row.name_hash != retail_hash(name) || row.payload_size == 0) continue;
        const auto view = openusm::format::pcpack_payload_view(bytes->data(), bytes->size(), row);
        if (!view) continue;
        if (row.key_type == 3)
            if (auto parsed = als::parse_als(view->data, view->size)) a->resource = std::move(*parsed);
        if (row.key_type == 4) a->vitals = vr::find_entity_vitals(view->data, view->size);
    }
    for (const auto& row : dir->tl_entries) {
        if (row.tl_type != 8 || row.payload_size == 0) continue;
        const auto view = openusm::format::pcpack_payload_view(bytes->data(), bytes->size(), row);
        if (!view) continue;
        const auto bank = openusm::format::parse_pcanim(view->data, view->size);
        if (!bank) continue;
        for (const auto& clip : bank->clips) {
            a->durations[clip.name.hash] = clip.duration;
            a->clips[clip.name.hash] = std::string(clip.name.text());
        }
    }
    if (!a->resource.base) return nullptr;
    a->machine = std::make_unique<als::AnimationLogicSystem>(&a->resource);
    auto* raw = a.get();
    a->machine->clip_duration = [raw](std::uint32_t anim) -> std::optional<float> {
        const auto it = raw->durations.find(anim);
        if (it == raw->durations.end()) return std::nullopt;
        return it->second;
    };
    a->machine->internal_param = [raw](std::uint32_t id) -> std::optional<float> {
        const auto& clip = raw->machine->base().clip();
        if (id == 93 && clip.valid && raw->durations.count(clip.anim)) return clip.time / raw->durations[clip.anim];
        return std::nullopt;
    };
    a->machine->set_active(retail_hash("idle"));
    a->machine->frame_advance(1.0f / 30);
    return a;
}

struct Run {
    std::vector<std::uint32_t> states;
    std::vector<float> entered;
    float reaction_end = -1, subdued = -1, unconscious = -1, got_up = -1;
};

Run play(Actor& a, vr::VictimAi& ai, vr::Vitals& v, float seconds) {
    Run run;
    const float dt = 1.0f / 30;
    std::uint32_t last = 0;
    for (float t = 0; t < seconds; t += dt) {
        vr::regenerate(v, dt);
        const auto e = ai.frame(a.machine->base(), v, dt);
        a.machine->frame_advance(dt);
        if (e.reaction_ended) run.reaction_end = t;
        if (e.subdued) run.subdued = t;
        if (e.unconscious) run.unconscious = t;
        if (e.got_up) run.got_up = t;
        const auto* s = a.machine->base().current_state();
        if (s && s->id != last) {
            last = s->id;
            run.states.push_back(last);
            run.entered.push_back(t);
            std::printf("    [victim] t=%.2f state=%08X clip=%s p54=%.0f\n", static_cast<double>(t), last,
                        a.clips.count(s->anim) ? a.clips[s->anim].c_str() : "?", static_cast<double>(ai.param54()));
        }
    }
    return run;
}

vr::Hit hit_of(const char* category, std::int32_t mode = 0, std::int32_t kind = 4) {
    vr::Hit h;
    h.category = retail_hash(category);
    h.mode = mode;
    h.move_kind = kind;
    h.stand_off = 1.1f;
    h.direction = {0, 0, 1};
    h.attacker_position = vr::Vec3{0, 0, -1};
    return h;
}

bool visits(const Run& r, std::initializer_list<const char*> names) {
    std::size_t at = 0;
    for (const auto* name : names) {
        while (at < r.states.size() && r.states[at] != retail_hash(name)) ++at;
        if (at == r.states.size()) return false;
    }
    return true;
}

#define VICTIM_CORPUS(actor, pack, name)                                             \
    const auto* root = std::getenv("OPENUSM_CORPUS");                                \
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for victim reaction evidence"); \
    auto actor = load_actor(root, pack, name);                                       \
    CHECK_TRUE(actor != nullptr)

}  // namespace

OPENUSM_TEST(VictimReactionCorpus, v08_electric_hit_plays_the_prone_shock_clip) {
    VICTIM_CORPUS(actor, "PK_V08_ELECTRO_FINALE.PCPACK", "ultimate_spidey_v08");
    auto& layer = actor->machine->base();
    CHECK_TRUE(layer.current_state() && layer.current_state()->anim == retail_hash("usmidl_uncon"));
    vr::VictimAi ai;
    CHECK_TRUE(ai.hit(layer, hit_of("Shocked")));
    auto vitals = actor->vitals.value_or(thug());
    bool played = false;
    for (int i = 0; i < 30; ++i) {
        static_cast<void>(ai.frame(layer, vitals, 1.0f / 30));
        actor->machine->frame_advance(1.0f / 30);
        if (layer.clip().valid && layer.clip().anim == retail_hash("usmgetshockelc") && layer.clip().time > 0) {
            played = true;
            break;
        }
    }
    CHECK_TRUE(played);
}

OPENUSM_TEST(VictimReactionCorpus, thug_blocks_and_collapses) {
    VICTIM_CORPUS(a, "CITY_SKINHEAD_THUG.PCPACK", "GANG_SKIN_BASE");
    // hit_avoid: the block (Dodge) plays and the thug is free again.
    vr::VictimAi ai;
    auto v = *a->vitals;
    CHECK_TRUE(ai.avoid(a->machine->base(), retail_hash("Dodge")));
    CHECK_TRUE(ai.state() == vr::AiState::Avoid);
    const auto run = play(*a, ai, v, 4.0f);
    CHECK_FALSE(run.states.empty());
    CHECK_FALSE(ai.active());
    CHECK_FALSE(ai.avoid(a->machine->base(), retail_hash("no such category")));
    // Hit points gone without a reaction: down at once.
    v.hit_points = 0.0f;
    v.subdual = 0.0f;
    ai.collapse(v);
    CHECK_TRUE(ai.state() == vr::AiState::Unconscious);
    CHECK_TRUE(visits(play(*a, ai, v, 2.0f), {"lie_unconscious"}));
    CHECK_TRUE(ai.state() == vr::AiState::Unconscious);
    // Webbed while down (0x6A4C1A): he stays down past the 8 s.
    vr::add_subdual(v, 10.0f);
    const auto held = play(*a, ai, v, 12.0f);
    CHECK_TRUE(held.subdued >= 0.0f && held.got_up < 0.0f);
    CHECK_TRUE(ai.state() == vr::AiState::Subdued);
}

OPENUSM_TEST(VictimReactionCorpus, thug_vitals) {
    VICTIM_CORPUS(a, "CITY_SKINHEAD_THUG.PCPACK", "GANG_SKIN_BASE");
    CHECK_TRUE(a->vitals.has_value());
    CHECK_TRUE(near(a->vitals->hit_points, 15.0f));  // control: the known hit points
    CHECK_TRUE(near(a->vitals->subdual, 0.0f) && near(a->vitals->min_subdual, 0.0f));
    CHECK_TRUE(near(a->vitals->max_subdual, 7.0f) && near(a->vitals->subdual_rate, -1.0f));
}

OPENUSM_TEST(VictimReactionCorpus, hero_vitals_do_not_drain) {
    VICTIM_CORPUS(a, "ULTIMATE_SPIDERMAN.PCPACK", "ULTIMATE_SPIDERMAN");
    CHECK_TRUE(a->vitals.has_value());
    CHECK_TRUE(near(a->vitals->hit_points, 100.0f));
    CHECK_TRUE(near(a->vitals->subdual, 1.0f) && near(a->vitals->subdual_rate, 0.0f));
}

OPENUSM_TEST(VictimReactionCorpus, punch_recovers) {
    VICTIM_CORPUS(a, "CITY_SKINHEAD_THUG.PCPACK", "GANG_SKIN_BASE");
    vr::VictimAi ai;
    auto v = *a->vitals;
    v.hit_points = 10;
    vr::add_subdual(v, 0.1f);
    CHECK_TRUE(ai.hit(a->machine->base(), hit_of("Wounded_Right")));
    const auto run = play(*a, ai, v, 6.0f);
    CHECK_TRUE(visits(run, {"Wounded_Right", "ReactionRecoverAlsLong", "idle"}));
    CHECK_TRUE(run.reaction_end > 0 && run.subdued < 0 && run.unconscious < 0);
    CHECK_FALSE(ai.active());
}

OPENUSM_TEST(VictimReactionCorpus, last_punch_knocks_down_and_subdues) {
    VICTIM_CORPUS(a, "CITY_SKINHEAD_THUG.PCPACK", "GANG_SKIN_BASE");
    vr::VictimAi ai;
    auto v = *a->vitals;
    v.hit_points = 0;
    vr::add_subdual(v, 0.1f);  // every combo hit, 0x4567B0
    CHECK_TRUE(ai.hit(a->machine->base(), hit_of("Wounded_Right")));
    const auto run = play(*a, ai, v, 20.0f);
    CHECK_TRUE(visits(run, {"Wounded_Right", "KnockDwPch1", "lie_unconscious", "lie_subdued"}));
    CHECK_TRUE(run.subdued > 0.3f);
    CHECK_TRUE(run.got_up < 0);
    CHECK_TRUE(ai.state() == vr::AiState::Subdued);
}

OPENUSM_TEST(VictimReactionCorpus, death_without_subdual_gets_up) {
    VICTIM_CORPUS(a, "CITY_SKINHEAD_THUG.PCPACK", "GANG_SKIN_BASE");
    vr::VictimAi ai;
    auto v = *a->vitals;
    v.hit_points = 0;
    CHECK_TRUE(ai.hit(a->machine->base(), hit_of("Wounded_Big_Left")));
    const auto run = play(*a, ai, v, 20.0f);
    CHECK_TRUE(visits(run, {"Wounded_Big_Left", "KnockDwKck2", "lie_unconscious", "unconscious_to_idle", "idle"}));
    CHECK_TRUE(run.unconscious > 0 && run.got_up - run.unconscious > 8.0f);
    CHECK_TRUE(near(v.hit_points, 15.0f));
}

// sh09: his pool is unset, so the cop a thug knocked out gets up whole. Taken for
// beaten, his script kept him at 0 hit points and he stood still for ever.
OPENUSM_TEST(VictimReactionCorpus, a_cop_knocked_out_gets_up) {
    VICTIM_CORPUS(a, "CITY_THIN_COP.PCPACK", "GMU_COP_THIN");
    CHECK_TRUE(a->vitals.has_value() && near(a->vitals->hit_points, 30.0f) && a->vitals->max_subdual < -1.0e8f);
    vr::VictimAi ai;
    auto v = *a->vitals;
    v.hit_points = 0;
    vr::add_subdual(v, 0.1f);
    CHECK_TRUE(vr::rises_again(v) && !vr::subdual_defeat(v));
    CHECK_TRUE(ai.hit(a->machine->base(), hit_of("Wounded_Right")));
    const auto run = play(*a, ai, v, 20.0f);
    CHECK_TRUE(run.unconscious > 0 && run.got_up > run.unconscious && run.subdued < 0 && near(v.hit_points, 30.0f));
    // Controls: a thug rises until a blow fills his pool; a hero never does.
    vr::Vitals thug{0, 15, 0, 0, 0, 7, -1, false}, hero{0, 100, 0, 1, 0, 100, 0, false};
    CHECK_TRUE(vr::rises_again(thug) && !vr::rises_again(hero));
    vr::add_subdual(thug, 0.1f);
    CHECK_FALSE(vr::rises_again(thug));
}

// 0x6A4AC7: with a policeman on him he does not wake up.
OPENUSM_TEST(VictimReactionCorpus, an_arrested_thug_stays_down) {
    VICTIM_CORPUS(a, "CITY_SKINHEAD_THUG.PCPACK", "GANG_SKIN_BASE");
    vr::VictimAi ai;
    ai.unconscious_time = 1.0f;
    auto v = *a->vitals;
    v.hit_points = 0;
    CHECK_TRUE(ai.hit(a->machine->base(), hit_of("Wounded_Big_Left")));
    ai.arrested = true;
    const auto run = play(*a, ai, v, 20.0f);
    CHECK_TRUE(run.got_up < 0);
    CHECK_TRUE(run.unconscious > 0 && run.subdued - run.unconscious > 8.0f && run.subdued - run.unconscious < 8.2f);
    CHECK_TRUE(ai.state() == vr::AiState::Subdued);
}

OPENUSM_TEST(VictimReactionCorpus, web_tie_lasts_the_subdual_pool) {
    VICTIM_CORPUS(a, "CITY_SKINHEAD_THUG.PCPACK", "GANG_SKIN_BASE");
    vr::VictimAi ai;
    auto v = *a->vitals;
    vr::add_subdual(v, 10.0f);
    CHECK_TRUE(ai.hit(a->machine->base(), hit_of("Fd_Web_Tie_By_Spider", vr::kSubdueMode, 3)));
    const auto run = play(*a, ai, v, 20.0f);
    CHECK_TRUE(visits(run, {"FdWebTieBySpiderStart", "FdWebTieBySpiderLoop", "FdWebTieBySpiderEnd", "idle"}));
    for (std::size_t i = 0; i < run.states.size(); ++i)
        if (run.states[i] == retail_hash("FdWebTieBySpiderEnd")) CHECK_TRUE(near(run.entered[i], 7.0f, 0.1f));
}

OPENUSM_TEST(VictimReactionCorpus, a_second_hit_restarts_the_reaction) {
    VICTIM_CORPUS(a, "CITY_SKINHEAD_THUG.PCPACK", "GANG_SKIN_BASE");
    vr::VictimAi ai;
    auto v = *a->vitals;
    CHECK_TRUE(ai.hit(a->machine->base(), hit_of("Wounded_Right")));
    static_cast<void>(play(*a, ai, v, 0.2f));
    CHECK_TRUE(ai.hit(a->machine->base(), hit_of("Wounded_Left")));
    CHECK_TRUE(near(ai.state_time(), 0.0f));
    const auto run = play(*a, ai, v, 0.1f);
    CHECK_TRUE(visits(run, {"Wounded_Left"}));
}

// Mocomp 0x204: snap once to face against the hit direction.
OPENUSM_TEST(VictimReactionCorpus, reaction_turns_to_the_attacker) {
    VICTIM_CORPUS(a, "CITY_SKINHEAD_THUG.PCPACK", "GANG_SKIN_BASE");
    vr::VictimAi ai;
    vr::VictimMotion motion;
    auto v = *a->vitals;
    CHECK_TRUE(ai.hit(a->machine->base(), hit_of("Wounded_Right")));
    static_cast<void>(ai.frame(a->machine->base(), v, 1.0f / 30));
    a->machine->frame_advance(1.0f / 30);
    const auto r = motion.step(*a->machine, als::Pose{}, als::RootDelta{}, {}, 0.5f, 1.0f / 30);
    CHECK_TRUE(r.moved && !r.physics);
    CHECK_TRUE(near(r.pose.z[2], -1.0f));  // hit direction +z: faces -z
}

// The ragdoll falls at 9.8 (0x8C0444) times +0x134 = 3.0 (0x59A7A9): thrown at
// 12 m/s it peaks at 12^2 / (2 * 29.4) = 2.45 m and lands where it should.
OPENUSM_TEST(VictimReaction, ragdoll_flight) {
    const std::vector<openusm::world::Triangle> floor{
        {{{-50, 0, -50}, {-50, 0, 50}, {50, 0, 50}}}, {{{-50, 0, -50}, {50, 0, 50}, {50, 0, -50}}}};
    openusm::world::WalkController body;
    body.position = {0, 0, 0};
    body.grounded = false;
    body.vertical_speed = 12;
    body.momentum = {5, 0, 0};
    float apex = 0;
    int ticks = 0;
    for (; ticks < 600 && !body.grounded; ++ticks) {
        body.step_reaction(floor, {}, 1.0f / 120, vr::kRagdollGravity);
        apex = std::max(apex, body.position[1]);
    }
    CHECK_TRUE(body.grounded);
    CHECK_TRUE(std::fabs(apex - 2.449f) < 0.06f);
    CHECK_TRUE(std::fabs(static_cast<float>(ticks) / 120 - 24 / 29.4f) < 0.03f);
    CHECK_TRUE(std::fabs(body.position[0] - 5 * 24 / 29.4f) < 0.15f);
    CHECK_TRUE(near(body.momentum[0], 0.0f));
}

// V12 regression: Carnage was punched through an open doorway and fell for ever.
OPENUSM_TEST(VictimReaction, a_reaction_does_not_leave_the_level) {
    // A floor that ends at z = 2, and past x = 10 a lower one beyond its edge.
    const std::vector<openusm::world::Triangle> world{
        {{{-50, 0, -50}, {-50, 0, 2}, {50, 0, 2}}}, {{{-50, 0, -50}, {50, 0, 2}, {50, 0, -50}}},
        {{{10, -30, 2}, {10, -30, 50}, {50, -30, 50}}}, {{{10, -30, 2}, {50, -30, 50}, {50, -30, 2}}}};
    const auto pushed = [&](float x, bool thrown) {
        openusm::world::WalkController body;
        body.position = {x, 0, 0};
        body.grounded = !thrown;
        if (thrown) {
            body.vertical_speed = 4;
            body.momentum = {0, 0, 14};
        }
        for (int i = 0; i < 600; ++i)
            body.step_reaction(world, {0, 0, thrown ? 0.0f : 0.02f}, 1.0f / 120, thrown ? vr::kRagdollGravity : 9.8f);
        return body;
    };
    for (const bool thrown : {false, true}) {
        const auto kept = pushed(0, thrown);
        CHECK_TRUE(kept.grounded && near(kept.position[1], 0, 0.05f));
        CHECK_TRUE(kept.position[2] > 1.5f && kept.position[2] < 2.5f);
        const auto fell = pushed(30, thrown);  // control: a real drop
        CHECK_TRUE(fell.grounded && near(fell.position[1], -30, 0.05f) && fell.position[2] > 2);
    }
}

// Mocomp 0x1ED: Enter_Prop_Physics carries force_scale 20 and force_y 10; the
// pelvis takes it and the ragdoll keeps 300 / 750.
OPENUSM_TEST(VictimReactionCorpus, physics_state_launches) {
    VICTIM_CORPUS(a, "CITY_SKINHEAD_THUG.PCPACK", "GANG_SKIN_BASE");
    vr::VictimAi ai;
    vr::VictimMotion motion;
    auto v = *a->vitals;
    CHECK_TRUE(ai.hit(a->machine->base(), hit_of("Enter_Prop_Physics")));
    static_cast<void>(ai.frame(a->machine->base(), v, 1.0f / 30));
    a->machine->frame_advance(1.0f / 30);
    const auto r = motion.step(*a->machine, als::Pose{}, als::RootDelta{}, {}, 0.5f, 1.0f / 30);
    CHECK_TRUE(r.physics && r.launch.has_value());
    if (r.launch) {
        std::printf("    [victim] launch %.2f %.2f %.2f\n", static_cast<double>((*r.launch)[0]),
                    static_cast<double>((*r.launch)[1]), static_cast<double>((*r.launch)[2]));
        CHECK_TRUE(near((*r.launch)[1], 4.0f) && near((*r.launch)[2], 8.0f));
    }
    const auto next = motion.step(*a->machine, als::Pose{}, als::RootDelta{}, {}, 0.5f, 1.0f / 30);
    CHECK_FALSE(next.launch.has_value());
}

namespace {

struct Defeat {
    bool launched = false, walled = false, down = false;
    float landed = -1, down_at = -1;
    std::uint32_t category = 0;
};

// The killing hit in the viewer's order (AI, ALS, mocomp, body) with a wall
// two metres behind the victim.
Defeat kill_against_a_wall(Actor& a, vr::VictimAi& ai, const char* reaction, float seconds) {
    const std::vector<openusm::world::Triangle> world{
        {{{-50, 0, -50}, {-50, 0, 50}, {50, 0, 50}}}, {{{-50, 0, -50}, {50, 0, 50}, {50, 0, -50}}},
        {{{-50, 0, 2}, {50, 0, 2}, {50, 20, 2}}},     {{{-50, 0, 2}, {50, 20, 2}, {-50, 20, 2}}}};
    Defeat out;
    vr::VictimMotion motion;
    openusm::world::WalkController body;
    body.position = {0, 0, 0};
    body.grounded = true;
    auto v = a.vitals.value_or(vr::Vitals{});
    v.hit_points = 0;
    vr::add_subdual(v, 0.1f);  // every combo hit, 0x4567B0
    v.has_ragdoll = true;
    if (!ai.hit(a.machine->base(), hit_of(reaction))) ai.collapse(v);  // no such reaction: down at once
    const float dt = 1.0f / 60;
    for (float t = 0; t < seconds; t += dt) {
        vr::regenerate(v, dt);
        static_cast<void>(ai.frame(a.machine->base(), v, dt));
        a.machine->frame_advance(dt);
        const auto r = motion.step(*a.machine, als::Pose{}, als::RootDelta{},
                                   {body.momentum[0], body.vertical_speed, body.momentum[2]}, 0.5f, dt);
        if (r.launch) {
            body.momentum = {(*r.launch)[0], 0, (*r.launch)[2]};
            body.vertical_speed = (*r.launch)[1];
            body.grounded = body.grounded && body.vertical_speed <= 0;
            out.launched = out.launched || !body.grounded;
        }
        const float speed = std::fabs(body.momentum[2]);
        const bool flying = !body.grounded;
        body.step_reaction(world, {}, dt, flying ? vr::kRagdollGravity : 9.8f);
        if (flying && !body.grounded && speed > 1 && std::fabs(body.momentum[2]) < speed * 0.5f) out.walled = true;
        if (body.position[2] > 2) out.walled = false;  // through the wall
        if (out.launched && body.grounded && out.landed < 0) out.landed = t;
        if (ai.down() && out.down_at < 0) out.down_at = t;
    }
    out.down = out.down_at >= 0;  // an unconscious victim gets up later
    if (const auto* s = a.machine->base().current_state()) out.category = s->category;
    return out;
}

}  // namespace

// V02 regression: Wolverine's knockdown states are physics states without an
// exit rule, so his hit_react never ends (retail's neither, 0x6A3F90) and only
// the script's HIT_POINTS poll ends the fight.
OPENUSM_TEST(VictimReactionCorpus, wolverine_launched_into_a_wall_is_beaten_by_the_script) {
    VICTIM_CORPUS(a, "CH_VWR_WOLVERINE.PCPACK", "WOLVERINE");
    vr::VictimAi ai;
    const auto r = kill_against_a_wall(*a, ai, "Wounded_Right", 20.0f);
    std::printf("    [victim] wolverine launched=%d walled=%d landed=%.2f down=%d\n", r.launched, r.walled,
                static_cast<double>(r.landed), r.down);
    CHECK_TRUE(r.launched && r.walled && r.landed > 0);
    CHECK_FALSE(r.down);
    CHECK_EQ(r.category, retail_hash("Knock_Down_Blow"));
    // wolverine_death_watch leaves its loop at 1 hit point and waits delay(1).
    const auto* defeat = openusm::world::campaign_boss_defeat("v02_wolverine");
    CHECK_TRUE(defeat != nullptr);
    CHECK_EQ(defeat->hit_points, 1);
    CHECK_EQ(defeat->delay, 1.0f);
    // Control: a thug thrown the same way ends his reaction and lies down.
    auto thug_actor = load_actor(root, "CITY_SKINHEAD_THUG.PCPACK", "GANG_SKIN_BASE");
    CHECK_TRUE(thug_actor != nullptr);
    vr::VictimAi thug_ai;
    CHECK_TRUE(kill_against_a_wall(*thug_actor, thug_ai, "Wounded_Right", 20.0f).down);
}

// Every kind of opponent the chapters' scripts create must be able to end his
// fight: his own reaction lays him down, or the script polls his hit points.
OPENUSM_TEST(VictimReactionCorpus, every_campaign_opponent_can_be_beaten) {
    namespace w = openusm::world;
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for victim reaction evidence");
    // PCPACK_DIRECTORY: a pack that carries him, his name, a chapter he fights in.
    struct Opponent { const char* script; const char* pack; const char* actor; };
    constexpr Opponent opponents[] = {
        {"s02_workout","S02_SHOCKER_PACK","SHOCKER"},
        {"s02_workout","S02_GANG_PACK","GANG_SKIN_BASE"},
        {"v01_feeding_time","S02_SHOCKER_PACK","GMU_COP_THIN"},
        {"v02_wolverine","CH_VWR_WOLVERINE","WOLVERINE"},
        {"s04_rhino_beatdown","S04_RHINO_PHASE1","RHINO"},
        {"v03_throw_down","PK_V03_THROW_DOWN","GMU_SABLE_MERC"},
        {"s08_class_trip","S08_GAMEPLAY_PACK","VENOM"},
        {"v08_electro_finale","ELECTRO_SUIT_PACK","ELECTRO_SUIT"},
        {"s07_gg_vs_spidey","PK_S07_GG_VS_SPIDEY","GREEN_GOBLIN"},
        {"s10_spidey_vs_sable","CH_VWR_SABLE","sable"},
        {"v12_venvscar","PK_V12_VENVSCAR","CARNAGE"},
    };
    int with_machine = 0, stuck = 0;
    for (const auto& one : opponents) {
        std::unique_ptr<Actor> actor;
        std::string used;
        for (const char* suffix : {"", "_SAW", "_PHASE2", "_s05", "_s10"}) {
            used = std::string(one.actor) + suffix;
            actor = load_actor(root, (std::string(one.pack) + ".PCPACK").c_str(), used.c_str());
            if (actor) break;
        }
        CHECK_MSG(actor != nullptr, one.actor);
        if (!actor) continue;
        ++with_machine;
        vr::VictimAi ai;
        const auto r = kill_against_a_wall(*actor, ai, "Wounded_Right", 20.0f);
        stuck += !r.down;
        std::printf("    [victim] %s %s: launched=%d down=%d at %.2f\n", one.script, used.c_str(), r.launched, r.down,
                    static_cast<double>(r.down_at));
        CHECK_MSG(r.down || w::campaign_boss_defeat(one.script), one.actor);
    }
    CHECK_EQ(with_machine, 11);
    // Wolverine, and Sable in S10: at 0 hit points her wounded categories have
    // no exit rule. Both scripts poll the hit points.
    CHECK_EQ(stuck, 2);
}

// loco_allow_aerial_hit_react (0x6A6F93, 0x45C8F1; zip 0x44CBAD).
OPENUSM_TEST(VictimReaction, a_hero_in_the_air_only_reacts_when_the_script_allows_it) {
    using vr::HeroPlace;
    for (const bool allowed : {false, true}) {
        CHECK_EQ(vr::hero_reacts(HeroPlace::Jump, allowed), allowed);
        CHECK_EQ(vr::hero_reacts(HeroPlace::Swing, allowed), allowed);
        CHECK_FALSE(vr::hero_reacts(HeroPlace::Zip, allowed));
        CHECK_TRUE(vr::hero_reacts(HeroPlace::Other, allowed));
    }
}

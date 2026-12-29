// Retail melee hit test (check_for_hits 0x477290 / 0x468740) and the victim's
// reaction request (0x467700). Synthetic tests exercise the ported rules;
// corpus tests (OPENUSM_CORPUS) read the hit radius off the retail moves.

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/ai_state_graph.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "test_harness.h"
#include "world/combat_hits.h"
#include "world/combo_system.h"

using namespace openusm::world::combat;
using openusm::retail_hash;
using openusm::world::combo::ComboMove;
using openusm::world::combo::ComboTable;

namespace {

HitVictim victim_at(std::uint32_t id, const Vec3& p, float radius) {
    HitVictim v;
    v.id = id;
    v.position = p;
    v.volumes.push_back(Sphere{p, radius});
    return v;
}

}  // namespace

// ---------------------------------------------------------------------------
// Hit window and sampling (0x472160 / 0x468330 / 0x468410).
// ---------------------------------------------------------------------------

OPENUSM_TEST(CombatHits, capsule_radius_is_half_the_mesh_sphere) {
    CHECK_TRUE(openusm::world::combat::capsule_hit_radius(1.2f) > 0.5999f &&
               openusm::world::combat::capsule_hit_radius(1.2f) < 0.6001f);
}

// 0x68A440: an upright hero, calves at 0.5 m, pelvis at 1, spine 1.1, head 1.7.
OPENUSM_TEST(CombatHits, the_heros_capsule_goes_from_his_calves_to_his_head) {
    const float base = 0.5f * 0.5f + 0.5f * 1.0f, end = 0.75f * 1.7f + 0.25f * 1.1f;
    CHECK_TRUE(std::abs(hero_capsule_hit_radius({-0.1f, 0.5f, 0}, {0.1f, 0.5f, 0}, {0, 1, 0}, {0, 1.7f, 0}, {0, 1.1f, 0}) -
                        (0.5f * (end - base) + 0.65f)) < 1e-5f);
}

OPENUSM_TEST(CombatHits, window_opens_on_attack_begin_and_closes_on_attack_end) {
    HitWindow w;
    CHECK_FALSE(w.open());
    w.attack_begin(retail_hash("hand_r"), {0, 1, 0});
    w.attack_begin(retail_hash("foot_l"), {0, 0, 0});
    w.attack_begin(retail_hash("hand_r"), {5, 5, 5});  // no duplicate check
    CHECK_EQ(w.nodes().size(), std::size_t{3});
    w.attack_end(retail_hash("hand_r"));  // erases the FIRST match
    CHECK_EQ(w.nodes().size(), std::size_t{2});
    CHECK_EQ(w.nodes()[0].node, retail_hash("foot_l"));
    CHECK_EQ(w.nodes()[1].previous[0], 5.0f);
    w.attack_end(retail_hash("missing"));  // no-op
    CHECK_EQ(w.nodes().size(), std::size_t{2});
    w.attack_end(retail_hash("foot_l"));
    w.attack_end(retail_hash("hand_r"));
    CHECK_FALSE(w.open());
}

OPENUSM_TEST(CombatHits, samples_add_midpoint_only_past_one_and_a_half_radius) {
    HitWindow w;
    w.attack_begin(1, {0, 0, 0});
    // Still: one sample, the current position.
    auto s = w.sample({{0, 0, 0}}, 0.7f);
    CHECK_EQ(s.size(), std::size_t{1});
    // Moved 1.0 m, below 1.5 r = 1.05: no midpoint.
    s = w.sample({{1.0f, 0, 0}}, 0.7f);
    CHECK_EQ(s.size(), std::size_t{1});
    CHECK_EQ(w.nodes()[0].previous[0], 1.0f);  // previous always updated
    // Moved 2 m: current, then the midpoint prev + (cur - prev) * 0.5.
    s = w.sample({{3.0f, 0, 0}}, 0.7f);
    CHECK_EQ(s.size(), std::size_t{2});
    CHECK_EQ(s[0][0], 3.0f);
    CHECK_EQ(s[1][0], 2.0f);
    CHECK_EQ(w.nodes()[0].previous[0], 3.0f);
    // Just past the limit (1.06 > 1.05) adds a midpoint.
    s = w.sample({{4.06f, 0, 0}}, 0.7f);
    CHECK_EQ(s.size(), std::size_t{2});
}

OPENUSM_TEST(CombatHits, samples_respect_the_cap) {
    HitWindow w;
    w.attack_begin(1, {0, 0, 0});
    w.attack_begin(2, {0, 0, 0});
    auto s = w.sample({{9, 0, 0}, {0, 9, 0}}, 0.3f, 3);
    CHECK_EQ(s.size(), std::size_t{3});  // cur1, mid1, cur2 (no room for mid2)
    CHECK_EQ(s[2][1], 9.0f);
    CHECK_EQ(w.nodes()[1].previous[1], 9.0f);  // still updated
    HitWindow one;
    one.attack_begin(1, {0, 0, 0});
    s = one.sample({{9, 0, 0}}, 0.3f, 1);
    CHECK_EQ(s.size(), std::size_t{1});
}

// ---------------------------------------------------------------------------
// Candidate test (0x468740 / 0x4685B0 / 0x447FC0).
// ---------------------------------------------------------------------------

OPENUSM_TEST(CombatHits, sphere_overlap_is_strict) {
    CHECK_TRUE(spheres_overlap({0, 0, 0}, 0.5f, {0.99f, 0, 0}, 0.5f));
    CHECK_FALSE(spheres_overlap({0, 0, 0}, 0.5f, {1.0f, 0, 0}, 0.5f));
}

OPENUSM_TEST(CombatHits, candidate_rejections_in_retail_order) {
    const float r = 0.7f;
    HitSet set;
    // a. broad phase: attacker-victim distance must be < r + 30.
    {
        const auto v = victim_at(7, {30.7f, 0, 0}, 0.5f);
        const auto t = test_hit_candidate({{30.7f, 0, 0}}, {0, 0, 0}, r, v, set);
        CHECK_FALSE(t.hit);
        CHECK_TRUE(t.reject == HitReject::OutOfBroadPhase);
    }
    // b. already in the hit set.
    {
        HitSet hit;
        hit.insert(7);
        const auto v = victim_at(7, {1, 0, 0}, 0.5f);
        const auto t = test_hit_candidate({{1, 0, 0}}, {0, 0, 0}, r, v, hit);
        CHECK_TRUE(t.reject == HitReject::AlreadyHit);
    }
    // c. nearest sample must be < r + 10 from the victim position.
    {
        const auto v = victim_at(7, {12.1f, 0, 0}, 50.0f);  // nearest 10.8 >= 10.7
        const auto t = test_hit_candidate({{1.3f, 0, 0}}, {0, 0, 0}, r, v, set);
        CHECK_TRUE(t.reject == HitReject::NoSampleNear);
        const auto none = test_hit_candidate({}, {0, 0, 0}, r, v, set);
        CHECK_TRUE(none.reject == HitReject::NoSampleNear);
    }
    // d. the sphere at the nearest sample must overlap a victim volume.
    {
        const auto v = victim_at(7, {2, 0, 0}, 0.5f);
        const auto miss = test_hit_candidate({{0.7f, 0, 0}}, {0, 0, 0}, r, v, set);  // 1.3 >= 1.2
        CHECK_TRUE(miss.reject == HitReject::NoOverlap);
        const auto hit = test_hit_candidate({{0.9f, 0, 0}}, {0, 0, 0}, r, v, set);  // 1.1 < 1.2
        CHECK_TRUE(hit.hit);
        CHECK_EQ(hit.hit_point[0], 0.9f);
    }
}

OPENUSM_TEST(CombatHits, nearest_sample_wins_and_first_wins_ties) {
    const auto v = victim_at(3, {0, 0, 0}, 0.4f);
    HitSet set;
    // The nearest sample decides: the far one would also overlap a big
    // compound volume, but only the nearest is tested.
    HitVictim compound;
    compound.id = 3;
    compound.position = {0, 0, 0};
    compound.volumes = {Sphere{{5, 0, 0}, 0.2f}};  // a child far from the origin
    const auto t = test_hit_candidate({{5, 0, 0}, {1, 0, 0}}, {0, 0, 0}, 0.3f, compound, set);
    CHECK_TRUE(t.reject == HitReject::NoOverlap);  // nearest is (1,0,0), not the child
    const auto tie = test_hit_candidate({{0.5f, 0, 0}, {-0.5f, 0, 0}}, {0, 0, 0}, 0.3f, v, set);
    CHECK_TRUE(tie.hit);
    CHECK_EQ(tie.sample_index, std::size_t{0});
    CHECK_EQ(tie.hit_point[0], 0.5f);
}

OPENUSM_TEST(CombatHits, check_for_hits_records_each_victim_once) {
    HitWindow w;
    HitSet set;
    std::vector<HitVictim> victims{victim_at(1, {0, 0, 0}, 0.5f),   // the attacker itself
                                   victim_at(2, {1, 0, 0}, 0.5f), victim_at(3, {9, 0, 0}, 0.5f)};
    // Window closed: nothing, even overlapping.
    auto hits = check_for_hits(w, {}, 1, {0, 0, 0}, 0.7f, victims, set);
    CHECK_TRUE(hits.empty());
    w.attack_begin(retail_hash("hand"), {0.8f, 0, 0});
    hits = check_for_hits(w, {{0.8f, 0, 0}}, 1, {0, 0, 0}, 0.7f, victims, set, 2u);
    CHECK_EQ(hits.size(), std::size_t{1});
    CHECK_EQ(hits[0].victim_index, std::size_t{1});
    CHECK_TRUE(hits[0].is_combat_target);
    CHECK_TRUE(set.contains(2));
    CHECK_FALSE(set.contains(1));
    // Same state, next frame: victim 2 is in the set.
    hits = check_for_hits(w, {{0.8f, 0, 0}}, 1, {0, 0, 0}, 0.7f, victims, set);
    CHECK_TRUE(hits.empty());
    set.reset();
    hits = check_for_hits(w, {{0.8f, 0, 0}}, 1, {0, 0, 0}, 0.7f, victims, set);
    CHECK_EQ(hits.size(), std::size_t{1});
    CHECK_FALSE(hits[0].is_combat_target);
}

OPENUSM_TEST(CombatHits, pedestrians_take_raw_damage_from_the_first_sample_in_reach) {
    std::vector<Pedestrian> peds(3);
    peds[0] = Pedestrian{10, {1.4f, 0, 0}, 5.0f, false, false};
    peds[1] = Pedestrian{11, {1.0f, 0, 0}, 5.0f, true, false};   // dead: skipped
    peds[2] = Pedestrian{12, {1.0f, 0, 1}, 5.0f, false, true};   // not eligible
    HitSet set;
    // reach = 0.75 + 0.7 = 1.45: the first sample (0,0,0) is 1.4 away.
    auto hits = check_pedestrian_hits({{0, 0, 0}, {1.4f, 0, 0}}, {0, 0, 0}, 0.7f, 5.0f, peds, set);
    CHECK_EQ(hits.size(), std::size_t{1});
    CHECK_EQ(hits[0].index, std::size_t{0});
    CHECK_EQ(hits[0].hit_point[0], 0.0f);
    CHECK_TRUE(hits[0].killed);  // 5 - 5 <= 0
    CHECK_EQ(peds[0].hit_points, 0.0f);
    CHECK_TRUE(peds[0].dead);
    CHECK_TRUE(set.contains(10));
    std::vector<Pedestrian> far{Pedestrian{20, {1.46f, 0, 0}, 5.0f, false, false}};
    CHECK_TRUE(check_pedestrian_hits({{0, 0, 0}}, {0, 0, 0}, 0.7f, 5.0f, far, set).empty());
}

// ---------------------------------------------------------------------------
// Reaction request (0x467700 / 0x454B60 / 0x454CE0 / 0x454E50 / 0x4677F0).
// ---------------------------------------------------------------------------

OPENUSM_TEST(CombatHits, hit_reaction_direction_defaults_to_victim_minus_attacker) {
    PendingReaction r;
    ReactionRequest q;
    q.category = retail_hash("Wounded_Left");
    q.attacker_category = retail_hash("Punch1");
    q.move_class = 3;
    q.attacker_id = 99;
    q.attacker_position = Vec3{0, 0, 0};
    q.victim_position = {3, 0, 4};
    q.frame_stamp = 1234;
    CHECK_TRUE(request_hit_reaction(r, q));
    CHECK_EQ(r.hit_category, retail_hash("Wounded_Left"));
    CHECK_EQ(r.hit_stamp, 1234);
    CHECK_EQ(r.attacker_id, std::uint32_t{99});
    CHECK_EQ(r.move_class, 3);
    CHECK_TRUE(std::fabs(r.direction[0] - 0.6f) < 1e-6f);
    CHECK_TRUE(std::fabs(r.direction[2] - 0.8f) < 1e-6f);
    // A given direction (>= 1e-4 squared) is kept as passed.
    PendingReaction r2;
    q.direction = {0, 1, 0};
    request_hit_reaction(r2, q);
    CHECK_EQ(r2.direction[1], 1.0f);
}

OPENUSM_TEST(CombatHits, hit_reaction_gates_and_payload_rule) {
    PendingReaction r;
    ReactionRequest q;
    q.category = 0;
    CHECK_FALSE(request_hit_reaction(r, q));  // empty string_hash
    q.category = retail_hash("Wounded_Right");
    q.force = false;
    r.hit_gate = true;
    CHECK_FALSE(request_hit_reaction(r, q));  // +0x82 blocks unforced
    q.force = true;
    CHECK_TRUE(request_hit_reaction(r, q));
    CHECK_TRUE(r.hit_latch);
    // A pending special request keeps its payload.
    PendingReaction s;
    s.special_stamp = 5;
    s.attacker_id = 42;
    q.attacker_id = 7;
    CHECK_TRUE(request_hit_reaction(s, q));
    CHECK_EQ(s.attacker_id, std::uint32_t{42});
    CHECK_EQ(s.hit_category, retail_hash("Wounded_Right"));
}

OPENUSM_TEST(CombatHits, clear_restores_defaults_only_without_special) {
    PendingReaction r;
    r.hit_stamp = 3;
    r.attacker_id = 9;
    r.move_class = 4;
    r.direction = {1, 0, 0};
    clear_hit_reaction(r);
    CHECK_EQ(r.hit_stamp, -1);
    CHECK_EQ(r.attacker_id, std::uint32_t{0});
    CHECK_EQ(r.move_class, kClearedMoveClass);
    CHECK_EQ(r.direction[2], 1.0f);
    PendingReaction s;
    s.special_stamp = 1;
    s.attacker_id = 9;
    clear_hit_reaction(s);
    CHECK_EQ(s.attacker_id, std::uint32_t{9});
}

OPENUSM_TEST(CombatHits, react_to_hit_base_branches) {
    HitReactionInput in;
    in.reaction = retail_hash("Wounded_Big_Right");
    in.attacker_category = retail_hash("Punch5");
    in.avoid_category = retail_hash("Dodge");
    in.move_class = 2;
    in.attacker_id = 5;
    in.attacker_position = Vec3{0, 0, 0};
    in.victim_position = {0, 0, 2};
    in.frame_stamp = 10;
    // Ordinary victim: the hit reaction stays pending, vt+0x128 returns false.
    PendingReaction a;
    auto out = react_to_hit(a, in);
    CHECK_TRUE(out.hit_requested);
    CHECK_TRUE(out.base == BaseReact::None);
    CHECK_FALSE(out.returned);
    CHECK_EQ(a.hit_stamp, 10);
    CHECK_EQ(a.hit_category, retail_hash("Wounded_Big_Right"));
    // Busy (+0x81): the hit request is cleared again.
    PendingReaction b;
    b.busy = true;
    out = react_to_hit(b, in);
    CHECK_TRUE(out.base == BaseReact::Busy);
    CHECK_TRUE(out.returned);
    CHECK_EQ(b.hit_stamp, -1);
    // The victim's ALS has the attacker's category: special request with the
    // avoid category, hit request cleared.
    PendingReaction c;
    in.victim_has_attacker_category = true;
    out = react_to_hit(c, in);
    CHECK_TRUE(out.base == BaseReact::Special);
    CHECK_EQ(c.hit_stamp, -1);
    CHECK_EQ(c.special_stamp, 10);
    CHECK_EQ(c.special_category, retail_hash("Dodge"));
    CHECK_EQ(c.attacker_id, std::uint32_t{5});
    // Venom's Feed_Loop on somebody with feed_reject_als_cat (Electro).
    PendingReaction d;
    in.victim_has_attacker_category = false;
    in.feed_reject_category = retail_hash("Feed_Reject");
    in.feed_burst_damage = 30.0f;
    CHECK_FALSE(react_to_hit(d, in).returned);  // another blow lands
    PendingReaction e;
    in.reaction = retail_hash("Feed_Loop_By_Venom");
    out = react_to_hit(e, in);
    CHECK_TRUE(out.base == BaseReact::FeedRejected);
    CHECK_TRUE(out.returned);
    CHECK_EQ(out.attacker_burst, 30.0f);
    CHECK_EQ(e.hit_stamp, -1);
    CHECK_EQ(e.special_category, retail_hash("Feed_Reject"));
    PendingReaction f;
    in.feed_reject_category = 0;
    CHECK_FALSE(react_to_hit(f, in).returned);
}

OPENUSM_TEST(CombatHits, orientated_react_faces_against_params_55_57) {
    const auto f = orientated_react_facing(1.0f, 0.0f);
    CHECK_TRUE(f.has_value());
    CHECK_EQ((*f)[0], -1.0f);
    CHECK_EQ((*f)[1], 0.0f);
    const auto g = orientated_react_facing(0.0f, -2.0f);
    CHECK_TRUE(g.has_value());
    CHECK_EQ((*g)[2], 1.0f);
    CHECK_FALSE(orientated_react_facing(0.0f, 0.0f).has_value());
}

OPENUSM_TEST(CombatHits, normalize_and_subdual_predicate) {
    const auto n = retail_normalize({0, 3, 4});
    CHECK_TRUE(std::fabs(n[1] - 0.6f) < 1e-6f);
    const auto tiny = retail_normalize({1e-6f, 0, 0});  // 1e-12 <= 1e-10: unchanged
    CHECK_EQ(tiny[0], 1e-6f);
    CHECK_TRUE(subdual_defeat(0.1f, 0.0f));
    CHECK_FALSE(subdual_defeat(0.0f, 0.0f));
    CHECK_FALSE(subdual_defeat(0.1f, 1.0f));
}

// ---------------------------------------------------------------------------
// Corpus: the hit radius and the reaction fields of the retail moves.
// ---------------------------------------------------------------------------

namespace {

std::optional<ComboTable> load_moves(const std::string& root, const char* pack, const char* actor) {
    const auto bytes = openusm::fs::read_file(root + "/" + pack);
    if (!bytes) return std::nullopt;
    const auto dir = openusm::format::parse_pcpack_directory(bytes->data(), bytes->size());
    if (!dir) return std::nullopt;
    for (const auto& row : dir->generic_entries) {
        if (row.name_hash != retail_hash(actor) || row.key_type != 56 || row.payload_size == 0) continue;
        const auto view = openusm::format::pcpack_payload_view(bytes->data(), bytes->size(), row);
        if (!view) continue;
        const auto ai = openusm::format::parse_base_ai(view->data, view->size);
        if (!ai || !ai->combo) continue;
        auto table = openusm::world::combo::decode_combo_table(view->data, view->size, *ai->combo);
        if (table) return std::move(*table);
    }
    return std::nullopt;
}

}  // namespace

OPENUSM_TEST(CombatHitsCorpus, hero_hit_radius) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the hero combo moves");
    struct Hero {
        const char* pack;
        const char* actor;
    };
    for (const auto hero : {Hero{"ULTIMATE_SPIDERMAN.PCPACK", "Spidey"}, Hero{"VENOM.PCPACK", "VENOM"}}) {
        const auto table = load_moves(root, hero.pack, hero.actor);
        CHECK_MSG(table.has_value(), hero.actor);
        if (!table) continue;
        std::map<float, std::size_t> radii;
        for (const auto& m : table->moves) ++radii[hit_radius(m)];
        std::string line;
        for (const auto& [r, n] : radii) line += " " + std::to_string(r) + "x" + std::to_string(n);
        std::printf("    [hits] %-6s %zu moves, results.field_3c:%s\n", hero.actor, table->moves.size(), line.c_str());
        CHECK_TRUE(!table->moves.empty());
        if (std::string(hero.actor) == "Spidey") {  // measured: 41 x 0.7, 11 x 0.3 (ctor default)
            CHECK_EQ(radii.size(), std::size_t{2});
            CHECK_EQ(radii[0.7f], std::size_t{41});
            CHECK_EQ(radii[kRetailRadiusDefault], std::size_t{11});
        }
        for (const auto& m : table->moves) CHECK_MSG(hit_radius(m) >= 0.0f, hero.actor);
    }
    // Spider-Man's punches and kicks all carry 0.7 (the retail data).
    const auto spidey = load_moves(root, "ULTIMATE_SPIDERMAN.PCPACK", "Spidey");
    CHECK_TRUE(spidey.has_value());
    if (!spidey) return;
    std::size_t checked = 0;
    for (const char* c : {"Punch1", "Punch2", "Punch3", "Punch4", "Punch5", "Kick1", "Kick2", "Kick3", "Kick4", "Kick5"}) {
        for (const auto& m : spidey->moves) {
            if (m.category_hash != retail_hash(c)) continue;
            CHECK_MSG(hit_radius(m) == 0.7f, c);
            // The reaction input carries the move's own fields.
            const auto in = reaction_input_for(m, 1, {0, 0, 0}, {0, 0, 1}, 0);
            CHECK_EQ(in.reaction, m.results_field_8);
            CHECK_EQ(in.avoid_category, m.results_field_c);
            CHECK_EQ(in.move_class, m.move_class);
            ++checked;
        }
    }
    CHECK_TRUE(checked >= 10);
}

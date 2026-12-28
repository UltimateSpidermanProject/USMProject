// Tests for engine/world/als_machine: the PC ".ALS" (generic key_type 3)
// reader and the retail ALS state machine.
//
// Synthetic cases build mash images word by word in the retail unmash order;
// they test the software, never the format. Corpus cases (OPENUSM_CORPUS) walk
// every ALS row and drive real Venom and Spider-Man transitions.

#include <cfloat>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "test_harness.h"
#include "world/als_machine.h"
#include "world/als_params.h"

using namespace openusm::world::als;
using openusm::retail_hash;

namespace {

constexpr std::uint32_t kVecFlags = 0xCDCDCD01u;

struct Image {
    std::vector<std::uint32_t> w;
    void put(std::uint32_t v) { w.push_back(v); }
    void f(float v) { std::uint32_t b; std::memcpy(&b, &v, 4); w.push_back(b); }
    void vec(std::uint32_t n) { put(0); put(n); put(n ? 1u : 0u); put(n); put(kVecFlags); }
    void ptrs(std::uint32_t n) { for (std::uint32_t i = 0; i < n; ++i) put(0); }
    std::vector<std::uint8_t> bytes() const {
        std::vector<std::uint8_t> out(w.size() * 4);
        std::memcpy(out.data(), w.data(), out.size());
        return out;
    }
};

// One implicit rule with one filter (param, min, max) and a TRANSITION action.
void implicit_rule(Image& im, std::uint32_t param, float lo, float hi, std::uint32_t dest) {
    im.vec(1);           // filters
    im.put(0); im.put(0); im.put(dest);  // rule_action: TRANSITION, no list
    im.put(0);           // post_action token
    im.ptrs(1);          // filter pointer array
    im.put(param); im.f(lo); im.f(hi);
}

void base_state(Image& im, std::uint32_t id, std::uint32_t cat, std::uint32_t flags,
                std::uint32_t anim, int rules) {
    im.put(kBaseLayerScriptedState); im.put(id); im.put(cat); im.put(0xCDCD0000u | flags);
    im.put(0); im.put(anim);
    im.put(0); im.put(0); im.put(0); im.put(0);  // trans group ints
    im.vec(static_cast<std::uint32_t>(rules));   // implicit
    im.vec(0);                                   // explicit
    im.put(0);                                   // layer rules token
    im.put(0x20A);                               // +0x54
}

// Minimal image: no layers, a base machine with two states and one category,
// A -(clip end)-> B, B -(param 7 in [2,3])-> A.
std::vector<std::uint8_t> two_state_image() {
    Image im;
    im.vec(0); im.put(1); im.put(0);  // root: layers, sm token, no meta table
    im.put(kStateMachineShared); im.vec(2); im.vec(1); im.vec(0);
    im.ptrs(2);
    base_state(im, 0xA, 0xC, 0x40, 0xAA, 1);
    im.ptrs(1);
    implicit_rule(im, kParamClipFramesLeft, -FLT_MAX, 0.0f, 0xB);
    base_state(im, 0xB, 0xC, 0x40, 0xBB, 1);
    im.ptrs(1);
    implicit_rule(im, 7, 2.0f, 3.0f, 0xA);
    im.ptrs(1);
    im.put(kScriptedCategory); im.put(0xC); im.put(0xCDCD0000u); im.put(0);
    im.put(0xA); im.put(0);                // default state, force default
    im.vec(0);                             // force conditions
    im.put(0); im.put(0); im.put(0); im.put(0);  // trans group ints
    im.vec(0); im.vec(0); im.vec(0);       // implicit, explicit, incoming
    im.put(0);                             // layer rules token
    return im.bytes();
}

}  // namespace

OPENUSM_TEST(AlsFormat, synthetic_image_walks_to_exact_end) {
    const auto bytes = two_state_image();
    const auto r = parse_als(bytes.data(), bytes.size());
    CHECK_OK(r, "minimal synthetic ALS");
    CHECK_TRUE(r->base.has_value());
    CHECK_EQ(r->base->states.size(), std::size_t{2});
    CHECK_EQ(r->base->categories.size(), std::size_t{1});
    CHECK_EQ(r->base->states[0].implicit_rules.size(), std::size_t{1});
    CHECK_EQ(r->base->states[0].implicit_rules[0].filters[0].param_id, kParamClipFramesLeft);
    CHECK_EQ(r->base->states[1].implicit_rules[0].action.dest, 0xAu);
    CHECK_EQ(r->base->states[0].base_layer_field_54, 0x20Au);
    CHECK_EQ(r->base->categories[0].default_state, 0xAu);
    CHECK_FALSE(r->has_meta_table);
}

OPENUSM_TEST(AlsFormat, rejects_truncation_trailing_bytes_and_unknown_class) {
    auto bytes = two_state_image();
    const auto truncated = parse_als(bytes.data(), bytes.size() - 4);
    CHECK_FALSE(truncated.has_value());
    auto longer = bytes;
    longer.resize(longer.size() + 4, 0);
    const auto trailing = parse_als(longer.data(), longer.size());
    CHECK_FALSE(trailing.has_value());
    // The base machine's class id sits at 0x1C.
    auto bad = bytes;
    if (bad.size() > 0x1C) bad[0x1C] = 0x99;
    const auto unknown = parse_als(bad.data(), bad.size());
    CHECK_FALSE(unknown.has_value());
}

OPENUSM_TEST(AlsRuntime, clip_end_and_param_window_drive_transitions) {
    const auto bytes = two_state_image();
    const auto r = parse_als(bytes.data(), bytes.size());
    CHECK_OK(r, "minimal synthetic ALS");
    AnimationLogicSystem als(&*r);
    als.clip_duration = [](std::uint32_t) { return std::optional<float>(0.5f); };
    // set_active (PC 0x49F9B0) does not play a clip, and internal 104 reads
    // 0 while no clip handle is valid (PC 0x49DDF5) -- so the next pass takes
    // A's clip-end rule at once. This is the retail order, kept literally.
    als.set_active(0xA);
    CHECK_TRUE(als.base().is_active());
    als.frame_advance(0.0f);
    CHECK_EQ(als.base().current_state()->id, 0xBu);
    // A forced state is processed BEFORE play_new_animations in the same
    // pass, so its clip is valid by the next implicit check.
    als.base().force_als_state(0xA);
    als.frame_advance(0.2f);
    CHECK_EQ(als.base().current_state()->id, 0xAu);
    CHECK_TRUE(als.base().clip().started);
    CHECK_EQ(als.base().clip().anim, 0xAAu);
    als.frame_advance(0.2f);
    CHECK_FALSE(als.base().clip().started);
    CHECK_EQ(als.base().current_state()->id, 0xAu);
    als.frame_advance(0.2f);  // 0.4 of 0.5 s before this pass: stays
    CHECK_EQ(als.base().current_state()->id, 0xAu);
    als.frame_advance(0.2f);  // clip time 0.6 > 0.5 before this pass
    CHECK_EQ(als.base().current_state()->id, 0xBu);
    CHECK_TRUE(als.base().clip().started);
    CHECK_EQ(als.base().clip().anim, 0xBBu);
    CHECK_EQ(als.base().previous_state()->id, 0xAu);
    // Outside the window: stays.
    als.base().set_desired_param(7, 5.0f);
    als.frame_advance(0.02f);
    als.frame_advance(0.02f);
    CHECK_EQ(als.base().current_state()->id, 0xBu);
    // Two writes in one frame: the last one is the value (0x49E1D0).
    als.base().set_desired_param(7, 2.5f);
    als.base().set_desired_param(7, 5.0f);
    float seen = 0;
    CHECK_TRUE(als.base().has_external_param(7, seen));
    CHECK_EQ(seen, 5.0f);
    als.frame_advance(0.02f);
    als.frame_advance(0.02f);
    CHECK_EQ(als.base().current_state()->id, 0xBu);
    // Inside [2,3]: latched by update_pending_params, read next pass.
    als.base().set_desired_param(7, 2.5f);
    als.frame_advance(0.02f);
    als.frame_advance(0.02f);
    CHECK_EQ(als.base().current_state()->id, 0xAu);
}

OPENUSM_TEST(AlsRuntime, filter_bounds_are_inclusive_and_missing_params_read_zero) {
    AlsResource res;
    StateMachineData sm;
    State s;
    s.id = 1;
    Rule rule;
    rule.filters.push_back({5, 0.0f, 0.0f});
    s.implicit_rules.push_back(rule);
    sm.states.push_back(s);
    res.base = sm;
    AnimationLogicSystem als(&res);
    als.set_active(1);
    StateMachine& m = als.base();
    CHECK_TRUE(can_transition(rule, als, m));  // param 5 absent -> 0.0 in [0,0]
    rule.filters[0] = {5, 0.0f, -1.0f};
    CHECK_FALSE(can_transition(rule, als, m));
    als.internal_param = [](std::uint32_t id) -> std::optional<float> {
        return id == 95 ? std::optional<float>(-6.0f) : std::nullopt;
    };
    Rule internal;
    internal.filters.push_back({95, -FLT_MAX, -5.0001f});
    CHECK_TRUE(can_transition(internal, als, m));
}

OPENUSM_TEST(AlsRuntime, weighted_destination_uses_supplied_rand) {
    AlsResource res;
    res.base = StateMachineData{};
    AnimationLogicSystem als(&res);
    RuleAction a;
    a.has_destinations = true;
    a.destinations = {{10, 0.25f}, {20, 0.75f}};
    als.rand = [] { return 0; };
    CHECK_EQ(als.get_dest(a), 10u);
    als.rand = [] { return 32767; };
    CHECK_EQ(als.get_dest(a), 20u);
    a.has_destinations = false;
    a.dest = 99;
    CHECK_EQ(als.get_dest(a), 99u);
}

OPENUSM_TEST(AlsRuntime, category_force_and_category_request) {
    AlsResource res;
    StateMachineData sm;
    State a; a.id = 1; a.category = 100;
    State b; b.id = 2; b.category = 200;
    State c; c.id = 3; c.category = 200;
    sm.states = {a, b, c};
    Category k1; k1.id = 100;
    Category k2; k2.id = 200; k2.flags = 2;  // forced
    k2.force_default = 3;
    k2.force_conditions.push_back({1, 1, 2});  // byte0 != 0: match state id 1 -> 2
    sm.categories = {k1, k2};
    res.base = sm;
    AnimationLogicSystem als(&res);
    als.set_active(1);
    als.frame_advance(0.0f);
    als.base().request_category_transition(200);
    als.frame_advance(0.0f);
    CHECK_EQ(als.base().current_state()->id, 2u);
    als.base().request_category_transition(200);
    als.frame_advance(0.0f);
    CHECK_EQ(als.base().current_state()->id, 3u);  // no condition matched -> default
    als.base().force_als_state(1);
    als.frame_advance(0.0f);
    CHECK_EQ(als.base().current_state()->id, 1u);
}

// ---------------------------------------------------------------------------
// Corpus
// ---------------------------------------------------------------------------
namespace {

struct Loaded {
    std::vector<std::uint8_t> bytes;
    std::vector<std::pair<std::uint32_t, std::vector<std::uint8_t>>> rows;
};

Loaded load_pack(const std::string& path) {
    Loaded out;
    auto bytes = openusm::fs::read_file(path);
    if (!bytes) return out;
    out.bytes = std::move(*bytes);
    const auto dir = openusm::format::parse_pcpack_directory(out.bytes.data(), out.bytes.size());
    if (!dir) return out;
    for (const auto& row : dir->generic_entries) {
        if (row.key_type != kAlsKeyType || row.payload_size == 0) continue;
        const auto v = openusm::format::pcpack_payload_view(out.bytes.data(), out.bytes.size(), row);
        if (!v) continue;
        out.rows.emplace_back(row.name_hash, std::vector<std::uint8_t>(v->data, v->data + v->size));
    }
    return out;
}

}  // namespace

OPENUSM_TEST(AlsCorpus, every_als_row_walks_to_the_exact_end) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (root == nullptr || *root == '\0') SKIP_AT("set OPENUSM_CORPUS for ALS evidence");
    const auto files = openusm::fs::list_directory(root);
    CHECK_OK(files, "corpus directory");
    std::size_t packs = 0, rows = 0, parsed = 0, tables = 0, machines = 0, sorted = 0;
    std::size_t states = 0, categories = 0;
    for (const auto& f : *files) {
        if (f.is_directory || openusm::fs::extension_of(f.path) != ".PCPACK") continue;
        ++packs;
        const auto pack = load_pack(f.path);
        for (const auto& row : pack.rows) {
            ++rows;
            const auto r = parse_als(row.second.data(), row.second.size());
            if (!r) {
                std::printf("ALS failed: %s %08X %s\n", f.path.c_str(), row.first,
                            openusm::to_string(r.error()));
                continue;
            }
            ++parsed;
            if (r->has_meta_table) ++tables;
            const auto count = [&](const StateMachineData& m) {
                ++machines;
                states += m.states.size();
                categories += m.categories.size();
                bool ok = true;
                for (std::size_t i = 1; i < m.categories.size(); ++i)
                    ok = ok && m.categories[i - 1].id < m.categories[i].id;
                if (ok) ++sorted;
            };
            if (r->base) count(*r->base);
            for (const auto& l : r->layers) count(l);
        }
    }
    std::printf("ALS corpus: packs=%zu rows=%zu parsed=%zu tables=%zu machines=%zu "
                "sorted=%zu states=%zu categories=%zu\n",
                packs, rows, parsed, tables, machines, sorted, states, categories);
    CHECK_EQ(packs, std::size_t{618});
    CHECK_EQ(rows, std::size_t{245});  // positive control: the directory count
    CHECK_EQ(parsed, rows);
    CHECK_EQ(tables, std::size_t{147});
    CHECK_EQ(machines, std::size_t{340});
    CHECK_EQ(sorted, machines);
    CHECK_EQ(states, std::size_t{24458 + 159});
    CHECK_EQ(categories, std::size_t{14368});
}

namespace {

const std::vector<std::uint8_t>* row_of(const Loaded& p, std::uint32_t hash) {
    for (const auto& r : p.rows)
        if (r.first == hash) return &r.second;
    return nullptr;
}

}  // namespace

OPENUSM_TEST(AlsCorpus, venom_combat_entries_use_actor_axes_and_clip_phase) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for ALS evidence");
    const auto pack = load_pack(std::string(root) + "/VENOM.PCPACK");
    const auto* bytes = row_of(pack, retail_hash("VENOM"));
    CHECK_TRUE(bytes != nullptr);
    const auto r = parse_als(bytes->data(), bytes->size());
    CHECK_OK(r, "Venom ALS");
    namespace ap = openusm::world::als_params;
    ap::InternalInputs input;
    const auto enter = [&](AnimationLogicSystem& als, const char* category) {
        ap::bind_internal_params(als, &input);
        als.set_active(retail_hash("idle"));
        als.frame_advance(0);
        als.base().request_category_transition(retail_hash(category));
        als.frame_advance(0);
        CHECK_TRUE(als.base().current_state() != nullptr);
        CHECK_EQ(als.base().current_state()->category, retail_hash(category));
    };
    for (bool loco : {false, true}) {
        AnimationLogicSystem als(&*r);
        enter(als, loco ? "Loco_Combat_Jump" : "Combat_Jump");
        CHECK_EQ(als.base().clip().anim, retail_hash("vencombatjmp"));
        const auto first = als.base().current_state()->id;
        input.clip = {true, 0.5f, 1.0f, false};  // normalized test clock
        als.frame_advance(0);
        CHECK_EQ(als.base().current_state()->id, first);
        input.clip.time = 0.5001f;
        als.frame_advance(0);
        if (loco) {
            CHECK_EQ(als.base().current_state()->id, retail_hash("CombatJump"));
            als.frame_advance(0);
        }
        CHECK_EQ(als.base().current_state()->id, retail_hash("JumpToFly"));
        input = {};
    }
    struct Orientation { float z_y, x_y; const char* clip; };
    const Orientation directions[] = {{1,0,"vencrwl2bounceup"}, {-1,0,"vencrwl2bouncedw"},
        {0,1,"vencrwl2bouncert"}, {0,-1,"vencrwl2bouncelt"}, {0.6f,0.8f,"vencrwl2bounceup"}};
    for (bool claw : {true, false}) for (const auto& d : directions) {
        AnimationLogicSystem als(&*r);
        input.z_axis[1] = d.z_y;
        input.x_axis[1] = d.x_y;
        enter(als, claw ? "Crawl_2_Flying_Claw" : "Crawl_2_Flying_Tent");
        CHECK_EQ(als.base().clip().anim, retail_hash(d.clip));
        CHECK_EQ(als.base().current_state()->base_layer_field_54, 0x211u);
        als.clip_duration = [](std::uint32_t) { return std::optional<float>(1.0f); };
        als.frame_advance(1);
        CHECK_EQ(als.base().clip().anim, retail_hash(d.clip));
        als.frame_advance(0);
        CHECK_EQ(als.base().clip().anim, retail_hash(claw ? "venairrake" : "venaerialflail"));
    }
    AnimationLogicSystem miss(&*r);
    enter(miss, "Grab_Out_of_Range");
    CHECK_EQ(miss.base().clip().anim, retail_hash("vengrabmiss"));
    const auto* failed = miss.base().find_state(retail_hash("Grab3Failed"));
    CHECK_TRUE(failed != nullptr);
    CHECK_EQ(failed->anim, retail_hash("vengrab_inmiss"));
}

OPENUSM_TEST(AlsCorpus, venom_grab_failure_uses_reaction_and_clip_phase) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for grab reactions");
    const auto pack = load_pack(std::string(root) + "/VENOM.PCPACK");
    const auto* bytes = row_of(pack, retail_hash("VENOM"));
    CHECK_TRUE(bytes != nullptr);
    const auto r = parse_als(bytes->data(), bytes->size());
    CHECK_OK(r, "Venom ALS");
    namespace ap = openusm::world::als_params;
    const auto verify = [&](const char* from, float phase, float reaction, const char* to, const char* clip) {
        AnimationLogicSystem als(&*r);
        als.set_active(retail_hash(from));
        CHECK_TRUE(als.base().current_state() != nullptr);
        CHECK_EQ(als.base().current_state()->base_layer_field_54, 0x1F0u);
        als.clip_duration = [](std::uint32_t) { return std::optional<float>(1.0f); };
        // Seed the controller before evaluating the category's 104 <= 0
        // fallback. A bare set_active has no valid clip yet.
        als.base().force_als_state(retail_hash(from));
        als.frame_advance(phase);
        als.internal_param = [phase](std::uint32_t id) -> std::optional<float> {
            if (id == ap::kClipPhase) return phase;
            return std::nullopt;
        };
        als.base().set_desired_param(ap::kReaction,reaction);
        als.frame_advance(0);
        CHECK_TRUE(als.base().current_state() != nullptr);
        CHECK_EQ(als.base().current_state()->id, retail_hash(to));
        CHECK_EQ(als.base().clip().anim, retail_hash(clip));
    };
    verify("Grab1Start",0.4999f,1,"Grab1Failed","vengrabmiss");
    verify("Grab1Start",0.5f,1,"Grab1Start","venbacksnap");
    verify("Grab1Start",0.1f,2,"Grab1Start","venbacksnap");
    verify("Grab3Start",0.8f,1,"Grab3Failed","vengrab_inmiss");
    verify("Grab3Start",0.1f,2,"Grab3Start","vengrab_in");
    verify("Grab3Start",0.1f,0,"Grab3Start","vengrab_in");
}

OPENUSM_TEST(AlsCorpus, pedestrian_feed_ends_in_subdued_state) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for pedestrian reactions");
    const auto pack = load_pack(std::string(root) + "/CITY_ARENA.PCPACK");
    for (const auto* identity : {"ped_male","ped_fem"}) {
        const auto* bytes = row_of(pack,retail_hash(identity));
        CHECK_TRUE(bytes != nullptr);
        const auto r = parse_als(bytes->data(),bytes->size());
        CHECK_OK(r,"Pedestrian ALS");
        AnimationLogicSystem als(&*r);
        const auto start = retail_hash("FdFeedCloseStartByVen");
        als.set_active(start);
        als.base().force_als_state(start);
        als.clip_duration = [](std::uint32_t) { return std::optional<float>(1.0f); };
        float phase = 0;
        als.internal_param = [&](std::uint32_t id) -> std::optional<float> {
            if (id == openusm::world::als_params::kClipPhase) return phase;
            return std::nullopt;
        };
        const auto expect = [&](const char* state, const char* clip) {
            als.frame_advance(0);
            CHECK_TRUE(als.base().current_state() != nullptr);
            CHECK_EQ(als.base().current_state()->id,retail_hash(state));
            CHECK_EQ(als.base().clip().anim,retail_hash(clip));
        };
        expect("FdFeedCloseStartByVen","pedtl_biteswallowven");
        als.frame_advance(1);
        expect("FdFeedCloseLoopByVen","pedtl_feedloopven");
        phase = 1;
        expect("FdFeedCloseLoopByVen","pedtl_feedloopven");
        phase = 1.0001f;
        expect("FdFeedCloseEndByVen","pedtl_feedreleaseven");
        als.frame_advance(1);
        expect("subdued_state","pedtl_ejectloop");
    }
}

OPENUSM_TEST(AlsCorpus, venom_super_jump_walks_launch_flight_and_landing) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (root == nullptr || *root == '\0') SKIP_AT("set OPENUSM_CORPUS for ALS evidence");
    const auto pack = load_pack(std::string(root) + "/VENOM.PCPACK");
    const auto* bytes = row_of(pack, 0x08909065u);
    CHECK_MSG(bytes != nullptr, "VENOM.PCPACK ALS row 08909065");
    if (bytes == nullptr) return;
    const auto r = parse_als(bytes->data(), bytes->size());
    CHECK_OK(r, "Venom ALS");
    CHECK_EQ(r->base->states.size(), std::size_t{243});
    CHECK_EQ(r->base->categories.size(), std::size_t{123});
    CHECK_EQ(r->base->trans_groups.size(), std::size_t{8});
    CHECK_EQ(r->layers.size(), std::size_t{1});
    CHECK_EQ(r->meta_anims.size(), std::size_t{7});

    AnimationLogicSystem als(&*r);
    als.clip_duration = [](std::uint32_t) { return std::optional<float>(0.5f); };
    // set_active does not start a clip (PC 0x4A6400 plays on the next pass),
    // so the launch is entered the way gameplay enters it: a forced state.
    als.set_active(retail_hash("SuperJumpLaunch"));
    als.base().force_als_state(retail_hash("SuperJumpLaunch"));
    const auto airborne = [&](float above) {
        als.base().set_desired_param(69, 0.0f);   // VENOM ALS data: fall distance window
        als.base().set_desired_param(70, above);  // and height window of trans group 1
    };
    const auto run = [&](int limit) {
        const auto start = als.base().current_state();
        int frames = 0;
        while (frames < limit && als.base().current_state() == start) {
            airborne(100.0f);
            als.frame_advance(1.0f / 30.0f);
            ++frames;
        }
        return frames;
    };
    airborne(100.0f);
    als.frame_advance(1.0f / 30.0f);
    CHECK_EQ(als.base().current_state()->id, retail_hash("SuperJumpLaunch"));
    CHECK_EQ(als.base().clip().anim, retail_hash("venbigjmplch"));
    const int launch = run(40);
    std::printf("Venom: launch frames=%d state=%08X\n", launch, als.base().current_state()->id);
    CHECK_EQ(als.base().current_state()->id, retail_hash("BigJumpToFly"));
    CHECK_TRUE(launch >= 14 && launch <= 17);  // 0.5 s clip at 30 Hz
    CHECK_EQ(als.base().clip().anim, retail_hash("venbigjmp2fly"));
    CHECK_TRUE(als.base().clip().started);
    run(40);
    CHECK_EQ(als.base().current_state()->id, retail_hash("BigJumpFly"));
    CHECK_EQ(als.base().clip().anim, retail_hash("venbigjmpfly"));
    // BigJumpFly has no rules of its own; it holds while high above ground.
    CHECK_EQ(run(30), 30);
    CHECK_EQ(als.base().current_state()->id, retail_hash("BigJumpFly"));
    // Its category's trans group 1 lands when 69 >= 20 and 70 in [0, 4].
    als.base().set_desired_param(69, 25.0f);
    als.base().set_desired_param(70, 2.0f);
    als.frame_advance(1.0f / 30.0f);
    als.frame_advance(1.0f / 30.0f);
    CHECK_EQ(als.base().current_state()->id, retail_hash("BigJmpLand"));
    CHECK_EQ(als.base().clip().anim, retail_hash("venbigjmplnd"));
    CHECK_EQ(als.base().previous_state()->id, retail_hash("BigJumpFly"));
}

OPENUSM_TEST(AlsCorpus, spiderman_jump_launch_reaches_jump_to_fly) {
    const auto* root = std::getenv("OPENUSM_CORPUS");
    if (root == nullptr || *root == '\0') SKIP_AT("set OPENUSM_CORPUS for ALS evidence");
    const auto pack = load_pack(std::string(root) + "/ULTIMATE_SPIDERMAN.PCPACK");
    const auto* bytes = row_of(pack, 0x1189AB87u);
    CHECK_MSG(bytes != nullptr, "ULTIMATE_SPIDERMAN.PCPACK ALS row 1189AB87");
    if (bytes == nullptr) return;
    const auto r = parse_als(bytes->data(), bytes->size());
    CHECK_OK(r, "Spider-Man ALS");
    CHECK_EQ(r->base->states.size(), std::size_t{299});
    AnimationLogicSystem als(&*r);
    als.clip_duration = [](std::uint32_t) { return std::optional<float>(0.4f); };
    float internal95 = 0.0f;
    als.internal_param = [&](std::uint32_t id) -> std::optional<float> {
        if (id == 95) return internal95;
        return std::nullopt;
    };
    als.set_active(retail_hash("JumpLaunch"));
    als.base().force_als_state(retail_hash("JumpLaunch"));
    als.frame_advance(1.0f / 30.0f);
    CHECK_EQ(als.base().clip().anim, retail_hash("usmjmp2lch"));
    int frames = 0;
    while (frames < 40 && als.base().current_state()->id == retail_hash("JumpLaunch")) {
        als.frame_advance(1.0f / 30.0f);
        ++frames;
    }
    std::printf("Spider-Man: launch frames=%d state=%08X\n", frames, als.base().current_state()->id);
    CHECK_EQ(als.base().current_state()->id, retail_hash("JumpToFly"));
    CHECK_EQ(als.base().clip().anim, retail_hash("usmjmp2fly"));
    // JumpToFly's first implicit rule fires on internal 95 <= -5.0001; state
    // rules run before the category's.
    internal95 = -10.0f;
    als.frame_advance(1.0f / 30.0f);
    CHECK_EQ(als.base().current_state()->id, 0xD67A141Du);
}

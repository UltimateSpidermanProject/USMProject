// world/held_pose: what a script has somebody play, by his own machine.
#include <algorithm>
#include <cstdlib>
#include <initializer_list>
#include <memory>
#include <string>
#include <utility>

#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "test_harness.h"
#include "world/ai_team.h"
#include "world/held_pose.h"

using namespace openusm;
using namespace openusm::world;

namespace {

als::State state(const char* id, const char* category, const char* anim, const char* then = nullptr) {
    als::State s;
    s.id = retail_hash(id);
    s.category = retail_hash(category);
    s.anim = retail_hash(anim);
    if (then) {  // "the clip ended"
        als::Rule rule;
        rule.filters.push_back({104, -3.40282e+38f, 0.0f});
        rule.action.dest = retail_hash(then);
        s.implicit_rules.push_back(rule);
    }
    return s;
}

als::Category category(const char* id, const char* entered, std::initializer_list<std::pair<const char*, const char*>> asked) {
    als::Category c;
    c.id = retail_hash(id);
    if (entered) {
        als::Rule rule;
        rule.action.dest = retail_hash(entered);
        c.incoming_rules.push_back(rule);
    }
    for (const auto& [signal, dest] : asked) {
        als::Rule rule;
        rule.signal = retail_hash(signal);
        rule.action.dest = retail_hash(dest);
        c.explicit_rules.push_back(rule);
    }
    return c;
}

// The rows of GMU_WOMAN (S07_TAM3_PACK) the rescues use.
std::shared_ptr<const als::AlsResource> woman() {
    als::StateMachineData m;
    m.states = {state("idle", "Idle_Walk_Run", "stand"),
                state("Pinned_Idle_State", "Pinned_Struggle", "pinned"),
                state("Crawl_Out_State", "Crawl_Out", "crawl", "idle"),
                state("TraumaSit_State", "TraumaSit", "sit", "TraumaSit_Idle_State"),
                state("TraumaSit_Idle_State", "TraumaSit", "seated", "TraumaSit_Idle_State")};
    m.categories = {category("Idle_Walk_Run", "idle", {}),
                    category("Pinned_Struggle", "Pinned_Idle_State", {{"Idle_Walk_Run", "Crawl_Out_State"}, {"Crawl_Out", "Crawl_Out_State"}}),
                    category("Crawl_Out", nullptr, {{"Idle_Walk_Run", "idle"}}),
                    category("TraumaSit", "TraumaSit_State", {})};
    std::sort(m.categories.begin(), m.categories.end(), [](const auto& a, const auto& b) { return a.id < b.id; });
    als::AlsResource out;
    out.base = std::move(m);
    return std::make_shared<const als::AlsResource>(std::move(out));
}

std::optional<float> two_seconds(std::uint32_t) { return 2.0f; }

}  // namespace

OPENUSM_TEST(HeldPose, who_sits_down_stays_seated) {
    HeldPose pose(woman(), two_seconds);
    CHECK_TRUE(!pose.step("", 0.1f));
    auto now = pose.step("TraumaSit", 0.1f);
    CHECK_TRUE(now && now->anim == retail_hash("sit"));
    for (int i = 0; i < 25; ++i) now = pose.step("TraumaSit", 0.1f);
    for (int i = 0; i < 60; ++i) {
        now = pose.step("TraumaSit", 0.1f);
        CHECK_TRUE(now && now->anim == retail_hash("seated"));
    }
    CHECK_TRUE(!pose.step("", 0.1f));  // no rule of his own: he stands at once
}

OPENUSM_TEST(HeldPose, who_is_pinned_crawls_out_before_he_walks) {
    HeldPose pose(woman(), two_seconds);
    auto now = pose.step("Pinned_Struggle", 0.1f);
    CHECK_TRUE(now && now->anim == retail_hash("pinned"));
    for (int i = 0; i < 19; ++i) {
        now = pose.step("", 0.1f);
        CHECK_TRUE(now && now->anim == retail_hash("crawl"));
    }
    for (int i = 0; i < 3; ++i) now = pose.step("", 0.1f);
    CHECK_TRUE(!now);
}

OPENUSM_TEST(HeldPose, what_his_machine_does_not_know_is_refused) {
    HeldPose pose(woman(), two_seconds);
    CHECK_TRUE(!pose.step("Crawl_Out", 0.1f));  // only from under something
    CHECK_TRUE(pose.refused());
    CHECK_TRUE(!pose.step("", 0.1f));
    CHECK_FALSE(pose.refused());
    HeldPose none(std::make_shared<const als::AlsResource>(), two_seconds);
    CHECK_TRUE(!none.step("TraumaSit", 0.1f) && none.refused());
}

OPENUSM_TEST(HeldPose, s03_worker_and_storeowner_use_their_own_rescue_clips) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root) SKIP_AT("OPENUSM_CORPUS not set");
    const auto bytes = fs::read_file(std::string(root) + "/S03_TAM1_PACK.PCPACK");
    if (!bytes) SKIP_AT("S03_TAM1_PACK.PCPACK not there");
    const auto dir = format::parse_pcpack_directory(bytes->data(), bytes->size());
    CHECK_TRUE(static_cast<bool>(dir));
    std::size_t people = 0;
    for (const auto& row : dir->generic_entries) {
        const bool worker = row.name_hash == retail_hash("GMU_UtilityWorker_Male");
        if (row.key_type != 3 || (!worker && row.name_hash != retail_hash("GMU_storeowner"))) continue;
        CHECK_TRUE(ai_team::entity_team(bytes->data(), bytes->size(), *dir, row.name_hash) == ai_team::Team::Civilian);
        const auto view = format::pcpack_payload_view(bytes->data(), bytes->size(), row);
        CHECK_TRUE(static_cast<bool>(view));
        auto parsed = als::parse_als(view->data, view->size);
        CHECK_TRUE(parsed && parsed->base);
        const auto& states = parsed->base->states;
        const auto idle = std::find_if(states.begin(), states.end(), [](const auto& s) { return s.id == retail_hash("idle"); });
        CHECK_TRUE(idle != states.end() && idle->anim == retail_hash(worker ? "gmu_mns_idl" : "gmu_shs_idl"));
        HeldPose pose(std::make_shared<const als::AlsResource>(std::move(*parsed)), two_seconds);
        const char* order = worker ? "injured_idle_floor" : "Pinned_Struggle";
        const auto first = pose.step(order, 0.1f);
        const auto next = pose.step(order, 0.1f);
        CHECK_TRUE(first && first->anim == retail_hash(worker ? "gmu_mns_idl_legflr" : "gmu_shs_pinned"));
        CHECK_TRUE(first && next && next->time > first->time);
        ++people;
    }
    CHECK_EQ(people, std::size_t{2});
}

// The real rows: the same three ways, in every pack that brings GMU_WOMAN or
// GMU_MAN with a pinned state.
OPENUSM_TEST(HeldPose, the_man_and_the_woman_of_a_mission_pack) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root) SKIP_AT("OPENUSM_CORPUS not set");
    const auto bytes = fs::read_file(std::string(root) + "/S07_TAM3_PACK.PCPACK");
    if (!bytes) SKIP_AT("S07_TAM3_PACK.PCPACK not there");
    const auto dir = format::parse_pcpack_directory(bytes->data(), bytes->size());
    CHECK_TRUE(static_cast<bool>(dir));
    std::size_t people = 0;
    for (const auto& row : dir->generic_entries) {
        if (row.key_type != 3 || (row.name_hash != retail_hash("GMU_WOMAN") && row.name_hash != retail_hash("GMU_MAN"))) continue;
        const auto view = format::pcpack_payload_view(bytes->data(), bytes->size(), row);
        auto parsed = als::parse_als(view->data, view->size);
        CHECK_TRUE(static_cast<bool>(parsed));
        const bool man = row.name_hash == retail_hash("GMU_MAN");
        HeldPose pose(std::make_shared<const als::AlsResource>(std::move(*parsed)), two_seconds);
        auto now = pose.step(man ? "Pinned_CarC_Struggle" : "Pinned_Struggle", 0.1f);
        CHECK_TRUE(now && now->anim == retail_hash(man ? "GMU_MNS_CarC_IdlPF" : "GMU_WMS_Pinned"));
        // S07 asks him for Run_Out_CarC, which nothing leads to (0x6A8050 does
        // not force it): he sits on until he is to walk, and gets out by the door.
        if (man) now = pose.step("Run_Out_CarC", 0.1f);
        if (man) CHECK_TRUE(now && now->anim == retail_hash("GMU_MNS_CarC_IdlPF"));
        now = pose.step("", 0.1f);
        CHECK_TRUE(now && now->anim == retail_hash(man ? "GMU_MNS_CarC_GETOutDFDrOpen" : "GMU_WMS_CrwlOut"));
        ++people;
    }
    CHECK_EQ(people, std::size_t{2});
}

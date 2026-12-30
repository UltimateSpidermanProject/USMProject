// Unlockables (U23 / N19 / N22): the gv_unlockable_* rules, tables and the
// unlockables menu mapping. Synthetic tests pin the ported rules; corpus
// tests (OPENUSM_CORPUS) re-derive them from the retail CHUCK bytecode (run on
// the CHUCK VM port), the retail panels, packs, texts and USM.exe tables.

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include "core/chuck_vm.h"
#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/pc_panel.h"
#include "format/pc_script.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "test_harness.h"
#include "world/unlockables.h"

using namespace openusm::world::unlock;
using openusm::retail_hash;


// ---------------------------------------------------------------------------
// Synthetic.
// ---------------------------------------------------------------------------

OPENUSM_TEST(Unlockables, gv_layout_is_contiguous_where_retail_is) {
    // covers end exactly where costumes start (the unbounded IDX_STORE case).
    CHECK_EQ(kGvCovers.offset + kGvCovers.count * 4, kGvCostumes.offset);
    CHECK_EQ(kGvChars.offset + kGvChars.count * 4, kGvConcept.offset);
    CHECK_EQ(kGvConcept.offset + kGvConcept.count * 4, kGvLandmark.offset);
    CHECK_EQ(kGvLandmark.offset + kGvLandmark.count * 4, kGvCovers.offset);
    CHECK_EQ(kGvCostumes.offset + kGvCostumes.count * 4, kGvPlatinum.offset);
    UnlockState s;
    s.chars[3] = 1;
    s.covers[78] = 1;
    s.platinum[6] = 1;
    s.costumes[0] = 0.5f;  // not exactly 1: locked for the readers
    std::vector<std::uint8_t> block(0x1600, 0xAB);
    CHECK_TRUE(s.write_to_gv_block(block));
    UnlockState r;
    CHECK_TRUE(r.read_from_gv_block(block));
    CHECK_TRUE(r.chars[3] == 1.0f && r.covers[78] == 1.0f && r.platinum[6] == 1.0f);
    CHECK_FALSE(r.costume(0));
    CHECK_EQ(r.unlocked(0), std::size_t{1});
    // The rule inputs read back from the same block layout.
    const auto put = [&](std::uint32_t offset, float v) { std::memcpy(block.data() + offset, &v, 4); };
    put(0x28, 12);
    put(0x7BC, 2);
    put(0x1068 + 12, 7);
    put(0x156C, 36);
    const auto in = progress_from_gv_block(block);
    CHECK_TRUE(in.story == 12.0f && in.shen_difficulty == 2.0f && in.token_tally[3] == 7.0f &&
               in.combat_tours_completed == 36.0f);
    CHECK_EQ(progress_from_gv_block({}).story, 0.0f);  // short block reads 0
    std::vector<std::uint8_t> small(0x700);
    CHECK_FALSE(s.write_to_gv_block(small));
    CHECK_FALSE(r.read_from_gv_block(small));
}

OPENUSM_TEST(Unlockables, chars_follow_story_step_and_difficulty) {
    UnlockState s;
    ProgressInputs in;
    in.story = 1;  // step 0: nothing story-gated
    unlock_chars(s, in);
    CHECK_EQ(s.unlocked(0), std::size_t{0});
    in.story = 35;  // Step 2 crosses step(2) == 1 but equals the second threshold.
    unlock_chars(s, in);
    CHECK_EQ(s.unlocked(0), std::size_t{15});
    CHECK_TRUE(character_unlocked(s, 38) && character_unlocked(s, 21) && !character_unlocked(s, 17));
    in.story = 3;  // Step 4 crosses both thresholds.
    unlock_chars(s, in);
    CHECK_EQ(s.unlocked(0), std::size_t{16});
    CHECK_TRUE(character_unlocked(s, 17));
    in.story = 41;  // step 31: everything story-gated except "> step(41)" (31 > 31 false)
    UnlockState t;
    unlock_chars(t, in);
    CHECK_FALSE(character_unlocked(t, 3));
    in.story = 24;  // step 32, the only step above 31
    unlock_chars(t, in);
    CHECK_TRUE(character_unlocked(t, 3));
    CHECK_EQ(t.unlocked(0), std::size_t{40 - 9});  // the 9 difficulty-gated stay locked
    in.shen_difficulty = 1;
    unlock_chars(t, in);
    CHECK_TRUE(character_unlocked(t, 2) && character_unlocked(t, 26) && !character_unlocked(t, 25));
    in.shen_difficulty = 0;
    in.tour_diff_unlocked = 3;
    UnlockState u;
    unlock_chars(u, in);
    CHECK_TRUE(character_unlocked(u, 25) && character_unlocked(u, 26) && !character_unlocked(u, 2));
    // Overrides from 0x625780.
    UnlockState none;
    CHECK_FALSE(character_unlocked(none, 0));
    CHECK_TRUE(character_unlocked(none, 0, CharacterOverrides{false, true, false}));
}

OPENUSM_TEST(Unlockables, concept_and_costumes) {
    UnlockState s;
    ProgressInputs in;
    in.story = 2;  // step 1 > step(1) = 0 only
    unlock_concept(s, in);
    CHECK_EQ(s.unlocked(1), std::size_t{1});
    CHECK_TRUE(s.concept_on(0));
    in.story = 24;
    unlock_concept(s, in);
    CHECK_EQ(s.unlocked(1), std::size_t{19});

    UnlockState c;
    ProgressInputs p;
    p.shens_successfully_completed = 100;
    p.token_tally = {100, 100, 0, 0};
    CHECK_FALSE(handle_costume_unlocking(c, p, 1));  // story not finished: nothing
    CHECK_EQ(c.unlocked(4), std::size_t{0});
    p.story_finished = 1;
    p.shens_successfully_completed = 30;
    p.token_tally = {10, 10, 5, 5};
    CHECK_TRUE(handle_costume_unlocking(c, p, 1));
    CHECK_TRUE(c.costume(3) && c.costume(5) && !c.costume(1));
    CHECK_FALSE(handle_costume_unlocking(c, p, 1));  // nothing new: no dialog
    p.shens_successfully_completed = 50;
    p.token_tally = {50, 0, 0, 0};
    CHECK_FALSE(handle_costume_unlocking(c, p, 1));  // costume 1 needs the torch race too
    p.torch_race_03_done = 1;
    CHECK_FALSE(handle_costume_unlocking(c, p, 0));  // set, but notify == 0
    CHECK_TRUE(c.costume(1));
    UnlockState only3;
    ProgressInputs fin;
    fin.story_finished = 1;
    CHECK_FALSE(handle_costume_unlocking(only3, fin, 1));  // costume 3 never raises the dialog
    CHECK_TRUE(only3.costume(3));
    UnlockState all;
    ProgressInputs max;
    max.story_finished = 1;
    max.shens_successfully_completed = 100;
    max.token_tally = {50, 50, 50, 40};
    max.combat_tours_completed = 36;
    max.easy_trick_races = 55;
    max.torch_race_03_done = 1;
    CHECK_TRUE(handle_unlockables(all, max, 1));
    CHECK_EQ(all.unlocked(4), std::size_t{6});
    UnlockState platinum;
    init_new_game(platinum);
    CHECK_EQ(platinum.unlocked(5), std::size_t{7});
}

OPENUSM_TEST(Unlockables, costume_checklist_tracks_script_counters_before_story_completion) {
    using Goal = CostumeGoal;
    ProgressInputs in;
    in.shens_successfully_completed = 101;
    in.token_tally = {30, 40, 50, 69};
    in.combat_tours_completed = 36;
    in.easy_trick_races = 21;
    in.medium_trick_races = 15;
    in.hard_trick_races = 11;
    in.insane_trick_races = 8;
    const auto black = costume_requirements(4, in);
    CHECK_EQ(black.size(), std::size_t{5});
    CHECK_TRUE(black[0].kind == Goal::Story && !black[0].met());
    CHECK_TRUE(black[1].kind == Goal::Events && black[1].value == 101 && black[1].target == 100 && black[1].met());
    CHECK_TRUE(black[2].kind == Goal::Tokens && black[2].value == 189 && black[2].target == 190 && !black[2].met());
    CHECK_TRUE(black[3].kind == Goal::CombatTours && black[3].target == 36 && black[3].met());
    CHECK_TRUE(black[4].kind == Goal::Races && black[4].value == 55 && black[4].target == 55 && black[4].met());
    CHECK_TRUE(costume_requirements(kCostumeCount, in).empty());

    in.story_finished = -1;
    in.torch_race_03_done = 0.5f;
    const auto peter = costume_requirements(1, in);
    CHECK_EQ(peter.size(), std::size_t{4});
    CHECK_TRUE(peter[0].value == 1 && peter[0].met());
    CHECK_TRUE(peter[3].kind == Goal::TorchRace && peter[3].value == 1 && peter[3].met());
    UnlockState state;
    CHECK_TRUE(handle_costume_unlocking(state, in, 1));
    CHECK_TRUE(state.costume(1) && !state.costume(4));
    ++in.token_tally[3];
    CHECK_TRUE(handle_costume_unlocking(state, in, 1));
    CHECK_TRUE(state.costume(4));
    CHECK_FALSE(handle_costume_unlocking(state, in, 1));
}

OPENUSM_TEST(Unlockables, costume_checklist_includes_only_applicable_requirements) {
    const auto classic = costume_requirements(3, {});
    CHECK_EQ(classic.size(), std::size_t{1});
    CHECK_TRUE(classic[0].kind == CostumeGoal::Story && !classic[0].met());
    const auto wrestling = costume_requirements(5, {});
    CHECK_EQ(wrestling.size(), std::size_t{3});
    CHECK_TRUE(wrestling[1].target == 30 && wrestling[2].target == 30);
    const auto hooded = costume_requirements(2, {});
    CHECK_EQ(hooded.size(), std::size_t{4});
    CHECK_TRUE(hooded[1].target == 75 && hooded[2].target == 75 && hooded[3].target == 8);
    const auto arachno = costume_requirements(0, {});
    CHECK_EQ(arachno.size(), std::size_t{4});
    CHECK_TRUE(arachno[1].target == 90 && arachno[2].target == 90 && arachno[3].target == 20);
}

OPENUSM_TEST(Unlockables, token_pickups) {
    UnlockState s;
    CHECK_TRUE(landmark_token_pickup(s, "MV_TOKEN_04") == std::vector<std::size_t>{0});
    CHECK_TRUE(landmark_token_pickup(s, "MV_TOKEN_15") == std::vector<std::size_t>{12});
    CHECK_TRUE(landmark_token_pickup(s, "MV_TOKEN_16").empty());
    CHECK_TRUE(landmark_token_pickup(s, "CV_TOKEN_01").empty());
    CHECK_EQ(s.unlocked(2), std::size_t{2});
    CHECK_TRUE(cover_token_pickup(s, "CV_TOKEN_01") == (std::vector<std::size_t>{0, 1, 2}));
    CHECK_TRUE(cover_token_pickup(s, "CV_TOKEN_02") == (std::vector<std::size_t>{3, 4}));
    CHECK_TRUE(cover_token_pickup(s, "CV_TOKEN_09") == std::vector<std::size_t>{11});
    CHECK_TRUE(cover_token_pickup(s, "CV_TOKEN_53") == std::vector<std::size_t>{55});
    CHECK_TRUE(cover_token_pickup(s, "CV_TOKEN_54") == (std::vector<std::size_t>{56, 57}));
    CHECK_TRUE(cover_token_pickup(s, "CV_TOKEN_75") == std::vector<std::size_t>{78});
    CHECK_TRUE(cover_token_pickup(s, "CV_TOKEN_5").empty());
    CHECK_TRUE(cover_token_pickup(s, "CV_TOKEN_010").empty());
    CHECK_TRUE(cover_token_pickup(s, "CV_TOKEN_80").empty());
    CHECK_EQ(s.unlocked(3), std::size_t{3 + 2 + 1 + 1 + 2 + 1});
    // Token 76 is past the cover names: retail writes into costumes[0].
    UnlockState spill;
    CHECK_TRUE(cover_token_pickup(spill, "CV_TOKEN_76") == std::vector<std::size_t>{79});
    CHECK_TRUE(spill.costume(0));
    // Every cover index is reachable from exactly one retail token (1..75).
    std::array<int, kCoverCount> hits{};
    for (int i = 1; i <= 75; ++i) {
        UnlockState x;
        const auto name = std::string(i < 10 ? "CV_TOKEN_0" : "CV_TOKEN_") + std::to_string(i);
        for (const auto index : cover_token_pickup(x, name)) ++hits.at(index);
    }
    CHECK_TRUE(std::all_of(hits.begin(), hits.end(), [](int h) { return h == 1; }));
}

OPENUSM_TEST(Unlockables, root_menu_mapping) {
    CHECK_TRUE(root_selection_target(0) == UnlockScreen::Characters);
    CHECK_TRUE(root_selection_target(1) == UnlockScreen::Covers);
    CHECK_TRUE(root_selection_target(2) == UnlockScreen::ConceptArt);
    CHECK_TRUE(root_selection_target(3) == UnlockScreen::Costumes);
    CHECK_TRUE(root_selection_target(4) == UnlockScreen::Landmarks);
    CHECK_TRUE(root_selection_target(5) == UnlockScreen::XmenTrailer);
    CHECK_TRUE(root_selection_target(6) == UnlockScreen::LimitedEdition);
    CHECK_FALSE(root_selection_target(7).has_value());
    CHECK_EQ(root_selection_text(0), 310u);
    CHECK_EQ(root_selection_text(4), 314u);
    CHECK_EQ(root_selection_text(5), 251u);
    CHECK_EQ(root_selection_text(6), 315u);
    CHECK_EQ(root_entry_count(false), std::size_t{5});
    CHECK_EQ(root_entry_count(true), std::size_t{7});
    Carousel c{40, 0};
    c.up();
    CHECK_EQ(c.selected, std::size_t{39});
    c.down();
    c.down();
    CHECK_EQ(c.selected, std::size_t{1});
}

// ---------------------------------------------------------------------------
// Corpus.
// ---------------------------------------------------------------------------
namespace {

std::optional<std::vector<std::uint8_t>> payload(const std::string& path, std::uint32_t name,
                                                 std::optional<std::uint32_t> type) {
    const auto pack = openusm::fs::read_file(path);
    if (!pack) return std::nullopt;
    const auto dir = openusm::format::parse_pcpack_directory(pack->data(), pack->size());
    if (!dir) return std::nullopt;
    for (const auto& e : dir->generic_entries) {
        if (e.name_hash != name || (type && e.key_type != *type) || e.payload_size == 0) continue;
        const auto view = openusm::format::pcpack_payload_view(pack->data(), pack->size(), e);
        if (!view) return std::nullopt;
        return std::vector<std::uint8_t>(view->data, view->data + view->size);
    }
    return std::nullopt;
}

std::string upper(std::string s) {
    for (auto& ch : s)
        if (ch >= 'a' && ch <= 'z') ch = static_cast<char>(ch - 'a' + 'A');
    return s;
}

float as_float(std::uint32_t bits) {
    float f;
    std::memcpy(&f, &bits, 4);
    return f;
}

std::uint32_t bits_of(float f) {
    std::uint32_t b;
    std::memcpy(&b, &f, 4);
    return b;
}

// The retail CITY_ARENA executable on the VM port, with the master game and
// shared variable blocks mapped.
struct ArenaVm {
    openusm::chuck::Vm vm;
    openusm::chuck::Executable* exe = nullptr;
    openusm::chuck::Instance* inst = nullptr;
    std::uint32_t gv_base = 0;
    std::vector<std::string> dialogs;

    bool open(const std::string& root, const char* pack, const char* script) {
        using namespace openusm::chuck;
        const auto table = payload(root + "/CITY_ARENA.PCPACK", retail_hash("all_slc_functions_mac"), std::nullopt);
        const auto gv = payload(root + "/GAME.PCPACK", retail_hash("master"), 42u);
        const auto sv = payload(root + "/GAME.PCPACK", retail_hash("master"), 43u);
        const auto image_bytes = payload(root + "/" + pack, retail_hash(script), 15u);
        if (!table || !gv || !sv || !image_bytes) return false;
        auto library = parse_library_table(table->data(), table->size());
        auto game = parse_global_variable_block(gv->data(), gv->size());
        auto shared = parse_global_variable_block(sv->data(), sv->size());
        auto image = parse_program_image(image_bytes->data(), image_bytes->size());
        if (!library || !game || !shared || !image) return false;
        vm.set_library(*library);
        vm.set_global_variables(*game);
        vm.set_global_variables(*shared);
        // bring_up_dialog_box_title(num,num,num,...) (class 0, slot 31,
        // 0x673240): the top cell is the argument count. Record the
        // arguments in call order and complete at once with a 0 the caller
        // drops (SPA -4 after the call).
        vm.bind_native(0, 31, [this](NativeContext& n) {
            const auto count = n.pop_num();
            if (!count || *count != 3.0f) return false;
            std::array<int, 3> args{};
            for (int i = 2; i >= 0; --i) {
                const auto v = n.pop_num();
                if (!v) return false;
                args[static_cast<std::size_t>(i)] = static_cast<int>(*v);
            }
            dialogs.push_back(std::to_string(args[0]) + "," + std::to_string(args[1]) + "," +
                              std::to_string(args[2]));
            return n.push_num(0);
        });
        auto loaded = vm.load(std::move(*image));
        if (!loaded) return false;
        exe = *loaded;
        vm.link(*exe);
        // The function's owner object; an instance without a constructor.
        const auto owner = std::find_if(exe->objects.begin(), exe->objects.end(), [&](const auto& o) {
            return std::any_of(o->image->functions.begin(), o->image->functions.end(), [&](std::size_t i) {
                return exe->image.script.functions[i].full_name == retail_hash("unlock_chars(num,num)");
            });
        });
        if (owner == exe->objects.end()) return false;
        inst = vm.add_plain_instance(**owner, retail_hash("__unlock_test"));
        // Game-variable base from a linked operand: the first POP into
        // gv_unlockable_chars inside unlock_chars.
        const auto fn = function("unlock_chars(num,num)");
        if (!fn) return false;
        const auto code = openusm::format::decode_pc_script_function(exe->image.script,
                                                                     exe->image.script.functions[*fn]);
        if (!code) return false;
        for (const auto& w : *code)
            if (w.argument_type == 17 && w.arguments[1] == 1 && w.arguments[0] == kGvChars.offset &&
                exe->link_state[w.word] == 1) {
                gv_base = exe->linked[w.word] - kGvChars.offset;
                break;
            }
        return inst && gv_base;
    }

    std::optional<std::size_t> function(const char* signature) const {
        for (std::size_t i = 0; i < exe->image.script.functions.size(); ++i)
            if (exe->image.script.functions[i].full_name == retail_hash(signature)) return i;
        return std::nullopt;
    }

    void set(std::uint32_t offset, float v) { vm.memory().write_u32(gv_base + offset, bits_of(v)); }
    float get(std::uint32_t offset) {
        std::uint32_t b = 0;
        vm.memory().read_u32(gv_base + offset, b);
        return as_float(b);
    }

    void load_state(const UnlockState& s, const ProgressInputs& in) {
        for (std::size_t g = 0; g < kGvArrays.size(); ++g)
            for (std::size_t i = 0; i < kGvArrays[g].count; ++i)
                set(kGvArrays[g].offset + static_cast<std::uint32_t>(i) * 4, s.array(g)[i]);
        set(0x7BC, in.shen_difficulty);
        set(0x1568, in.tour_diff_unlocked);
        set(0x03C, in.story_finished);
        set(0x7B8, in.shens_successfully_completed);
        for (std::uint32_t i = 0; i < 4; ++i) set(0x1068 + 4 * i, in.token_tally[i]);
        set(0x770, in.easy_trick_races);
        set(0x774, in.medium_trick_races);
        set(0x778, in.hard_trick_races);
        set(0x77C, in.insane_trick_races);
        set(0x156C, in.combat_tours_completed);
        set(0x1064, in.torch_race_03_done);
    }

    UnlockState read_state() {
        UnlockState s;
        for (std::size_t g = 0; g < kGvArrays.size(); ++g)
            for (std::size_t i = 0; i < kGvArrays[g].count; ++i)
                s.array(g)[i] = get(kGvArrays[g].offset + static_cast<std::uint32_t>(i) * 4);
        return s;
    }

    // Run fn(story, notify) to completion; empty string on success.
    std::string call(std::size_t fn, float story, float notify) {
        using namespace openusm::chuck;
        auto* t = vm.add_thread(*inst, FunctionRef{exe, fn});
        NativeContext args(vm, *t, NativeEntry::First);
        if (!args.push_num(story) || !args.push_num(notify)) return "argument push";
        const bool done = vm.run_thread(*t);
        std::string fault = t->fault;
        if (!done && fault.empty()) fault = "did not finish";
        vm.delete_thread(*inst, *t);
        return fault;
    }
};

bool same(const UnlockState& a, const UnlockState& b) {
    for (std::size_t g = 0; g < kGvArrays.size(); ++g)
        if (std::memcmp(a.array(g), b.array(g), kGvArrays[g].count * 4) != 0) return false;
    return true;
}

}  // namespace

OPENUSM_TEST(UnlockablesCorpus, gv_layout_matches_script_gv_master) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the script_gv master layout");
    const auto gv = payload(std::string(root) + "/GAME.PCPACK", retail_hash("master"), 42u);
    CHECK_TRUE(gv.has_value());
    const auto block = openusm::chuck::parse_global_variable_block(gv->data(), gv->size());
    CHECK_OK(block, "script_gv master");
    std::map<std::string, std::uint32_t> offsets;
    for (const auto& [name, off] : block->names) offsets[name] = off;
    CHECK_EQ(offsets.at("gv_combat_level"), 0x48u);  // positive control (combat_rules.h)
    std::size_t matched = 0;
    for (const auto& a : kGvArrays) {
        CHECK_MSG(offsets.count(a.name) && offsets.at(a.name) == a.offset, a.name);
        // The array ends where the next variable by offset starts.
        std::uint32_t next = 0xFFFFFFFFu;
        for (const auto& [name, off] : offsets)
            if (off > a.offset) next = std::min(next, off);
        CHECK_MSG(next == a.offset + a.count * 4, a.name);
        ++matched;
    }
    CHECK_EQ(matched, std::size_t{6});
    for (const auto& [name, off] : std::map<std::string, std::uint32_t>{
             {"gv_shen_difficulty", 0x7BC}, {"gv_tour_diff_ulocked", 0x1568}, {"gv_story_finished", 0x3C},
             {"gv_shens_successfully_completed", 0x7B8}, {"gv_token_tally", 0x1068},
             {"gv_easy_trick_races_completed", 0x770}, {"gv_insane_trick_races_completed", 0x77C},
             {"gv_combat_tours_completed", 0x156C}, {"gv_torch_race_03_done", 0x1064}})
        CHECK_MSG(offsets.count(name) && offsets.at(name) == off, name);
    UnlockState zero;
    CHECK_TRUE(zero.read_from_gv_block(block->initial));
    CHECK_EQ(zero.unlocked(0) + zero.unlocked(4) + zero.unlocked(5), std::size_t{0});  // block values 0
}

OPENUSM_TEST(UnlockablesCorpus, retail_unlock_scripts_match_the_port) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS to run the retail unlock functions");
    // CITY_ARENA plus a combat-tour copy of the same functions.
    std::size_t runs = 0, dialogs = 0, chars_seen = 0;
    for (const auto& [pack, script] : std::vector<std::pair<const char*, const char*>>{
             {"CITY_ARENA.PCPACK", "CITY_ARENA"}, {"PK_DOWNTOWN_COMBAT_TOUR.PCPACK", "DOWNTOWN_COMBAT_TOUR"}}) {
        ArenaVm arena;
        CHECK_MSG(arena.open(root, pack, script), pack);
        const auto chars = arena.function("unlock_chars(num,num)");
        const auto concept_unlock = arena.function("unlock_concept(num,num)");
        const auto costume = arena.function("handle_costume_unlocking(num,num)");
        CHECK_TRUE(chars && concept_unlock && costume);
        // Characters and concept art: every story value and difficulty mix.
        for (int story = -1; story <= 43; ++story) {
            for (const float shen : {0.0f, 1.0f, 2.0f}) {
                for (const float tour : {0.0f, 2.0f, 3.0f}) {
                    ProgressInputs in;
                    in.story = static_cast<float>(story);
                    in.shen_difficulty = shen;
                    in.tour_diff_unlocked = tour;
                    UnlockState port;
                    arena.load_state(port, in);
                    CHECK_EQ(arena.call(*chars, in.story, 0), std::string());
                    CHECK_EQ(arena.call(*concept_unlock, in.story, 0), std::string());
                    unlock_chars(port, in);
                    unlock_concept(port, in);
                    CHECK_MSG(same(arena.read_state(), port), std::string(pack) + " story " + std::to_string(story));
                    chars_seen += port.unlocked(0);
                    ++runs;
                }
            }
        }
        // Costumes: a deterministic sweep over the thresholds.
        std::mt19937 rng(1234);
        const std::array<float, 8> shens{0, 29, 30, 50, 75, 89, 90, 100};
        const std::array<float, 7> tours{0, 7, 8, 19, 20, 35, 36};
        for (int k = 0; k < 600; ++k) {
            ProgressInputs in;
            in.story_finished = (k % 7 == 0) ? 0.0f : 1.0f;
            in.shens_successfully_completed = shens[rng() % shens.size()];
            for (auto& t : in.token_tally) t = static_cast<float>(rng() % 60);
            in.easy_trick_races = static_cast<float>(rng() % 20);
            in.medium_trick_races = static_cast<float>(rng() % 20);
            in.hard_trick_races = static_cast<float>(rng() % 20);
            in.insane_trick_races = static_cast<float>(rng() % 10);
            in.combat_tours_completed = tours[rng() % tours.size()];
            in.torch_race_03_done = static_cast<float>(rng() % 2);
            UnlockState port;
            for (auto& c : port.costumes) c = (rng() % 4 == 0) ? 1.0f : 0.0f;
            const float notify = static_cast<float>(rng() % 2);
            arena.load_state(port, in);
            arena.dialogs.clear();
            CHECK_EQ(arena.call(*costume, 0, notify), std::string());
            const bool raised = handle_costume_unlocking(port, in, notify);
            CHECK_MSG(same(arena.read_state(), port), std::string(pack) + " costume case " + std::to_string(k));
            CHECK_EQ(arena.dialogs.size(), std::size_t{raised ? 1u : 0u});
            if (raised) CHECK_EQ(arena.dialogs.front(), std::to_string(kScriptTextNewCostumeBody) + ",1," + std::to_string(kScriptTextNewCostumeTitle));
            dialogs += arena.dialogs.size();
            ++runs;
        }
        CHECK_TRUE(arena.vm.faults().empty());
    }
    CHECK_EQ(runs, std::size_t{2 * (45 * 9 + 600)});
    CHECK_TRUE(dialogs > 0);      // positive control: the dialog path ran
    CHECK_TRUE(chars_seen > 0);   // positive control: unlock_chars wrote
    std::printf("    [unlock] %zu retail runs compared, %zu costume dialogs\n", runs, dialogs);
}

OPENUSM_TEST(UnlockablesCorpus, init_gv_and_token_pickup_writers) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the INIT_GV and on_token_pickup writers");
    // INIT_GV: seven PSH 1 / PSH i / IDX_STORE / POP gv_unlockable_platinum.
    const auto init = payload(std::string(root) + "/GAME.PCPACK", retail_hash("INIT_GV"), 15u);
    CHECK_TRUE(init.has_value());
    const auto init_script = openusm::format::parse_pc_script(init->data(), init->size());
    CHECK_OK(init_script, "INIT_GV");
    std::vector<int> platinum;
    for (const auto& f : init_script->functions) {
        const auto ins = openusm::format::decode_pc_script_function(*init_script, f);
        if (!ins) continue;
        for (std::size_t i = 3; i < ins->size(); ++i) {
            const auto& w = (*ins)[i];
            if (w.argument_type != 17 || w.arguments[1] != 1 || w.arguments[0] != kGvPlatinum.offset) continue;
            const auto& value = (*ins)[i - 3];
            const auto& index = (*ins)[i - 2];
            CHECK_EQ(as_float((std::uint32_t{value.arguments[0]} << 16) | value.arguments[1]), 1.0f);
            platinum.push_back(static_cast<int>(as_float((std::uint32_t{index.arguments[0]} << 16) | index.arguments[1])));
        }
    }
    CHECK_TRUE(platinum == (std::vector<int>{0, 1, 2, 3, 4, 5, 6}));

    // on_token_pickup: each "MV_TOKEN_NN" literal is followed by the index it stores.
    const auto city = payload(std::string(root) + "/CITY_ARENA.PCPACK", retail_hash("CITY_ARENA"), 15u);
    CHECK_TRUE(city.has_value());
    const auto script = openusm::format::parse_pc_script(city->data(), city->size());
    CHECK_OK(script, "CITY_ARENA");
    const auto fn = std::find_if(script->functions.begin(), script->functions.end(), [](const auto& f) {
        return f.full_name == retail_hash("on_token_pickup(entity,num,num,num,str)");
    });
    CHECK_TRUE(fn != script->functions.end());
    const auto code = openusm::format::decode_pc_script_function(*script, *fn);
    CHECK_OK(code, "on_token_pickup");
    std::size_t landmarks = 0, cover_writes = 0;
    for (std::size_t i = 0; i + 6 < code->size(); ++i) {
        const auto& w = (*code)[i];
        if (w.opcode == 29 && w.argument_type == 3 && w.arguments[0] < script->strings.size() &&
            script->strings[w.arguments[0]].rfind("MV_TOKEN_", 0) == 0) {
            const auto& idx = (*code)[i + 4];
            const auto& pop = (*code)[i + 6];
            CHECK_TRUE(pop.argument_type == 17 && pop.arguments[0] == kGvLandmark.offset);
            const auto stored = static_cast<std::size_t>(as_float((std::uint32_t{idx.arguments[0]} << 16) | idx.arguments[1]));
            UnlockState s;
            CHECK_TRUE(landmark_token_pickup(s, script->strings[w.arguments[0]]) == std::vector<std::size_t>{stored});
            ++landmarks;
        }
        if (w.argument_type == 17 && w.arguments[1] == 1 && w.arguments[0] == kGvCovers.offset) ++cover_writes;
    }
    CHECK_EQ(landmarks, std::size_t{15});
    CHECK_EQ(cover_writes, std::size_t{10});  // 3 + 2 + 1 + 1 + 2 + 1 stores in the loop body
}

OPENUSM_TEST(UnlockablesCorpus, panels_packs_and_texts) {
    const char* root_env = std::getenv("OPENUSM_CORPUS");
    if (!root_env || !*root_env) SKIP_AT("set OPENUSM_CORPUS for the unlockables panels");
    const std::string root = root_env;
    using openusm::format::parse_pc_panel;
    const auto panel = [&](const char* pack, const char* name) {
        const auto bytes = payload(root + "/" + pack, retail_hash(name), 18u);
        CHECK_MSG(bytes.has_value(), name);
        auto p = parse_pc_panel({bytes->data(), bytes->size()}, true, false);
        CHECK_OK(p, name);
        return std::move(*p);
    };
    const auto quad_texture = [](const openusm::format::PcPanel& p, const std::string& name) -> std::string {
        for (const auto& q : p.quads)
            if (q.name == name) return q.sections.empty() ? std::string("-") : q.sections.front().texture;
        return std::string();
    };
    const auto menu = panel("UNLOCKABLES.PCPACK", "unlock_menu");
    for (int i = 1; i <= 7; ++i) {
        const auto n = std::to_string(i);
        CHECK_EQ(quad_texture(menu, "u_mm_icon_0" + n), "u_mm_big_icon_0" + n);
    }
    std::size_t text_hits = 0;
    for (const auto& t : menu.texts)
        text_hits += t.name == "u_mm_unlockables_text" || t.name == "u_mm_title_box_text" ? 1u : 0u;
    CHECK_EQ(text_hits, std::size_t{2});
    const auto chars = panel("UNLOCKABLES_CHARS_COSTUMES.PCPACK", "unlock_chars");
    for (std::size_t i = 0; i < kCharacterCount; ++i) {
        char name[32];
        std::snprintf(name, sizeof(name), "u_char_icon_%02zu_0", i + 1);
        CHECK_MSG(quad_texture(chars, name) == kCharacterIcons[i], name);
    }
    const auto costumes = panel("UNLOCKABLES_CHARS_COSTUMES.PCPACK", "unlock_costumes");
    for (std::size_t i = 0; i < kCostumeCount; ++i)
        CHECK_EQ(quad_texture(costumes, "u_cost_icon_0" + std::to_string(i + 1)), std::string(kCostumeIcons[i]));
    // Every viewer pack and every costume pack exists.
    std::size_t packs = 0;
    for (const auto* f : kCharacterFiles)
        packs += std::filesystem::exists(root + "/CH_VWR_" + upper(f) + ".PCPACK") ? 1u : 0u;
    for (const auto* f : kCostumeViewerFiles)
        packs += std::filesystem::exists(root + "/CH_VWR_" + upper(f) + ".PCPACK") ? 1u : 0u;
    for (const auto* f : kCostumeHeroPacks)
        packs += std::filesystem::exists(root + "/" + upper(f) + ".PCPACK") ? 1u : 0u;
    CHECK_EQ(packs, kCharacterCount + 2 * kCostumeCount);
    CHECK_FALSE(std::filesystem::exists(root + "/CH_VWR_NOT_A_CHARACTER.PCPACK"));  // negative control
    // Global texts: 324 LOCKED, 325..364 the 40 names, 366..371 the costumes.
    const auto text = payload(root + "/GLOBALTEXT_ENGLISH.PCPACK", retail_hash("globaltext_ENGLISH_PS2"), 48u);
    CHECK_TRUE(text.has_value());
    const auto word = [&](std::size_t o) {
        std::uint32_t v = 0;
        std::memcpy(&v, text->data() + o, 4);
        return v;
    };
    const auto at = [&](unsigned id) {
        const auto off = word(word(0) + id * 4u);
        return std::string(reinterpret_cast<const char*>(text->data() + word(8) + off));
    };
    CHECK_EQ(at(kTextUnlockables), std::string("UNLOCKABLES"));
    CHECK_EQ(at(kTextLocked), std::string("LOCKED"));
    CHECK_EQ(at(kTextFirstCharacter + 35), std::string("SPIDER-MAN"));   // ultimate_spiderman_vwr
    CHECK_EQ(at(kTextFirstCharacter + 39), std::string("WOLVERINE"));
    CHECK_EQ(at(kTextFirstCostume + 4), std::string("BLACK SUIT"));     // usm_blacksuit
    CHECK_EQ(at(kTextFirstLandmark), std::string("THE BAXTER BUILDING"));
    CHECK_EQ(at(root_selection_text(3)), std::string("COSTUMES"));
    CHECK_EQ(at(kTextCovers), std::string("COVERS"));
    CHECK_EQ(at(kTextLandmarks), std::string("LANDMARKS"));
    // 389 + index: the 19 concept-art mission names, none empty or LOCKED.
    std::size_t missions = 0;
    for (std::size_t i = 0; i < kConceptCount; ++i) {
        const auto name = at(kTextFirstMission + static_cast<unsigned>(i));
        missions += !name.empty() && name != at(kTextLocked);
    }
    std::printf("    [unlock] concept art: %s / %s ... %s\n", at(kTextConceptArt).c_str(), at(kTextFirstMission).c_str(),
                at(kTextFirstMission + 18).c_str());
    CHECK_EQ(missions, kConceptCount);
}

OPENUSM_TEST(UnlockablesCorpus, executable_tables) {
    const char* root_env = std::getenv("OPENUSM_CORPUS");
    if (!root_env || !*root_env) SKIP_AT("set OPENUSM_CORPUS for the USM.exe tables");
    // OPENUSM_CORPUS is <install>/Data/packs/pc; the executable is <install>/USM.exe.
    const auto exe_path = std::filesystem::path(root_env) / ".." / ".." / ".." / "USM.exe";
    const auto exe = openusm::fs::read_file(exe_path.lexically_normal().string());
    if (!exe) SKIP_AT("USM.exe not beside the corpus");
    const auto& d = *exe;
    const auto u32 = [&](std::size_t o) {
        std::uint32_t v = 0;
        if (o + 4 <= d.size()) std::memcpy(&v, d.data() + o, 4);
        return v;
    };
    const auto pe = u32(0x3C);
    const auto sections = static_cast<std::size_t>(d[pe + 6] | (d[pe + 7] << 8));
    const auto optional = static_cast<std::size_t>(d[pe + 20] | (d[pe + 21] << 8));
    const auto file_offset = [&](std::uint32_t va) -> std::optional<std::size_t> {
        for (std::size_t i = 0; i < sections; ++i) {
            const auto s = pe + 24 + optional + 40 * i;
            const auto vaddr = 0x400000u + u32(s + 12), raw = u32(s + 20), rawsize = u32(s + 16);
            if (va >= vaddr && va < vaddr + rawsize) return raw + (va - vaddr);
        }
        return std::nullopt;
    };
    const auto string_at = [&](std::uint32_t va) -> std::string {
        const auto o = file_offset(va);
        if (!o) return {};
        return std::string(reinterpret_cast<const char*>(d.data() + *o));
    };
    const auto table = [&](std::uint32_t va, std::size_t i) { return string_at(u32(*file_offset(va + 4u * static_cast<std::uint32_t>(i)))); };
    std::size_t matched = 0;
    for (std::size_t i = 0; i < kCharacterCount; ++i) matched += table(0x937948, i) == kCharacterFiles[i];
    for (std::size_t i = 0; i < kCostumeCount; ++i) matched += table(0x937798, i) == kCostumeViewerFiles[i];
    for (std::size_t i = 0; i < kCostumeCount; ++i) matched += table(0x9377B0, i) == kCostumeHeroPacks[i];
    for (std::size_t i = 0; i < kLandmarkCount; ++i) matched += table(0x9377C8, i) == kLandmarkFiles[i];
    for (std::size_t i = 0; i < kCoverCount; ++i) matched += table(0x937808, i) == kCoverFiles[i];
    for (std::size_t i = 0; i < kPlatinumCount; ++i) matched += table(0x93777C, i) == kLimitedEditionStreams[i];
    CHECK_EQ(matched, kCharacterCount + 2 * kCostumeCount + kLandmarkCount + kCoverCount + kPlatinumCount);
    CHECK_EQ(string_at(0x895840), std::string("x_men_trailer"));   // OnCross selection 5
    CHECK_EQ(string_at(0x895600), std::string("set_hero_costume(str)"));
}

// ---------------------------------------------------------------------------
// Model view (render/model_view): the rasterizer the viewers draw with.
// ---------------------------------------------------------------------------

#include "format/dds_image.h"
#include "format/pcmesh.h"
#include "format/entity_variant.h"
#include "format/pcmesh_decode.h"
#include "render/model_view.h"

namespace {

openusm::render::Vertex mv(float x, float y, float z, std::uint32_t color) {
    openusm::render::Vertex v{};
    v.x = x;
    v.y = y;
    v.z = z;
    v.color = color;
    return v;
}

}  // namespace

OPENUSM_TEST(ModelView, depth_test_keeps_the_nearer_quad_and_alpha_tests_the_texture) {
    using namespace openusm::render;
    // Two squares facing the camera: red at z = 0, green at z = 0.5 (nearer).
    std::vector<Vertex> v{mv(-1, -1, 0, 0xffff0000u), mv(1, -1, 0, 0xffff0000u), mv(1, 1, 0, 0xffff0000u),
                          mv(-1, 1, 0, 0xffff0000u), mv(-0.5f, -0.5f, 0.5f, 0xff00ff00u), mv(0.5f, -0.5f, 0.5f, 0xff00ff00u),
                          mv(0.5f, 0.5f, 0.5f, 0xff00ff00u), mv(-0.5f, 0.5f, 0.5f, 0xff00ff00u)};
    // Green first: the depth test, not the order, must decide.
    std::vector<std::uint32_t> idx{4, 5, 6, 4, 6, 7, 0, 1, 2, 0, 2, 3};
    ModelViewCamera cam;
    cam.distance = 4;
    const auto img = rasterize_model(v, {}, idx, {{0, 12, nullptr}}, cam, 64, 64);
    const auto at = [&](unsigned x, unsigned y) { return &img.rgba[(y * 64u + x) * 4u]; };
    CHECK_EQ(int(at(32, 32)[1]), 255);  // centre: green
    CHECK_EQ(int(at(32, 32)[0]), 0);
    CHECK_EQ(int(at(20, 32)[0]), 255);  // between the squares: red
    CHECK_EQ(int(at(1, 1)[3]), 0);      // outside: untouched
    const auto cover = model_view_coverage(img);
    CHECK_TRUE(cover.covered > 0 && cover.covered < cover.pixels);
    CHECK_EQ(cover.lit, cover.covered);
    // A transparent texture is alpha tested away (Canvas rule: alpha < 0.5).
    openusm::format::DdsImage clear{1, 1, 4, {255, 255, 255, 0}};
    const auto none = rasterize_model(v, {}, idx, {{0, 12, &clear}}, cam, 32, 32);
    CHECK_EQ(model_view_coverage(none).covered, std::size_t{0});
    // Posed positions override the vertices: everything moved off screen.
    std::vector<std::array<float, 3>> away(v.size(), std::array<float, 3>{50, 50, 0});
    CHECK_EQ(model_view_coverage(rasterize_model(v, away, idx, {{0, 12, nullptr}}, cam, 32, 32)).covered, std::size_t{0});
}

OPENUSM_TEST(ModelView, person_batches_follow_the_viewport_person_path_and_draw_an_outline) {
    using namespace openusm::render;
    // One square facing the camera, normals toward it (+Z).
    std::vector<Vertex> v{mv(-1, -1, 0, 0xff808080u), mv(1, -1, 0, 0xff808080u), mv(1, 1, 0, 0xff808080u),
                          mv(-1, 1, 0, 0xff808080u)};
    for (auto& x : v) x.normal = {0, 0, 1};
    const std::vector<std::uint32_t> idx{0, 1, 2, 0, 2, 3};
    ModelViewCamera cam;
    cam.distance = 4;
    openusm::format::DdsImage white{1, 1, 4, {255, 255, 255, 255}};
    // Sphere map: rgb 0x40 highlight, alpha 0.5 ink.
    openusm::format::DdsImage sphere{1, 1, 4, {64, 64, 64, 128}};
    ModelViewBatch b{0, 6, &white};
    b.person = true;
    b.tint = {0.5f, 1, 1};
    b.sphere = &sphere;
    b.ink = b.highlight = true;
    const auto img = rasterize_model(v, {}, idx, {b}, cam, 32, 32);
    const auto* c = &img.rgba[(16 * 32 + 16) * 4];
    // r = 1 * 0.5 * (128/255) + 64/255; g = 1 * 1 * (128/255) + 64/255.
    CHECK_TRUE(std::abs(int(c[0]) - 128) <= 2);
    CHECK_TRUE(std::abs(int(c[1]) - 192) <= 2);
    // The outline hull of a closed box shows a black rim around it.
    std::vector<Vertex> box;
    for (int i = 0; i < 8; ++i) {
        const float x = i & 1 ? 0.5f : -0.5f, y = i & 2 ? 0.5f : -0.5f, z = i & 4 ? 0.5f : -0.5f;
        auto vertex = mv(x, y, z, 0xffffffffu);
        vertex.normal = {x, y, z};
        box.push_back(vertex);
    }
    const std::vector<std::uint32_t> faces{0, 1, 3, 0, 3, 2, 4, 5, 7, 4, 7, 6, 0, 1, 5, 0, 5, 4,
                                           2, 3, 7, 2, 7, 6, 0, 2, 6, 0, 6, 4, 1, 3, 7, 1, 7, 5};
    ModelViewBatch plain{0, faces.size(), &white};
    plain.person = true;
    ModelViewBatch outlined = plain;
    outlined.outline = 0.15f;
    const auto without = model_view_coverage(rasterize_model(box, {}, faces, {plain}, cam, 64, 64));
    const auto with = model_view_coverage(rasterize_model(box, {}, faces, {outlined}, cam, 64, 64));
    CHECK_TRUE(with.covered > without.covered);       // the rim adds pixels
    CHECK_EQ(with.lit, without.covered);              // and hides none of the model
    CHECK_EQ(with.covered - with.lit, with.covered - without.covered);  // every added pixel is black
}

OPENUSM_TEST(ModelView, frame_model_fits_any_yaw_and_the_spin_turns_the_model) {
    using namespace openusm::render;
    // A tall thin box (a standing figure).
    std::vector<Vertex> v;
    for (int i = 0; i < 8; ++i)
        v.push_back(mv(i & 1 ? 0.3f : -0.3f, i & 2 ? 1.0f : -1.0f, i & 4 ? 0.2f : -0.2f, 0xffffffffu));
    std::vector<std::uint32_t> idx{0, 1, 3, 0, 3, 2, 4, 5, 7, 4, 7, 6, 0, 1, 5, 0, 5, 4,
                                   2, 3, 7, 2, 7, 6, 0, 2, 6, 0, 6, 4, 1, 3, 7, 1, 7, 5};
    auto cam = frame_model({-0.3f, -1, -0.2f}, {0.3f, 1, 0.2f}, 470.0f / 340.0f);
    for (const float yaw : {0.0f, 0.7f, 1.57f, 3.0f}) {
        cam.yaw = yaw;
        const auto img = rasterize_model(v, {}, idx, {{0, idx.size(), nullptr}}, cam, 94, 68);
        // Nothing touches the border, and the figure fills most of the height.
        std::size_t border = 0, top = 68, bottom = 0;
        for (unsigned y = 0; y < 68; ++y)
            for (unsigned x = 0; x < 94; ++x)
                if (img.rgba[(y * 94u + x) * 4u + 3]) {
                    border += x == 0 || y == 0 || x == 93 || y == 67;
                    top = std::min<std::size_t>(top, y);
                    bottom = std::max<std::size_t>(bottom, y);
                }
        CHECK_EQ(border, std::size_t{0});
        CHECK_TRUE(bottom - top > 50);
    }
}

namespace {

struct PackTl {
    std::vector<std::uint8_t> bytes;
    openusm::format::PcPackDirectory dir;
};

std::optional<PackTl> open_pack(const std::string& path) {
    auto bytes = openusm::fs::read_file(path);
    if (!bytes) return std::nullopt;
    auto dir = openusm::format::parse_pcpack_directory(bytes->data(), bytes->size());
    if (!dir) return std::nullopt;
    return PackTl{std::move(*bytes), std::move(*dir)};
}

// Decodes TL1 texture `name` of a pack; nullopt when absent or undecodable.
std::optional<openusm::format::DdsImage> tl1_texture(const PackTl& pack, std::uint32_t hash) {
    for (const auto& row : pack.dir.tl_entries) {
        if (row.tl_type != 1 || row.name_hash != hash || !row.payload_size) continue;
        const auto view = openusm::format::pcpack_payload_view(pack.bytes.data(), pack.bytes.size(), row);
        if (!view) return std::nullopt;
        auto image = openusm::format::decode_dds_image(view->data, view->size, 0);
        if (!image) return std::nullopt;
        return std::move(*image);
    }
    return std::nullopt;
}

bool has_content(const openusm::format::DdsImage& image) {
    for (std::size_t i = 0; i + 3 < image.rgba.size(); i += 4)
        if (image.rgba[i + 3] >= 128 && std::max({image.rgba[i], image.rgba[i + 1], image.rgba[i + 2]}) > 24) return true;
    return false;
}

struct Rect {
    float l, t, r, b;
};
Rect rect_of(const openusm::format::PcPanelSection& s) {
    Rect r{1e9f, 1e9f, -1e9f, -1e9f};
    for (const auto& v : s.vertices) {
        r.l = std::min(r.l, v.x);
        r.t = std::min(r.t, v.y);
        r.r = std::max(r.r, v.x);
        r.b = std::max(r.b, v.y);
    }
    return r;
}

}  // namespace

// The broken screens of the first port: opaque untextured frames drawn over
// the icons, the main icon and the main window. Under the depth order every
// opaque untextured section lies behind any textured section it mostly
// covers; under panel file order it does not (the positive control).
OPENUSM_TEST(UnlockablesCorpus, no_untextured_quad_covers_content_in_depth_order) {
    const char* root_env = std::getenv("OPENUSM_CORPUS");
    if (!root_env || !*root_env) SKIP_AT("set OPENUSM_CORPUS for the unlockables panels");
    const std::string root = root_env;
    const std::array<std::pair<const char*, const char*>, 7> panels{{
        {"UNLOCKABLES.PCPACK", "unlock_menu"},
        {"UNLOCKABLES_CHARS_COSTUMES.PCPACK", "unlock_chars"},
        {"UNLOCKABLES_CHARS_COSTUMES.PCPACK", "unlock_costumes"},
        {"UNLOCKABLES_COVERS.PCPACK", "unlock_covers"},
        {"UNLOCKABLES_LANDMARKS.PCPACK", "unlock_landmarks"},
        {"UNLOCKABLES_CONCEPT_ART_A.PCPACK", "unlock_conarta"},
        {"UNLOCKABLES_CONCEPT_ART_B.PCPACK", "unlock_conartb"},
    }};
    const auto game = open_pack(root + "/GAME.PCPACK");
    const auto chars = open_pack(root + "/UNLOCKABLES_CHARS_COSTUMES.PCPACK");
    CHECK_TRUE(game && chars);
    std::size_t depth_bad = 0, file_bad = 0, pairs = 0, textures = 0, missing = 0, blank = 0;
    for (const auto& [file, name] : panels) {
        const auto bytes = payload(root + "/" + file, retail_hash(name), 18u);
        CHECK_MSG(bytes.has_value(), name);
        const auto panel = openusm::format::parse_pc_panel({bytes->data(), bytes->size()}, true, false);
        CHECK_OK(panel, name);
        const auto pack = open_pack(root + "/" + file);
        CHECK_TRUE(pack.has_value());
        // textured: a texture that shows (not every vertex black, which the
        // frame borders of the slot quads are); opaque: every vertex alpha 0xFF.
        struct Item { std::size_t quad; float depth; Rect r; bool textured, opaque; };
        std::vector<Item> items;
        for (std::size_t q = 0; q < panel->quads.size(); ++q)
            for (const auto& s : panel->quads[q].sections) {
                bool opaque = true, shown = false;
                for (const auto& v : s.vertices) {
                    opaque = opaque && (v.color >> 24) == 0xffu;
                    shown = shown || (v.color & 0xffffffu) != 0;
                }
                items.push_back({q, panel->quads[q].depth, rect_of(s), !s.texture.empty() && shown, opaque});
                if (s.texture.empty()) continue;
                ++textures;
                const auto hash = retail_hash(s.texture);
                auto image = tl1_texture(*pack, hash);
                if (!image) image = tl1_texture(*chars, hash);
                if (!image) image = tl1_texture(*game, hash);
                if (!image) {
                    ++missing;
                    std::printf("    [unlock] %s: texture %s missing\n", name, s.texture.c_str());
                } else if (!has_content(*image)) {
                    ++blank;
                }
            }
        for (const auto& cover : items) {
            if (cover.textured || !cover.opaque) continue;
            for (const auto& content : items) {
                if (!content.textured || content.quad == cover.quad) continue;
                if (content.r.t >= 480 || content.r.b <= 0) continue;  // carousel rows off screen
                if (content.depth >= 1000) continue;  // the background layer (bkg quads, depth 1000)
                const float area = (content.r.r - content.r.l) * (content.r.b - content.r.t);
                const float w = std::min(cover.r.r, content.r.r) - std::max(cover.r.l, content.r.l);
                const float h = std::min(cover.r.b, content.r.b) - std::max(cover.r.t, content.r.t);
                if (area <= 0 || w <= 0 || h <= 0 || w * h < 0.5f * area) continue;
                ++pairs;
                if (cover.depth < content.depth) {
                    ++depth_bad;
                    std::printf("    [unlock] %s: %s (depth %.0f) covers %s (depth %.0f)\n", name,
                                panel->quads[cover.quad].name.c_str(), double(cover.depth),
                                panel->quads[content.quad].name.c_str(), double(content.depth));
                }
                file_bad += cover.quad > content.quad;
            }
        }
    }
    std::printf("    [unlock] textures=%zu missing=%zu blank=%zu overlap_pairs=%zu depth_order_bad=%zu file_order_bad=%zu\n",
                textures, missing, blank, pairs, depth_bad, file_bad);
    CHECK_TRUE(pairs > 0);
    CHECK_TRUE(file_bad > 0);  // positive control: the old order did cover content
    CHECK_EQ(depth_bad, std::size_t{0});
    CHECK_EQ(missing, std::size_t{0});
    CHECK_EQ(blank, std::size_t{0});
}

// Every texture the pages swap in (set_info SetTexture) exists and has content.
OPENUSM_TEST(UnlockablesCorpus, swapped_textures_exist_and_are_not_blank) {
    const char* root_env = std::getenv("OPENUSM_CORPUS");
    if (!root_env || !*root_env) SKIP_AT("set OPENUSM_CORPUS for the unlockables textures");
    const std::string root = root_env;
    std::size_t found = 0, wanted = 0;
    const auto need = [&](const std::vector<std::string>& packs, const std::string& texture) {
        ++wanted;
        for (const auto& file : packs) {
            const auto pack = open_pack(root + "/" + file);
            if (!pack) continue;
            const auto image = tl1_texture(*pack, retail_hash(texture));
            if (image && has_content(*image)) {
                ++found;
                return;
            }
        }
        std::printf("    [unlock] %s not found\n", texture.c_str());
    };
    for (const auto* t : kCharacterIcons) need({"UNLOCKABLES_CHARS_COSTUMES.PCPACK"}, t);
    for (const auto* t : kCostumeIcons) need({"UNLOCKABLES_CHARS_COSTUMES.PCPACK"}, t);
    const std::vector<std::string> covers{"UNLOCKABLES_COVERS_TEXTURES_A.PCPACK", "UNLOCKABLES_COVERS_TEXTURES_B.PCPACK",
                                          "UNLOCKABLES_COVERS_TEXTURES_C.PCPACK", "UNLOCKABLES_COVERS_TEXTURES_D.PCPACK"};
    for (const auto* t : kCoverFiles) need(covers, t);
    need({"UNLOCKABLES_COVERS.PCPACK"}, "u_cov_00_cov");
    for (const auto* t : kLandmarkFiles) {
        need({"UNLOCKABLES_LANDMARKS.PCPACK"}, std::string("u_i_big_") + t);
        need({"UNLOCKABLES_LANDMARKS.PCPACK"}, std::string("u_i_full_") + t);
    }
    std::size_t images = 0;
    for (std::size_t i = 1; i <= kConceptCount; ++i) {
        char big[40], full[40], pack[64], first[40];
        std::snprintf(big, sizeof(big), "u_i_conarta_big_%02zu", i);
        std::snprintf(full, sizeof(full), "u_i_conarta_full_%02zu", i);
        std::snprintf(pack, sizeof(pack), "UNLOCKABLES_CONCEPT_ART_M%02zu.PCPACK", i);
        std::snprintf(first, sizeof(first), "u_i_conartb_m%02zu_01", i);
        need({"UNLOCKABLES_CONCEPT_ART_A.PCPACK"}, big);
        need({"UNLOCKABLES_CONCEPT_ART_A.PCPACK"}, full);
        need({pack}, first);
        const auto mission = open_pack(root + "/" + pack);
        if (!mission) continue;
        for (std::size_t k = 1; k < kConceptImageLimit; ++k) {
            char name[40];
            std::snprintf(name, sizeof(name), "u_i_conartb_m%02zu_%02zu", i, k);
            if (!tl1_texture(*mission, retail_hash(name))) break;
            ++images;
        }
    }
    std::printf("    [unlock] swapped textures %zu/%zu, concept images %zu\n", found, wanted, images);
    CHECK_EQ(found, wanted);
    CHECK_TRUE(images >= kConceptCount);
    // Negative control: a name no pack holds is not found.
    const auto a = open_pack(root + "/UNLOCKABLES_LANDMARKS.PCPACK");
    CHECK_FALSE(tl1_texture(*a, retail_hash("u_i_full_not_a_landmark")).has_value());
}

// The viewer packs' entity mesh: the row named like the entity (0x63FC90
// spawns that name), else the largest skinned row; decoded, it renders a
// standing (taller than wide), non-empty figure.
OPENUSM_TEST(UnlockablesCorpus, viewer_models_render_a_standing_figure) {
    const char* root_env = std::getenv("OPENUSM_CORPUS");
    if (!root_env || !*root_env) SKIP_AT("set OPENUSM_CORPUS for the viewer packs");
    const std::string root = root_env;
    std::vector<std::string> files(kCharacterFiles.begin(), kCharacterFiles.end());
    files.insert(files.end(), kCostumeViewerFiles.begin(), kCostumeViewerFiles.end());
    std::size_t rendered = 0, named = 0;
    for (const auto& file : files) {
        const auto pack = open_pack(root + "/CH_VWR_" + upper(file) + ".PCPACK");
        CHECK_MSG(pack.has_value(), file.c_str());
        const openusm::format::TlDirectoryEntry* mesh = nullptr;
        for (const auto& row : pack->dir.tl_entries)
            if (row.tl_type == 2 && row.payload_size && row.name_hash == retail_hash(file)) mesh = &row;
        named += mesh != nullptr;
        if (!mesh)
            for (const auto& row : pack->dir.tl_entries) {
                if (row.tl_type != 2 || !row.payload_size) continue;
                const bool rig = std::any_of(pack->dir.tl_entries.begin(), pack->dir.tl_entries.end(),
                    [&](const auto& s) { return s.tl_type == 11 && s.name_hash == row.name_hash; });
                if (rig && (!mesh || row.payload_size > mesh->payload_size)) mesh = &row;
            }
        if (!mesh)  // packs without a skeleton (ultimate_spiderman_vwr, venom_viewer): the largest row
            for (const auto& row : pack->dir.tl_entries)
                if (row.tl_type == 2 && row.payload_size && (!mesh || row.payload_size > mesh->payload_size)) mesh = &row;
        CHECK_MSG(mesh != nullptr, file.c_str());
        const auto view = openusm::format::pcpack_payload_view(pack->bytes.data(), pack->bytes.size(), *mesh);
        CHECK_TRUE(view.has_value());
        const auto parsed = openusm::format::parse_pcmesh(view->data, view->size);
        CHECK_OK(parsed, file.c_str());
        // The meshes the viewer shows: the entity's first variant (U19 table)
        // or, without one, every mesh no other mesh lists as its LOD.
        std::vector<std::size_t> shown;
        for (const auto& e : pack->dir.generic_entries) {
            if (e.key_type != openusm::format::kEntityKeyType || e.name_hash != mesh->name_hash || !e.payload_size) continue;
            const auto ent = openusm::format::pcpack_payload_view(pack->bytes.data(), pack->bytes.size(), e);
            if (!ent) continue;
            const auto table = openusm::format::find_entity_variant_table(ent->data, ent->size);
            if (table && table->has_value() && !(*table)->variants.empty()) {
                const auto applied = openusm::format::apply_entity_variant((*table)->variants.front(), [] { return 0u; });
                shown.assign(applied.meshes.begin(), applied.meshes.end());
            }
        }
        if (shown.empty())
            for (std::size_t m = 0; m < parsed->meshes.size(); ++m) {
                const auto& part = parsed->meshes[m];
                const bool lod = std::any_of(parsed->meshes.begin(), parsed->meshes.end(), [&](const auto& parent) {
                    return &parent != &part && std::any_of(parent.lods.begin(), parent.lods.end(), [&](const auto& link) {
                        return link.name.hash == part.name.hash && link.name.text() == part.name.text();
                    });
                });
                if (!lod) shown.push_back(m);
            }
        std::vector<openusm::render::Vertex> v;
        std::vector<std::uint32_t> indices;
        std::array<float, 3> lo{1e9f, 1e9f, 1e9f}, hi{-1e9f, -1e9f, -1e9f};
        for (const auto m : shown) {
            if (m >= parsed->meshes.size()) continue;
            const auto decoded = openusm::format::decode_pcmesh_mesh(view->data, view->size, *parsed, m);
            if (!decoded) continue;
            const auto base = static_cast<std::uint32_t>(v.size());
            for (const auto i : decoded->indices) indices.push_back(base + i);
            for (const auto& d : decoded->vertices) {
                v.push_back(mv(d.position[0], d.position[1], d.position[2], 0xffffffffu));
                for (std::size_t j = 0; j < 3; ++j) {
                    lo[j] = std::min(lo[j], d.position[j]);
                    hi[j] = std::max(hi[j], d.position[j]);
                }
            }
        }
        CHECK_MSG(!v.empty(), file.c_str());
        const auto cam = openusm::render::frame_model(lo, hi, 470.0f / 340.0f);
        const auto img = openusm::render::rasterize_model(v, {}, indices, {{0, indices.size(), nullptr}}, cam, 235, 170);
        const auto cover = openusm::render::model_view_coverage(img);
        // Y up: a figure (bind T-pose included) is far taller than it is deep.
        const bool standing = hi[1] - lo[1] > 1.2f * (hi[2] - lo[2]);
        if (cover.covered * 50 >= cover.pixels && standing) ++rendered;
        else std::printf("    [unlock] %s covered=%zu/%zu height=%.2f width=%.2f depth=%.2f\n", file.c_str(), cover.covered,
                         cover.pixels, double(hi[1] - lo[1]), double(hi[0] - lo[0]), double(hi[2] - lo[2]));
    }
    std::printf("    [unlock] viewer models rendered %zu/%zu, named rows %zu\n", rendered, files.size(), named);
    CHECK_EQ(rendered, files.size());
}

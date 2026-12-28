// format/gab_database, world/gab_manager and the speaker half of the entity
// variant. Synthetic images test the software; the corpus case reads the
// shipped GAB_DATABASE of GAME.PCPACK.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/entity_variant.h"
#include "format/gab_database.h"
#include "test_harness.h"
#include "world/gab_manager.h"

using namespace openusm;
using namespace openusm::world;

namespace {

struct Image {
    std::vector<std::uint8_t> b;
    void u32(std::uint32_t v) { for (int i = 0; i < 4; ++i) b.push_back(static_cast<std::uint8_t>(v >> (8 * i))); }
    void f32(float v) { std::uint32_t w; std::memcpy(&w, &v, 4); u32(w); }
};

// speakers -> {expression hash, cooldown, lines}
struct Expr { std::uint32_t name; float cooldown; std::vector<std::pair<std::uint32_t, std::uint32_t>> lines; };
Image image(const std::vector<std::pair<std::string, std::vector<Expr>>>& speakers) {
    Image out;
    out.u32(0); out.u32(static_cast<std::uint32_t>(speakers.size())); out.u32(0); out.u32(0); out.u32(0);
    for (std::size_t i = 0; i < speakers.size(); ++i) out.u32(0);
    for (const auto& [id, expressions] : speakers) {
        for (char c : id) out.b.push_back(static_cast<std::uint8_t>(c));
        out.b.push_back(0xCD);
        out.u32(0); out.u32(static_cast<std::uint32_t>(expressions.size())); out.u32(0); out.u32(0); out.u32(0);
        for (std::size_t i = 0; i < expressions.size(); ++i) out.u32(0);
        for (const auto& e : expressions) {
            out.u32(e.name); out.f32(e.cooldown); out.u32(0);
            out.u32(static_cast<std::uint32_t>(e.lines.size())); out.u32(0); out.u32(0);
            for (const auto& [line, sound] : e.lines) out.u32(line), out.u32(sound);
        }
    }
    return out;
}

format::GabDatabase two_speakers() {
    const auto data = image({{"FW1", {{10, 5.0f, {{1, 101}, {2, 102}, {3, 103}}}}},
                             {"MW1", {{10, 5.0f, {{1, 201}, {2, 202}}}, {20, 30.0f, {{9, 209}}}}}});
    auto parsed = format::GabDatabase::parse(data.b.data(), data.b.size());
    return parsed ? std::move(*parsed) : format::GabDatabase{};
}
int zero() { return 0; }

OPENUSM_TEST(Gabs, a_respected_team_that_speaks_drops_the_line_or_makes_it_wait) {
    const auto db = two_speakers();
    GabManager gabs;
    gabs.set_database(&db);
    VoiceBox box;
    box.speaker = "MW1";
    box.hushed = true;  // 0x6D1220
    CHECK_FALSE(gabs.say(box, {10, GabMode::interrupt, GabPriority::high, GabKind::gab}, zero).has_value());
    CHECK_TRUE(box.queue.empty());
    CHECK_FALSE(gabs.say(box, {10, GabMode::wait, GabPriority::low, GabKind::gab}, zero).has_value());
    CHECK_EQ(box.queue.size(), std::size_t{1});
    box.hushed = false;
    CHECK_TRUE(gabs.advance_box(box, 0.1f, true, zero).has_value());
}
}  // namespace

OPENUSM_TEST(Gabs, database_walks_every_byte_and_finds_by_speaker_and_expression) {
    auto data = image({{"FW1", {{10, 5.0f, {{1, 101}}}}}, {"MW1", {}}});
    const auto db = format::GabDatabase::parse(data.b.data(), data.b.size());
    CHECK_TRUE(db.has_value());
    CHECK_EQ(db->speakers().size(), std::size_t{2});
    CHECK_TRUE(db->find("fw1", 10) != nullptr);   // _strnicmp
    CHECK_TRUE(db->find("FW1", 11) == nullptr);
    CHECK_TRUE(db->find("ZZZ", 10) == nullptr);
    CHECK_FALSE(format::GabDatabase::parse(data.b.data(), data.b.size() - 1).has_value());
    data.b.push_back(0);
    CHECK_FALSE(format::GabDatabase::parse(data.b.data(), data.b.size()).has_value());
}

OPENUSM_TEST(Gabs, a_line_said_by_one_speaker_is_not_repeated_by_another) {
    const auto db = two_speakers();
    GabManager gabs;
    gabs.set_database(&db);
    const auto first = gabs.pick("MW1", 10, zero);
    CHECK_TRUE(first && first->sound == 201);
    const auto second = gabs.pick("FW1", 10, zero);      // line 1 is taken
    CHECK_TRUE(second && second->sound == 102);
    CHECK_FALSE(gabs.pick("MW1", 10, zero).has_value()); // 1 and 2 both said
    gabs.advance(4.9f);
    CHECK_FALSE(gabs.pick("MW1", 10, zero).has_value());
    gabs.advance(0.2f);
    CHECK_TRUE(gabs.pick("MW1", 10, zero).has_value());
}

OPENUSM_TEST(Gabs, an_unavailable_recording_does_not_consume_a_line_or_change_the_actor) {
    const auto db = two_speakers();
    GabManager gabs;
    gabs.set_database(&db);
    const auto only_second = [](RetailStringHash wave) { return wave == 102; };
    const auto second = gabs.pick("FW1", 10, zero, only_second);
    CHECK_TRUE(second && second->line == 2 && second->sound == 102);
    CHECK_FALSE(gabs.pick("FW1", 10, zero, only_second).has_value());
    const auto first = gabs.pick("MW1", 10, zero);
    CHECK_TRUE(first && first->line == 1 && first->sound == 201);
    CHECK_FALSE(gabs.pick("MW1", 10, zero).has_value());
}

OPENUSM_TEST(Gabs, the_last_free_line_is_never_drawn_while_others_are_free) {
    const auto db = two_speakers();
    std::set<std::uint32_t> heard;
    for (int draw = 0; draw < 32768; draw += 7) {
        GabManager gabs;
        gabs.set_database(&db);
        if (const auto line = gabs.pick("FW1", 10, [&] { return draw; })) heard.insert(line->sound);
    }
    CHECK_TRUE(heard == (std::set<std::uint32_t>{101, 102}));  // 0x5D9984: count - 1
}

OPENUSM_TEST(Gabs, voice_box_modes_and_priorities) {
    const auto db = two_speakers();
    const auto ask = [&](float remaining, GabPriority speaking, GabMode mode, GabPriority priority) {
        GabManager gabs;
        gabs.set_database(&db);
        VoiceBox box;
        box.speaker = "MW1";
        box.remaining = remaining;
        box.priority = speaking;
        const auto play = gabs.say(box, {10, mode, priority, GabKind::gab}, zero);
        return std::pair{play.has_value() && play->sound != 0, box.queue.size()};
    };
    using P = GabPriority; using M = GabMode;
    CHECK_TRUE(ask(0, P::high, M::interrupt, P::low) == std::pair(true, std::size_t{0}));
    CHECK_TRUE(ask(1, P::low, M::interrupt, P::low) == std::pair(false, std::size_t{0}));
    CHECK_TRUE(ask(1, P::low, M::interrupt, P::medium) == std::pair(true, std::size_t{0}));
    CHECK_TRUE(ask(1, P::low, M::interrupt_lequal, P::low) == std::pair(true, std::size_t{0}));
    CHECK_TRUE(ask(1, P::medium, M::interrupt_lequal, P::low) == std::pair(false, std::size_t{0}));
    CHECK_TRUE(ask(1, P::low, M::wait, P::low) == std::pair(false, std::size_t{1}));
    CHECK_TRUE(ask(1, P::high, M::interrupt, P::high) == std::pair(false, std::size_t{1}));
}

OPENUSM_TEST(Gabs, a_waiting_line_plays_when_the_speaker_falls_silent) {
    const auto db = two_speakers();
    GabManager gabs;
    gabs.set_database(&db);
    VoiceBox box;
    box.speaker = "MW1";
    CHECK_TRUE(gabs.say(box, {10}, zero).has_value());
    GabManager::started(box, 1.0f);
    CHECK_FALSE(gabs.say(box, {20, GabMode::wait}, zero).has_value());
    CHECK_FALSE(gabs.advance_box(box, 0.5f, true, zero).has_value());
    const auto play = gabs.advance_box(box, 0.6f, true, zero);
    CHECK_TRUE(play && play->sound == 209 && !play->interrupts);
    GabManager::started(box, 1.0f);
    const auto hushed = gabs.advance_box(box, 0.1f, false, zero);
    CHECK_TRUE(hushed && hushed->interrupts && !hushed->sound && box.remaining == 0);
}

OPENUSM_TEST(Gabs, an_enemy_barks_once_in_five_seconds_and_only_with_a_voice) {
    const auto db = two_speakers();
    GabManager gabs;
    gabs.set_database(&db);
    VoiceBox mute;
    CHECK_FALSE(gabs.bark(mute, 10, zero).has_value());
    VoiceBox box;
    box.speaker = "MW1";
    CHECK_TRUE(gabs.bark(box, 10, zero).has_value());
    CHECK_FALSE(gabs.bark(box, 20, zero).has_value());
    static_cast<void>(gabs.advance_box(box, 5.1f, true, zero));
    CHECK_TRUE(gabs.bark(box, 20, zero).has_value());
}

OPENUSM_TEST(Gabs, the_speaker_comes_from_the_dressed_part) {
    format::EntityVariantTable table;
    format::EntityVariant variant;
    variant.parts = {static_cast<std::uint8_t>(0x80 | 3), static_cast<std::uint8_t>(0x80 | 5)};
    variant.frames = {0, format::kVariantRandomFrame};
    table.voices.resize(2);
    table.voices[0].part = 5; table.voices[0].frame_lo = 0; table.voices[0].frame_hi = 1; table.voices[0].ids = {"MW1", "MW2"};
    table.voices[1].part = 5; table.voices[1].frame_lo = 2; table.voices[1].frame_hi = 2; table.voices[1].ids = {"MB1"};
    // Random frame byte 5 -> 5 % 3 = 2; byte 3 -> 0.
    CHECK_EQ(format::pick_variant_speaker(table, variant, 5, [] { return 0u; }), std::string("MB1"));
    CHECK_EQ(format::pick_variant_speaker(table, variant, 3, [] { return 0u; }), std::string("MW1"));
    CHECK_EQ(format::pick_variant_speaker(table, variant, 3, [] { return 32767u; }), std::string("MW2"));
    variant.parts = {static_cast<std::uint8_t>(0x80 | 9)};
    variant.frames = {0};
    CHECK_TRUE(format::pick_variant_speaker(table, variant, 3, [] { return 0u; }).empty());
}

OPENUSM_TEST(GabsCorpus, game_pack_database) {
    const char* corpus = std::getenv("OPENUSM_CORPUS");
    if (!corpus || !*corpus) SKIP_AT("OPENUSM_CORPUS is not set");
    const auto pack = fs::read_file(std::string(corpus) + "/GAME.PCPACK");
    CHECK_TRUE(pack.has_value());
    const auto db = format::GabDatabase::from_pack(pack->data(), pack->size());
    CHECK_TRUE(db.has_value());
    std::size_t lines = 0;
    std::map<std::string, std::set<std::string>> owners;
    for (const auto& speaker : db->speakers())
        for (const auto& e : speaker.expressions) {
            lines += e.lines.size();
            for (const char* name : {"THUG_WATK", "THUG_WBEY", "THUG_TDMG", "greet"})
                if (e.name == retail_hash(name) && !e.lines.empty()) owners[name].insert(speaker.id);
        }
    std::printf("GAB_DATABASE speakers=%zu lines=%zu watk=%zu greet=%zu tdmg=%zu wbey=%zu\n", db->speakers().size(), lines,
                owners["THUG_WATK"].size(), owners["greet"].size(), owners["THUG_TDMG"].size(), owners["THUG_WBEY"].size());
    CHECK_EQ(db->speakers().size(), std::size_t{65});
    CHECK_EQ(lines, std::size_t{7088});
    // Positive controls first; then the two barks of 0x6AF3C0.
    CHECK_TRUE(!owners["THUG_WATK"].empty() && !owners["greet"].empty());
    CHECK_TRUE(owners["THUG_WBEY"].empty());
    for (const auto& id : owners["THUG_TDMG"]) CHECK_TRUE(id.rfind("9_", 0) == 0);
}

// Tests for engine/world/swing_audio: the retail web-swing sounds.
// Synthetic cases test the ported rules (they test the software, never the
// format, reference 13). Corpus cases (OPENUSM_CORPUS) check the shipped data: the
// WBK wave entries, the heroes' web sounds and the sound signals of their clips.
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string>
#include <vector>

#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/entity_sounds.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "format/wave_bank.h"
#include "test_harness.h"
#include "world/swing_audio.h"

namespace {

using openusm::retail_hash;
using openusm::format::EntitySounds;
using openusm::format::SoundGroupBag;
using openusm::world::Point;
using openusm::world::SwingAudio;
using openusm::world::SwingAudioFrame;
using openusm::world::SwingSoundAction;
using openusm::world::SwingSoundEvent;
using openusm::world::SwingSoundRole;

bool near(float a, float b, float eps = 1e-5f) { return std::fabs(a - b) <= eps; }

// A pointer the rest of the case dereferences: fail and stop when it is null.
#define REQUIRE_PTR(p)                              \
    do {                                            \
        if ((p) == nullptr) {                       \
            FAIL_AT("required pointer is null: " #p); \
            return;                                 \
        }                                           \
    } while (0)

const SwingSoundEvent* find_role(const std::vector<SwingSoundEvent>& events, SwingSoundRole role,
                                 SwingSoundAction action) {
    for (const auto& e : events)
        if (e.role == role && e.action == action) return &e;
    return nullptr;
}

bool in_set(std::uint32_t wave, std::initializer_list<const char*> names) {
    for (const char* n : names)
        if (retail_hash(n) == wave) return true;
    return false;
}

// Spider-Man's web groups and records, as his entity has them.
const EntitySounds& hero_sounds() {
    static const EntitySounds sounds = [] {
        EntitySounds out;
        const auto group = [&](const char* name, std::int32_t no_repeat, std::initializer_list<const char*> waves, float variance) {
            auto& one = out.groups[retail_hash(name)];
            one.no_repeat = no_repeat;
            for (const char* wave : waves) one.waves.push_back({retail_hash(wave), 0.2f, variance});
        };
        group("web_shot", 2, {"Web1TH", "Web2TH", "Web3TH"}, 0.15f);
        group("web_swing", 2, {"Web1Wi", "Web2Wi", "Web2Wi"}, 0.1f);
        group("web_shot_impact", 2, {"Web1P", "Web2P", "Web3P"}, 0.1f);
        group("WEB_ZIP", 2, {"WebZip_1", "WebZip_2", "WebZip_3"}, 0.15f);
        group("null_3d", -1, {"null_3d"}, 0);
        out.webs = {{retail_hash("SWING"), retail_hash("web_shot"), retail_hash("web_swing"), retail_hash("web_shot_impact"), 7},
                    {retail_hash("ZIP"), retail_hash("WEB_ZIP"), retail_hash("null_3d"), retail_hash("null_3d"), 10}};
        return out;
    }();
    return sounds;
}
std::optional<SoundGroupBag::Draw> draw_one(std::uint32_t group) {
    static SoundGroupBag bag;
    static std::uint32_t state = 1;
    return bag.draw(hero_sounds(), group, [] {
        state = state * 214013u + 2531011u;
        return static_cast<int>(state >> 16 & 0x7fffu);
    });
}

SwingAudioFrame moving(float speed, float dt = 1.0f / 30.0f) {
    SwingAudioFrame f;
    f.dt = dt;
    f.hero_velocity = {speed, 0, 0};
    f.sounds = &hero_sounds();
    f.draw = draw_one;
    return f;
}

}  // namespace

OPENUSM_TEST(SwingAudio, whoosh_starts_once_and_ramps_by_the_rate_per_frame) {
    SwingAudio audio;
    auto first = audio.frame(moving(60));
    const auto* play = find_role(first, SwingSoundRole::Whoosh, SwingSoundAction::Play);
    REQUIRE_PTR(play);
    CHECK_EQ(play->wave, retail_hash("spide027"));
    CHECK_TRUE(play->loop);
    CHECK_FALSE(play->positional);
    CHECK_TRUE(near(play->volume, 0.05f));  // 0 + 0.05 toward 1
    CHECK_TRUE(near(play->pitch, 1.05f));   // 1 + 0.05 toward 2
    // The step is per frame, not per second: a huge dt changes nothing.
    auto second = audio.frame(moving(60, 10.0f));
    CHECK_TRUE(find_role(second, SwingSoundRole::Whoosh, SwingSoundAction::Play) == nullptr);
    const auto* update = find_role(second, SwingSoundRole::Whoosh, SwingSoundAction::Update);
    REQUIRE_PTR(update);
    CHECK_TRUE(near(update->volume, 0.10f));
    CHECK_TRUE(near(update->pitch, 1.10f));
    for (int i = 0; i < 40; ++i) (void)audio.frame(moving(60));
    CHECK_TRUE(near(audio.whoosh_volume(), 1.0f));
    CHECK_TRUE(near(audio.whoosh_pitch(), 2.0f));
}

OPENUSM_TEST(SwingAudio, whoosh_maps_speed_20_to_60_linearly_and_clamps) {
    SwingAudio audio;
    for (int i = 0; i < 60; ++i) (void)audio.frame(moving(40));
    CHECK_TRUE(near(audio.whoosh_volume(), 0.5f));
    CHECK_TRUE(near(audio.whoosh_pitch(), 1.5f));
    for (int i = 0; i < 60; ++i) (void)audio.frame(moving(5));  // below 20 -> 20
    CHECK_TRUE(near(audio.whoosh_volume(), 0.0f));
    CHECK_TRUE(near(audio.whoosh_pitch(), 1.0f));
    for (int i = 0; i < 60; ++i) (void)audio.frame(moving(500));  // above 60 -> 60
    CHECK_TRUE(near(audio.whoosh_volume(), 1.0f));
    CHECK_TRUE(near(audio.whoosh_pitch(), 2.0f));
}

OPENUSM_TEST(SwingAudio, a_muted_frame_stores_zero_and_the_ramp_restarts_from_it) {
    SwingAudio audio;
    for (int i = 0; i < 30; ++i) (void)audio.frame(moving(60));
    CHECK_TRUE(near(audio.whoosh_volume(), 1.0f));
    auto f = moving(60);
    f.muted = true;
    auto events = audio.frame(f);
    const auto* silent = find_role(events, SwingSoundRole::Whoosh, SwingSoundAction::Update);
    REQUIRE_PTR(silent);
    CHECK_TRUE(near(silent->volume, 0.0f));
    events = audio.frame(moving(60));
    const auto* back = find_role(events, SwingSoundRole::Whoosh, SwingSoundAction::Update);
    REQUIRE_PTR(back);
    CHECK_TRUE(near(back->volume, 0.05f));
}

OPENUSM_TEST(SwingAudio, the_time_scale_multiplies_and_is_stored_in_the_pitch) {
    SwingAudio audio;
    auto f = moving(60);
    f.time_scale = 0.5f;
    (void)audio.frame(f);
    CHECK_TRUE(near(audio.whoosh_pitch(), 0.525f));  // (1 + 0.05) * 0.5
    (void)audio.frame(moving(60));
    CHECK_TRUE(near(audio.whoosh_pitch(), 0.575f));  // 0.525 + 0.05, scale 1
}

OPENUSM_TEST(SwingAudio, an_absent_hero_silences_but_never_starts_the_whoosh) {
    SwingAudio audio;
    auto f = moving(60);
    f.hero_present = false;
    CHECK_TRUE(audio.frame(f).empty());
    CHECK_FALSE(audio.whoosh_started());
    (void)audio.frame(moving(60));
    (void)audio.frame(moving(60));
    auto events = audio.frame(f);
    const auto* update = find_role(events, SwingSoundRole::Whoosh, SwingSoundAction::Update);
    REQUIRE_PTR(update);
    CHECK_TRUE(near(update->volume, 0.0f));
}

OPENUSM_TEST(SwingAudio, a_fired_web_plays_fire_then_moves_the_travel_wave_then_the_impact) {
    SwingAudio audio;
    SwingAudioFrame f = moving(30, 0.25f);
    f.hero_position = {0, 0, 0};
    f.anchor = {0, 14, 0};  // distance 14: total time 7/14 = 0.5 s
    f.web_fired = true;
    auto events = audio.frame(f);
    const auto* fire = find_role(events, SwingSoundRole::WebFire, SwingSoundAction::Play);
    REQUIRE_PTR(fire);
    CHECK_TRUE(in_set(fire->wave, {"Web1TH", "Web2TH", "Web3TH"}));
    CHECK_FALSE(fire->positional);
    CHECK_TRUE(fire->pitch >= 0.85f && fire->pitch <= 1.15f);
    const auto* travel = find_role(events, SwingSoundRole::WebTravel, SwingSoundAction::Play);
    REQUIRE_PTR(travel);
    CHECK_TRUE(in_set(travel->wave, {"Web1Wi", "Web2Wi"}));
    CHECK_TRUE(travel->positional);
    CHECK_TRUE(travel->pitch >= 0.9f && travel->pitch <= 1.1f);
    // The node is updated in the same frame: 0.25 of 0.5 s gone -> halfway.
    const auto* moved = find_role(events, SwingSoundRole::WebTravel, SwingSoundAction::Update);
    REQUIRE_PTR(moved);
    CHECK_EQ(moved->voice, travel->voice);
    CHECK_TRUE(near(moved->position[1], 7.0f));
    CHECK_TRUE(find_role(events, SwingSoundRole::WebImpact, SwingSoundAction::Play) == nullptr);
    CHECK_EQ(audio.travelling_webs(), std::size_t{1});
    // The hero moved: the travel point follows the CURRENT hero position.
    SwingAudioFrame g = moving(30, 0.25f);
    g.hero_position = {2, 0, 0};
    events = audio.frame(g);
    moved = find_role(events, SwingSoundRole::WebTravel, SwingSoundAction::Update);
    REQUIRE_PTR(moved);
    CHECK_TRUE(near(moved->position[0], 0.0f) && near(moved->position[1], 14.0f));
    const auto* impact = find_role(events, SwingSoundRole::WebImpact, SwingSoundAction::Play);
    REQUIRE_PTR(impact);
    CHECK_TRUE(in_set(impact->wave, {"Web1P", "Web2P", "Web3P"}));
    CHECK_FALSE(impact->positional);
    CHECK_EQ(audio.travelling_webs(), std::size_t{0});
}

OPENUSM_TEST(SwingAudio, the_travel_time_is_the_record_constant_over_the_distance) {
    SwingAudio audio;
    SwingAudioFrame f = moving(30, 0.0f);
    f.anchor = {0, 0, 70};  // 7/70 = 0.1 s
    f.web_fired = true;
    (void)audio.frame(f);
    auto events = audio.frame(moving(30, 0.09f));
    CHECK_TRUE(find_role(events, SwingSoundRole::WebImpact, SwingSoundAction::Play) == nullptr);
    events = audio.frame(moving(30, 0.02f));
    CHECK_TRUE(find_role(events, SwingSoundRole::WebImpact, SwingSoundAction::Play) != nullptr);
}

OPENUSM_TEST(SwingAudio, a_swing_ended_unfired_plays_the_same_web_sound) {
    SwingAudio audio;
    SwingAudioFrame f = moving(10, 0.0f);
    f.anchor = {0, 7, 0};
    f.swing_ended_unfired = true;
    const auto events = audio.frame(f);
    CHECK_TRUE(find_role(events, SwingSoundRole::WebFire, SwingSoundAction::Play) != nullptr);
    CHECK_TRUE(find_role(events, SwingSoundRole::WebTravel, SwingSoundAction::Play) != nullptr);
}

OPENUSM_TEST(SwingAudio, the_zip_record_fires_web_zip_and_a_silent_travel) {
    SwingAudio audio;
    SwingAudioFrame f = moving(10, 0.0f);
    f.anchor = {0, 0, 10};
    f.web_zip_fired = true;
    const auto events = audio.frame(f);
    const auto* fire = find_role(events, SwingSoundRole::WebFire, SwingSoundAction::Play);
    REQUIRE_PTR(fire);
    CHECK_TRUE(in_set(fire->wave, {"WebZip_1", "WebZip_2", "WebZip_3"}));
    const auto* travel = find_role(events, SwingSoundRole::WebTravel, SwingSoundAction::Play);
    REQUIRE_PTR(travel);
    CHECK_EQ(travel->wave, retail_hash("null_3d"));
}

OPENUSM_TEST(SwingAudio, no_web_sound_without_a_hero_and_nodes_are_dropped) {
    SwingAudio audio;
    SwingAudioFrame f = moving(10, 0.0f);
    f.hero_present = false;
    f.web_fired = true;
    f.anchor = {0, 10, 0};
    CHECK_TRUE(audio.frame(f).empty());
    f.hero_present = true;
    (void)audio.frame(f);
    CHECK_EQ(audio.travelling_webs(), std::size_t{1});
    SwingAudioFrame gone = moving(10, 0.0f);
    gone.hero_present = false;
    const auto events = audio.frame(gone);
    CHECK_TRUE(find_role(events, SwingSoundRole::WebImpact, SwingSoundAction::Play) == nullptr);
    CHECK_EQ(audio.travelling_webs(), std::size_t{0});
}

OPENUSM_TEST(SwingAudio, a_zero_distance_web_never_times_out) {
    SwingAudio audio;
    SwingAudioFrame f = moving(10, 1.0f);
    f.web_fired = true;  // anchor == hero
    (void)audio.frame(f);
    for (int i = 0; i < 10; ++i) (void)audio.frame(moving(10, 1.0f));
    CHECK_EQ(audio.travelling_webs(), std::size_t{1});
}

OPENUSM_TEST(SwingAudio, a_hero_without_webs_has_only_the_wind) {
    SwingAudio audio;
    EntitySounds venom = hero_sounds();
    venom.webs.clear();
    SwingAudioFrame f = moving(30);
    f.sounds = &venom;
    f.anchor = {0, 10, 0};
    f.web_fired = f.web_zip_fired = true;
    const auto events = audio.frame(f);
    CHECK_EQ(events.size(), std::size_t{1});
    CHECK_TRUE(events[0].role == SwingSoundRole::Whoosh);
    CHECK_EQ(audio.travelling_webs(), std::size_t{0});
}

OPENUSM_TEST(SwingAudio, a_landing_is_as_loud_as_the_fall) {
    using openusm::world::jump_land_volume;
    CHECK_TRUE(near(jump_land_volume(-1), 0) && near(jump_land_volume(0), 0));
    CHECK_TRUE(near(jump_land_volume(2.5f), 0.25f));
    CHECK_TRUE(near(jump_land_volume(10), 1) && near(jump_land_volume(80), 1));
}

// ---------------------------------------------------------------------------
// Corpus

namespace {

std::string corpus_root() {
    const char* env = std::getenv("OPENUSM_CORPUS");
    return env && *env ? std::string(env) : std::string();
}

// The sounds of the entity `name` of a hero's pack.
std::optional<EntitySounds> pack_sounds(const std::string& root, const std::string& pack) {
    using namespace openusm::format;
    const auto bytes = openusm::fs::read_file(root + "/" + pack + ".PCPACK");
    if (!bytes) return std::nullopt;
    const auto directory = parse_pcpack_directory(bytes->data(), bytes->size());
    if (!directory) return std::nullopt;
    for (const auto& row : directory->generic_entries) {
        if (row.key_type != 4 || !row.payload_size) continue;
        const auto view = pcpack_payload_view(bytes->data(), bytes->size(), row);
        if (!view) continue;
        if (auto sounds = find_entity_sounds(view->data, view->size, retail_hash("whoosh"))) return sounds;
    }
    return std::nullopt;
}

}  // namespace

OPENUSM_TEST(SwingAudioCorpus, every_recovered_wave_is_a_shipped_wbk_entry_and_only_the_whoosh_loops) {
    const auto root = corpus_root();
    if (root.empty()) SKIP_AT("set OPENUSM_CORPUS for the WBK banks");
    auto files = openusm::fs::list_files_recursive(root + "/../../Sound/pc");
    CHECK_OK(files, "sound directory");
    std::vector<openusm::format::WaveBank> banks;
    for (const auto& f : *files) {
        if (f.size() < 4 || f.compare(f.size() - 4, 4, ".WBK") != 0) continue;
        auto bytes = openusm::fs::read_file(f);
        CHECK_OK(bytes, f.c_str());
        auto bank = openusm::format::parse_wave_bank(*bytes);
        CHECK_OK(bank, f.c_str());
        banks.push_back(std::move(*bank));
    }
    CHECK_EQ(banks.size(), std::size_t{128});
    const auto entry = [&](const char* name) -> const openusm::format::WaveBankEntry* {
        for (const auto& bank : banks)
            for (const auto& e : bank.entries)
                if (e.hash == openusm::retail_hash(name)) return &e;
        return nullptr;
    };
    // Positive and negative controls (reference 22).
    CHECK_TRUE(entry("FS_PET_L_1") != nullptr);
    CHECK_TRUE(entry("NOT_A_SOUND_XYZ") == nullptr);
    const auto sounds = pack_sounds(root, "ULTIMATE_SPIDERMAN");
    if (!sounds) {
        FAIL_AT("Spider-Man's sounds");
        return;
    }
    const auto by_hash = [&](std::uint32_t hash) -> const openusm::format::WaveBankEntry* {
        for (const auto& bank : banks)
            for (const auto& e : bank.entries)
                if (e.hash == hash) return &e;
        return nullptr;
    };
    for (const char* group : {"web_shot", "web_swing", "web_shot_impact", "WEB_ZIP", "leap_short", "leap_long", "flip"}) {
        const auto found = sounds->groups.find(retail_hash(group));
        CHECK_MSG(found != sounds->groups.end() && !found->second.waves.empty(), group);
        if (found == sounds->groups.end()) continue;
        for (const auto& wave : found->second.waves) {
            const auto* e = by_hash(wave.wave);
            CHECK_MSG(e != nullptr && (e->flags & 0x08u) == 0u, group);  // one-shots: flags 0x01
        }
    }
    CHECK_MSG(entry("null_3d") == nullptr, "null_3d is expected to be silent");
    const auto* whoosh = entry("spide027");
    REQUIRE_PTR(whoosh);
    if (whoosh) CHECK_EQ(static_cast<unsigned>(whoosh->flags), 0x09u);  // as VH_USM_Engine_Loop01
    const auto* loop = entry("VH_USM_Engine_Loop01");
    REQUIRE_PTR(loop);
    if (loop) CHECK_EQ(static_cast<unsigned>(loop->flags), 0x09u);
}

OPENUSM_TEST(SwingAudioCorpus, every_web_hero_has_the_same_two_web_sounds) {
    const auto root = corpus_root();
    if (root.empty()) SKIP_AT("set OPENUSM_CORPUS for the heroes' packs");
    for (const char* pack : {"ULTIMATE_SPIDERMAN", "PETER_PARKER", "PETER_HOODED"}) {
        const auto sounds = pack_sounds(root, pack);
        CHECK_MSG(sounds && sounds->webs.size() == 2, pack);
        if (!sounds) continue;
        const auto* swing = sounds->web(retail_hash("SWING"));
        const auto* zip = sounds->web(retail_hash("ZIP"));
        CHECK_MSG(swing && zip, pack);
        if (!swing || !zip) continue;
        CHECK_TRUE(swing->fire == retail_hash("web_shot") && swing->travel == retail_hash("web_swing") &&
                   swing->impact == retail_hash("web_shot_impact"));
        const bool suit = std::string(pack) == "ULTIMATE_SPIDERMAN";
        CHECK_TRUE(near(swing->travel_constant, suit ? 7.0f : 6.5f));
        CHECK_TRUE(zip->fire == retail_hash("WEB_ZIP") && zip->travel == retail_hash("null_3d") &&
                   zip->impact == retail_hash("null_3d") && near(zip->travel_constant, 10));
        for (const auto hash : {swing->fire, swing->travel, swing->impact, zip->fire}) CHECK_MSG(sounds->groups.count(hash) == 1, pack);
        const auto car = sounds->surface_group(retail_hash("JUMP_LAND"), retail_hash("CAR"));
        CHECK_MSG(car == retail_hash("jump_land_car"), pack);
    }
    const auto venom = pack_sounds(root, "VENOM");
    CHECK_TRUE(venom && venom->webs.empty());
}

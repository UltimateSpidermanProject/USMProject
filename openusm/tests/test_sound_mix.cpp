// Tests for the retail sound rules: engine/world/sound_mix, city_audio and
// rumble, and the data they read (audio boxes, entity sounds, WBK parameters).
// Synthetic cases test the software; the SoundCorpus cases read the packs and
// banks of OPENUSM_CORPUS (reference 13).
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/audio_box.h"
#include "format/entity_sounds.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "format/sound_alias.h"
#include "format/wave_bank.h"
#include "test_harness.h"
#include "world/city_audio.h"
#include "world/rumble.h"
#include "world/sound_mix.h"

namespace {

namespace ca = openusm::world::city_audio;
namespace sm = openusm::world::sound;
using openusm::retail_hash;
using openusm::format::AudioBox;
using openusm::world::Point;
using openusm::world::RumbleManager;

bool near(float a, float b, float eps = 1e-3f) { return std::fabs(a - b) <= eps; }

AudioBox box(const char* sound, Point center, Point half, bool exterior = true) {
    AudioBox out;
    out.name = sound;
    out.center = center;
    out.half_extents = half;
    out.axes = {{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};
    out.exterior = exterior;
    out.ambients.push_back({43200, 43200, retail_hash(sound)});
    return out;
}

// The bed of `sound`; an id of 0 means there is none.
ca::BedTrack track(const ca::BedMixer& mixer, const char* sound) {
    for (const auto& row : mixer.tracks())
        if (row.sound == retail_hash(sound)) return row;
    return {};
}

std::string corpus_root() {
    const char* env = std::getenv("OPENUSM_CORPUS");
    return env ? env : "";
}

}  // namespace

OPENUSM_TEST(SoundMix, volume_is_clamped_and_written_in_hundredths_of_a_decibel) {
    CHECK_EQ(sm::millibels(1.0f), 0);
    CHECK_EQ(sm::millibels(3.0f), 0);
    CHECK_EQ(sm::millibels(0.5f), -602);
    CHECK_EQ(sm::millibels(0.0f), -8000);
    CHECK_TRUE(near(sm::voice_gain(0.25f), 0.25f));
    CHECK_EQ(sm::voice_gain(0.0f), 0.0f);
    CHECK_EQ(sm::voice_rate(20.0f), 100.0f);
    CHECK_EQ(sm::voice_rate(1e6f), 200000.0f);
}

OPENUSM_TEST(SoundMix, distance_follows_the_inverse_law_with_rolloff_two) {
    CHECK_EQ(sm::attenuation(0.0f, 5.0f), 1.0f);
    CHECK_EQ(sm::attenuation(5.0f, 5.0f), 1.0f);
    CHECK_TRUE(near(sm::attenuation(7.5f, 5.0f), 0.5f));
    CHECK_TRUE(near(sm::attenuation(10.0f, 5.0f), 1.0f / 3.0f));
    CHECK_TRUE(near(sm::attenuation(10.0f, 5.0f, 1.0f), 0.5f));
    const auto range = sm::sanitize({0.0f, 0.0f});
    CHECK_TRUE(near(range.near_distance, 0.1f) && near(range.far_distance, 0.2f));
}

OPENUSM_TEST(SoundMix, a_loop_keeps_its_voice_a_tenth_past_the_limit) {
    CHECK_TRUE(sm::audible(49.9f, 50.0f) && !sm::audible(50.0f, 50.0f));
    CHECK_TRUE(sm::loop_keeps_voice(true, 54.0f, 50.0f));
    CHECK_TRUE(!sm::loop_keeps_voice(false, 54.0f, 50.0f));
    CHECK_TRUE(!sm::loop_keeps_voice(true, 56.0f, 50.0f));
}

OPENUSM_TEST(SoundMix, panning_is_left_handed_and_keeps_the_power) {
    const sm::Listener listener;  // looking down +z, up +y: +x is the right
    const auto ahead = sm::spatial_gain(listener, {0, 0, 1}, {5, 50});
    CHECK_TRUE(near(ahead.left, sm::kCentre3d) && near(ahead.right, sm::kCentre3d));
    const auto right = sm::spatial_gain(listener, {1, 0, 0}, {5, 50});
    CHECK_TRUE(near(right.left, 0) && near(right.right, 0.5688f, 0.01f));
    const auto left = sm::spatial_gain(listener, {-1, 0, 0}, {5, 50});
    CHECK_TRUE(near(left.right, 0) && near(left.left, 0.5688f, 0.01f));
    // Behind equals ahead, and height alone never pans.
    const auto behind = sm::spatial_gain(listener, {0, 0, -1}, {5, 50});
    CHECK_TRUE(near(behind.left, behind.right) && near(behind.left, ahead.left));
    CHECK_EQ(sm::side_of(listener, {0, 9, 0}), 0.0f);
    CHECK_EQ(sm::side_of(listener, {3, 9, 0}), 1.0f);
    for (int degrees = 0; degrees <= 90; degrees += 5) {
        const auto gain = sm::pan_gain(std::sin(static_cast<float>(degrees) * 0.0174532925f));
        CHECK_TRUE(near(gain.left * gain.left + gain.right * gain.right, 0.332f));
    }
    // A listener turned to +x hears +z on its left.
    const sm::Listener turned{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}};
    CHECK_TRUE(near(sm::side_of(turned, {0, 0, 4}), -1.0f));
}

OPENUSM_TEST(SoundMix, scenes_silence_the_rest_and_cinematics_halve_it) {
    using sm::Group;
    CHECK_EQ(sm::duck({}, Group::Sfx, false), 1.0f);
    CHECK_EQ(sm::duck({false, false, true}, Group::Music, false), 0.5f);
    CHECK_EQ(sm::duck({false, false, true}, Group::Voice, false), 0.5f);
    CHECK_EQ(sm::duck({false, false, true}, Group::Cinematic, false), 1.0f);
    CHECK_EQ(sm::duck({true, false, true}, Group::Music, false), 0.0f);
    CHECK_EQ(sm::duck({false, true, false}, Group::Sfx, false), 0.0f);
    CHECK_EQ(sm::duck({true, false, false}, Group::Sfx, true), 1.0f);
}

OPENUSM_TEST(SoundMix, groups_and_pools_come_from_the_wave) {
    using sm::Group;
    using sm::Pool;
    CHECK_TRUE(sm::group_from_name("CINEMATIC") == Group::Cinematic);
    CHECK_TRUE(!sm::group_from_name("cinematics"));
    CHECK_TRUE(sm::is_music_slider(Group::Music) && !sm::is_music_slider(Group::Voice));
    CHECK_TRUE(sm::pool_of(0x01, 1, 24000) == Pool::Resident3d);
    CHECK_TRUE(sm::pool_of(0x00, 1, 24000) == Pool::Resident2d);
    CHECK_TRUE(sm::pool_of(0x03, 1, 24000) == Pool::StreamedMono3d);
    CHECK_TRUE(sm::pool_of(0x02, 1, 24000) == Pool::StreamedMono2d);
    CHECK_TRUE(sm::pool_of(0x0A, 2, 48000) == Pool::StreamedMusic);
    CHECK_TRUE(sm::pool_of(0x0A, 2, 12000) == Pool::StreamedBed);
}

OPENUSM_TEST(SoundMix, a_full_pool_only_yields_to_the_priority_flag) {
    std::vector<sm::PoolVoice> voices;
    for (std::uint32_t i = 0; i < 36; ++i) voices.push_back({sm::Pool::Resident3d, i, i < 2});
    const auto plain = sm::admit(voices.data(), voices.size(), {sm::Pool::Resident3d, 99, false});
    CHECK_TRUE(!plain.admitted);
    const auto urgent = sm::admit(voices.data(), voices.size(), {sm::Pool::Resident3d, 99, true});
    CHECK_TRUE(urgent.admitted && urgent.victim && *urgent.victim == 2);
    const auto other = sm::admit(voices.data(), voices.size(), {sm::Pool::Resident2d, 99, false});
    CHECK_TRUE(other.admitted && !other.victim);
}

OPENUSM_TEST(CityBeds, overlapping_boxes_crossfade_along_their_centres) {
    const auto low = box("low", {0, 0, 0}, {100, 10, 100});     // y -10..10
    const auto high = box("high", {0, 20, 0}, {100, 15, 100});  // y 5..35
    // The overlap is 5..10: high's entry seen from low, and low's from high.
    const auto bottom = ca::pair_weight({0, 5, 0}, low, high);
    CHECK_TRUE(near(bottom.a, 1) && near(bottom.b, 0));
    const auto middle = ca::pair_weight({30, 7.5f, 4}, low, high);
    CHECK_TRUE(near(middle.a, 0.5f) && near(middle.b, 0.5f));
    const auto top = ca::pair_weight({0, 10, 0}, low, high);
    CHECK_TRUE(near(top.a, 0) && near(top.b, 1));
    const auto same = ca::pair_weight({0, 0, 0}, low, low);
    CHECK_TRUE(near(same.a, 1) && near(same.b, 1));
}

OPENUSM_TEST(CityBeds, exterior_boxes_win_and_only_two_share) {
    const std::vector<AudioBox> boxes{box("low", {0, 0, 0}, {100, 10, 100}), box("high", {0, 20, 0}, {100, 15, 100}),
                                      box("sky", {0, 60, 0}, {100, 53, 100}),
                                      box("room", {0, 0, 0}, {5, 5, 5}, false),
                                      box("hall", {0, 0, 0}, {200, 200, 200}, false)};
    auto beds = ca::select_beds(boxes, {0, 0, 0}, 43200);
    CHECK_EQ(beds.size(), std::size_t{1});
    CHECK_TRUE(!beds.empty() && beds[0].sound == retail_hash("low") && near(beds[0].weight, 1));
    beds = ca::select_beds(boxes, {0, 8, 0}, 43200);  // inside all three
    CHECK_EQ(beds.size(), std::size_t{2});
    float total = 0;
    for (const auto& bed : beds) total += bed.weight;
    CHECK_TRUE(near(total, 1));
    beds = ca::select_beds(boxes, {150, 0, 0}, 43200);  // only the hall
    CHECK_EQ(beds.size(), std::size_t{1});
    const std::vector<AudioBox> rooms(boxes.begin() + 3, boxes.end());
    beds = ca::select_beds(rooms, {0, 0, 0}, 0);
    CHECK_EQ(beds.size(), std::size_t{2});
    CHECK_TRUE(beds.size() == 2 && near(beds[0].weight, 0.5f) && near(beds[1].weight, 0.5f));
    CHECK_TRUE(ca::select_beds(boxes, {900, 0, 0}, 0).empty());
}

OPENUSM_TEST(CityBeds, the_narrowest_interval_of_the_day_wins) {
    auto place = box("day", {0, 0, 0}, {10, 10, 10});
    place.ambients.push_back({79200, 21600, retail_hash("night")});  // 22:00 to 06:00
    CHECK_EQ(ca::select_beds({place}, {0, 0, 0}, 43200).at(0).sound, retail_hash("day"));
    CHECK_EQ(ca::select_beds({place}, {0, 0, 0}, 82800).at(0).sound, retail_hash("night"));
    CHECK_EQ(ca::select_beds({place}, {0, 0, 0}, 3600).at(0).sound, retail_hash("night"));
    CHECK_EQ(ca::select_beds({place}, {0, 0, 0}, 21600).at(0).sound, retail_hash("day"));
}

OPENUSM_TEST(CityBeds, tracks_fade_and_never_exceed_two) {
    ca::BedMixer mixer;
    const auto want = [](std::initializer_list<const char*> names) {
        std::vector<ca::BedWeight> beds;
        for (const char* name : names) beds.push_back({retail_hash(name), 1.0f});
        return beds;
    };
    mixer.update(0.1f, want({"a"}));
    CHECK_TRUE(track(mixer, "a").id != 0 && track(mixer, "a").playing && track(mixer, "a").volume == 0);
    mixer.update(0.125f, want({"a"}));
    CHECK_TRUE(track(mixer, "a").id != 0 && near(track(mixer, "a").volume, 0.5f));
    mixer.update(0.2f, want({"a"}));
    CHECK_TRUE(track(mixer, "a").id != 0 && track(mixer, "a").volume == 1);
    mixer.update(0.01f, want({"b", "c"}));
    CHECK_TRUE(track(mixer, "a").id != 0 && track(mixer, "a").ending);
    std::size_t most = 0;
    for (int i = 0; i < 60; ++i) {
        mixer.update(0.02f, want({"b", "c"}));
        std::size_t playing = 0;
        for (const auto& row : mixer.tracks()) playing += row.playing;
        most = std::max(most, playing);
    }
    CHECK_EQ(most, std::size_t{2});
    CHECK_TRUE(track(mixer, "a").id == 0);
    CHECK_TRUE(track(mixer, "b").id != 0 && track(mixer, "b").volume == 1);
    CHECK_TRUE(track(mixer, "c").id != 0 && track(mixer, "c").volume == 1);
    for (int i = 0; i < 20; ++i) mixer.update(0.02f, {});
    CHECK_TRUE(mixer.tracks().empty());
}

OPENUSM_TEST(CityMusic, waits_plays_five_minutes_and_rests) {
    ca::CityMusic music;
    int asked = 0;
    const auto random = [&](int limit) { asked = limit; return limit - 1; };
    using Action = ca::CityMusic::Action;
    CHECK_TRUE(music.update(1, false, random).action == Action::None);
    float waited = 0;
    ca::CityMusic::Step step;
    while (step.action == Action::None && waited < 100) step = music.update(0.5f, true, random), waited += 0.5f;
    CHECK_TRUE(step.action == Action::Start && step.loop == 3 && asked == 4);
    CHECK_TRUE(near(waited, 59.5f, 0.6f));  // 30 + random(30) = 59
    float played = 0;
    step = {};
    while (step.action == Action::None && played < 400) step = music.update(0.5f, true, random), played += 0.5f;
    CHECK_TRUE(step.action == Action::FadeOut && near(played, 300, 0.6f));
    CHECK_TRUE(!music.playing());
    // A mission takes the slot: the wait starts from nothing afterwards.
    CHECK_TRUE(music.update(1, false, random).action == Action::None);
    music.switch_now();
    waited = 0;
    step = {};
    while (step.action == Action::None && waited < 100) step = music.update(0.5f, true, random), waited += 0.5f;
    CHECK_TRUE(step.action == Action::Start && near(waited, 3.5f, 0.6f));
}

OPENUSM_TEST(CityCars, idle_gives_way_to_the_driving_loop) {
    const auto still = ca::car_loops(0, 0);
    CHECK_TRUE(still.idle == 1 && still.driving == 0 && near(still.driving_pitch, 0.6f) && still.tire_straight == 0);
    const auto slow = ca::car_loops(2.5f, 0);
    CHECK_TRUE(near(slow.idle, 0.5f) && near(slow.driving, 0.5f));
    const auto cruise = ca::car_loops(12.5f, 0.25f);
    CHECK_TRUE(cruise.idle == 0 && cruise.driving == 1 && near(cruise.driving_pitch, 0.925f));
    CHECK_TRUE(near(cruise.tire_straight, 0.75f) && near(cruise.tire_corner, 0.25f));
    CHECK_TRUE(near(ca::car_loops(25, 0).driving_pitch, 0.6f));  // second gear
}

OPENUSM_TEST(CityAudio, tyres_corner_skid_and_stop) {
    // 0x6D38B0: a turn of speed * sin(steering * 40 degrees) / wheelbase.
    CHECK_TRUE(near(ca::steering_of_turn(10 * std::sin(0.5f * 0.6981317f) / 3, 10, 3), 0.5f));
    CHECK_TRUE(near(ca::steering_of_turn(-10 * std::sin(0.5f * 0.6981317f) / 3, 10, 3), 0.5f));
    CHECK_EQ(ca::steering_of_turn(1, 0, 3), 0.0f);
    CHECK_EQ(ca::steering_of_turn(100, 10, 3), 1.0f);
    // An ambient car never skids; a script's one does by steering or braking.
    CHECK_EQ(ca::tire_skid(1, 20, 1, false), 0.0f);
    CHECK_TRUE(near(ca::tire_skid(1, 20, 0, true), 0.5f));
    CHECK_TRUE(near(ca::tire_skid(0, 20, 0.875f, true), 0.5f));
    CHECK_EQ(ca::tire_skid(0, 20, 0.5f, true), 0.0f);
    CHECK_EQ(ca::tire_skid(1, 0.9f, 1, true), 0.0f);
    CHECK_TRUE(ca::car_stops(0.6f, 0.5f));
    CHECK_FALSE(ca::car_stops(0.5f, 0));
}

OPENUSM_TEST(CityCars, the_horn_repeats_while_the_car_is_blocked) {
    ca::CarHorn horn;
    std::vector<int> rolls;
    std::size_t next = 0;
    const auto rand = [&] { return next < rolls.size() ? rolls[next++] : 20000; };
    CHECK_TRUE(ca::update_horn(horn, 0.1f, false, rand) == ca::HornAction::None);
    CHECK_TRUE(ca::update_horn(horn, 0.1f, true, rand) == ca::HornAction::Start);
    float seconds = 0;
    ca::HornAction action = ca::HornAction::None;
    while (action == ca::HornAction::None && seconds < 5) action = ca::update_horn(horn, 0.05f, true, rand), seconds += 0.05f;
    CHECK_TRUE(action == ca::HornAction::Stop && near(seconds, 0.75f, 0.06f));
    seconds = 0;
    action = ca::HornAction::None;
    while (action == ca::HornAction::None && seconds < 5) action = ca::update_horn(horn, 0.05f, true, rand), seconds += 0.05f;
    CHECK_TRUE(action == ca::HornAction::Start && near(seconds, 2, 0.06f));
    CHECK_TRUE(ca::update_horn(horn, 0.05f, false, rand) == ca::HornAction::Stop);
    // One time in 20 the driver shouts, then ten quiet seconds.
    horn = {};
    rolls = {100};
    next = 0;
    CHECK_TRUE(ca::update_horn(horn, 0.1f, true, rand) == ca::HornAction::Shout);
    for (int i = 0; i < 95; ++i) CHECK_TRUE(ca::update_horn(horn, 0.1f, true, rand) == ca::HornAction::None);
}

OPENUSM_TEST(CityGround, the_face_under_the_foot_names_the_terrain) {
    openusm::format::PcTerrainBox ground;
    ground.half_axes = {{{10, 0, 0}, {0, 1, 0}, {0, 0, 10}}};
    ground.terrain = {1, 2, 6, 3, 4, 5};
    CHECK_TRUE(ca::terrain_at({ground}, {2, 1.05f, 3}) == std::uint8_t{6});
    CHECK_TRUE(ca::terrain_at({ground}, {-10.1f, 0.2f, 0}) == std::uint8_t{2});
    CHECK_TRUE(!ca::terrain_at({ground}, {0, 2, 0}));
}

OPENUSM_TEST(Rumble, a_vibration_ends_and_a_held_level_does_not) {
    RumbleManager manager;
    manager.vibrate(2.0f, 0.5f);
    CHECK_EQ(manager.level(), 1.0f);
    CHECK_EQ(manager.update(0.4f), 1.0f);
    CHECK_EQ(manager.update(0.2f), 0.0f);
    CHECK_TRUE(!manager.active());
    manager.hold(0.4f);
    for (int i = 0; i < 100; ++i) CHECK_EQ(manager.update(0.1f), 0.4f);
    manager.stop();
    CHECK_EQ(manager.update(0.1f), 0.0f);
}

OPENUSM_TEST(Rumble, attack_repeat_and_safety) {
    RumbleManager manager;
    manager.vibrate(1, 1, 0.5f, 0, 2, 0.5f);
    CHECK_EQ(manager.level(), 0.0f);
    CHECK_TRUE(near(manager.update(0.25f), 0.5f));
    CHECK_EQ(manager.update(0.5f), 1.0f);
    CHECK_EQ(manager.update(0.3f), 0.0f);  // the gap
    CHECK_TRUE(manager.active());
    manager.update(0.5f);
    CHECK_TRUE(near(manager.update(0.25f), 0.5f));
    manager.update(1);
    CHECK_TRUE(!manager.active());
    // Repeats past five seconds are cut.
    manager.vibrate(1, 1, 0, 0, 50, 0);
    float seconds = 0;
    while (manager.active() && seconds < 60) manager.update(0.1f), seconds += 0.1f;
    CHECK_TRUE(near(seconds, 5, 0.15f));
}

OPENUSM_TEST(Rumble, the_option_silences_it) {
    RumbleManager manager;
    manager.hold(1);
    manager.enable(false);
    CHECK_EQ(manager.update(0.1f), 0.0f);
    manager.vibrate(1, 1);
    CHECK_TRUE(!manager.active());
    manager.enable(true);
    manager.confirm_enabled();
    CHECK_EQ(manager.level(), 0.5f);
}

OPENUSM_TEST(Rumble, game_events) {
    using namespace openusm::world;
    RumbleManager manager;
    rumble_damage(manager, 4);
    CHECK_TRUE(near(manager.magnitude(), 0.7f));
    rumble_damage(manager, 2);  // weaker: ignored
    CHECK_TRUE(near(manager.magnitude(), 0.7f));
    manager.stop();
    rumble_landing(manager, 5, 10, 20);
    CHECK_TRUE(!manager.active());
    rumble_landing(manager, 12, 10, 20);
    CHECK_EQ(manager.level(), 0.5f);
    rumble_landing(manager, 25, 10, 20);
    CHECK_EQ(manager.level(), 1.0f);
    CHECK_EQ(motor_speed(1), std::uint16_t{65535});
    CHECK_EQ(motor_speed(0), std::uint16_t{0});
}

OPENUSM_TEST(EntitySounds, a_bag_does_not_repeat_until_it_is_empty) {
    openusm::format::EntitySounds sounds;
    sounds.groups[7] = {-1, {{1, 1, 0}, {2, 1, 0}, {3, 1, 0.5f}}};
    openusm::format::SoundGroupBag bag;
    int seed = 0;
    const auto rand = [&] { return (seed += 7919) % 32768; };
    for (int round = 0; round < 5; ++round) {
        std::set<std::uint32_t> drawn;
        for (int i = 0; i < 3; ++i) {
            const auto wave = bag.draw(sounds, 7, rand);
            CHECK_TRUE(wave.has_value());
            if (!wave) return;
            drawn.insert(wave->wave);
            CHECK_TRUE(wave->pitch >= 0.5f && wave->pitch <= 1.5f && (wave->wave == 3 || wave->pitch == 1));
        }
        CHECK_EQ(drawn.size(), std::size_t{3});
    }
    CHECK_TRUE(!bag.draw(sounds, 8, rand));
}

OPENUSM_TEST(EntitySounds, footsteps_ask_for_the_surface) {
    using openusm::format::footstep_event;
    CHECK_EQ(footstep_event(true, 1, false), retail_hash("GROUND_FOOTSTEP_L"));
    CHECK_EQ(footstep_event(false, 0.81f, true), retail_hash("GROUND_FOOTSTEP_R"));
    CHECK_EQ(footstep_event(true, 0.1f, true), retail_hash("WALL_CRAWLSTEP_L"));
    CHECK_EQ(footstep_event(false, 0.8f, false), retail_hash("WALL_FOOTSTEP_R"));
}

OPENUSM_TEST(SoundCorpus, every_audio_box_resource_parses) {
    const auto root = corpus_root();
    if (root.empty()) SKIP_AT("set OPENUSM_CORPUS for the audio boxes");
    using namespace openusm::format;
    std::size_t resources = 0, bare = 0, boxes = 0, exterior = 0, ambients = 0, whole_day = 0;
    std::map<std::uint32_t, std::size_t> sounds;
    for (const auto& item : std::filesystem::directory_iterator(root)) {
        if (item.path().extension() != ".PCPACK") continue;
        const auto bytes = openusm::fs::read_file(item.path().string());
        CHECK_OK(bytes, "pack");
        const auto directory = parse_pcpack_directory(bytes->data(), bytes->size());
        CHECK_OK(directory, "directory");
        for (const auto& row : directory->generic_entries) {
            if (row.key_type != kAudioBoxResource || !row.payload_size) continue;
            const auto view = pcpack_payload_view(bytes->data(), bytes->size(), row);
            CHECK_OK(view, "payload");
            ++resources;
            bare += view->size == 4;
            const auto parsed = parse_audio_boxes(view->data, view->size);
            CHECK_OK(parsed, item.path().filename().string());
            for (const auto& entry : *parsed) {
                ++boxes;
                exterior += entry.exterior;
                CHECK_TRUE(!entry.name.empty() && entry.contains(entry.center));
                for (const auto& ambient : entry.ambients) {
                    ++ambients;
                    ++sounds[ambient.sound];
                    whole_day += ambient.start_seconds == ambient.end_seconds;
                }
            }
        }
    }
    CHECK_EQ(resources, std::size_t{238});
    CHECK_EQ(bare, std::size_t{15});
    CHECK_EQ(boxes, std::size_t{632});
    CHECK_EQ(exterior, std::size_t{613});
    CHECK_EQ(ambients, std::size_t{559});
    CHECK_EQ(whole_day, ambients);
    CHECK_EQ(sounds.size(), std::size_t{5});
    CHECK_EQ(sounds[retail_hash("BG_DEF_Sky")], std::size_t{181});
    CHECK_EQ(sounds[retail_hash("BG_DEF_Street")], std::size_t{180});
    // The two loops the viewer used to play belong to no box.
    CHECK_EQ(sounds.count(retail_hash("BG_City_Street_01")), std::size_t{0});
    CHECK_EQ(sounds.count(retail_hash("BG_City_Rain_01")), std::size_t{0});
}

OPENUSM_TEST(SoundCorpus, heroes_name_a_group_for_each_surface) {
    const auto root = corpus_root();
    if (root.empty()) SKIP_AT("set OPENUSM_CORPUS for the hero packs");
    using namespace openusm::format;
    const auto load = [&](const char* pack, std::uint32_t name, std::uint32_t type) {
        std::vector<std::uint8_t> out;
        const auto bytes = openusm::fs::read_file(root + "/" + pack + ".PCPACK");
        if (!bytes) return out;
        const auto directory = parse_pcpack_directory(bytes->data(), bytes->size());
        if (!directory) return out;
        for (const auto& row : directory->generic_entries) {
            if (row.name_hash != name || row.key_type != type || !row.payload_size) continue;
            const auto view = pcpack_payload_view(bytes->data(), bytes->size(), row);
            if (view) out.assign(view->data, view->data + view->size);
            break;
        }
        return out;
    };
    const auto names = load("GAME", retail_hash("TERRAIN_TYPES"), kTerrainTypesResource);
    const auto terrain = parse_terrain_types(names.data(), names.size());
    CHECK_EQ(terrain.size(), std::size_t{15});
    CHECK_TRUE(terrain.size() == 15 && terrain[0] == retail_hash("DEFAULT") && terrain[3] == retail_hash("CONCRETE") &&
               terrain[6] == retail_hash("EARTH") && terrain[9] == retail_hash("CAR"));
    const auto suit = load("ULTIMATE_SPIDERMAN", retail_hash("ULTIMATE_SPIDERMAN"), 4);
    const auto spidey = find_entity_sounds(suit.data(), suit.size(), retail_hash("whoosh"));
    CHECK_TRUE(spidey.has_value());
    if (!spidey) return;
    CHECK_EQ(spidey->groups.size(), std::size_t{98});
    CHECK_EQ(spidey->surfaces.size(), std::size_t{54});
    const auto left = retail_hash("GROUND_FOOTSTEP_L");
    CHECK_EQ(spidey->surface_group(left, retail_hash("EARTH")), retail_hash("grassstep_l"));
    CHECK_EQ(spidey->surface_group(left, retail_hash("CONCRETE")), retail_hash("footstep_left"));
    CHECK_EQ(spidey->surface_group(left, retail_hash("INVALID")), 0u);
    for (const auto& row : spidey->surfaces) CHECK_EQ(spidey->groups.count(row.group), std::size_t{1});
    // "webpull" (0xBB18111B): asked for by three finisher clips, defined by no
    // entity. The control group of the same clips is there.
    CHECK_EQ(retail_hash("webpull"), 0xBB18111Bu);
    CHECK_EQ(spidey->groups.count(retail_hash("webpull")), std::size_t{0});
    CHECK_EQ(spidey->groups.count(retail_hash("sm_webtie")), std::size_t{1});
    // What is hit picks the second sound of a blow (0x4E1D00).
    CHECK_EQ(int{entity_terrain(suit.data(), suit.size())}, 13);
    CHECK_TRUE(terrain[13] == retail_hash("SPIDERMAN") && terrain[10] == retail_hash("RHINO"));
    CHECK_EQ(spidey->surface_group(retail_hash("ATTACK_IMPACT"), terrain[10]), retail_hash("hit_rhino"));
    CHECK_EQ(spidey->surface_group(retail_hash("ATTACK_IMPACT"), terrain[0]), retail_hash("impact"));
    CHECK_EQ(int{entity_terrain(nullptr, 0)}, 0);
    const auto beast = load("VENOM", retail_hash("VENOM"), 4);
    CHECK_EQ(int{entity_terrain(beast.data(), beast.size())}, 11);
    const auto venom = find_entity_sounds(beast.data(), beast.size(), retail_hash("whoosh"));
    CHECK_TRUE(venom.has_value());
    if (!venom) return;
    CHECK_EQ(venom->surfaces.size(), std::size_t{18});
    CHECK_EQ(venom->surface_group(retail_hash("WALL_CRAWLSTEP_L"), retail_hash("GLASS")), retail_hash("wallcrawlstep_l"));
    CHECK_TRUE(venom->groups.count(retail_hash("hungry")) && venom->groups.at(retail_hash("hungry")).waves.size() == 5);
    // Tables whose header starts on a multiple of 8 carry four bytes of padding.
    const struct { const char *pack, *entity, *group; std::size_t groups, waves; } padded[] = {
        {"ELECTRO_NOSUIT_PACK", "ELECTRO_NOSUIT", "Shortcircuit", 23, 8},
        {"PK_V07_ELECTRO_CHASE", "ELECTRO_V07", "taunt_far", 27, 4},
        {"PK_S07_GG_VS_SPIDEY", "GREEN_GOBLIN", "s07_goblin_taunts", 20, 6},
        {"PK_S13_FINAL_BATTLE", "VCL_TRASKCOPTER", "s13_trask_lines", 3, 6},
    };
    for (const auto& one : padded) {
        const auto body = load(one.pack, retail_hash(one.entity), 4);
        const auto sounds = find_entity_sounds(body.data(), body.size(), retail_hash(one.group));
        CHECK_TRUE(sounds && sounds->groups.size() == one.groups && sounds->groups.at(retail_hash(one.group)).waves.size() == one.waves);
    }
}

OPENUSM_TEST(SoundCorpus, every_wave_stores_its_playback_parameters) {
    const auto root = corpus_root();
    if (root.empty()) SKIP_AT("set OPENUSM_CORPUS for the WBK banks");
    using namespace openusm::format;
    const auto sound = std::filesystem::path(root).parent_path().parent_path() / "Sound" / "pc";
    std::size_t waves = 0, present = 0, ranged = 0, groups = 0, half = 0, ambient = 0;
    for (const auto& item : std::filesystem::recursive_directory_iterator(sound)) {
        if (item.path().extension() != ".WBK") continue;
        const auto bytes = openusm::fs::read_file(item.path().string());
        CHECK_OK(bytes, "bank");
        const auto bank = parse_wave_bank(*bytes);
        CHECK_OK(bank, "bank");
        for (const auto& entry : bank->entries) {
            const auto& p = entry.parameters;
            ++waves;
            present += p.present;
            ranged += p.near_distance > 0 && p.far_distance > p.near_distance;
            half += p.volume == 0.5f;
            const auto group = sm::group_from_name(entry.group);
            groups += group.has_value();
            ambient += group == sm::Group::Ambient;
        }
    }
    CHECK_EQ(waves, std::size_t{12068});
    CHECK_EQ(present, waves);
    CHECK_EQ(groups, waves);
    CHECK_EQ(half, std::size_t{5221});
    CHECK_EQ(ambient, std::size_t{0});
    CHECK_TRUE(ranged > waves * 9 / 10);
}

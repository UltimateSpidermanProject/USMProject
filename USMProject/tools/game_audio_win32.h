#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string_view>
#include <vector>

#include "world/sound_mix.h"
#include "format/wave_bank.h" // in-memory disc audio

// The slot a voice belongs to for the caller. Every slot but Effect holds one
// voice; keyed voices (hold) sit outside that rule. The mix itself follows the
// volume group of the wave, not the slot.
enum class AudioLayer { Effect, Interface, Music, Ambience, Voice, Scene, Wind, Collector, Playlist }; // MODS: extras have a separate stop control

// The mixer of the game. The rules are engine/world/sound_mix's; this file owns
// the banks, the voices and the output device. `volume` is the factor of the
// sound instance (1 in nearly every retail call): the wave and its alias bring
// their own volume, pitch and distances.
class GameAudio {
public:
    using Point = openusm::world::Point;
    GameAudio();
    ~GameAudio();
    bool start(const std::filesystem::path& root, bool silent);
    // Diagnostic: write the mix to a WAV and print the level of each volume
    // group when the mixer closes. Call before start().
    void record(const std::filesystem::path& path);
    // Where 3D sounds are heard from.
    void listen(const openusm::world::sound::Listener& listener);
    // Without a place: heard at the listener when the wave is 3D.
    bool play(std::string_view name, float volume, float pan = 0, float pitch = 1,
              AudioLayer layer = AudioLayer::Effect, bool loop = false, std::uint32_t actor = 0);
    bool play(std::uint32_t hash, float volume, float pan = 0, float pitch = 1,
              AudioLayer layer = AudioLayer::Effect, bool loop = false, std::uint32_t actor = 0);
    // A sound at a place in the world. False when the banks do not hold it;
    // true and silent when it is out of its range (0x5516D0 frees it).
    bool play_at(std::uint32_t hash, const Point& at, float volume = 1, float pitch = 1, std::uint32_t actor = 0);
    // A voice the caller keeps under `key`: starts it, or moves the one that is
    // there. Waves with the loop flag loop; others end by themselves, and
    // adjust() returns false from then on.
    bool hold(std::uint64_t key, std::uint32_t hash, const Point* at, float volume = 1, float pitch = 1,
              AudioLayer layer = AudioLayer::Effect);
    bool adjust(std::uint64_t key, const Point* at, float volume, float pitch);
    void release(std::uint64_t key);
    void fade(std::uint64_t key, float seconds);  // to silence, then released
    // One actor's voice box: replaces the line `speaker` is saying. Returns the
    // length of the new line in seconds, 0 when the banks do not hold it.
    float say(std::uint32_t speaker, std::uint32_t hash, const Point* at = nullptr);
    void hush(std::uint32_t speaker);
    // Active audible speech, with scripted voices preferred over idle city barks.
    std::vector<std::uint32_t> dialogue_hashes() const;
    void stop(AudioLayer layer);
    bool play_playlist(std::shared_ptr<const openusm::format::WavePcm> pcm);
    bool play_bonus_pcm(std::shared_ptr<const openusm::format::WavePcm> pcm); // disc audio
    void refresh_music(); // MODS: keep the playing slot and fades
    bool has_track(std::uint32_t hash) const; // MODS: validate requests
    // Fade every voice on a layer to `target` (0..1) over `seconds`; reaching 0
    // stops them. fade_in starts the layer's voices silent and raises them.
    void fade(AudioLayer layer, float seconds, float target = 0);
    void fade_in(AudioLayer layer, float seconds);
    void clear(bool keep_music = false);
    // The pause menu: every group but INTERFACE fades out and stops where it
    // is. The Scene slot keeps going (the scripted S01 cuts use it).
    void pause(bool paused);
    void set_gains(float sound, float music);
    void set_master(float gain);  // of the whole mix; clear() returns it to 1
    float duration(AudioLayer layer) const;
    float length(std::uint32_t hash);  // seconds of a sound, 0 when no bank holds it
    bool playing(AudioLayer layer) const;
    // True once `hash` can play without decoding it on this thread (or no bank
    // holds it). Until then a worker decodes it: ask again. A track of the
    // city's music takes about 90 ms.
    bool fetch(std::uint32_t hash);
    // Game thread. Decode one candidate per long-lived layer, or up to
    // eight short scripted effect and voice cues, without
    // creating a voice, changing the clock, or displacing playing audio.
    void preload(std::uint32_t hash, AudioLayer layer, bool arrival = false);
    // In-flight reads are retired by pump_city without waiting at menu entry.
    void release_preloads() noexcept;
    // Main thread, once per frame. Only city voices and positional one-shots
    // can be deferred. Never submit an undecoded wave to the mixer.
    void pump_city(bool background);
    bool ready() const;
    std::size_t decoded() const;
    std::uint32_t submitted_audible() const;

private:
    struct State;
    std::unique_ptr<State> state_;
};

#include "world/hero_vitals.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>

namespace openusm::world::vitals {
namespace {

// The retail clamp order: max first, then min (0x4EC4E6..0x4EC51E,
// 0x4C9342..0x4C9382). min > max leaves min.
float clamp_meter(float value, const HitPoints& hp) noexcept {
    if (value > hp.maximum) value = hp.maximum;
    if (value < hp.minimum) value = hp.minimum;
    return value;
}

}  // namespace

float meter_frame_advance(HitPoints hp, float seconds, float rate) noexcept {
    return clamp_meter(hp.value + seconds * rate, hp);
}

float ScriptRegen::start(HitPoints hp, float amount, float seconds) noexcept {
    // 0x4C9130..0x4C9144: |amount| <= 1e-4 does nothing.
    if (!(std::fabs(amount) > kMeterEpsilon)) return hp.value;
    if (seconds > kMeterEpsilon) {
        // 0x4C91F8: rate = amount / seconds, then 0x4C9010(amount, rate, rate):
        // +0x1E4 = +0x1E8 = amount, +0x1EC = +0x1F0 = rate.
        const float rate = amount / seconds;
        total_ = remaining_ = amount;
        rate_start_ = rate_end_ = rate;
        return hp.value;
    }
    // 0x4C914A..0x4C91E6: clamp(amount + value) to [0, max], store, clamp to
    // [min, max] and clear the pool (+0x1E8 = 0).
    float value = amount + hp.value;
    if (value > hp.maximum) value = hp.maximum;
    if (!(value > 0.0f)) value = 0.0f;
    remaining_ = 0;
    return clamp_meter(value, hp);
}

float ScriptRegen::advance(HitPoints hp, float seconds) noexcept {
    // 0x4C9250..0x4C9263: nothing to do while |pool| < 1e-4.
    if (std::fabs(remaining_) < kMeterEpsilon) return hp.value;
    float fraction = total_ != 0.0f ? 1.0f - remaining_ / total_ : 0.0f;
    if (!(fraction > 0.0f)) fraction = 0.0f;                       // 0x4C9287..0x4C929C
    const float rate = rate_start_ + (rate_end_ - rate_start_) * fraction;
    const float step = seconds * rate;
    remaining_ -= step;                                            // 0x4C92B4..0x4C92C0
    const float value = step + hp.value;                           // 0x4C92C6
    if (rate > 0.0f) {
        // 0x4C931A..0x4C9336: done at max, or when the pool runs out.
        if (!(value < hp.maximum) || !(remaining_ > kMeterEpsilon)) remaining_ = 0;
    } else {
        // 0x4C92E1..0x4C92FD: done at zero, or when the pool runs out.
        if (!(value > 0.0f) || remaining_ > -kMeterEpsilon) remaining_ = 0;
    }
    return clamp_meter(value, hp);                                 // 0x4C9342..0x4C9382
}

bool ScriptRegen::active() const noexcept {
    return !(std::fabs(remaining_) < kMeterEpsilon);
}

bool feed_hint_allowed(float game_variable_40) noexcept {
    // venom_feed_hint @0000..@0031: (gv == 23 || gv == 18 || gv == 4) -> LNT.
    return std::none_of(kFeedHintSuppressingGv40.begin(), kFeedHintSuppressingGv40.end(),
                        [&](float story) { return game_variable_40 == story; });
}

VenomHunger::Step VenomHunger::advance(float seconds, float hp, bool cut_scene_playing) noexcept {
    Step out;
    out.hit_points = hp;
    // Helper threads first: their delay() ends are independent of the loop.
    // INFERENCE: the relative order of threads waking in the same frame is
    // not modelled (CHUCK runs them in list order).
    if (hint_reset_ && (*hint_reset_ -= seconds) <= 0.0f) {
        hint_reset_.reset();
        hint_ready_ = true;      // venom_feed_hint_reset: +28 = 1
    }
    if (voice_reset_ && (*voice_reset_ -= seconds) <= 0.0f) {
        voice_reset_.reset();
        voice_ready_ = true;     // venom_hungry_vo_reset: +32 = 1
    }
    for (std::size_t i = 0; i < watcher_count_;) {
        watchers_[i] -= seconds;
        if (watchers_[i] > 0.0f) {
            ++i;
            continue;
        }
        // watch_feed @0006..@0037: a pulse since the last check keeps the
        // feed alive for another second, otherwise feeding ends.
        if (recently_fed_) {
            recently_fed_ = false;
            watchers_[i] += kFeedWatchSeconds;
            ++i;
        } else {
            feeding_ = false;
            watchers_[i] = watchers_[--watcher_count_];
        }
    }
    wake_ -= seconds;
    while (wake_ <= 0.0f) {
        const float now = out.hit_points;   // @0039..@0049 get_ifc_num
        if (!feeding_ && !cut_scene_playing) {
            if (now > kHungerDrainFloor * max_) {
                out.hit_points = now - kHungerDrainAmount;  // @0076..@0089
                ++out.drains;
            }
            if (now < kHungerHintBelow * max_ && hint_ready_) {
                hint_ready_ = false;
                ++hints_;
                out.feed_hint = true;
                hint_reset_ = kHintResetBase + kHintResetPerHint * static_cast<float>(hints_);
            }
            if (now < kHungerVoiceBelow * max_ && voice_ready_) {
                voice_ready_ = false;
                out.hungry_voice = true;
                voice_reset_ = kVoiceReset;
            }
        }
        float delay = kHungerSlowDelay;
        if (now > kHungerFastAbove * max_) delay = kHungerFastDelay;
        else if (now > kHungerSlowAbove * max_) {
            hints_ = 0;                                     // @0221..@0224
            delay = kHungerMediumDelay;
        }
        wake_ += delay;
    }
    return out;
}

void VenomHunger::started_feed() noexcept {
    // started_feed: +24 = 1, +36 = 0, spawn watch_feed().
    feeding_ = true;
    recently_fed_ = false;
    if (watcher_count_ < watchers_.size()) watchers_[watcher_count_++] = kFeedWatchSeconds;
}

void VenomHunger::stopped_feed() noexcept { feeding_ = false; }   // +24 = 0
void VenomHunger::feed_pulse() noexcept { recently_fed_ = true; } // +36 = 1

bool story_death_single_button(float story) noexcept {
    // hero_death @047..@071: gv_num_current_story == 1 || == 2.
    return story == 1.0f || story == 2.0f;
}

std::uint32_t death_dialog_text(bool venom, bool mission) noexcept {
    if (mission) return venom ? 253u : 252u;
    return venom ? 268u : 267u;
}

HeroDeath::Events HeroDeath::advance(float seconds) noexcept {
    Events events;
    time_ += seconds;
    phase_time_ += seconds;
    switch (phase_) {
    case Phase::Dying:
        if (phase_time_ >= kDeathDialogDelay) {
            phase_time_ = 0;
            if (flow_ == DeathFlow::Pursuit) {
                outcome_ = Outcome::Respawned;
                phase_ = Phase::FadeOut;
                break;
            }
            phase_ = Phase::Dialog;
            dialog_shown_ = true;
            events.show_dialog = true;
        }
        break;
    case Phase::Dialog:
        if (!answer_) break;
        if (flow_ == DeathFlow::Story) {
            // blackscreen_on(1); delay(1); then unload_script or
            // MISSION_END_FAIL, then HIT_POINTS = MAX (@179..@253).
            outcome_ = *answer_ ? Outcome::RetryMission : Outcome::MissionFailed;
            teleport_after_fade_ = false;
        } else if (mission_ && *answer_) {
            // handle_respawn(1) as a sub-thread: blackscreen, refill, no
            // teleport and no blackscreen_off. DEATH_RETRY_YES after 1 s.
            outcome_ = Outcome::RetryMission;
            teleport_after_fade_ = false;
        } else if (mission_) {
            outcome_ = Outcome::MissionFailed;
            events.fail = true;
        } else {
            outcome_ = Outcome::Respawned;
        }
        phase_ = Phase::FadeOut;
        phase_time_ = 0;
        break;
    case Phase::FadeOut:
        black_ = std::min(1.0f, phase_time_ / kBlackscreenFade);
        if (outcome_ == Outcome::RetryMission && phase_time_ >= kRetryYesDelay && !events.retry) {
            // hero_death @374..@380 runs beside handle_respawn: both wait 1 s.
            events.retry = true;
        }
        if (flow_ == DeathFlow::Story && outcome_ == Outcome::MissionFailed && phase_time_ >= kRespawnHold)
            events.fail = true;
        if (phase_time_ >= kBlackscreenFade) {
            black_ = 1;
            events.refill = true;
            if (teleport_after_fade_) {
                events.teleport = true;
                phase_ = Phase::FadeIn;
            } else {
                phase_ = Phase::Done;
                events.finished = true;
            }
            phase_time_ = 0;
        }
        break;
    case Phase::FadeIn:
        black_ = std::max(0.0f, 1.0f - phase_time_ / kBlackscreenFade);
        if (phase_time_ >= kRespawnHold) {
            black_ = 0;
            phase_ = Phase::Done;
            events.finished = true;
        }
        break;
    case Phase::Done:
        break;
    }
    return events;
}

void HeroDeath::answer(bool first_button) noexcept {
    if (phase_ == Phase::Dialog && dialog_shown_) answer_ = single_ ? true : first_button;
}

int neighborhood_of_district(std::uint32_t district_id) noexcept {
    // 0x936C70: 116 rows of {region id, neighborhood}, copied into the map at
    // 0x969FB8 by 0x5E0FA0. VERIFIED, read from the executable's data.
    static constexpr std::pair<std::uint16_t, std::uint8_t> kTable[] = {
        {20,1},{21,1},{22,1},{23,1},{24,1},{36,1},{37,1},{38,1},{39,1},{40,1},
        {51,1},{52,1},{53,1},{54,1},{55,1},{56,1},{67,1},{68,1},{69,1},{70,1},{71,1},
        {73,0},{74,0},{75,0},{76,0},{83,1},{84,1},{85,1},{86,1},{87,1},
        {88,0},{89,0},{90,0},{91,0},{92,0},{98,1},{99,1},{100,1},{101,1},{102,1},
        {103,0},{104,0},{105,0},{106,0},{107,0},{108,0},{114,1},{115,1},{116,1},{117,1},{118,1},
        {119,0},{120,0},{121,0},{122,0},{123,0},{128,1},{129,1},{130,1},{131,1},{132,1},{133,1},
        {134,0},{135,0},{136,0},{137,0},{138,0},
        {143,2},{144,2},{145,2},{146,2},{147,2},{148,2},{149,2},{159,2},{160,2},{161,2},{162,2},{163,2},{164,2},
        {175,2},{176,2},{177,2},{178,2},{179,2},{180,2},{191,2},{192,2},{193,2},{194,2},{195,2},{196,2},
        {207,3},{208,3},{209,3},{210,3},{211,3},{212,3},{223,3},{224,3},{225,3},{226,3},{227,3},{228,3},
        {239,3},{240,3},{241,3},{242,3},{243,3},{254,3},{255,3},{256,3},{257,3},{270,3},{271,3},{272,3},
    };
    static_assert(std::size(kTable) == 116);
    for (const auto& [id, neighborhood] : kTable)
        if (id == district_id) return neighborhood;
    return 4;  // 0x5E102A: not found
}

Vec3 respawn_point(bool venom, int neighborhood) noexcept {
    // CITY_ARENA mission_handler @0125..@0190 (vector3d(x, y, z)).
    constexpr Vec3 queens_default{-1280.0f, 17.8f, -788.0f};   // shared +1344
    constexpr Vec3 midtown_downtown{128.0f, 106.0f, 353.0f};   // shared +1356
    constexpr Vec3 uptown{237.0f, 6.0f, -1222.5f};             // shared +1368
    constexpr Vec3 venom_point{103.0f, -6.8f, -254.6f};        // shared +1380
    if (venom) return venom_point;
    switch (neighborhood) {
    case 1: return uptown;
    case 2:
    case 3: return midtown_downtown;
    default: return queens_default;
    }
}

Vec3 hero_start_point(int story) noexcept {
    switch (story) {
    case 7: case 9: case 10: case 11: case 18: case 19: case 20: case 22: case 23: case 27: case 28: case 30:
        return respawn_point(false, 1);  // RESPAWN_ESU
    case 15: case 16: case 17: case 24: case 31: case 32: case 33: case 38:
        return respawn_point(false, 2);  // RESPAWN_DAILY_BUGLE
    default: return respawn_point(false, 0);  // RESPAWN_PETERS_HOUSE, also 1..6, 8, 25, 35, 36, 40
    }
}

}  // namespace openusm::world::vitals

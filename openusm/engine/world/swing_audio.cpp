#include "world/swing_audio.h"

#include <algorithm>
#include <cmath>
#include <limits>

// The groups and the two web sounds come from the entity of the hero on screen
// (format/entity_sounds).
//
// Measured absences, with positive controls in the same run:
//  - set_whoosh_*_range / set_whoosh_interp_rate (class 0 slots 333..336):
//    0 BSL calls over all PCPACK scripts, while create_sound_inst(str) (slot
//    71) has 429, stop_all_sounds (411) 27 and spiderman_is_swinging (377) 1.
//    So the defaults in WhooshParams are the values in effect.
//  - Sound calls from the swing/jump code (0x44A000-0x44D000, 0x458000-
//    0x45E000, 0x477000-0x479200, 0x47D000-0x47F800, 0x481000-0x489000) into
//    the sound layer: only the web-sound record player (0x45C832, 0x45D5DE,
//    0x4789AB, 0x484405), JUMP_LAND (0x4587A8) and ATTACH_TO_WALL (0x45AC24).
//    No tension/creak sound exists in the swing code; release
//    (initiate_from_swing 0x44ADA0) plays nothing from code.
//  - Swing clip signals (ULTIMATE_SPIDERMAN.PCPACK event tables, 112 found):
//    usmswingenter* / usmswingnorm* / usmidl2swingentr carry only ANIM_ACTION
//    (frame 7 / 1), no sound. usmswingexitnorm1/norm2/flail1 carry SOUND_GROUP
//    leap_short at frame 0; usmswingexitflip1 flip at 2 and 24, flip2 at 2
//    and 22, flip3 at 6 and 30.

namespace openusm::world {
namespace {

// 0x556438..0x556483 (volume) and 0x556510..0x55655B (pitch).
float approach(float current, float target, float rate) noexcept {
    if (target > current) {
        current += rate;
        if (current > target) current = target;
    } else if (target < current) {
        current -= rate;
        if (current < target) current = target;
    }
    return current;
}

float distance(const Point& a, const Point& b) noexcept {
    const float dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

}  // namespace

float jump_land_volume(float metres_fallen) noexcept { return std::clamp(metres_fallen / 10.0f, 0.0f, 1.0f); }

SwingAudio::SwingAudio(WhooshParams params) noexcept : params_(params) {}

void SwingAudio::fire_web(RetailStringHash name, const SwingAudioFrame& input, std::vector<SwingSoundEvent>& out) {
    const auto* record = input.sounds ? input.sounds->web(name) : nullptr;
    if (!record || !input.draw) return;
    const auto& hero = input.hero_position;
    // a. fire group on the hero (0x556D63 -> 0x4DE370, vol 1, pitch 1).
    if (const auto fire = input.draw(record->fire))
        out.push_back({SwingSoundRole::WebFire, SwingSoundAction::Play, next_voice_++, fire->wave, 1.0f, fire->pitch,
                       false, false, hero});
    // b. travel group as a 3D instance at the hero (0x556D75..0x556E57).
    Node node;
    node.voice = next_voice_++;
    node.impact = record->impact;
    node.target = input.anchor;
    if (const auto travel = input.draw(record->travel)) {
        out.push_back({SwingSoundRole::WebTravel, SwingSoundAction::Play, node.voice, travel->wave, 1.0f, travel->pitch,
                       false, true, hero});
        node.travel_playing = true;
    }
    // c. time = total = constant / |hero - target| (0x556E7A..0x556EB3). At
    // zero distance retail divides by zero; the node then never times out.
    const float d = distance(hero, input.anchor);
    node.total = d > 0 ? record->travel_constant / d : std::numeric_limits<float>::infinity();
    node.time_left = node.total;
    nodes_.push_back(node);
}

void SwingAudio::whoosh(const SwingAudioFrame& input, std::vector<SwingSoundEvent>& out) {
    if (!input.hero_present) {
        // 0x556585: an existing instance is silenced; nothing is created.
        if (whoosh_started_) {
            whoosh_volume_ = 0;
            out.push_back({SwingSoundRole::Whoosh, SwingSoundAction::Update, 1, retail_hash(params_.wave), whoosh_volume_,
                           whoosh_pitch_, true, false, {}});
        }
        return;
    }
    const bool started_now = !whoosh_started_;
    if (started_now) {
        // 0x5562A8..0x556300: create, play (2D), volume 0.
        whoosh_started_ = true;
        whoosh_volume_ = 0;
    }
    float speed = std::sqrt(input.hero_velocity[0] * input.hero_velocity[0] +
                            input.hero_velocity[1] * input.hero_velocity[1] +
                            input.hero_velocity[2] * input.hero_velocity[2]);
    speed = std::max(speed, params_.speed_min);  // 0x556375
    speed = std::min(speed, params_.speed_max);  // 0x55638A
    const float span = params_.speed_max - params_.speed_min;
    const float t = span != 0 ? (speed - params_.speed_min) / span : 0.0f;  // 0x5563C2
    float target_volume = params_.volume_min + (params_.volume_max - params_.volume_min) * t;
    target_volume = std::clamp(target_volume, 0.0f, 1.0f);  // 0x5563FE..0x556426
    const float mute = input.muted ? 0.0f : 1.0f;            // 0x5563C4..0x5563DC
    whoosh_volume_ = approach(whoosh_volume_, target_volume, params_.interp_rate) * mute;
    const float target_pitch = params_.pitch_min + (params_.pitch_max - params_.pitch_min) * t;  // 0x5564EC
    whoosh_pitch_ = approach(whoosh_pitch_, target_pitch, params_.interp_rate) * input.time_scale;
    out.push_back({SwingSoundRole::Whoosh, started_now ? SwingSoundAction::Play : SwingSoundAction::Update, 1,
                   retail_hash(params_.wave), whoosh_volume_, whoosh_pitch_, true, false, {}});
}

void SwingAudio::nodes(const SwingAudioFrame& input, std::vector<SwingSoundEvent>& out) {
    for (auto it = nodes_.begin(); it != nodes_.end();) {
        auto& node = *it;
        if (!input.hero_present) {  // 0x520CEE: no entity -> dropped, no impact
            it = nodes_.erase(it);
            continue;
        }
        node.time_left -= input.dt;  // 0x520CC6
        if (node.time_left < 0) node.time_left = 0;
        if (node.travel_playing) {
            // 0x520D34..0x520DFD: hero + (target - hero) * (1 - time/total).
            const float fraction = std::isinf(node.total) ? 0.0f : 1.0f - node.time_left / node.total;
            Point at{};
            for (std::size_t i = 0; i < 3; ++i)
                at[i] = input.hero_position[i] + (node.target[i] - input.hero_position[i]) * fraction;
            out.push_back({SwingSoundRole::WebTravel, SwingSoundAction::Update, node.voice, 0, 1.0f, 1.0f,
                           false, true, at});
        }
        if (node.time_left > 0) {
            ++it;
            continue;
        }
        // 0x520E12..0x520E43: the impact group on the hero; the node ends.
        if (const auto impact = input.draw ? input.draw(node.impact) : std::nullopt)
            out.push_back({SwingSoundRole::WebImpact, SwingSoundAction::Play, next_voice_++, impact->wave, 1.0f,
                           impact->pitch, false, false, input.hero_position});
        it = nodes_.erase(it);
    }
}

std::vector<SwingSoundEvent> SwingAudio::frame(const SwingAudioFrame& input) {
    std::vector<SwingSoundEvent> out;
    // 0x45C7B0 / 0x45D5DE only play for a valid hero (entity vtable+8).
    if (input.hero_present) {
        if (input.web_fired) fire_web(retail_hash("SWING"), input, out);
        if (input.swing_ended_unfired) fire_web(retail_hash("SWING"), input, out);
        if (input.web_zip_fired) fire_web(retail_hash("ZIP"), input, out);
    }
    whoosh(input, out);
    nodes(input, out);
    return out;
}

}  // namespace openusm::world

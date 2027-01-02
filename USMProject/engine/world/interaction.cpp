#include "world/interaction.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "core/retail_string_hash.h"
#include "format/pc_scene.h"
#include "format/pcanim_preview.h"

namespace openusm::world::interaction {
namespace {

constexpr float kMeterStep = 0.1f;       // [0x87E63C]
constexpr float kDecayScale = -0.1f;     // [0x87E98C]
constexpr float kWindowScale = 0.5f;     // [0x870D44]
constexpr float kFailBelow = 0.1f;       // [0x87E63C], 0x482773
constexpr float kNoThreshold = -1.0f;    // 0xBF800000, 0x4831DC

float word_f(const format::AiStrengthTest& t, std::size_t i) { return t.as_float(i); }

const format::AiStrengthTest* current_test(const format::AiInteractionData& data, std::uint16_t index) {
    return index < data.strength_tests.size() ? &data.strength_tests[index] : nullptr;
}

}  // namespace

const char* phase_signal(Phase phase) noexcept {
    switch (phase) {  // set_phase 0x462EA0
        case Phase::PreAnims: return "entity::INTERACTION_PRE_ANIMS_PHASE";
        case Phase::PreInteract: return "entity::INTERACTION_PRE_INTERACT_PHASE";
        case Phase::Interact: return "entity::INTERACTION_INTERACT_PHASE";
        case Phase::PostInteract: return "entity::INTERACTION_POST_INTERACT_PHASE";
        case Phase::PostFailInteract: return "entity::INTERACTION_POST_FAIL_INTERACT_PHASE";
    }
    return "";
}

std::uint32_t anim_key_for_phase(Phase phase) noexcept {
    switch (phase) {  // set_curr_anim at 0x4750ED, 0x4823E2, 0x485028, 0x485372
        case Phase::PreInteract: return 1;
        case Phase::Interact: return 2;
        case Phase::PostInteract: return 4;
        case Phase::PostFailInteract: return 5;
        default: return 0;
    }
}

std::uint32_t lift_target_anim(const format::AiInteractionData& data) noexcept {
    const auto* r = data.anim_for_key(anim_key_for_phase(Phase::Interact));
    return r && r->type == 0x92 ? r->extra[0] : 0;
}

void chain_lift_clip(format::PcanimRigidTrack& next, const format::PcanimRigidTrack& previous, Phase phase) noexcept {
    if (next.bones != 1 || previous.bones != 1 || previous.poses.empty()) return;
    if (phase != Phase::Interact && phase != Phase::PostInteract && phase != Phase::PostFailInteract) return;
    // S03_TAM4_PACK: cargrab * carlift * carwin (in playback order)
    // closes to within 3 mm of the map pose. On failure carlose starts
    // at zero lift, where the grab ended. Root deltas are local (0x4A9390).
    const auto& base = phase == Phase::PostFailInteract ? previous.poses.front() : previous.poses.back();
    for (auto& pose : next.poses) pose = format::compose_poses(pose,base);
}

Interaction* Interface::find(std::uint32_t name_hash) noexcept {
    for (auto& i : interactions)
        if (i.name_hash == name_hash) return &i;
    return nullptr;
}

Interaction& Interface::create(std::uint32_t name_hash, std::uint32_t mode,
                               std::shared_ptr<const format::AiInteractionData> data) {
    Interaction i;
    i.name_hash = name_hash;
    i.mode = mode;
    i.data = std::move(data);
    interactions.push_back(std::move(i));
    return interactions.back();
}

Vec3 PointTrigger::center(const Pose& owner) const noexcept {
    if (!relative) return offset;
    Vec3 at{};
    for (std::size_t k = 0; k < 3; ++k)
        at[k] = owner.position[k] + offset[0] * owner.right[k] + offset[1] * owner.up[k] + offset[2] * owner.forward[k];
    return at;
}

bool PointTrigger::contains(const Pose& owner, const Vec3& point) const noexcept {  // 0x4E0120
    const auto at = center(owner);
    const float dx = at[0] - point[0], dy = at[1] - point[1], dz = at[2] - point[2];
    return dx * dx + dy * dy + dz * dz <= radius_sq;
}

bool Interaction::holds(const Pose& owner, const Vec3& point) const noexcept {  // 0x4CAC10
    for (const auto& t : triggers)
        if (t.contains(owner, point)) return true;
    return false;
}

Interaction* Interface::find_for(std::uint32_t mode, std::uint32_t button, const Pose& owner, const Vec3& point,
                                 std::uint32_t interactor) noexcept {
    for (auto& i : interactions)  // 0x4CAB30
        if ((!i.exclusive || i.exclusive == interactor) && i.mode == mode && i.button == button && i.enabled && i.rest <= 0.0f && i.holds(owner, point)) return &i;
    return nullptr;
}

void Interface::tick(float dt) noexcept {
    for (auto& i : interactions)
        if (i.rest > 0) i.rest = i.rest > dt ? i.rest - dt : 0.0f;
}

std::optional<Found> find_nearest(const std::vector<Owner>& owners, std::uint32_t mode, std::uint32_t button,
                                  const Pose& hero, bool facing, std::uint32_t interactor) {
    std::optional<Found> best;
    float best_sq = 3.4028235e38f;  // 0x7F7FFFFF
    for (const auto& o : owners) {  // 0x4DFF37
        if (!o.ifc) continue;
        auto* i = o.ifc->find_for(mode, button, o.pose, hero.position, interactor);
        if (!i) continue;
        float d[3];
        for (std::size_t k = 0; k < 3; ++k) d[k] = o.pose.position[k] - hero.position[k];
        const float sq = d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
        if (!(sq < best_sq)) continue;  // 0x4E0057
        if (facing && !i->nondirectional) {  // 0x4E0079
            if (sq > 0.0f) {
                const float inv = 1.0f / std::sqrt(sq);
                for (auto& c : d) c *= inv;
            }
            const float dot = d[0] * hero.forward[0] + d[1] * hero.forward[1] + d[2] * hero.forward[2];
            if (dot < kFacingCos) continue;  // 0x4E00C6
        }
        best_sq = sq;
        best = Found{i, o.entity, sq};
    }
    return best;
}

std::optional<Found> find_for_button(const std::vector<Owner>& owners, std::uint32_t button, const Pose& hero,
                                     std::uint32_t mode_mask, std::uint32_t interactor) {
    const bool scripted = button == 4;  // 0x475CFD
    static constexpr std::uint32_t kModes[4] = {0, 1, 3, 2};
    static constexpr std::uint32_t kBits[4] = {1, 2, 8, 4};  // 0x91F4C0, C4, CC, C8
    for (std::size_t k = 0; k < 4; ++k) {
        if (!scripted && !(mode_mask & kBits[k])) continue;
        if (auto f = find_nearest(owners, kModes[k], button, hero, true, interactor)) return f;
    }
    return std::nullopt;
}

std::optional<Activation> find_activation(const std::vector<Owner>& owners, const ActivationInput& in,
                                          const Pose& hero, std::uint32_t mode_mask) {
    const auto attempt = [&](bool held, std::uint32_t button) -> std::optional<Activation> {
        if (!held) return std::nullopt;
        if (auto f = find_for_button(owners, button, hero, mode_mask)) return Activation{*f, button};
        return std::nullopt;
    };
    if (auto a = attempt(in.slot1_pressed && !in.slot1_blocked, 0)) return a;
    if (auto a = attempt(in.slot1_down && !in.slot1_blocked, 6)) return a;
    if (auto a = attempt(in.slot3_pressed, 2)) return a;
    if (auto a = attempt(in.slot2, 1)) return a;
    if (auto a = attempt(in.slot4, 3)) return a;
    return attempt(true, 5);
}

bool has_place(const format::AiInteractionData& data) noexcept {
    const float x = data.f32(0x0C), y = data.f32(0x10), z = data.f32(0x14), w = data.f32(0x18);
    return std::fabs(x * x + y * y + z * z + w * w - 1.0f) < 0.01f;
}

Place interact_place(const format::AiInteractionData& data, const Pose& target) noexcept {
    const float x = data.f32(0x0C), y = data.f32(0x10), z = data.f32(0x14), w = data.f32(0x18);
    const Vec3 at{data.f32(0x00), data.f32(0x04), data.f32(0x08)};
    // The second and third rows of 0x588550's matrix.
    const Vec3 above{2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)};
    const Vec3 ahead{2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)};
    Place out;
    for (std::size_t k = 0; k < 3; ++k) {
        out.position[k] = at[0] * target.right[k] + at[1] * target.up[k] + at[2] * target.forward[k] + target.position[k];
        out.forward[k] = ahead[0] * target.right[k] + ahead[1] * target.up[k] + ahead[2] * target.forward[k];
        out.up[k] = above[0] * target.right[k] + above[1] * target.up[k] + above[2] * target.forward[k];
    }
    return out;
}

Place place_from_his_side(Place place, const Pose& target, const Vec3& actor) noexcept {
    const Vec3 at{place.position[0] - target.position[0], place.position[1] - target.position[1], place.position[2] - target.position[2]};
    const Vec3 gap{actor[0] - target.position[0], actor[1] - target.position[1], actor[2] - target.position[2]};
    const float reach = std::hypot(at[0], at[2]), away = std::hypot(gap[0], gap[2]);
    if (reach <= 0 || away <= 1e-3f) return place;
    place.position = {target.position[0] + gap[0] / away * reach, place.position[1], target.position[2] + gap[2] / away * reach};
    const float turn = std::atan2(gap[0], gap[2]) - std::atan2(at[0], at[2]), c = std::cos(turn), s = std::sin(turn);
    place.forward = {place.forward[0] * c + place.forward[2] * s, place.forward[1], place.forward[2] * c - place.forward[0] * s};
    return place;
}

void add_wolverine_grapple(Interface& ifc, std::shared_ptr<const format::AiInteractionData> data) {
    const auto name = retail_hash("wolverine_grapple");
    if (ifc.find(name)) return;  // 0x6F81B6
    auto& i = ifc.create(name, 0, std::move(data));
    i.button = 4;        // 0x4CF450(name, 4)
    i.one_shot = true;   // 0x4CF410(name, 1)
    i.nondirectional = true;  // 0x4CF430(name, 1)
    i.approach = 3;      // 0x4CF470(name, 3)
}

void StrengthTest::setup(const format::AiInteractionData& data) {
    active = true;
    adv = !data.strength_tests.empty();
    hero = ai = time = 0;
    index = 0;
    state = 0;
    last_button = 0;
}

void StrengthTest::start() { state = 1; }

bool StrengthTest::step(const format::AiInteractionData& data, float dt, int buttons, float* npc_clock) {
    if (!active) return false;
    time += dt;
    const float ramp = data.f32(0x3C);
    // 0x47F6D0: decay, then the press (0x46E590 returns 0 and edits +0x20).
    const auto hero_meter = [&] {
        hero += dt * data.f32(0x34) * kDecayScale;
        if (npc_clock) {
            // 0x47F6FB calls vtable+0x30. The NPC implementation at
            // 0x451810 integrates 0x9591C4 only while the meter is running.
            // PC constants 0x91F6A4, 0x91F6A8 and 0x91F6AC.
            *npc_clock += dt;
            hero += (0.2f + 0.2f * std::sin(3.0f * *npc_clock)) * dt;
        } else if (buttons == 3) hero += kMeterStep;
        else if (buttons == 1 || buttons == 2) {
            hero += buttons == last_button ? -kMeterStep : kMeterStep;
            last_button = buttons;
        }
        if (hero <= 0.0f) hero = 0.0f;
        else if (hero >= 1.0f) hero = 1.0f;
    };
    switch (state) {
        case 1: {
            if (time >= ramp) {
                state = adv ? 3 : 2;
                time = ramp;
            }
            hero = ramp > 0 ? time / ramp * data.f32(0x38) : data.f32(0x38);
            if (adv)
                if (const auto* t = current_test(data, index))
                    ai = ramp > 0 ? time / ramp * word_f(*t, 5) : word_f(*t, 5);
            return false;
        }
        case 2:
            hero_meter();
            if (hero == 0.0f || hero == 1.0f) { state = 4; return true; }
            return false;
        case 3: {
            hero_meter();
            if (const auto* t = current_test(data, index)) {  // 0x4640E0
                const float w0 = word_f(*t, 0), w1 = word_f(*t, 1), w2 = word_f(*t, 2);
                const float inner = w1 * kWindowScale, outer = (w2 + w1) * kWindowScale;
                if (w0 - inner <= hero && hero <= w0 + inner) ai += dt / word_f(*t, 3);
                else if (w0 - outer > hero || hero > w0 + outer) ai -= dt / word_f(*t, 4);
                if (ai <= 0.0f) ai = 0.0f;
                else if (ai >= 1.0f) ai = 1.0f;
            }
            if (ai == 0.0f || ai == 1.0f) { state = 4; return true; }
            if (const auto* t = current_test(data, index)) {  // 0x4831CC
                const float next = word_f(*t, 6);
                if (next != kNoThreshold && ai >= next) ++index;  // 0x464190
            }
            return false;
        }
        default: return false;
    }
}

Session::Session(Interaction& interaction, std::uint32_t target) : interaction_(&interaction), target_(target) {}

bool Session::has_strength_test() const noexcept {
    return interaction_->data && (interaction_->data->header[0x30] != 0);
}

const format::AiAnimRecord* Session::record(Phase phase) const noexcept {
    const auto key = anim_key_for_phase(phase);
    return key && interaction_->data ? interaction_->data->anim_for_key(key) : nullptr;
}

void Session::finish(bool success, Events& out) {  // 0x485131 / 0x46E3E0
    if (success && interaction_->one_shot) interaction_->enabled = false;  // 0x4BF440
    interaction_->close_for(1.0f);  // 0x4BF480(1.0)
    out.target_signals.push_back(success ? kSuccessSignal : kFailureSignal);
    out.finished = finished_ = true;
    out.success = success;
}

namespace {
// 0x4642B0 / 0x464190: the zones of the current record (advanced) or 1.0 /
// 0.3 / 0.6.
void meter_zones(TrackFieldMeter& m, const StrengthTest& test, const format::AiInteractionData& data) {
    const auto* t = test.adv ? current_test(data, test.index) : nullptr;
    if (t) {
        m.center = word_f(*t, 0);
        m.inner = word_f(*t, 1) * 0.5f;                   // [0x870D44] = 0.5
        m.outer = (word_f(*t, 2) + word_f(*t, 1)) * 0.5f;
    } else if (!test.adv) {
        m.center = 1.0f;
        m.inner = 0.3f;   // 0x3E99999A
        m.outer = 0.6f;   // 0x3F19999A
    }
}
}  // namespace

void TrackFieldMeter::show(const StrengthTest& test, const format::AiInteractionData& data) {
    meter_zones(*this, test, data);
    shown = true;
    delay = kShowDelay;
}

void TrackFieldMeter::next_test(const StrengthTest& test, const format::AiInteractionData& data) {
    meter_zones(*this, test, data);
}

void TrackFieldMeter::show_track_field() noexcept {
    center = 1.0f;
    inner = 0.3f;
    outer = 0.6f;
    value = 0;
    shown = true;
    delay = kShowDelay;
}

void TrackField::start(float difficulty) noexcept {
    if (active) return;
    active = true;
    value = 0;
    rate = difficulty;
    last_button = 0;
}

void TrackField::step(float dt, int buttons) noexcept {
    if (!active) return;
    value -= dt * rate * kDecay;
    if (buttons == 3) {
        value += kPress;
    } else if (buttons == 1 || buttons == 2) {
        value += buttons == last_button ? -kPress : kPress;
        last_button = buttons;
    }
    value = value < 0 ? 0 : value > 1 ? 1 : value;
}

void TrackFieldMeter::update(float dt) noexcept {  // 0x630150
    if (delay > 0) {
        delay -= dt;
        if (delay < 0) delay = 0;
    }
}

int TrackFieldMeter::zone(std::size_t bar) const noexcept {  // 0x60E2C0
    float x = 0.03846154f;  // 0x3D1D89D9
    for (std::size_t i = 0; i < bar; ++i) x += 0.07692308f;  // [0x893F34], accumulated as retail does
    float d = x - center;
    if (d < 0) d = -d;
    if (d <= inner) return 0;
    if (d <= outer) return 1;
    return 2;
}

void Session::enter(Phase phase, Events& out) {  // set_phase 0x462EA0
    phase_ = phase;
    time_ = 0;
    out.target_signals.push_back(phase_signal(phase));
    if (const auto* r = record(phase)) {
        const auto target_hash = r->type == 0x92 ? r->extra[0] : r->anim_hash;  // 0x68DDF0, a3 = 0
        const bool strength_interact = phase == Phase::Interact && has_strength_test();
        out.anims.emplace_back(r->anim_hash, false);
        if (!strength_interact) out.anims.emplace_back(target_hash, true);
    }
    if (phase == Phase::Interact && has_strength_test()) {
        strength_.start();                          // 0x47F410
        meter_.show(strength_, *interaction_->data);  // strength vtable +0x34
    }
    if (phase == Phase::PostInteract || phase == Phase::PostFailInteract) meter_.hide();  // +0x3C
}

Events Session::step(float dt, bool target_anim_done, std::optional<bool> forced, int buttons, float* npc_clock) {
    Events out;
    if (finished_) return out;
    const auto& data = *interaction_->data;
    if (!started_) {
        started_ = true;
        // INFERENCE: the interaction state's entry is set_phase(0).
        enter(Phase::PreAnims, out);
        if (has_strength_test()) strength_.setup(data);  // 0x484E0F -> 0x451700
    }
    // The strength inode advances with the brain (0x483140).
    if (phase_ == Phase::Interact && has_strength_test()) {
        const auto index = strength_.index;
        strength_.step(data, dt, buttons, npc_clock);
        if (strength_.index != index) meter_.next_test(strength_, data);  // 0x464190
        meter_.set_value(strength_.hero);  // 0x483151 -> 0x4517D0
    }
    meter_.update(dt);
    bool is_forced = forced.has_value();
    const bool forced_success = forced.value_or(false);
    // Each handler re-runs frame_advance after a phase change (call [vtbl+0x20]).
    for (int guard = 0; guard < 8 && !finished_; ++guard) {
        const Phase before = phase_;
        switch (phase_) {
            case Phase::PreAnims:
                // 0x484CA0: approach 3 -> phase 1 now. Other approaches walk to
                // the point first (INFERENCE: done after 0.5 s; walk not ported).
                if (interaction_->approach == 3 || time_ > kApproachSeconds) enter(Phase::PreInteract, out);
                break;
            case Phase::PreInteract:  // 0x4750A0
                if (!record(Phase::PreInteract) || is_forced || (target_anim_done && time_ > 0.0f))
                    enter(Phase::Interact, out);
                break;
            case Phase::Interact:  // 0x4823B0
                if (has_strength_test()) {
                    if (is_forced) {  // 0x464070
                        if (strength_.adv) {
                            const auto* t = current_test(data, strength_.index);
                            strength_.hero = t ? word_f(*t, 0) : 0.0f;
                            strength_.ai = forced_success ? 1.0f : 0.0f;
                        } else strength_.hero = forced_success ? 1.0f : 0.0f;
                        strength_.state = 4;
                    }
                    if (strength_.state == 4)
                        enter(strength_.outcome() < kFailBelow ? Phase::PostFailInteract : Phase::PostInteract, out);
                } else if (is_forced || (target_anim_done && time_ > 0.0f)) {
                    // 0x46D850: forced (0x462FB0), or the target's animation is
                    // over (0x4C0DB0); a looping one waits for the signal.
                    enter(!is_forced || forced_success ? Phase::PostInteract : Phase::PostFailInteract, out);
                }
                break;
            case Phase::PostInteract:  // 0x484FE0
                if (!record(Phase::PostInteract) || is_forced || (target_anim_done && time_ > 0.0f)) finish(true, out);
                break;
            case Phase::PostFailInteract:  // 0x485340
                if (!record(Phase::PostFailInteract) || is_forced || (target_anim_done && time_ > 0.0f)) finish(false, out);
                break;
        }
        if (phase_ == before || finished_) break;
        target_anim_done = false;  // a freshly started animation is not done yet
        is_forced = false;
    }
    time_ += dt;
    return out;
}

void Carry::play(std::uint32_t key, Out& out) const {
    const auto* record = data_ ? data_->anim_for_key(key) : nullptr;
    if (!record) return;
    out.anims.emplace_back(record->anim_hash, false);
    out.anims.emplace_back(record->extra[0], true);
}

Carry::Out Carry::begin(std::shared_ptr<const format::AiInteractionData> data, std::uint32_t target) {
    Out out;
    data_ = std::move(data);
    target_ = target;
    putting_ = false;
    play(6, out);
    out.target_signals.push_back("entity::PICKED_UP");
    return out;
}

Carry::Out Carry::step(bool target_anim_done, bool button) {
    Out out;
    if (!target_) return out;
    if (!putting_) {
        if (!button) return out;
        putting_ = true;
        play(7, out);
        for (const char* signal : {"entity::INTERACTION_PRE_ANIMS_PHASE", "entity::INTERACTION_PRE_INTERACT_PHASE",
                                   "entity::BEGIN_PUT_DOWN", "entity::INTERACTION_INTERACT_PHASE"})
            out.target_signals.push_back(signal);
        return out;
    }
    if (!target_anim_done) return out;
    out.target_signals = {"entity::INTERACTION_POST_INTERACT_PHASE", "entity::PUT_DOWN"};
    out.released = true;
    drop();
    return out;
}

}  // namespace openusm::world::interaction

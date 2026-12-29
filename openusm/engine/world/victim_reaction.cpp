#include "world/victim_reaction.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "world/enemy_combat.h"

namespace openusm::world::victim {

namespace {

float load_f32(const std::uint8_t* p) noexcept {
    float v = 0.0f;
    std::memcpy(&v, p, sizeof v);
    return v;
}

float clamp_max_min(float v, float lo, float hi) noexcept {
    if (v > hi) v = hi;  // retail order: maximum first, then minimum
    if (v < lo) v = lo;
    return v;
}

std::uint32_t category_of(const als::StateMachine& m) noexcept {
    return m.current_state() != nullptr ? m.current_state()->category : 0u;
}

}  // namespace

std::optional<Vitals> find_entity_vitals(const std::uint8_t* data, std::size_t size) noexcept {
    std::size_t at = 0;
    const auto hp = combat::find_entity_hit_points(data, size, &at);
    if (!hp || at + 0x22C > size) return std::nullopt;
    Vitals v;
    v.hit_points = hp->hit_points;
    v.max_hit_points = hp->max_hit_points;
    v.hit_point_rate = load_f32(data + at + 0x208);
    v.subdual = load_f32(data + at + 0x21C);
    v.min_subdual = load_f32(data + at + 0x220);
    v.max_subdual = load_f32(data + at + 0x224);
    v.subdual_rate = load_f32(data + at + 0x228);
    return v;
}

void regenerate(Vitals& v, float dt) noexcept {
    v.hit_points = clamp_max_min(v.hit_points + dt * v.hit_point_rate, 0.0f, v.max_hit_points);
    if (v.hit_points > kVitalsEpsilon)  // 0x4EC572
        v.subdual = clamp_max_min(v.subdual + dt * v.subdual_rate, v.min_subdual, v.max_subdual);
}

void add_subdual(Vitals& v, float amount) noexcept {
    v.subdual = clamp_max_min(v.subdual + amount, v.min_subdual, v.max_subdual);
}

bool subdual_defeat(const Vitals& v) noexcept {
    return v.subdual > kVitalsEpsilon && v.hit_points < kVitalsEpsilon;
}

bool rises_again(const Vitals& v) noexcept {
    if (v.max_subdual < 0.0f) return true;
    return v.max_subdual > 0.0f && v.max_subdual < 100.0f && v.subdual_rate < 0.0f && v.subdual <= kVitalsEpsilon;
}

Vec3 stand_off_target(const Vec3& attacker, const Vec3& victim, float stand_off) noexcept {
    const Vec3 d{attacker[0] - victim[0], attacker[1] - victim[1], attacker[2] - victim[2]};
    const float len = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    // 0x4016C0 leaves a vector with |v|^2 <= 1e-10 unchanged.
    const float k = len * len > 1.0e-10f ? (len - stand_off) / len : len - stand_off;
    return {victim[0] + d[0] * k, victim[1] + d[1] * k, victim[2] + d[2] * k};
}

// ---------------------------------------------------------------------------
// ai states
// ---------------------------------------------------------------------------

void VictimAi::write_hit_params(als::StateMachine& m) const {
    const auto write3 = [&](std::uint32_t id, const Vec3& v) {
        for (std::uint32_t i = 0; i < 3; ++i) m.set_desired_param(id + i, v[i]);
    };
    write3(kParamForceDir, hit_.direction);   // 0x6906CF
    write3(kParamCombatDir, hit_.direction);  // 0x6AF55C / 0x6AFF6E
    if (hit_.move_kind == kStandOffMoveKind && hit_.attacker_position)
        write3(kParamTarget, stand_off_target(*hit_.attacker_position, hit_.victim_position, hit_.stand_off));
}

bool VictimAi::hit(als::StateMachine& m, const Hit& h) {
    // An empty category requests no reaction (request_hit_reaction, 0x454B87).
    // Otherwise an inactive layer's category_of() == 0 would hold the victim forever.
    if (h.category == 0 || down()) return false;
    if (state_ == AiState::HitReact) {
        if (!m.is_interruptable()) return false;  // 0x6AFF2B
        hit_ = h;
        entered_ = false;
        time_ = 0.0f;  // 0x6B00A5
        m.request_category_transition(h.category);
        write_hit_params(m);
        return true;
    }
    hit_ = h;
    state_ = AiState::HitReact;
    time_ = 0.0f;
    // INFERENCE: +0x30 clears with a new category; activate sets it (and drops
    // the category) only when the layer cannot be taken.
    entered_ = !m.is_interruptable();
    if (entered_) {
        hit_.category = 0;
        write_hit_params(m);
        return false;
    }
    m.request_category_transition(h.category);
    write_hit_params(m);
    return true;
}

bool VictimAi::avoid(als::StateMachine& m, std::uint32_t category) {
    if (down() || m.find_category(category) == nullptr || !m.is_interruptable()) return false;  // 0x6A45BB
    state_ = AiState::Avoid;
    hit_ = {};
    hit_.category = category;
    time_ = 0.0f;
    entered_ = false;
    m.request_category_transition(category);
    return true;
}

void VictimAi::collapse(const Vitals& v) noexcept {
    if (down()) return;
    enter(subdual_defeat(v) ? AiState::Subdued : AiState::Unconscious, v);
}

bool VictimAi::reaction_done(const als::StateMachine& m) {  // 0x6A3F90
    const auto now = category_of(m);
    if (!entered_) {
        if (now == hit_.category) entered_ = true;
        else return time_ > kNeverEnteredSeconds;
        return false;
    }
    if (now == hit_.category) return false;
    return now != kReactionRecover && now != kKnockDownBlow && now != kWebRecover;
}

void VictimAi::enter(AiState next, const Vitals& v) noexcept {
    state_ = next;
    time_ = 0.0f;
    requested_ = getting_up_ = entered_ = false;
    held_subdual_ = v.subdual;
}

FrameEvents VictimAi::frame(als::StateMachine& m, Vitals& v, float dt) {
    FrameEvents out;
    if (state_ == AiState::None) return out;
    time_ += dt;
    switch (state_) {
    case AiState::HitReact: {
        const float alive = v.has_ragdoll ? 4.0f : 3.0f;
        if (v.hit_points <= 0.0f) param54_ = 2.0f;                                         // 0x6AFC50
        else if (hit_.mode == kSubdueMode) param54_ = v.subdual > 0.0f ? alive : 0.0f;     // 0x6AFC75
        else param54_ = time_ < kReactionHoldSeconds ? alive : 0.0f;                       // 0x6AFED6
        m.set_desired_param(kParamReaction, param54_);
        if (!reaction_done(m)) break;
        out.reaction_ended = true;
        if (subdual_defeat(v)) {
            enter(AiState::Subdued, v);
            out.subdued = true;
        } else if (v.hit_points <= 0.0f) {
            enter(AiState::Unconscious, v);
            out.unconscious = true;
        } else {
            enter(AiState::None, v);
        }
        break;
    }
    case AiState::Avoid:
        if (!reaction_done(m)) break;
        out.reaction_ended = true;
        enter(AiState::None, v);
        break;
    case AiState::Subdued:
        if (v.has_ragdoll) m.set_desired_param(kParamReaction, param54_ = 4.0f);  // 0x6A4E7C
        if (!requested_ && m.is_interruptable()) {
            const auto down = arrested ? kArrestedIdle : kSubdued;  // 0x6A4EE0
            if (category_of(m) != down) m.request_category_transition(down);
            requested_ = true;
        }
        v.subdual = clamp_max_min(held_subdual_, v.min_subdual, v.max_subdual);  // 0x6A4FF6
        break;
    case AiState::Unconscious:
        if (!getting_up_ && subdual_defeat(v)) {  // 0x6A4C1A
            enter(AiState::Subdued, v);
            out.subdued = true;
            break;
        }
        if (getting_up_) {  // phase 2, 0x6A4A14
            if (v.hit_points <= 0.0f) v.hit_points = v.max_hit_points;
            enter(AiState::None, v);
            out.got_up = true;
        } else if (!requested_) {  // phase 0, 0x6A4B6F
            if (m.is_interruptable()) {
                if (category_of(m) != kUnconscious) m.request_category_transition(kUnconscious);
                requested_ = true;
            }
        } else if (category_of(m) == kUnconscious && arrested) {  // 0x6A4AC7
            if (time_ > std::max(4.0f * unconscious_time, 8.0f)) add_subdual(v, 15.0f);
        } else if (category_of(m) == kUnconscious && unconscious_time >= 0.0f && time_ > unconscious_time) {
            m.request_category_transition(kIdleWalkRun);  // 0x6A4B61
            getting_up_ = true;
        }
        break;
    case AiState::None: break;
    }
    return out;
}

// ---------------------------------------------------------------------------
// movement
// ---------------------------------------------------------------------------

MotionResult VictimMotion::step(als::AnimationLogicSystem& system, const als::Pose& pose, const als::RootDelta& root,
                                const Vec3& velocity, float clip_time_left, float dt, std::optional<als::Pose> holder,
                                float attack_eta, float anim_action_eta) {
    MotionResult out;
    out.pose = pose;
    auto& base = system.base();
    const auto* state = base.current_state();
    if (state == nullptr) return out;
    const auto cls = state->base_layer_field_54;
    auto params = als::read_mocomp_params(base, system);
    const auto pb = [&](const char* name) { return base.get_optional_pb_float(retail_hash(name)); };
    params.pb_velocity_left_c = pb("velocity_left_c");
    params.pb_velocity_y_left_c = pb("velocity_y_left_c");
    params.pb_velocity_left_deactivate_c = pb("velocity_left_deactivate_c");
    params.pb_force_scale = pb("force_scale");
    params.pb_force_y = pb("force_y");
    params.pb_rotate_xz_ang = pb("rotate_xz_ang");
    for (std::uint32_t i = 0; i < 3; ++i) params.p83_force_dir[i] = base.get_param(system, kParamForceDir + i);
    params.p86_force = base.get_param(system, 86);
    params.held_by = std::move(holder);  // 0x496510
    params.pb_target_cheat_k = 1.0f - std::pow(1.0f - std::clamp(params.pb_target_cheat_k, 0.0f, 1.0f), dt * 30.0f);  // per retail frame
    als::MocompFrame frame;
    frame.dt = dt;
    frame.pose = pose;
    frame.root = root;
    frame.clip_time_left = clip_time_left;
    frame.attack_eta = attack_eta;
    frame.anim_action_eta = anim_action_eta;
    if (class_ != cls || als::should_restart_mocomp(base.did_transition_succeed(), false, class_, cls, state->flags)) {
        mocomp_ = als::activate_mocomp(cls, params, frame);
        class_ = cls;
        if (cls == als::kMcBeginBipedPhysics) {
            // Unit mass: the pelvis's own cancels, its share does not.
            const auto impulse = als::biped_physics_activate(params, velocity, 1.0f);
            auto v = impulse.velocity;
            if (impulse.apply_impulse)
                for (std::size_t i = 0; i < 3; ++i) v[i] += impulse.impulse[i] * (kPelvisMass / kRagdollMass);
            out.launch = v;
        }
    }
    const auto r = als::step_mocomp(cls, mocomp_, params, frame);
    base.set_playback_speed(r.playback_speed.value_or(1.0f));
    out.physics = r.physics_owns_pose;
    out.visible = r.visible;
    if (out.physics || r.unported) return out;
    out.pose = r.pose;
    out.delta = r.frame_delta;
    out.moved = true;
    return out;
}

}  // namespace openusm::world::victim

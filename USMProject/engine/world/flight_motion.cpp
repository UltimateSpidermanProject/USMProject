#include "world/flight_motion.h"

#include <algorithm>
#include <cmath>

#include "core/retail_string_hash.h"
#include "world/als_machine.h"

namespace openusm::world::flight {

std::optional<Params> class_params(std::uint32_t mocomp_class) noexcept {
    switch (mocomp_class) {
    case 0x1EC: return Params{16.0f, 10.0f, 50.0f, 0.3f, 0.3f, 3.0f, true};     // 0x496BA0, the Beetle
    case 0x1EF: return Params{32.0f, 64.0f, 1000.0f, 0.15f, 0.25f, 0.0f, true};  // 0x496BE0, helicopters
    case 0x1FA: return Params{20.0f, 30.0f, 50.0f, 0.3f, 0.3f, 0.0f, true};     // 0x496B60, Electro
    // VERIFIED: 0x878D80 (Johnny) and 0x878BA0 (Sable), slots +0x18..+0x70
    // match. +0x60 = 0x496AD0. Fly_Idle overrides these via state_params.
    case 0x1FE:
    case 0x1FD: return Params{8.0f, 8.0f, 1000.0f, 0.15f, 0.15f, 0.0f, true};
    default: return std::nullopt;
    }
}

std::optional<Params> state_params(const als::StateMachine& base) {
    const auto* state = base.current_state();
    auto p = state ? class_params(state->base_layer_field_54) : std::nullopt;
    if (!p) return p;
    const auto read = [&](const char* name, float& value) { value = base.get_optional_pb_float(retail_hash(name)).value_or(value); };
    read("move_acceleration", p->acceleration);
    read("move_deceleration", p->deceleration);
    read("move_speed_max", p->speed_max);
    read("move_turn_percent", p->move_turn);
    read("face_turn_percent", p->face_turn);
    read("falling_speed", p->falling_speed);
    p->strafe = base.get_optional_pb_int(retail_hash("allow_strafe"), 1) != 0;
    return p;
}

Vec3 follow(const Vec3& from, const Vec3& to, float percent, float dt) noexcept {
    const float t = std::min(1.0f, 30.0f * dt * percent);  // 0x91FA34
    const float cosine = std::clamp(from[0] * to[0] + from[1] * to[1] + from[2] * to[2], -1.0f, 1.0f);
    const float angle = std::acos(cosine), sine = std::sin(angle);
    Vec3 out{};
    float length = 0.0f;
    for (std::size_t i = 0; i < 3; ++i) {
        const float straight = from[i] + (to[i] - from[i]) * t;
        // 0x4AD5F0; (nearly) parallel ones have no arc between them.
        const float round = sine < 1e-4f ? from[i] : (std::sin((1.0f - t) * angle) * from[i] + std::sin(t * angle) * to[i]) / sine;
        out[i] = 0.5f * (straight + round);
        length += out[i] * out[i];
    }
    if (length <= 1e-10f) return out;
    length = std::sqrt(length);
    for (auto& c : out) c /= length;
    return out;
}

void Motion::start(const Vec3& forward) noexcept {
    direction_ = facing_ = forward;
    speed_ = 0.0f;
}

void Motion::step(const Params& p, const std::optional<Vec3>& way, float speed, const std::optional<Vec3>& look, float dt) noexcept {
    const auto had = direction_;
    const auto faced = facing_;
    const auto wanted = way.value_or(had);
    const float asked = std::min(speed, p.speed_max);
    speed_ = asked < speed_ ? std::max(asked, speed_ - p.deceleration * dt) : std::min(asked, speed_ + p.acceleration * dt);
    direction_ = follow(had, wanted, p.move_turn, dt);
    facing_ = p.strafe ? follow(faced, look.value_or(wanted), p.face_turn, dt) : direction_;
}

}  // namespace openusm::world::flight

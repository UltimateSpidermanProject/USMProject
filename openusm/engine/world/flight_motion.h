#pragma once

// How the characters that fly move: the Beetle, Electro, Silver Sable on her
// line, the helicopters and Johnny Storm. The goto of their flight_layer (0x6AE610) only asks
// for a direction, a speed and a facing; the movement of the playing animation
// (mocomps 0x1EC, 0x1EF, 0x1FA, 0x1FD and 0x1FE, post step 0x4A57B0) turns that into a
// flight with weight. VERIFIED (activate 0x4A8390, frame 0x4A59A0):
//  * the speed goes to the one asked for, never over `move_speed_max`, by
//    `move_acceleration` up and `move_deceleration` down, m/s^2 (0x496B10);
//  * the direction follows by min(1, 30 dt move_turn_percent) of what is left,
//    halfway between a straight and a round blend (0x49AA30); the one he had is
//    kept when nothing is asked for;
//  * with `allow_strafe` the facing follows on its own by face_turn_percent,
//    without it he looks where he goes;
//  * `falling_speed`, m/s, brings him down until he touches the floor (0x4A57F0).
// The defaults are each class's own (0x496BA0, 0x496BE0, 0x496B60, 0x496AD0);
// the state and its category replace them by name (0x49A740).

#include <array>
#include <cstdint>
#include <optional>

namespace openusm::world::als {
class StateMachine;
}

namespace openusm::world::flight {

using Vec3 = std::array<float, 3>;

struct Params {
    float acceleration = 0.0f, deceleration = 0.0f, speed_max = 0.0f;
    float move_turn = 0.0f, face_turn = 0.0f;
    float falling_speed = 0.0f;
    bool strafe = true;
};

// The class's own numbers; nullopt for one that does not fly this way.
[[nodiscard]] std::optional<Params> class_params(std::uint32_t mocomp_class) noexcept;
// Those of the state that is playing.
[[nodiscard]] std::optional<Params> state_params(const als::StateMachine& base);

// 0x49AA30.
[[nodiscard]] Vec3 follow(const Vec3& from, const Vec3& to, float percent, float dt) noexcept;

class Motion {
public:
    // Another class took over (0x4A8390): from a standstill, facing `forward`.
    void start(const Vec3& forward) noexcept;
    // One frame. `way` (unit) and `look` are nullopt when nobody asks.
    void step(const Params& p, const std::optional<Vec3>& way, float speed, const std::optional<Vec3>& look, float dt) noexcept;

    [[nodiscard]] const Vec3& direction() const noexcept { return direction_; }
    [[nodiscard]] const Vec3& facing() const noexcept { return facing_; }
    [[nodiscard]] float speed() const noexcept { return speed_; }
    [[nodiscard]] Vec3 velocity() const noexcept {
        return {direction_[0] * speed_, direction_[1] * speed_, direction_[2] * speed_};
    }

private:
    Vec3 direction_{0.0f, 0.0f, 1.0f}, facing_{0.0f, 0.0f, 1.0f};
    float speed_ = 0.0f;
};

}  // namespace openusm::world::flight

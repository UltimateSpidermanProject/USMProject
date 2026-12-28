// PC ambient cars (+0x1C4 == 0). No scripted cars or special manoeuvres.
// VERIFIED PC formulas at the addresses below. INFERENCE: U18 still advances along the authored lane and owns junctions and contacts.
#pragma once

#include <algorithm>
#include <cmath>
#include <optional>

#include "world/traffic_drive.h"

namespace openusm::world {

enum class TrafficMotion { behind, distant, nearby };

// PC 0x6D1CEC, 0x6D7FB1..D8 and 0x6D808B: start at 10, grow once
// per update with a successful placement (0x6D98AA), stop at 40.
inline constexpr float kTrafficInitialPhysicsRadius = 10.0f;
[[nodiscard]] constexpr float traffic_physics_radius(float radius, bool placed) noexcept {
    return placed && radius < 40.0f ? radius + 1.0f : radius;
}

// 0x6B9C50..6B9DA6, 0x6D540F. Bit 0 uses the sign of the 3D
// camera dot product. Bit 2 compares horizontal distance, not 3D.
[[nodiscard]] inline TrafficMotion traffic_motion_mode(const format::PcWorldPoint& car,
        const format::PcWorldPoint& eye, const format::PcWorldPoint& forward, float radius) noexcept {
    const float x = car[0] - eye[0], y = car[1] - eye[1], z = car[2] - eye[2];
    if (x*forward[0] + y*forward[1] + z*forward[2] <= 0) return TrafficMotion::behind;
    return x*x + z*z < radius*radius ? TrafficMotion::nearby : TrafficMotion::distant;
}

// PC 0x6D4C55, 0x6D51D0..0x6D52AF. Only the lower limit is scaled.
[[nodiscard]] inline float traffic_pedal(float speed, TrafficSpeedCommand command,
                                         float scale = kTrafficDefaultSpeedScale) noexcept {
    const float minimum = std::abs(speed) < 1.0f ? 0.1f : 0.0f;
    const float error = (command.desired - speed) * 0.1f;
    if (speed < command.desired) return std::min(0.33f, std::max(minimum, error));
    if (speed > command.desired) return std::max(command.brake_limit * scale, std::min(-minimum, error));
    return 0;
}

[[nodiscard]] inline float traffic_motion_speed(TrafficMotion mode, float speed,
        TrafficSpeedCommand command, float seconds, float scale = kTrafficDefaultSpeedScale) noexcept {
    // 0x6D5174: an upright, unforced ambient car settles at rest.
    // INFERENCE: this yaw-only follower passes 0x6DA290 (no pitch/roll).
    if (speed < 0.25f && command.desired < 0.25f) return 0;
    // 0x6C3940 -> 0x6C22B0: fixed weight per call, even at a short dt.
    if (mode == TrafficMotion::behind) return command.desired;
    if (mode == TrafficMotion::distant) return (3.0f * speed + command.desired) * 0.25f;
    // 0x6D563E -> 0x6D3917..0x6D3A47. No snap to desired speed.
    const float pedal = traffic_pedal(speed,command,scale);
    if (pedal > 0.05f) {
        const float rate = speed > -1.0f ? 30.0f : 37.5f;
        const float next = std::min(50.0f, speed + rate * seconds * pedal);
        return speed < 0 && next > 0 ? 0 : next;
    }
    if (pedal < -0.05f) {
        const float next = std::max(-50.0f, speed + 37.5f * seconds * pedal);
        return speed > 0 && next < 0 ? 0 : next;
    }
    return speed;
}

struct TrafficHeading {
    float yaw = 0;       // atan2(forward.x,forward.z), in radians
    float steering = 0;  // PC +0xFC, not a wheel angle
};

// 0x6D52F0..0x6D54CF. A turn's exit leg uses state 11 rather than 10.
// The +/-40 degree clamp at 0x6D3D2F is for drawing front wheels only.
[[nodiscard]] inline float traffic_steering(float steering, float error, float distance,
                                            bool exiting, float seconds) noexcept {
    constexpr float degree = 0.01745329252f;
    const float threshold = (10.0f - std::clamp(distance / 3.0f,0.0f,10.0f)) * degree;
    const float request = std::abs(error) < threshold || (!exiting && std::abs(error) < degree)
        ? 0.0f : error * 1.9098593f;
    const float step = seconds * 7.5f;
    return std::clamp(request,steering-step,steering+step);
}

// INFERENCE, U18 adapter: the port has an upright basis. The caller supplies the current
// GOTO vector from the car centre in lane space. The near branch measures from
// the nose instead (0x6D4CB0). No decision here about advancing a GOTO.
[[nodiscard]] inline std::optional<TrafficHeading> traffic_motion_heading(TrafficMotion mode,
        TrafficHeading current, format::PcWorldPoint delta, float speed, float wheelbase,
        bool exiting, float seconds) noexcept {
    const float x = std::sin(current.yaw), z = std::cos(current.yaw);
    if (mode != TrafficMotion::nearby) {
        // 0x6C23CC..0x6C24F7. Blend vectors, never angles across +/-pi.
        if (delta[0]*delta[0] + delta[2]*delta[2] < 0.01f) return current;
        const float length = std::hypot(delta[0],delta[1],delta[2]);
        float dx = delta[0] / length, dz = delta[2] / length;
        if (mode == TrafficMotion::distant) {
            dx = x + (dx - x) * 0.25f;
            dz = z + (dz - z) * 0.25f;
        }
        return TrafficHeading{std::atan2(dx,dz),current.steering};
    }
    delta[0] -= kTrafficNoseOffset * x;
    delta[2] -= kTrafficNoseOffset * z;
    const float along = delta[0]*x + delta[2]*z;
    // No equivalent of the PC node-arrival transition (+0x1BC) in a follower
    // which changes nodes at its centre. Never brake it short of its node.
    // The PC can rebuild a missing wheelbase (0x6D38C7). Leave it to U18 here.
    if (along <= 0 || wheelbase <= 0.0001f) return std::nullopt;
    const float distance = std::hypot(delta[0],delta[2]);
    const float length = std::hypot(distance,delta[1]);
    // PC 0x5E1E90 and 0x6D535A: unsigned angle with sign from the side dot.
    const float angle = std::acos(std::clamp(along/length,-1.0f,1.0f));
    const float error = delta[0]*z - delta[2]*x < 0 ? -angle : angle;
    const float steering = traffic_steering(current.steering,error,distance,exiting,seconds);
    // 0x6D3C1A..87, 0x6D3E1B, 0x6BADE0. Use std::sin in place of the PC
    // polynomial (0x504850). The PC's positive rotation decreases this yaw.
    // INFERENCE: apply the increment each tick. The x87 version can skip
    // an identical increment (0x6D3E26) after comparison with a stored float.
    const float turn = seconds * speed * std::sin(steering * 0.6981317f) / wheelbase;
    return TrafficHeading{current.yaw + turn,steering};
}

// INFERENCE: choose the active GOTO using U18's path progress. PC sets a
// corner in 0x6D2789..0x6D297F, then the exit in 0x6D2AA2, on arrival.
// Positions here are on the authored lane, before U18's floor correction.
[[nodiscard]] inline std::optional<TrafficHeading> traffic_lane_heading(TrafficMotion mode,
        TrafficHeading current, const TrafficFollower& follower, const format::PcWorldPoint& start,
        const format::PcWorldPoint& end, const format::PcWorldPoint& position,
        float speed, float seconds) noexcept {
    const auto* goal = &end;
    bool exiting = false;
    if (follower.crossing && follower.corner) {
        const auto& corner = *follower.corner;
        const float x = corner[0]-start[0], y = corner[1]-start[1], z = corner[2]-start[2];
        exiting = follower.progress >= std::sqrt(x*x + y*y + z*z);
        if (!exiting) goal = &corner;
    }
    const format::PcWorldPoint delta{(*goal)[0]-position[0],(*goal)[1]-position[1],(*goal)[2]-position[2]};
    return traffic_motion_heading(mode,current,delta,speed,follower.wheelbase,exiting,seconds);
}

} // namespace openusm::world

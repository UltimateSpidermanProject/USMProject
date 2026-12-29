// ---------------------------------------------------------------------------
// openusm - the cars the scripts drive (getaways, road rage, cop chases)
//
// A script puts a car entity in the traffic system and gives it orders; the
// same brain drives it as an ambient car. VERIFIED in USM.exe unless tagged:
//   add_vehicle_to_traffic_system 7.5  -> 0x6C8640: scripted (+0x1C9 = 1),
//     not recycled (+0x04 = 0), not stealable (+0x200 = 0).
//   remove_vehicle_from_traffic_system 7.181 -> 0x6CD340: state 13, speed 0.
//   ai_traffic_set_value 7.21 -> 0x6C7FC0, get_value 7.18 -> 0x6C4510:
//     0 hit points        1 speed scale (+0x1B8)   2 stopped (state 13)
//     3 disabled (state 12)  4 type (+0x1C4)       5 +0x200  6 +0x3D
//     7 swerve (+0x1CC = ftol(value * 8), side +0x1D0 flips; only from state 3
//       with no swerve running, 0x6BCDA0)
//     8 +0x1C8   9 +0x04   10 front   11 rear   12 body (reads 0)
//     Flags are "value > 0.0001" (0x8711FC).
//   type: 0 ambient, 1 follower, 2 getaway, 3 parked. A type other than 0 does
//     not read the lights, keeps its speed at middle nodes, takes only
//     0.75 before a turn and drives 1.33 times faster (0x6D50F0, 0x6D516A).
//   ai_traffic_spawn_near 7.24 -> 0x6D2E90: the closest lane point.
//   ai_traffic_spawn_away_from 7.22 -> 0x6D2EE0: the closest lane point of
//     from - Z*d, from - X*d, from + X*d, from + X*d again (0x6D3199 repeats
//     it), from + Z*d with the camera's axes, the first whose flat distance to
//     `from` is in [0.5 d, 2 d]; the last one is taken as it is (from - Z*d).
//   ai_traffic_come_on_camera 7.15 -> 0x6C83D0: on the lane closest to the
//     first point, target the second one with radius^2, facing the next node.
//   ai_traffic_goto 7.20 -> 0x6D8370: target and radius^2, a route to it.
//   ai_traffic_follow_entity 7.16 / _vehicle 7.17 (20 m) -> 0x6BCF00.
//   Inside the radius (0x6D4F2C, flat, from the nose point) the order ends
//     (0x6D0830) and the target becomes (-100000, -100000, -100000): a
//     getaway is only pulled that way, the draw stays random. +0x1C8 (6 for a new car,
//     0x6D663D) says what else: bit 0 raises entity::FINISHED_TRAFFIC_GOTO,
//     bit 1 stops the car, bit 3 disables it.
//   A car without a route left draws its turn from traffic_goal_weights.
// INFERENCE: the route is the shortest one over the lane graph (0x6D6670 is
// not ported), and the car follows the lane polyline kinematically like the
// ambient cars (traffic_drive.h).
// ---------------------------------------------------------------------------
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <vector>

#include "format/pc_scene.h"
#include "world/mission_world.h"
#include "world/traffic_drive.h"

namespace openusm::world {

inline constexpr float kScriptCarFlag = 0.0001f;            // 0x8711FC
inline constexpr float kScriptCarSpeedFactor = 1.33f;       // 0x8A5D4C
inline constexpr float kScriptCarTurnFactor = 0.75f;        // 0x87EA34
inline constexpr float kScriptCarComeRadius = 25.0f;        // 0x41C80000 at 0x6D2EC2, 0x6D3327
inline constexpr float kScriptCarNowhere = -100000.0f;       // 0x9381C8
inline constexpr float kScriptCarFollowVehicle = 20.0f;     // 0x41A00000 at 0x67DDB7

enum class ScriptCarType : int { Ambient = 0, Follower = 1, Getaway = 2, Parked = 3 };

struct ScriptCar {
    ScriptVector3 position, facing{0, 0, 1};
    float speed = 0;
    float speed_scale = kTrafficDefaultSpeedScale;
    int type = 0;
    bool stopped = false, disabled = false;  // states 13 and 12
    bool stealable = false, flag_3d = false, recycled = false;
    int swerve = 0;
    float swerve_side = 1.0f;
    int stop_flags = 6;           // +0x1C8, 0x6D663D
    int front = 0, rear = 0, body = 0;
    float hit_points = 0, whole = 0;  // `whole`: what the script gave it
    unsigned node_blows = 0;      // blows of a fight on it, and the side of the last one
    int node_side = 0;
    std::optional<ScriptVector3> goal;
    float goal_radius2 = 0;
    EntityHandle follows = 0;
    std::vector<std::size_t> route;  // lanes still to take, the next one first
    std::optional<TrafficFollower> path;
    float wheel_travel = 0;          // metres driven, for the wheels
};

class ScriptTraffic {
public:
    // The graph must outlive the cars; a new one drops their lanes.
    void set_graph(const format::PcTrafficGraph* graph);
    [[nodiscard]] const format::PcTrafficGraph* graph() const noexcept { return graph_; }

    [[nodiscard]] const std::map<EntityHandle, ScriptCar>& cars() const noexcept { return cars_; }
    [[nodiscard]] ScriptCar* car(EntityHandle handle);

    void add(EntityHandle handle, const ScriptVector3& position, const ScriptVector3& facing);
    void remove(EntityHandle handle);  // the car stays where it is, stopped
    void erase(EntityHandle handle) { cars_.erase(handle); }

    void set_value(EntityHandle handle, int what, float value);
    // Takes hit points; true when that broke the car (raise
    // entity::TRAFFIC_CAR_KILLED): it loses control and rolls to a stop.
    // `node_side`: of a blow of the fight on it (VehicleDents::take).
    bool damage(EntityHandle handle, float amount, std::optional<int> node_side = std::nullopt);
    [[nodiscard]] float value(EntityHandle handle, int what) const;

    // 0x6D0910. `skip_parked`: UNKNOWN use of the last argument, unused here.
    struct LanePoint {
        std::size_t lane = 0, node = 1;  // node: end of the closest segment
        float progress = 0;
        ScriptVector3 position, facing;
    };
    [[nodiscard]] std::optional<LanePoint> closest_lane(const ScriptVector3& to) const;

    struct CameraAxes {
        ScriptVector3 x{1, 0, 0}, z{0, 0, 1};
    };
    void spawn_near(EntityHandle handle, const ScriptVector3& at);
    void spawn_away_from(EntityHandle handle, const ScriptVector3& from, float distance, const CameraAxes& camera);
    void come_on_camera(EntityHandle handle, const ScriptVector3& from, const ScriptVector3& to, float radius);
    void go_to(EntityHandle handle, const ScriptVector3& to, float radius);
    void follow(EntityHandle handle, EntityHandle target, float distance);

    // One frame. `blocked` = something stands in front of the car (the ambient
    // rule of the host); `place` gives the followed entity. Returns the cars
    // whose order ended this frame (raise entity::FINISHED_TRAFFIC_GOTO).
    struct World {
        std::function<bool(EntityHandle, const ScriptCar&)> blocked;
        std::function<std::optional<ScriptVector3>(EntityHandle)> place;
        std::function<int()> rand15;
    };
    std::vector<EntityHandle> advance(float seconds, const World& world);

private:
    void put_on_lane(ScriptCar& car, const LanePoint& at);
    void plan_route(ScriptCar& car, const ScriptVector3& to);
    const format::PcTrafficGraph* graph_ = nullptr;
    std::map<EntityHandle, ScriptCar> cars_;
};

// One frame of the scripts' cars: their entities go where the traffic brain
// takes them, and an order that ended raises entity::FINISHED_TRAFFIC_GOTO.
void drive_script_cars(MissionWorld& world, ScriptTraffic& cars, float seconds,
                       const std::function<bool(EntityHandle, const ScriptCar&)>& blocked);

// Desired speed of a car whose type is not ambient (0x6D4C40).
[[nodiscard]] float script_car_speed(float speed_scale, std::uint16_t lane_flags, bool crossing, TrafficTurn turn,
                                     bool near_end) noexcept;

// Lanes from `from` to `to` through the junctions, both included; empty when
// there is no way. INFERENCE: shortest by lane length.
[[nodiscard]] std::vector<std::size_t> traffic_route(const format::PcTrafficGraph& graph, std::size_t from,
                                                     std::size_t to);

}  // namespace openusm::world

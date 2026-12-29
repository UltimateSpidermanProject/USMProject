// Ambient pedestrians, ported from USM.exe.
//
// Retail keeps one pool of ten pedestrians around the hero instead of a crowd
// per district. The pool (ped_spawner, 0x6D1960 creates 10) is created once,
// each with a random sex and variant, and then only moved: a pedestrian far
// behind the hero is taken away and set down again on a sidewalk lane or a
// street corner he cannot see.
//
//   density      0x6D8610 (per frame), cap 0x6C2E60
//   spawning     0x6D1B30: corners 0x6CCD60 / 0x6CA320, lanes 0x6D0590 / 0x5CCFB0
//   despawning   0x6C2EA0, 0x6B9B60
//   walking      state graph ped_base_real / ped_lane_real / ped_qp_real
//   reactions    "civilian info" zones 0x6CBE40 / 0x6A2EB0, graph ped_react_real,
//                select_poi_reaction 0x6ED5A0
//   car dodging  0x6A3100 / 0x6A0F20
//   voices       0x6ADFA0 (thug_idle, greet), 0x6ADEF0 (Fear, Terror), 0x6EC420 (bump)
//
// Values are VERIFIED at the cited address unless marked. NATIVE: steering is a
// straight line with a turn-rate limit; the retail avoidance steering
// (AVOIDANCE_INODE) is not ported.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include "core/retail_string_hash.h"
#include "format/pc_scene.h"
#include "world/gab_manager.h"
#include "world/traffic_signal.h"

namespace openusm::world::peds {

using Vec = format::PcWorldPoint;

inline constexpr std::size_t kPoolSize = 10;              // 0x6D1AA0: cmp ebp, 0xa
inline constexpr float kSeedSpread = 4.0f;                // 0x9371F8: metres between seeded pedestrians
inline constexpr int kLaneCapacity = 0x14;                // 0x5CCFD6
inline constexpr float kHiddenDistance = 35.0f;           // 0x938214
inline constexpr float kHiddenCosine = 0.65f;             // 0x938210
inline constexpr float kFarSquared = 3025.0f;             // 0x6C2F4E: 55 m
inline constexpr float kNearSquared = 400.0f;             // 0x6C2F69: 20 m
inline constexpr float kLostSquared = 70.0f * 70.0f * 1.21f;  // 0x937FA8, 0x6B9BF6
inline constexpr float kHitPoints = 60.0f;                // BASE_AI ped_male / ped_fem hit_points
inline constexpr float kWalkSpeed = 2.0f;                 // goto_speed default 0x8A43B8
inline constexpr float kFleeFarSpeed = 4.0f;              // flee_traffic_path1 goto_speed
inline constexpr float kFleeNearSpeed = 8.0f;             // flee_traffic_path2 goto_speed
inline constexpr float kNearFleeDistance = 20.0f;         // near_flee_distance

// Civilian info zones: what frightens or interests pedestrians.
enum class ZoneType : int { flee = 1, calm = 2, no_spawn = 3, cheer = 4, look = 5 };

struct Zone {
    Vec position{};
    int type = 0;
    float weight = 0, radius = 0;
    std::uint64_t owner = 0;  // 0: a fixed point; else the actor it follows
};

class Zones {
public:
    static constexpr std::size_t kSlots = 0x4B;
    // 0x6CBE40. -1 when the actor already has that type, an equal fixed zone
    // exists, or the table is full.
    int add(const Zone& zone);
    void remove(int slot);
    void remove_owner(std::uint64_t owner, int type);  // 0x6C4840
    void clear();
    void move_owner(std::uint64_t owner, const Vec& position);
    [[nodiscard]] const Zone* at(int slot) const noexcept;
    // 0x6C49B0: flat distance.
    [[nodiscard]] bool contains(const Vec& point, int type) const noexcept;
    // 0x6A2EB0: the heaviest zone around `point` in 3D; `current` wins ties.
    [[nodiscard]] int strongest(const Vec& point, int current) const noexcept;
    [[nodiscard]] std::size_t size() const noexcept;

private:
    std::array<std::optional<Zone>, kSlots> slots_{};
};

// One clip per ALS state of ped_male / ped_fem (CITY_ARENA) used here.
enum class Clip : std::uint8_t {
    idle, walk, walk_f1, walk_f2, walk_m2, run, run_scream,
    cower_in, cower, cower_out, cheer1, cheer2, clap,
    point_left, point_right, point_forward, point_up_left, point_up_right, spot,
    dodge_left, dodge_right, dodge_forward, dodge_back, wounded,
    bite, feed, release, subdued, count
};
inline constexpr std::size_t kClipCount = static_cast<std::size_t>(Clip::count);
// ALS state that owns each clip, by state name.
[[nodiscard]] const char* clip_state(Clip clip) noexcept;
// ALS category Idle_Walk_Run, parameter 0 = speed.
[[nodiscard]] Clip locomotion_clip(float speed, Clip current) noexcept;

enum class State : std::uint8_t {
    lane_walk, wait_to_cross, cross, corner_walk,
    flee_lane, flee_open, cower, spot, point, wait_point, cheer, wait_cheer,
    dodge, hit, subdued, held
};

struct Pedestrian {
    bool active = false;
    bool female = false;               // ped_spawner +0x44: 2 = ped_fem
    std::uint32_t serial = 0;          // ped_spawner +0x48, picks the walking pace
    Vec position{};
    float facing = 0;                  // radians, 0 = +z
    float speed = 0;                   // speed asked of the locomotion, m/s
    State state = State::lane_walk;
    Clip clip = Clip::idle;
    float clip_time = 0;
    float hit_points = kHitPoints;
    bool spent = false;                // inode +0xD1: out of hit points
    int zone = -1;
    // Lane walking.
    std::optional<std::size_t> lane;
    std::size_t node = 0;
    int direction = 1;                 // +1 towards nodes.back()
    std::optional<std::size_t> next_lane;
    std::size_t next_node = 0;
    std::optional<std::size_t> crossing_junction;
    // Corner walking: cell set id and cell.
    std::size_t cell_set = 0, cell = 0;
    Vec goal{};
    float timer = 0;                   // state timeout
    float stuck = 0;
    float fear_delay = 0, fear_interval = 0;  // inode +0xB8 / +0xBC
    bool terror = false, afraid = false;      // inode bits 14 / 13
    Vec threat{};                      // unit direction of the car being dodged
};

// A voice line asked by a pedestrian (index into the pool).
struct Gab {
    std::size_t pedestrian = 0;
    GabRequest request;
};

struct Car {
    Vec position{}, velocity{};
};

// The navigation cells of one resident district. `id` must stay the same
// while districts stream in and out: a corner pedestrian remembers it.
struct CellSet {
    std::size_t id = 0;
    const std::vector<format::PcQuadPathCell>* cells = nullptr;
};

struct Hero {
    Vec position{};
    float facing = 0;
    bool spider_man = true;  // hero type 1 (0x64D4C0): only he is greeted
    bool present = true;
};

// What the population needs from the game.
struct Environment {
    const format::PcTrafficGraph* graph = nullptr;
    std::vector<CellSet> cells;
    const TrafficSignalManager* signals = nullptr;
    std::vector<Car> cars;
    // Floor height below `from`, not lower than `lowest`.
    std::function<std::optional<float>(const Vec& from, float lowest)> floor;
    std::function<bool(const Vec& from, const Vec& to)> clear;
    // 0x6CAA40: nobody signs in while cars that go first are out (0x96D2AC, 0x96CA48 + 0x96CA4C).
    bool crossings_closed = false;
    std::function<float(std::size_t pedestrian, Clip clip)> clip_length;
    std::function<int()> rand;  // msvcr71 rand(), 0..32767
    // Optional camera frustum test for the ambient pool, independent of hero facing.
    std::function<bool(const Vec&)> visible;
};

// 0x6D8610: `actors` = simulated characters other than cars and pedestrians.
[[nodiscard]] float density_for(int actors) noexcept;
// 0x46EFF0 -> 0x46E660: the navigation cell `point` is over, seen from above;
// its height is the mean of its corners (0x452050).
[[nodiscard]] std::optional<float> cell_height(const std::vector<format::PcQuadPathCell>& cells, const Vec& point) noexcept;

class Population {
public:
    // Sexes are drawn once per pool entity (0x6C30A0: rand * 2 / 32768, 1 = ped_fem).
    void create(const std::function<int()>& rand);
    void clear();
    [[nodiscard]] bool created() const noexcept { return created_; }

    void set_density(float density) noexcept;      // 0x6C2E10 clamps to 0..1
    [[nodiscard]] std::size_t cap() const noexcept;  // 0x6C2E60
    [[nodiscard]] std::size_t active() const noexcept;
    // Flag 0x88 (enable_civilians): off removes every pedestrian.
    void enable(bool on);
    [[nodiscard]] bool enabled() const noexcept { return enabled_; }

    void advance(float seconds, const Hero& hero, const Zones& zones, const Environment& env);

    [[nodiscard]] const std::array<Pedestrian, kPoolSize>& all() const noexcept { return pool_; }
    [[nodiscard]] Pedestrian& at(std::size_t index) { return pool_.at(index); }
    // Voice lines asked since the last call.
    [[nodiscard]] std::vector<Gab> take_gabs();

    // Sets a pedestrian down on the lane or corner nearest to `position`.
    void place(std::size_t index, const Vec& position, float facing, const Environment& env);
    void remove(std::size_t index);
    // A character of a script on the graph ped_base_fake (states 0xAF..0xB4, the
    // street's own): somebody else moves his body, so he starts each frame
    // where it is. What he answers is where he is after the step, his speed and
    // state. nullptr while the ground below him is not there.
    const Pedestrian* drive(std::size_t index, const Vec& position, float facing, float seconds, const Hero& hero,
                            const Zones& zones, const Environment& env);
    // The hero carries or bites him: his own states stop (the caller moves him
    // and advances clip_time) until subdue() or release().
    void hold(std::size_t index);
    void release(std::size_t index, const Environment& env);
    // Fd_Feed_Close_By_Ven ended: he stays down (SUBDUED) until he is out of sight.
    void subdue(std::size_t index);
    // 0x72E326..0x72E385: damage and the Wounded_Upper reaction.
    void hit(std::size_t index, float damage);

    struct Counters {
        std::size_t lane_spawns = 0, corner_spawns = 0, despawns = 0, crossings = 0, waits = 0,
                    lanes_followed = 0, flees = 0, cowers = 0, spots = 0, points = 0, cheers = 0, dodges = 0;
    };
    [[nodiscard]] const Counters& counters() const noexcept { return counters_; }

private:
    void populate_corners(const Hero& hero, const Zones& zones, const Environment& env);
    void seed_corner(std::size_t set, std::size_t cell, const Hero& hero, const Zones& zones, const Environment& env);
    void populate_lanes(const Hero& hero, const Zones& zones, const Environment& env);
    void seed_lane(std::size_t lane, std::size_t budget, const Hero& hero, const Zones& zones, const Environment& env);
    std::optional<std::size_t> free_slot() const noexcept;
    bool set_down(std::size_t index, const Vec& position, float facing, const Environment& env);
    void despawn_check(std::size_t index, const Hero& hero, const Environment& env);
    void step(std::size_t index, float seconds, const Hero& hero, const Zones& zones, const Environment& env);
    bool move(Pedestrian& ped, const Vec& goal, float speed, float radius, float seconds, const Environment& env,
              bool& blocked);
    void play(std::size_t index, Clip clip);
    void start_lane(Pedestrian& ped, const Environment& env);
    void choose_next_lane(Pedestrian& ped, const Zones& zones, const Environment& env);
    void react(std::size_t index, const Zones& zones, const Environment& env);
    void calm(std::size_t index, const Environment& env);
    void frighten(Pedestrian& ped, float interval, bool terror, const Environment& env);
    bool begin_flee(std::size_t index, float speed, const Zones& zones, const Environment& env);
    bool begin_open_flee(std::size_t index, const Zones& zones, const Environment& env);
    bool check_cars(std::size_t index, const Environment& env);
    void talk(std::size_t index, float seconds, const Hero& hero, const Zones& zones, const Environment& env);

    std::array<Pedestrian, kPoolSize> pool_{};
    std::vector<Gab> gabs_;
    Counters counters_;
    float density_ = 1.0f, slice_ = 0, talk_cooldown_ = 0, city_cooldown_ = 0;
    std::size_t next_check_ = 0;
    std::uint64_t frame_ = 0;
    bool created_ = false, enabled_ = true;
    // Lanes near the hero, refreshed as he moves (retail walks the resident list).
    std::vector<std::size_t> nearby_;
    Vec nearby_from_{};
    const format::PcTrafficGraph* nearby_graph_ = nullptr;
};

// Walking or reacting by himself: neither held nor down.
[[nodiscard]] inline bool available(const Pedestrian& ped) noexcept {
    return ped.active && ped.state != State::held && ped.state != State::subdued;
}
// Clips that end instead of repeating.
[[nodiscard]] bool plays_once(Clip clip) noexcept;

// The three choices at the end of a sidewalk, 0x6A3230. `needs_crossing` is
// 0x69E470: false only for the lane round the same corner.
struct SidewalkExit {
    std::size_t lane = 0;
    int offset = 0;             // road record offset 1, 2 or 3
    bool needs_crossing = false;
};
[[nodiscard]] std::vector<SidewalkExit> sidewalk_exits(const format::PcTrafficGraph& graph, std::size_t lane, bool at_back);
// Node `index` of a lane; the end nodes lie 1.5 m further out (0x68EF50, 0x937EF8).
[[nodiscard]] Vec lane_node(const format::PcTrafficWalkway& lane, std::size_t index) noexcept;

}  // namespace openusm::world::peds

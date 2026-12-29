#include "world/pedestrians.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace openusm::world::peds {
namespace {

constexpr float kPi = 3.14159265f;
constexpr float kLaneReached = 1.0f;     // reached_radius default of wait_for_movement
constexpr float kEndExtension = 1.5f;    // 0x937EF8
constexpr float kWaitBack = 3.5f;        // 0x72B89E
constexpr float kWaitSpacing = 1.5f;     // 0x72B9BA; "too close" is 2.25 = 1.5 squared
constexpr float kBumpDamageFloor = 0.0f;
constexpr float kTurnRate = 6.0f;        // NATIVE: radians per second
constexpr float kStuckSeconds = 1.0f;    // NATIVE: how long a blocked walk is tried
// Keep the ambient pool stable during a fast swing. Scripted placements
// and simulations without a camera retain their original rules.
constexpr float kSeedMin = 34.0f, kSeedMax = 72.0f;
constexpr float kNearbyReach = kSeedMax+2.0f;
constexpr float kNearbyRefresh = 8.0f;

float flat2(const Vec& a, const Vec& b) noexcept {
    const float x = a[0] - b[0], z = a[2] - b[2];
    return x * x + z * z;
}
float full2(const Vec& a, const Vec& b) noexcept {
    const float y = a[1] - b[1];
    return flat2(a, b) + y * y;
}
// Flat unit vector; zero when the points coincide (retail tests 1e-10).
Vec flat_dir(const Vec& from, const Vec& to) noexcept {
    const float x = to[0] - from[0], z = to[2] - from[2], l2 = x * x + z * z;
    if (l2 <= 1e-10f) return {};
    const float inverse = 1.0f / std::sqrt(l2);
    return {x * inverse, 0, z * inverse};
}
float dot(const Vec& a, const Vec& b) noexcept { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Vec along(const Vec& from, const Vec& direction, float metres) noexcept {
    return {from[0] + direction[0] * metres, from[1] + direction[1] * metres, from[2] + direction[2] * metres};
}
Vec heading(float facing) noexcept { return {std::sin(facing), 0, std::cos(facing)}; }
float facing_of(const Vec& direction) noexcept { return std::atan2(direction[0], direction[2]); }
float wrap(float angle) noexcept {
    while (angle > kPi) angle -= 2 * kPi;
    while (angle < -kPi) angle += 2 * kPi;
    return angle;
}
float unit(int draw) noexcept { return static_cast<float>(draw & 0x7FFF) / 32767.0f; }
int scaled(int draw, int count) noexcept { return ((draw & 0x7FFF) * count) >> 15; }

// 0x6BBC20: a place the hero would see somebody appear.
bool hero_sees(const Hero& hero, const Vec& point) noexcept {
    if (full2(hero.position, point) >= kHiddenDistance * kHiddenDistance) return false;
    Vec to{point[0] - hero.position[0], point[1] - hero.position[1], point[2] - hero.position[2]};
    const float length = std::sqrt(dot(to, to));
    return length > 1e-5f && dot(to, heading(hero.facing)) / length > kHiddenCosine;
}

// The player can look away from the hero's heading. Protect the foreground
// while still allowing the normal 40 m lane seeds ahead of the camera.
bool visible_nearby(const Hero& hero, const Vec& point, const Environment& env) {
    if (!env.visible) return false;
    const float d = flat2(hero.position,point);
    return d < kSeedMin*kSeedMin || d > kSeedMax*kSeedMax || env.visible(point);
}

// 0x5B9BA0: crossing of two flat segments.
std::optional<Vec> cross_point(const Vec& a, const Vec& b, const Vec& c, const Vec& d) noexcept {
    const float rx = b[0] - a[0], rz = b[2] - a[2], sx = d[0] - c[0], sz = d[2] - c[2];
    const float denominator = rx * sz - rz * sx;
    if (std::fabs(denominator) < 1e-8f) return std::nullopt;
    const float t = ((c[0] - a[0]) * sz - (c[2] - a[2]) * sx) / denominator;
    const float u = ((c[0] - a[0]) * rz - (c[2] - a[2]) * rx) / denominator;
    if (t < 0 || t > 1 || u < 0 || u > 1) return std::nullopt;
    return Vec{a[0] + rx * t, 0, a[2] + rz * t};
}

// 0x5C0B00: the crossing, kept 3 m (0x9371F0) from the segment's ends unless
// that end is already in view.
std::optional<Vec> seed_crossing(const Vec& a, const Vec& b, const Vec& c, const Vec& d, bool a_seen, bool b_seen) {
    auto hit = cross_point(a, b, c, d);
    if (!hit) return hit;
    if (flat2(*hit, a) < 9.0f) return a_seen ? std::nullopt : std::optional<Vec>(along(a, flat_dir(a, b), 3.0f));
    if (flat2(*hit, b) < 9.0f) return b_seen ? std::nullopt : std::optional<Vec>(along(b, flat_dir(b, a), 3.0f));
    return hit;
}

Vec cell_center(const format::PcQuadPathCell& cell) noexcept {
    Vec out{};
    for (const auto& corner : cell.corners)
        for (std::size_t i = 0; i < 3; ++i) out[i] += corner[i] * 0.25f;
    return out;
}

bool inside_cell(const format::PcQuadPathCell& cell, const Vec& point) noexcept {
    int side = 0;
    for (std::size_t i = 0; i < 4; ++i) {
        const auto &a = cell.corners[i], &b = cell.corners[(i + 1) % 4];
        const float turn = (b[0] - a[0]) * (point[2] - a[2]) - (b[2] - a[2]) * (point[0] - a[0]);
        const int now = turn > 0 ? 1 : turn < 0 ? -1 : 0;
        if (now && side && now != side) return false;
        if (now) side = now;
    }
    return true;
}

bool reacting(State state) noexcept {
    switch (state) {
    case State::flee_lane: case State::flee_open: case State::cower: case State::spot: case State::point:
    case State::wait_point: case State::cheer: case State::wait_cheer: return true;
    default: return false;
    }
}

const format::PcTrafficWalkway* lane_of(const Pedestrian& ped, const Environment& env) noexcept {
    if (!env.graph || !ped.lane || *ped.lane >= env.graph->walkways.size()) return nullptr;
    return &env.graph->walkways[*ped.lane];
}

const std::vector<format::PcQuadPathCell>* cells_of(const Pedestrian& ped, const Environment& env) noexcept {
    for (const auto& set : env.cells)
        if (set.id == ped.cell_set) return set.cells && ped.cell < set.cells->size() ? set.cells : nullptr;
    return nullptr;
}

std::size_t nearest_node(const format::PcTrafficWalkway& lane, const Vec& point) noexcept {
    std::size_t best = 0;
    float distance = std::numeric_limits<float>::max();
    for (std::size_t i = 0; i < lane.nodes.size(); ++i)  // 0x69B240: flat distance
        if (const float d = flat2(lane_node(lane, i), point); d < distance) distance = d, best = i;
    return best;
}

// 0x68F600: the ordinary walk of 2 m/s has slower variants for some.
float pace(const Pedestrian& ped) noexcept {
    if (!ped.female) return ped.serial % 6 == 0 ? 1.5f : kWalkSpeed;
    if (ped.serial % 5 == 0) return 1.0f;
    return ped.serial % 5 == 1 ? 1.25f : kWalkSpeed;
}

}  // namespace

std::optional<float> cell_height(const std::vector<format::PcQuadPathCell>& cells, const Vec& point) noexcept {
    for (const auto& cell : cells)
        if (inside_cell(cell, point)) return cell_center(cell)[1];
    return std::nullopt;
}

int Zones::add(const Zone& zone) {
    int slot = -1;
    for (std::size_t i = 0; i < kSlots; ++i) {
        if (!slots_[i]) {
            if (slot < 0) slot = static_cast<int>(i);
            continue;
        }
        const auto& old = *slots_[i];
        if (old.type != zone.type || old.owner != zone.owner) continue;
        if (zone.owner) return -1;                                           // 0x6CBE93
        if (std::fabs(old.weight - zone.weight) < 0.0001f && std::fabs(old.radius - zone.radius) < 0.0001f &&
            full2(old.position, zone.position) < 0.1f) return -1;            // 0x6CBF43..0x6CBFAD
    }
    if (slot >= 0) slots_[static_cast<std::size_t>(slot)] = zone;
    return slot;
}

void Zones::remove(int slot) {
    if (slot >= 0 && slot < static_cast<int>(kSlots)) slots_[static_cast<std::size_t>(slot)].reset();
}

void Zones::remove_owner(std::uint64_t owner, int type) {
    for (auto& slot : slots_)
        if (slot && slot->owner == owner && slot->type == type) slot.reset();
}

void Zones::clear() { slots_.fill(std::nullopt); }

void Zones::move_owner(std::uint64_t owner, const Vec& position) {
    if (!owner) return;
    for (auto& slot : slots_)
        if (slot && slot->owner == owner) slot->position = position;
}

const Zone* Zones::at(int slot) const noexcept {
    return slot >= 0 && slot < static_cast<int>(kSlots) && slots_[static_cast<std::size_t>(slot)]
               ? &*slots_[static_cast<std::size_t>(slot)] : nullptr;
}

bool Zones::contains(const Vec& point, int type) const noexcept {
    return std::any_of(slots_.begin(), slots_.end(), [&](const auto& slot) {
        return slot && slot->type == type && flat2(slot->position, point) <= slot->radius * slot->radius;
    });
}

int Zones::strongest(const Vec& point, int current) const noexcept {
    const auto holds = [&](const Zone& zone) { return full2(zone.position, point) <= zone.radius * zone.radius; };
    int best = -1;
    float weight = 0;
    if (const auto* kept = at(current); kept && holds(*kept)) best = current, weight = kept->weight;
    for (std::size_t i = 0; i < kSlots; ++i)
        if (slots_[i] && slots_[i]->type != static_cast<int>(ZoneType::no_spawn) && holds(*slots_[i]) &&
            (best < 0 || slots_[i]->weight > weight)) best = static_cast<int>(i), weight = slots_[i]->weight;
    return best;
}

std::size_t Zones::size() const noexcept {
    return static_cast<std::size_t>(std::count_if(slots_.begin(), slots_.end(), [](const auto& s) { return bool(s); }));
}

const char* clip_state(Clip clip) noexcept {
    switch (clip) {
    case Clip::idle: return "idle";
    case Clip::walk: return "Walk";
    case Clip::walk_f1: return "Walk_Special_Fem1";
    case Clip::walk_f2: return "Walk_Special_Fem2";
    case Clip::walk_m2: return "Walk_Special_Male2";
    case Clip::run: return "RUN";
    case Clip::run_scream: return "RunFlee";
    case Clip::cower_in: return "Cower_In_State";
    case Clip::cower: return "Cower_State";
    case Clip::cower_out: return "Cower_Out_State";
    case Clip::cheer1: return "Cheer1_State";
    case Clip::cheer2: return "Cheer2_State";
    case Clip::clap: return "Clap_State";
    case Clip::point_left: return "PointLeft";
    case Clip::point_right: return "PointRight";
    case Clip::point_forward: return "PointForward";
    case Clip::point_up_left: return "PointUpLt";
    case Clip::point_up_right: return "PointUpRt";
    case Clip::spot: return "Spot_State";
    case Clip::dodge_left: return "DodgeLeft";
    case Clip::dodge_right: return "DodgeRight";
    case Clip::dodge_forward: return "DodgeForward";
    case Clip::dodge_back: return "DodgeBack";
    case Clip::wounded: return "Wounded_Upper";
    case Clip::bite: return "FdFeedCloseStartByVen";
    case Clip::feed: return "FdFeedCloseLoopByVen";
    case Clip::release: return "FdFeedCloseEndByVen";
    case Clip::subdued: return "subdued_state";
    case Clip::count: break;
    }
    return "";
}

bool plays_once(Clip clip) noexcept {
    switch (clip) {
    case Clip::cower_in: case Clip::cower_out: case Clip::cheer1: case Clip::cheer2: case Clip::clap:
    case Clip::point_left: case Clip::point_right: case Clip::point_forward: case Clip::point_up_left:
    case Clip::point_up_right: case Clip::dodge_left: case Clip::dodge_right: case Clip::dodge_forward:
    case Clip::dodge_back: case Clip::wounded: case Clip::bite: case Clip::release: return true;
    default: return false;
    }
}

// ALS ped_male / ped_fem, category Idle_Walk_Run (PCPACK_DIRECTORY): the bands
// of parameter 0. A speed between two bands keeps the running state.
Clip locomotion_clip(float speed, Clip current) noexcept {
    if (speed <= 0.1f) return Clip::idle;
    if (speed >= 0.9f && speed <= 1.1f) return Clip::walk_f1;
    if (speed >= 1.15f && speed <= 1.35f) return Clip::walk_f2;
    if (speed >= 1.4f && speed <= 1.6f) return Clip::walk_m2;
    if (speed >= 1.9f && speed <= 2.1f) return Clip::walk;
    if (speed >= 3.0f && speed <= 5.0f) return Clip::run;
    if (speed > 5.0f) return Clip::run_scream;
    return current <= Clip::run_scream ? current : Clip::idle;
}

float density_for(int actors) noexcept {
    if (actors <= 3) return 1.0f;
    if (actors >= 7) return 0.2f;
    return (1.0f - static_cast<float>(actors - 3) * 0.25f) * 0.8f + 0.2f;
}

Vec lane_node(const format::PcTrafficWalkway& lane, std::size_t index) noexcept {
    const auto& nodes = lane.nodes;
    if (nodes.size() < 2) return nodes.empty() ? Vec{} : nodes.front();
    if (index == 0) return along(nodes[0], flat_dir(nodes[1], nodes[0]), kEndExtension);
    if (index + 1 >= nodes.size()) return along(nodes.back(), flat_dir(nodes[nodes.size() - 2], nodes.back()), kEndExtension);
    return nodes[index];
}

std::vector<SidewalkExit> sidewalk_exits(const format::PcTrafficGraph& graph, std::size_t lane, bool at_back) {
    std::vector<SidewalkExit> out;
    if (lane >= graph.walkways.size()) return out;
    const auto& end = graph.walkways[lane].ends[at_back ? 1 : 0];
    if (!end || end->junction >= graph.junctions.size() || end->road > 3) return out;
    const auto& junction = graph.junctions[end->junction];
    // 0x69B670: whether the lane is the first sidewalk of its street, turned
    // round when he stands at its first node. The street is lane +4, which
    // 0x5C7A72 sets from the ENTERING list: always the road at the last node.
    const auto& last = graph.walkways[lane].ends[1];
    if (!last || last->junction >= graph.junctions.size() || last->road > 3) return out;
    const auto& street = graph.junctions[last->junction].walkways[last->road];
    const bool side = (!street.empty() && street.front() == lane) == at_back;
    for (int offset = 1; offset < 4; ++offset) {  // 0x6A32B0
        const auto& road = junction.walkways[(end->road + static_cast<unsigned>(offset)) & 3u];
        if (road.empty()) continue;
        const bool first = offset == 1 || (offset == 2 && !side);
        const auto next = first ? road.front() : road.back();
        if (next == lane) continue;
        const bool crossing = offset == 2 || (offset == 1 ? side : !side);  // 0x69E470
        out.push_back({next, offset, crossing});
    }
    return out;
}

void Population::create(const std::function<int()>& rand) {
    pool_ = {};
    for (std::size_t i = 0; i < pool_.size(); ++i) {
        pool_[i].serial = static_cast<std::uint32_t>(i);
        pool_[i].female = scaled(rand(), 2) == 1;  // 0x6C30E4..0x6C3107
    }
    created_ = true;
}

void Population::clear() { *this = Population{}; }

void Population::set_density(float density) noexcept { density_ = std::clamp(density, 0.0f, 1.0f); }

std::size_t Population::cap() const noexcept {
    return static_cast<std::size_t>(static_cast<float>(kPoolSize) * density_);
}

std::size_t Population::active() const noexcept {
    return static_cast<std::size_t>(std::count_if(pool_.begin(), pool_.end(), [](const auto& p) { return p.active; }));
}

void Population::enable(bool on) {
    enabled_ = on;
    if (on) return;
    for (std::size_t i = 0; i < pool_.size(); ++i)  // 0x6CDB50
        if (pool_[i].active && pool_[i].state != State::held) remove(i);
}

std::vector<Gab> Population::take_gabs() { return std::exchange(gabs_, {}); }

std::optional<std::size_t> Population::free_slot() const noexcept {
    for (std::size_t i = 0; i < pool_.size(); ++i)
        if (!pool_[i].active) return i;
    return std::nullopt;
}

// False, and nothing changes, where the world has no floor.
bool Population::set_down(std::size_t index, const Vec& position, float facing, const Environment& env) {
    std::optional<float> floor;
    if (env.floor) {
        floor = env.floor({position[0], position[1] + 2.0f, position[2]}, position[1] - 3.0f);
        if (!floor) return false;
    }
    auto& ped = pool_[index];
    Pedestrian fresh;  // the body (sex, serial, clothes) is kept, the rest starts over
    fresh.female = ped.female;
    fresh.serial = ped.serial;
    fresh.active = true;
    fresh.position = position;
    fresh.facing = facing;
    if (floor) fresh.position[1] = *floor;
    ped = fresh;
    return true;
}

void Population::remove(std::size_t index) {
    auto& ped = pool_.at(index);
    if (ped.active) ++counters_.despawns;
    ped.active = false;
    ped.lane.reset();
    ped.crossing_junction.reset();
    ped.zone = -1;
}

void Population::play(std::size_t index, Clip clip) {
    auto& ped = pool_[index];
    if (ped.clip == clip) return;
    ped.clip = clip;
    ped.clip_time = 0;
}

void Population::hold(std::size_t index) {
    auto& ped = pool_.at(index);
    ped.state = State::held;
    ped.speed = 0;
    ped.crossing_junction.reset();
    ped.afraid = ped.terror = false;
}

void Population::release(std::size_t index, const Environment& env) {
    if (pool_.at(index).state == State::held) calm(index, env);
}

void Population::subdue(std::size_t index) {
    hold(index);
    auto& ped = pool_.at(index);
    ped.state = State::subdued;
    ped.spent = true;
    play(index, Clip::subdued);
}

void Population::hit(std::size_t index, float damage) {
    auto& ped = pool_.at(index);
    if (!ped.active || ped.state == State::held || ped.state == State::subdued) return;
    ped.hit_points = std::max(kBumpDamageFloor, ped.hit_points - damage);
    ped.state = State::hit;
    ped.speed = 0;
    ped.crossing_junction.reset();
    ped.clip = Clip::wounded;
    ped.clip_time = 0;
    gabs_.push_back({index, {retail_hash("thug_hit"), GabMode::interrupt, GabPriority::high, GabKind::gab}});  // 0x6ECE40
}

void Population::place(std::size_t index, const Vec& position, float facing, const Environment& env) {
    if (!set_down(index, position, facing, env)) return;
    auto& ped = pool_[index];
    float best = 16.0f;
    if (env.graph)
        for (std::size_t i = 0; i < env.graph->walkways.size(); ++i) {
            const auto& nodes = env.graph->walkways[i].nodes;
            for (std::size_t n = 1; n < nodes.size(); ++n) {
                const auto direction = flat_dir(nodes[n - 1], nodes[n]);
                const float length = std::sqrt(flat2(nodes[n - 1], nodes[n]));
                const float t = std::clamp((position[0] - nodes[n - 1][0]) * direction[0] +
                                           (position[2] - nodes[n - 1][2]) * direction[2], 0.0f, length);
                const float d = flat2(along(nodes[n - 1], direction, t), position);
                if (d < best) best = d, ped.lane = i;
            }
        }
    if (ped.lane) return start_lane(ped, env);
    ped.state = State::corner_walk;
    ped.goal = position;
    best = std::numeric_limits<float>::max();
    for (std::size_t set = 0; set < env.cells.size(); ++set)
        for (std::size_t cell = 0; env.cells[set].cells && cell < env.cells[set].cells->size(); ++cell)
            if (const float d = flat2(cell_center((*env.cells[set].cells)[cell]), position); d < best)
                best = d, ped.cell_set = env.cells[set].id, ped.cell = cell;
}

const Pedestrian* Population::drive(std::size_t index, const Vec& position, float facing, float seconds, const Hero& hero,
                                    const Zones& zones, const Environment& env) {
    if (!env.rand) return nullptr;
    ++frame_;
    auto& ped = pool_.at(index);
    if (!ped.active) place(index, position, facing, env);
    if (!ped.active) return nullptr;
    ped.position = position;
    step(index, seconds, hero, zones, env);
    return &ped;
}

void Population::start_lane(Pedestrian& ped, const Environment& env) {
    const auto* lane = lane_of(ped, env);
    ped.state = State::lane_walk;
    ped.next_lane.reset();
    ped.stuck = 0;
    if (!lane || lane->nodes.size() < 2) return;
    // The node ahead of him (0x69B2D0 prefers what he already faces).
    const auto forward = heading(ped.facing);
    const auto direction = flat_dir(lane->nodes.front(), lane->nodes.back());
    ped.direction = dot(forward, direction) >= 0 ? 1 : -1;
    std::size_t best = ped.direction > 0 ? lane->nodes.size() - 1 : 0;
    float distance = std::numeric_limits<float>::max();
    for (std::size_t i = 0; i < lane->nodes.size(); ++i) {
        const auto node = lane_node(*lane, i);
        const auto to = flat_dir(ped.position, node);
        if (dot(to, forward) <= 0) continue;
        if (const float d = flat2(node, ped.position); d < distance) distance = d, best = i;
    }
    ped.node = best;
}

void Population::populate_corners(const Hero& hero, const Zones& zones, const Environment& env) {
    if (active() >= cap()) return;
    // 0x6BBA10: 5 to 15 m from the hero, any direction.
    const float angle = unit(env.rand()) * 2.0f * kPi;
    const float distance = unit(env.rand()) * 10.0f + (env.visible ? 40.0f : 5.0f);
    const Vec point{hero.position[0] + std::sin(angle) * distance, hero.position[1],
                    hero.position[2] + std::cos(angle) * distance};
    std::optional<std::pair<std::size_t, std::size_t>> found;
    float nearest = 4.0f;  // 0x6CCDB6: within 2 m
    for (std::size_t set = 0; set < env.cells.size(); ++set) {
        if (!env.cells[set].cells) continue;
        const auto& cells = *env.cells[set].cells;
        for (std::size_t i = 0; i < cells.size(); ++i) {
            const auto center = cell_center(cells[i]);
            if (std::fabs(center[1] - point[1]) > 4.0f || flat2(center, point) > 2500.0f) continue;
            float d = inside_cell(cells[i], point) ? 0.0f : std::numeric_limits<float>::max();
            for (std::size_t e = 0; d > 0 && e < 4; ++e) {
                const auto &a = cells[i].corners[e], &b = cells[i].corners[(e + 1) % 4];
                const auto direction = flat_dir(a, b);
                const float length = std::sqrt(flat2(a, b));
                const float t = std::clamp((point[0] - a[0]) * direction[0] + (point[2] - a[2]) * direction[2], 0.0f, length);
                d = std::min(d, flat2(along(a, direction, t), point));
            }
            if (d <= nearest && (d < nearest || !found)) nearest = d, found = std::pair(set, i);
        }
    }
    if (!found) return;
    const auto [set, index] = *found;
    const auto& cells = *env.cells[set].cells;
    if (cells[index].flags & 1) seed_corner(set, index, hero, zones, env);
    for (const auto& edge : cells[index].neighbors)
        for (const auto neighbor : edge) {
            if (active() >= cap()) return;
            if (neighbor < cells.size() && (cells[neighbor].flags & 1)) seed_corner(set, neighbor, hero, zones, env);
        }
}

void Population::seed_corner(std::size_t set, std::size_t index, const Hero& hero, const Zones& zones,
                             const Environment& env) {
    const auto& cell = (*env.cells[set].cells)[index];
    int here = 0;
    for (const auto& ped : pool_)
        if (ped.active && !ped.lane && ped.cell_set == env.cells[set].id && ped.cell == index) ++here;
    if (here >= 3) return;  // 0x6CA3D2
    const int first = scaled(env.rand(), 4);
    const auto center = cell_center(cell);
    std::vector<Vec> points;
    for (int i = 0; i < 4 && here + static_cast<int>(points.size()) < 3; ++i) {
        const auto& corner = cell.corners[static_cast<std::size_t>((i + first) & 3)];
        if (full2(corner, center) <= 1.0f) continue;  // 0x96D390 = 1.0
        Vec point{};
        for (std::size_t k = 0; k < 3; ++k) point[k] = (corner[k] - center[k]) * 0.67f + center[k];
        // 0x6CA5D7: not right in front of the hero.
        if (dot(flat_dir(hero.position, point), heading(hero.facing)) >= 0.707f &&
            full2(point, hero.position) <= 35.0f) continue;
        const auto close = [&](const Vec& other) { return full2(other, point) < 16.0f; };
        if (std::any_of(pool_.begin(), pool_.end(), [&](const auto& ped) {
                return ped.active && !ped.lane && ped.cell_set == env.cells[set].id && ped.cell == index && close(ped.position); }) ||
            std::any_of(points.begin(), points.end(), close) || hero_sees(hero, point) || visible_nearby(hero, point, env) ||
            zones.contains(point, static_cast<int>(ZoneType::no_spawn))) continue;
        points.push_back(point);
    }
    for (const auto& point : points) {
        const auto slot = free_slot();
        if (!slot) return;
        // 0x938058..0x938060: every corner pedestrian starts facing +z.
        if (!set_down(*slot, point, 0, env)) continue;
        auto& ped = pool_[*slot];
        ped.state = State::corner_walk;
        ped.cell_set = env.cells[set].id;
        ped.cell = index;
        ped.goal = ped.position;
        ++counters_.corner_spawns;
    }
}

void Population::populate_lanes(const Hero& hero, const Zones& zones, const Environment& env) {
    if (!env.graph || active() >= cap()) return;
    // Retail walks the lanes of the resident districts; only those with a
    // stretch within the 50 m of 0x5CCFB0 can give a pedestrian.
    if (nearby_graph_ != env.graph || flat2(nearby_from_, hero.position) > kNearbyRefresh * kNearbyRefresh) {
        nearby_graph_ = env.graph;
        nearby_from_ = hero.position;
        nearby_.clear();
        const float reach = kNearbyReach + kNearbyRefresh;
        for (std::size_t i = 0; i < env.graph->walkways.size(); ++i) {
            const auto& nodes = env.graph->walkways[i].nodes;
            for (std::size_t n = 1; n < nodes.size(); ++n) {
                const auto direction = flat_dir(nodes[n - 1], nodes[n]);
                const float length = std::sqrt(flat2(nodes[n - 1], nodes[n]));
                const float t = std::clamp((hero.position[0] - nodes[n - 1][0]) * direction[0] +
                                           (hero.position[2] - nodes[n - 1][2]) * direction[2], 0.0f, length);
                if (flat2(along(nodes[n - 1], direction, t), hero.position) < reach * reach) {
                    nearby_.push_back(i);
                    break;
                }
            }
        }
    }
    auto lanes = nearby_;
    for (std::size_t i = lanes.size(); i > 1; --i)  // 0x6DB300: shuffled
        std::swap(lanes[i - 1], lanes[static_cast<std::size_t>(scaled(env.rand(), static_cast<int>(i)))]);
    // 0x6D06F0: every second lane, two pedestrians at most on each.
    std::size_t left = lanes.size();
    for (const auto lane : lanes) {
        const auto now = active();
        if (left-- % 2 == 0 && now < cap()) seed_lane(lane, std::min<std::size_t>(2, cap() - now), hero, zones, env);
    }
}

void Population::seed_lane(std::size_t index, std::size_t budget, const Hero& hero, const Zones& zones,
                           const Environment& env) {
    const auto& nodes = env.graph->walkways[index].nodes;
    const auto users = [&] {
        return static_cast<int>(std::count_if(pool_.begin(), pool_.end(),
                                              [&](const auto& p) { return p.active && p.lane == index; }));
    };
    if (users() >= kLaneCapacity) return;
    const auto forward = heading(hero.facing);
    const auto& p = hero.position;
    for (std::size_t n = 0; n + 1 < nodes.size() && budget; ++n) {
        const auto &a = nodes[n], &b = nodes[n + 1];
        const float ca = dot(forward, flat_dir(p, a)), cb = dot(forward, flat_dir(p, b));
        const float da = flat2(a, p), db = flat2(b, p);
        std::optional<Vec> spot;
        if (env.visible) {
            // Intersect the entire lane segment with rings around the player.
            // A long sidewalk can cross the ring with both endpoints outside.
            const auto dir=flat_dir(a,b);
            const float length=std::sqrt(flat2(a,b));
            if (length<0.5f || std::max(da,db)<kSeedMin*kSeedMin) continue;
            const float projection=(p[0]-a[0])*dir[0]+(p[2]-a[2])*dir[2];
            const float side2=std::max(0.0f,da-projection*projection);
            if (side2>kSeedMax*kSeedMax) continue;
            for (const float radius : {47.0f,63.0f,37.0f,70.0f}) {
                const float offset=std::sqrt(std::max(0.0f,radius*radius-side2));
                for (const float u : {projection+offset,projection-offset}) {
                    const float t=std::clamp(u,0.2f,length-0.2f)/length;
                    const Vec candidate{a[0]+t*(b[0]-a[0]),a[1]+t*(b[1]-a[1]),a[2]+t*(b[2]-a[2])};
                    if (visible_nearby(hero,candidate,env) || hero_sees(hero,candidate) ||
                        zones.contains(candidate,static_cast<int>(ZoneType::no_spawn))) continue;
                    spot=candidate;
                    break;
                }
                if (spot) break;
            }
        } else if (ca > 0.5f && cb > 0.5f) {  // 0x5CD2F0: the stretch runs ahead of him
            if (da >= 2500.0f && db >= 2500.0f) continue;
            const bool straight = ca > 0.9397f && cb > 0.9397f;
            if (straight && da < db && da > 1600.0f && da < 2500.0f) spot = along(a, flat_dir(a, b), 3.0f);
            else if (straight && db < da && db > 1600.0f && db < 2500.0f) spot = along(b, flat_dir(b, a), 3.0f);
            else {  // 0x5CD512: a 30 m bar across his view, 40 m ahead
                const auto middle = along(p, forward, 40.0f);
                const Vec side{forward[2], 0, -forward[0]};
                spot = seed_crossing(a, b, along(middle, side, -15.0f), along(middle, side, 15.0f), false, false);
            }
        } else {  // 0x5CD655: it enters or leaves his view
            if ((ca <= 0 && cb <= 0) || (ca >= 0.5f && cb >= 0.5f)) continue;
            const Vec middle{(a[0] + b[0]) * 0.5f, 0, (a[2] + b[2]) * 0.5f};
            Vec side{forward[2], 0, -forward[0]};
            // The bar starts 4 m behind and 3 m to the far side of him and ends
            // 25 m out at 60 degrees (0x96A504) towards the stretch.
            if ((middle[0] - p[0]) * side[0] + (middle[2] - p[2]) * side[2] >= 0) side = {-side[0], 0, -side[2]};
            const auto start = along(along(p, forward, -4.0f), side, 3.0f);
            const auto end = along(along(p, forward, 25.0f * std::cos(kPi / 3)), side, -25.0f * std::sin(kPi / 3));
            spot = seed_crossing(a, b, start, end, ca > 0.707f, cb > 0.707f);
            if (!spot) {
                if (ca > cb && ca > 0 && ca < 0.5f && da < 625.0f) spot = along(a, flat_dir(a, b), 3.0f);
                else if (cb > ca && cb > 0 && cb < 0.5f && db < 625.0f) spot = along(b, flat_dir(b, a), 3.0f);
                if (spot && flat2(*spot, p) <= 9.0f) spot.reset();  // 0x5CDC1D
            }
        }
        if (!spot) continue;
        const float length = std::sqrt(flat2(a, b));
        const float t = length > 0 ? std::sqrt(flat2(a, *spot)) / length : 0;
        const Vec point{(b[0] - a[0]) * t + a[0], (b[1] - a[1]) * t + a[1], (b[2] - a[2]) * t + a[2]};
        if (hero_sees(hero, point) || zones.contains(point, static_cast<int>(ZoneType::no_spawn))) continue;
        if (std::any_of(pool_.begin(), pool_.end(), [&](const auto& ped) {
                return ped.active && ped.lane == index && full2(ped.position, point) < kSeedSpread * kSeedSpread;
            })) continue;  // 0x5CDDD6
        const auto direction = flat_dir(a, b);
        const Vec across{-direction[2], 0, direction[0]};
        const int count = users();
        const auto put = [&](float offset) {
            const auto slot = free_slot();
            if (!slot || !budget) return;
            // 0x6B98A0: either way along the sidewalk, half and half.
            const bool forwards = unit(env.rand()) < 0.5f;
            const Vec position = along(point, across, offset);
            if (visible_nearby(hero, position, env)) return;
            if (!set_down(*slot, position, facing_of(forwards ? direction : flat_dir(b, a)), env)) return;
            auto& ped = pool_[*slot];
            ped.lane = index;
            ped.state = State::lane_walk;
            ped.direction = forwards ? 1 : -1;
            ped.node = forwards ? n + 1 : n;
            ++counters_.lane_spawns;
            --budget;
        };
        if (budget > 1 && count < kLaneCapacity - 1 && scaled(env.rand(), 100) < 10) {  // 0x9371F4
            put(-0.5f);
            put(0.5f);
        } else if (count < kLaneCapacity) {
            const float offset = (unit(env.rand()) * 2.0f - 1.0f) * 0.25f + 0.3f;  // 0x5CE137
            put(count % 2 ? offset : -offset);
        }
    }
}

void Population::despawn_check(std::size_t index, const Hero& hero, const Environment& env) {
    const auto& ped = pool_[index];
    if (!ped.active || ped.state == State::held) return;
    const float d = flat2(ped.position, hero.position);
    if (d > (env.visible ? 96.0f*96.0f : kLostSquared)) return remove(index);
    // Keep visible walkers past the usual recycling distance, with a hard
    // limit so actors cannot outlive the navigation data of their sector.
    if (!ped.spent && env.visible && env.visible(ped.position)) return;
    if (env.visible && d>=kSeedMin*kSeedMin && d<=82.0f*82.0f && !ped.spent && active()<=cap()) return;
    if (d > kFarSquared) return remove(index);
    if (d <= kNearSquared && active() <= cap() && !ped.spent) return;
    if (dot(Vec{ped.position[0] - hero.position[0], 0, ped.position[2] - hero.position[2]}, heading(hero.facing)) < 0)
        remove(index);
}

void Population::frighten(Pedestrian& ped, float interval, bool terror, const Environment& env) {
    ped.fear_delay = unit(env.rand()) * 2.0f;  // 0x68F490
    ped.fear_interval = interval;
    ped.terror = terror;
    ped.afraid = true;
}

bool Population::begin_flee(std::size_t index, float speed, const Zones& zones, const Environment& env) {
    auto& ped = pool_[index];
    const auto* zone = zones.at(ped.zone);
    const auto* lane = lane_of(ped, env);
    if (!zone || !lane || lane->nodes.size() < 2) return false;
    // 0x6EE0F0: the nearest node that leads away from the danger.
    const auto away = flat_dir(zone->position, ped.position);
    std::optional<std::size_t> best;
    float distance = std::numeric_limits<float>::max();
    // Only the nearest node and its neighbours; the nearest is out when he
    // stands within 1 m of it (0x6EE1FF).
    const std::size_t at = nearest_node(*lane, ped.position);
    for (std::size_t i = at ? at - 1 : 0; i < std::min(at + 2, lane->nodes.size()); ++i) {
        const auto node = lane_node(*lane, i);
        const float d = flat2(node, ped.position);
        if ((i == at && d < 1.0f) || dot(flat_dir(ped.position, node), away) <= 0) continue;
        if (d < distance) distance = d, best = i;
    }
    const std::size_t last = lane->nodes.size() - 1;
    if (best) {
        ped.direction = flat2(lane_node(*lane, last), zone->position) >= flat2(lane_node(*lane, 0), zone->position) ? 1 : -1;
        ped.node = *best;
    } else {
        // Both ways lead back: on to another street, away from it (0x72E450).
        const std::size_t end = nearest_node(*lane, ped.position);
        if (end != 0 && end != last) return false;
        const auto exits = sidewalk_exits(*env.graph, *ped.lane, end == last);
        float farthest = flat2(ped.position, zone->position);
        std::optional<std::size_t> chosen;
        for (const auto& exit : exits) {
            const auto& next = env.graph->walkways[exit.lane];
            for (const std::size_t i : {std::size_t{0}, next.nodes.size() - 1})
                if (const float d = flat2(lane_node(next, i), zone->position); d > farthest) farthest = d, chosen = exit.lane;
        }
        if (!chosen) return false;
        ped.lane = chosen;
        const auto& next = env.graph->walkways[*chosen];
        const bool back = flat2(lane_node(next, next.nodes.size() - 1), zone->position) > flat2(lane_node(next, 0), zone->position);
        ped.direction = back ? 1 : -1;
        ped.node = back ? 0 : next.nodes.size() - 1;
    }
    ped.state = State::flee_lane;
    ped.speed = speed;
    ped.stuck = 0;
    ped.crossing_junction.reset();
    ++counters_.flees;
    return true;
}

bool Population::begin_open_flee(std::size_t index, const Zones& zones, const Environment& env) {
    auto& ped = pool_[index];
    const auto* zone = zones.at(ped.zone);
    const auto* cells = cells_of(ped, env);
    if (!zone) return false;
    const auto away = flat_dir(zone->position, ped.position);
    // select_quad_path_dest with away_from_poi (0x70DD40).
    if (cells && !ped.lane) {
        float best = 0;
        const auto& cell = (*cells)[ped.cell];
        for (std::size_t e = 0; e < 4; ++e)
            for (const auto neighbor : cell.neighbors[e]) {
                if (neighbor >= cells->size() || !((*cells)[neighbor].flags & 1)) continue;
                Vec gate{};
                for (std::size_t k = 0; k < 3; ++k) gate[k] = (cell.corners[e][k] + cell.corners[(e + 1) % 4][k]) * 0.5f;
                if (full2(gate, ped.position) <= 6.25f) continue;
                if (const float c = dot(flat_dir(ped.position, gate), away); c > best) best = c, ped.goal = gate, ped.cell = neighbor;
            }
        if (best > 0) {
            ped.state = State::flee_open;
            ped.speed = kFleeNearSpeed;
            ++counters_.flees;
            return true;
        }
    }
    // flee_quad_path: as far as 30 m (desired_distance), not under 5.
    for (const float metres : {30.0f, 20.0f, 10.0f, 5.0f}) {
        const auto goal = along(ped.position, away, metres);
        const Vec from{ped.position[0], ped.position[1] + 1.0f, ped.position[2]}, to{goal[0], goal[1] + 1.0f, goal[2]};
        if (env.clear && !env.clear(from, to)) continue;
        ped.goal = goal;
        ped.state = State::flee_open;
        ped.speed = kFleeNearSpeed;
        ped.stuck = 0;
        ++counters_.flees;
        return true;
    }
    return false;
}

void Population::calm(std::size_t index, const Environment& env) {
    auto& ped = pool_[index];
    ped.afraid = ped.terror = false;
    ped.stuck = 0;
    if (ped.lane) return start_lane(ped, env);
    ped.state = State::corner_walk;
    ped.goal = ped.position;
}

// select_poi_reaction 0x6ED5A0.
void Population::react(std::size_t index, const Zones& zones, const Environment& env) {
    auto& ped = pool_[index];
    const auto* zone = zones.at(ped.zone);
    if (!zone) return calm(index, env);
    ped.afraid = ped.terror = false;  // 0x6ED618
    const float distance = std::sqrt(full2(zone->position, ped.position));
    const auto cower = [&] {
        ped.state = State::cower;
        ped.timer = 5.0f;  // duration
        ped.speed = 0;
        play(index, Clip::cower_in);
        frighten(ped, 3.0f, false, env);
        ++counters_.cowers;
    };
    const auto wait = [&] {
        ped.state = State::wait_point;
        ped.timer = 4.0f + unit(env.rand()) * 3.0f;  // timeout_min 4, timeout_max 7
    };
    ped.speed = 0;
    switch (static_cast<ZoneType>(zone->type)) {
    case ZoneType::flee: {
        bool near = true;
        if (ped.lane) {
            if (distance < kNearFleeDistance) near = scaled(env.rand(), 2) != 0;   // 0x6ED6BB
            else {
                const bool on_road = ped.crossing_junction.has_value();            // inode bits 3 and 4
                ped.crossing_junction.reset();
                if (!on_road && unit(env.rand()) * 100.0f < 50.0f) return cower();  // 0x938970
                near = scaled(env.rand(), 4) == 0;                                 // 0x6ED748
            }
        }
        if (begin_flee(index, near ? kFleeNearSpeed : kFleeFarSpeed, zones, env) || begin_open_flee(index, zones, env))
            return frighten(pool_[index], near ? 4.0f : 3.0f, near, env);
        return cower();
    }
    case ZoneType::cheer: {
        ped.facing = facing_of(flat_dir(ped.position, zone->position));  // 0x6ED76E
        ped.state = State::cheer;
        ped.timer = 2.0f;
        const Clip clips[] = {Clip::cheer1, Clip::cheer2, Clip::clap, Clip::idle};  // four of 0.25
        ped.clip = clips[scaled(env.rand(), 4)];
        ped.clip_time = 0;
        ++counters_.cheers;
        return;
    }
    case ZoneType::calm: case ZoneType::no_spawn: case ZoneType::look: {
        const int choice = scaled(env.rand(), 2);
        if (distance <= 5.0f) return wait();  // spot_min_distance, point_min_distance
        ped.state = choice == 0 ? State::spot : State::point;
        ped.timer = 4.0f + unit(env.rand()) * 3.0f;
        ++(choice == 0 ? counters_.spots : counters_.points);
        return;
    }
    }
    calm(index, env);
}

// 0x72E0C0 at the end of a sidewalk; 0x72EB40 turns him round when there is none.
void Population::choose_next_lane(Pedestrian& ped, const Zones&, const Environment& env) {
    const auto* lane = lane_of(ped, env);
    if (!lane) return;
    const bool back = ped.node != 0;
    auto exits = sidewalk_exits(*env.graph, *ped.lane, back);
    exits.erase(std::remove_if(exits.begin(), exits.end(), [&](const auto& exit) {
        return env.graph->walkways[exit.lane].nodes.size() < 2 ||
               std::count_if(pool_.begin(), pool_.end(), [&](const auto& p) { return p.active && p.lane == exit.lane; }) >= kLaneCapacity;
    }), exits.end());
    if (exits.empty()) {
        ped.direction = back ? -1 : 1;
        ped.node = back ? lane->nodes.size() - 2 : 1;
        return;
    }
    const auto& exit = exits[static_cast<std::size_t>(scaled(env.rand(), static_cast<int>(exits.size())))];
    const auto& next = env.graph->walkways[exit.lane];
    const std::size_t last = next.nodes.size() - 1;
    const auto here = lane_node(*lane, ped.node);
    const std::size_t entry = flat2(lane_node(next, 0), here) <= flat2(lane_node(next, last), here) ? 0 : last;
    if (!exit.needs_crossing) {
        ped.lane = exit.lane;
        ped.node = entry;
        ped.direction = entry == 0 ? 1 : -1;
        ++counters_.lanes_followed;
        return;
    }
    ped.next_lane = exit.lane;
    ped.next_node = entry;
    // 0x72B7D0: on the pavement, 3.5 m back from the kerb, beside those who
    // already wait there.
    const auto inwards = flat_dir(here, lane_node(*lane, back ? lane->nodes.size() - 2 : 1));
    ped.goal = along(here, inwards, kWaitBack);
    const Vec across{-inwards[2], 0, inwards[0]};
    const auto base = ped.goal;
    for (int i = 0; i < 4; ++i) {
        const bool taken = std::any_of(pool_.begin(), pool_.end(), [&](const auto& other) {
            return &other != &ped && other.active && flat2(other.position, ped.goal) < kWaitSpacing * kWaitSpacing;
        });
        if (!taken) break;
        ped.goal = along(base, across, i % 2 ? -kWaitSpacing : kWaitSpacing);
    }
    ped.state = State::wait_to_cross;
    ped.timer = 0;
    ++counters_.waits;
}

bool Population::move(Pedestrian& ped, const Vec& goal, float speed, float radius, float seconds,
                      const Environment& env, bool& blocked) {
    const float distance = std::sqrt(flat2(goal, ped.position));
    if (distance <= radius) return true;
    const float wanted = facing_of(flat_dir(ped.position, goal));
    const float turn = wrap(wanted - ped.facing);
    ped.facing = wrap(ped.facing + std::clamp(turn, -kTurnRate * seconds, kTurnRate * seconds));
    ped.speed = speed;
    if (std::fabs(turn) > kPi * 0.5f) return false;  // turns on the spot first
    const float step = std::min(speed * seconds, distance);
    auto next = along(ped.position, heading(ped.facing), step);
    const Vec from{ped.position[0], ped.position[1] + 0.9f, ped.position[2]}, to{next[0], next[1] + 0.9f, next[2]};
    if (env.clear && !env.clear(from, along(to, heading(ped.facing), 0.3f))) {
        ped.speed = 0;
        ped.stuck += seconds;
        blocked = ped.stuck > kStuckSeconds;
        return false;
    }
    if (env.floor) {
        const auto y = env.floor({next[0], next[1] + 1.0f, next[2]}, next[1] - 2.0f);
        if (!y) {  // the end of the loaded world
            ped.speed = 0;
            ped.stuck += seconds;
            blocked = ped.stuck > kStuckSeconds;
            return false;
        }
        next[1] = *y;
    }
    ped.stuck = 0;
    ped.position = next;
    return false;
}

// 0x6A3100 / 0x6A0F20 / 0x69E1B0.
bool Population::check_cars(std::size_t index, const Environment& env) {
    auto& ped = pool_[index];
    for (const auto& car : env.cars) {
        const float d2 = full2(car.position, ped.position);
        const float speed = std::sqrt(dot(car.velocity, car.velocity));
        if (d2 >= 25.0f || speed <= 0.5f) continue;  // 0x937D68
        const Vec way{car.velocity[0] / speed, 0, car.velocity[2] / speed};
        const auto forward = heading(ped.facing);
        Vec closest{};
        bool threat = d2 < 0.64f && speed < 2.0f;    // 0x937D6C, 0x937D70: touching
        if (threat) closest = car.position;
        else {
            // Three looks ahead along the pedestrian's own walk.
            float ahead = 0;
            Vec self{};
            for (int i = 0; i < 3; ++i) {
                self = along(ped.position, forward, ahead * ped.speed);
                const float reach = (self[0] - car.position[0]) * way[0] + (self[2] - car.position[2]) * way[2];
                if (i == 2 && reach < 0) { ahead = -1; break; }
                closest = along(car.position, way, reach);
                ahead = std::fabs(reach) / speed;
            }
            threat = ahead >= 0 && flat2(closest, self) < 1.0f;
        }
        if (!threat) continue;
        const auto to = flat_dir(ped.position, closest);
        const float facing = dot(way, forward);
        Clip clip;
        if (std::fabs(facing) > 0.5f)  // along his own line: step aside, off its path
            clip = to[0] * forward[2] - to[2] * forward[0] > 0 ? Clip::dodge_right : Clip::dodge_left;
        else  // across it: hurry on or step back
            clip = dot(to, forward) > 0 ? Clip::dodge_back : Clip::dodge_forward;
        // Clip sides are the actor's own; +x is his left in the PC skeleton.
        ped.state = State::dodge;
        ped.speed = 0;
        ped.threat = way;
        ped.clip = clip;
        ped.clip_time = 0;
        ++counters_.dodges;
        return true;
    }
    return false;
}

void Population::talk(std::size_t index, float seconds, const Hero& hero, const Zones&, const Environment& env) {
    auto& ped = pool_[index];
    if (ped.afraid) {  // 0x6ADEF0
        ped.fear_delay -= seconds;
        if (ped.fear_delay <= 0) {
            gabs_.push_back({index, {retail_hash(ped.terror ? "Terror" : "Fear"), GabMode::interrupt, GabPriority::low, GabKind::gab}});
            ped.fear_delay = ped.fear_interval;
        }
        return;
    }
    const auto walking = ped.state == State::lane_walk || ped.state == State::cross || ped.state == State::wait_to_cross ||
                         ped.state == State::corner_walk;
    if (walking && city_cooldown_ <= 0 && ped.speed > 0) {
        // 0x6AE1D0: small talk, half a second between two pedestrians.
        gabs_.push_back({index, {retail_hash("City"), GabMode::interrupt, GabPriority::low, GabKind::gab}});
        city_cooldown_ = 0.5f;
    }
    if (talk_cooldown_ > 0) return;                 // 0x6ADFA0
    if (scaled(env.rand(), 3) != 0) return;
    if (!hero.spider_man || !hero.present || ped.spent) return;
    const float d2 = full2(ped.position, hero.position);
    if (d2 >= 144.0f) return;                       // 0x937F78
    const Vec to{hero.position[0] - ped.position[0], hero.position[1] - ped.position[1], hero.position[2] - ped.position[2]};
    const bool greet = d2 < 25.0f && dot(to, heading(ped.facing)) > 0;  // 0x937F74
    gabs_.push_back({index, {retail_hash(greet ? "greet" : "thug_idle"), GabMode::interrupt, GabPriority::low, GabKind::gab}});
    talk_cooldown_ = 3.0f + unit(env.rand()) * 2.0f;  // 0x6AE18C
}

void Population::step(std::size_t index, float seconds, const Hero& hero, const Zones& zones, const Environment& env) {
    auto& ped = pool_[index];
    if (ped.state == State::held) return;
    ped.clip_time += seconds;
    if (ped.state == State::subdued) return;
    const auto length = [&] { return env.clip_length ? env.clip_length(index, ped.clip) : 1.0f; };

    if (ped.state == State::hit) {
        if (ped.clip_time < length()) return;
        if (ped.hit_points <= 0) return subdue(index);
        react(index, zones, env);
        return;
    }
    if (ped.state == State::dodge) {
        if (ped.clip_time < length()) return;
        react(index, zones, env);
        return;
    }
    // 0x6B5950 looks at the zones one frame in three.
    if ((frame_ + index) % 3 == 0) {
        const int zone = zones.strongest(ped.position, ped.zone);
        const bool changed = zone != ped.zone;
        ped.zone = zone;
        // Idle returns REACT when a zone holds him; ped_react_real leaves with
        // failure once there is none (select_poi_reaction).
        if (zone >= 0 && (!reacting(ped.state) || (changed && ped.state != State::cower))) return react(index, zones, env);
    }
    const auto* zone = zones.at(ped.zone);
    const bool fleeing = zone && zone->type == static_cast<int>(ZoneType::flee);
    if (check_cars(index, env)) {
        if (!fleeing && hero.spider_man)  // 0x6EC5D6
            gabs_.push_back({index, {retail_hash("bump"), GabMode::interrupt, GabPriority::medium, GabKind::gab}});
        return;
    }
    talk(index, seconds, hero, zones, env);

    const auto* lane = lane_of(ped, env);
    bool blocked = false;
    switch (ped.state) {
    case State::lane_walk: {
        if (!lane || lane->nodes.size() < 2) { ped.speed = 0; break; }
        if (move(ped, lane_node(*lane, ped.node), pace(ped), kLaneReached, seconds, env, blocked)) {
            const bool end = ped.direction > 0 ? ped.node + 1 >= lane->nodes.size() : ped.node == 0;
            if (end) choose_next_lane(ped, zones, env);
            else ped.direction > 0 ? ++ped.node : --ped.node;
        } else if (blocked) {
            ped.stuck = 0;
            ped.direction = -ped.direction;
            if (ped.direction > 0) ped.node = std::min(ped.node + 1, lane->nodes.size() - 1);
            else if (ped.node) --ped.node;
        }
        break;
    }
    case State::wait_to_cross: {
        if (!lane || !ped.next_lane) { calm(index, env); break; }
        if (!move(ped, ped.goal, pace(ped), 1.0f, seconds, env, blocked)) {
            if (blocked) calm(index, env);
            break;
        }
        ped.speed = 0;
        const auto& end = lane->ends[nearest_node(*lane, ped.position) == 0 ? 0 : 1];
        // 0x6EC120: his own road must have the green, then he signs in at the
        // junction (0x6CAA40), which holds 19 (0x5C1B0C) and asks nothing of
        // the cars in it: 0x5C18E0 and 0x5CE2B0 always answer yes. VERIFIED.
        const bool green = !end || !env.signals ||
                           (static_cast<int>(end->road & 1u) == env.signals->green_axis && env.signals->state == 2);
        const auto junction = end ? std::optional<std::size_t>(end->junction) : std::nullopt;
        const bool full = junction && std::count_if(pool_.begin(), pool_.end(), [&](const auto& other) {
            return other.active && other.crossing_junction == junction; }) >= 19;
        if (green && !full && !env.crossings_closed) {
            ped.crossing_junction = junction;
            ped.state = State::cross;
            ped.stuck = 0;
            ++counters_.crossings;
        } else {
            const auto wanted = facing_of(flat_dir(ped.position, lane_node(env.graph->walkways[*ped.next_lane], ped.next_node)));
            ped.facing = wrap(ped.facing + std::clamp(wrap(wanted - ped.facing), -kTurnRate * seconds, kTurnRate * seconds));
        }
        break;
    }
    case State::cross: {
        if (!ped.next_lane) { calm(index, env); break; }
        const auto& next = env.graph->walkways[*ped.next_lane];
        const bool arrived = move(ped, lane_node(next, ped.next_node), pace(ped), kLaneReached, seconds, env, blocked);
        if (!arrived && !blocked) break;
        ped.crossing_junction.reset();
        if (arrived) {
            ped.lane = ped.next_lane;
            ped.direction = ped.next_node == 0 ? 1 : -1;
            ped.node = ped.next_node == 0 ? 1 : next.nodes.size() - 2;
            ++counters_.lanes_followed;
        }
        ped.next_lane.reset();
        ped.state = State::lane_walk;
        ped.stuck = 0;
        break;
    }
    case State::corner_walk: {
        if (!move(ped, ped.goal, pace(ped), 0.5f, seconds, env, blocked) && !blocked) break;
        ped.stuck = 0;
        const auto* cells = cells_of(ped, env);
        if (!cells) { ped.speed = 0; break; }
        const auto& cell = (*cells)[ped.cell];
        const auto forward = heading(ped.facing);
        // 0x70DD40: the gate most nearly ahead, more than 2.5 m away.
        float best = -1.0f;
        std::optional<std::size_t> into;
        Vec goal = ped.position;
        for (std::size_t e = 0; e < 4; ++e)
            for (const auto neighbor : cell.neighbors[e]) {
                if (neighbor >= cells->size() || !((*cells)[neighbor].flags & 1)) continue;
                Vec gate{};
                for (std::size_t k = 0; k < 3; ++k) gate[k] = (cell.corners[e][k] + cell.corners[(e + 1) % 4][k]) * 0.5f;
                if (full2(gate, ped.position) <= 6.25f) continue;
                if (const float c = dot(flat_dir(ped.position, gate), forward); !into || c >= best) best = c, into = neighbor, goal = gate;
            }
        if (!into) {  // 0x70DF85: a corner beside the nearest one, 0.3 towards the centre
            std::size_t nearest = 0;
            for (std::size_t i = 1; i < 4; ++i)
                if (full2(cell.corners[i], ped.position) < full2(cell.corners[nearest], ped.position)) nearest = i;
            const auto corner = (nearest + (scaled(env.rand(), 2) ? 1u : 3u)) & 3u;
            const auto center = cell_center(cell);
            for (std::size_t k = 0; k < 3; ++k) goal[k] = (center[k] - cell.corners[corner][k]) * 0.3f + cell.corners[corner][k];
            if (full2(goal, ped.position) <= 6.25f) { ped.speed = 0; break; }  // 0x70E0D9: fails, tries again
        } else {
            ped.cell = *into;
        }
        ped.goal = goal;
        break;
    }
    case State::flee_lane: {
        if (!lane) { react(index, zones, env); break; }
        const float speed = ped.speed > 0 ? ped.speed : kFleeNearSpeed;
        const bool arrived = move(ped, lane_node(*lane, ped.node), speed, 2.0f, seconds, env, blocked);
        ped.speed = speed;
        if (!arrived && !blocked) break;
        ped.stuck = 0;
        react(index, zones, env);  // wait_traffic_flee -> select_poi_reaction
        // INFERENCE: he keeps running while he decides. reached_radius is 2 m
        // and the node only drops out at 1 m, so stopping here would choose the
        // same node again every frame.
        if (arrived && ped.state == State::flee_lane)
            if (const auto* now = lane_of(ped, env))
                static_cast<void>(move(ped, lane_node(*now, ped.node), ped.speed, 0.0f, seconds, env, blocked));
        break;
    }
    case State::flee_open: {
        const bool arrived = move(ped, ped.goal, kFleeNearSpeed, 2.0f, seconds, env, blocked);
        if (arrived || blocked) react(index, zones, env);
        break;
    }
    case State::cower:
        ped.timer -= seconds;
        if (ped.clip == Clip::cower_in && ped.clip_time >= length()) play(index, Clip::cower);
        if (ped.timer <= 0) {
            if (fleeing || zone) { react(index, zones, env); break; }
            // CAT cower -> Idle_Walk_Run plays Cower_Out_State first.
            if (ped.clip != Clip::cower_out) play(index, Clip::cower_out);
            else if (ped.clip_time >= length()) calm(index, env);
        }
        return;
    case State::spot: case State::point: case State::wait_point: case State::wait_cheer: {
        if (!zone) { calm(index, env); break; }
        const auto to = flat_dir(ped.position, zone->position);
        if (ped.state == State::spot) play(index, Clip::spot);
        else if (ped.state == State::point) {
            // 0x6EDC20, decided once when the state starts.
            if (ped.clip < Clip::point_left || ped.clip > Clip::point_up_right) {
                const auto forward = heading(ped.facing);
                const bool up = zone->position[1] - ped.position[1] > 3.0f;
                const bool left = to[0] * forward[2] - to[2] * forward[0] > 0;
                play(index, dot(to, forward) > 0.5f ? Clip::point_forward
                                                    : left ? (up ? Clip::point_up_left : Clip::point_left)
                                                           : (up ? Clip::point_up_right : Clip::point_right));
            }
        } else play(index, Clip::idle);
        ped.timer -= seconds;
        if (ped.timer > 0) return;
        if (ped.state == State::wait_cheer) { react(index, zones, env); return; }
        // 0x6EDA20: success beyond success_min_dist with its chance, failure
        // beyond failure_min_dist, else the state goes on.
        const float d2 = full2(zone->position, ped.position);
        const float chance = ped.state == State::point ? 0.7f : 0.5f;
        const float near = ped.state == State::spot ? 0.0f : 10.0f;
        const bool success = unit(env.rand()) < chance && d2 > near * near;
        const bool failure = !success && d2 > (ped.state == State::wait_point ? 25.0f : 0.0f);
        if (!success && !failure) return;
        const State next = ped.state == State::spot ? (success ? State::wait_point : State::point)
                         : ped.state == State::point ? (success ? State::spot : State::wait_point)
                                                     : (success ? State::spot : State::point);
        ped.state = next;
        ped.timer = 4.0f + unit(env.rand()) * 3.0f;
        if (next == State::spot) ++counters_.spots;
        if (next == State::point) ++counters_.points;
        play(index, Clip::idle);
        return;
    }
    case State::cheer:
        if (ped.clip_time >= length()) play(index, Clip::idle);  // parameter 104 -> idle
        ped.timer -= seconds;
        if (ped.timer > 0) return;
        ped.state = State::wait_cheer;
        ped.timer = 1.0f + unit(env.rand()) * 2.0f;  // timeout_min 1, timeout_max 3
        return;
    default: break;
    }
    if (ped.state == State::cower || ped.state == State::spot || ped.state == State::point ||
        ped.state == State::cheer) return;
    const auto clip = locomotion_clip(ped.speed, ped.clip);
    play(index, clip);
}

void Population::advance(float seconds, const Hero& hero, const Zones& zones, const Environment& env) {
    if (!created_ || !env.rand) return;
    ++frame_;
    talk_cooldown_ -= seconds;
    city_cooldown_ -= seconds;
    if (enabled_ && hero.present) {
        if (active() < cap()) {
            if (frame_ % 2 == 0) populate_corners(hero, zones, env);  // 0x6D1BC3: even frames
            populate_lanes(hero, zones, env);
        }
        // One pedestrian per 1/90 s is considered for removal.
        slice_ += seconds;
        for (int i = 0; slice_ >= 1.0f / 90.0f && i < static_cast<int>(kPoolSize); ++i) {
            slice_ -= 1.0f / 90.0f;
            despawn_check(next_check_, hero, env);
            next_check_ = (next_check_ + 1) % kPoolSize;
        }
        slice_ = std::min(slice_, 1.0f / 90.0f);
    }
    for (std::size_t i = 0; i < pool_.size(); ++i)
        if (pool_[i].active) step(i, seconds, hero, zones, env);
}

}  // namespace openusm::world::peds

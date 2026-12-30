#include "world/walk_controller.h"
#include "world/jump_types.h"
#include "world/als_mocomp.h"
#include "world/foot_capsule.h"

#include <algorithm>
#include <initializer_list>
#include <cmath>
#include <limits>
#include <tuple>

namespace openusm::world {
namespace {

Point subtract(const Point& a, const Point& b) {
    return {a[0]-b[0], a[1]-b[1], a[2]-b[2]};
}

float dot(const Point& a, const Point& b) {
    return a[0]*b[0] + a[1]*b[1] + a[2]*b[2];
}

Point cross(const Point& a, const Point& b) {
    return {a[1]*b[2]-a[2]*b[1], a[2]*b[0]-a[0]*b[2], a[0]*b[1]-a[1]*b[0]};
}

Point scaled(const Point& p, float scale) {
    return {p[0]*scale, p[1]*scale, p[2]*scale};
}

Point offset(const Point& p, const Point& direction, float distance) {
    return {p[0]+direction[0]*distance, p[1]+direction[1]*distance, p[2]+direction[2]*distance};
}

Point normalized(const Point& p) {
    const float length = std::sqrt(dot(p, p));
    return length > 0 ? scaled(p, 1/length) : Point{};
}

std::optional<float> intersect(const Triangle& triangle, const Point& start, const Point& direction) {
    const auto ab = subtract(triangle[1], triangle[0]), ac = subtract(triangle[2], triangle[0]);
    const auto p = cross(direction, ac);
    const auto determinant = dot(ab, p);
    if (std::abs(determinant) < 1e-7f) return std::nullopt;
    const auto offset = subtract(start, triangle[0]);
    const float u = dot(offset, p)/determinant;
    if (u < -1e-5f || u > 1.00001f) return std::nullopt;
    const auto q = cross(offset, ab);
    const float v = dot(direction, q)/determinant;
    if (v < -1e-5f || u+v > 1.00001f) return std::nullopt;
    const float distance = dot(ac, q)/determinant;
    if (distance < 0) return std::nullopt;
    return distance;
}

bool overlaps_column(const Triangle& t, const Point& p) {
    for (const std::size_t axis : {0u, 2u}) {
        if (p[axis] < std::min({t[0][axis], t[1][axis], t[2][axis]}) ||
            p[axis] > std::max({t[0][axis], t[1][axis], t[2][axis]})) return false;
    }
    return true;
}

struct Hit {
    float distance;
    Point normal;
    bool crawlable = true;  // 0x68A9D0
    bool tight = false;     // 0x694A30
};

std::optional<Hit> cast(CollisionSurface surface, const Point& start,
                        const Point& direction, float maximum, bool wall_only = false,
                        const FaceFilter& accept = {}) {
    const auto end = offset(start, direction, maximum);
    const auto min_x = std::min(start[0],end[0]), max_x = std::max(start[0],end[0]);
    const auto min_z = std::min(start[2],end[2]), max_z = std::max(start[2],end[2]);
    std::optional<Hit> nearest;
    const Triangle* face = nullptr;
    surface.visit(min_x,max_x,min_z,max_z,[&](const Triangle& t) {
        if (max_x < std::min({t[0][0], t[1][0], t[2][0]}) ||
            min_x > std::max({t[0][0], t[1][0], t[2][0]}) ||
            max_z < std::min({t[0][2], t[1][2], t[2][2]}) ||
            min_z > std::max({t[0][2], t[1][2], t[2][2]})) return;
        const auto distance = intersect(t, start, direction);
        if (!distance || *distance <= 1e-4f || *distance > maximum) return;
        auto normal = normalized(cross(subtract(t[1], t[0]), subtract(t[2], t[0])));
        if (wall_only && std::abs(normal[1]) > 0.25f) return;
        if (accept && !accept(t)) return;
        if (dot(normal, direction) > 0) normal = scaled(normal, -1);
        nearest = Hit{*distance, normal};
        maximum = *distance;
        face = &t;
    });
    if (face) {
        nearest->crawlable = surface.crawlable(*face);
        nearest->tight = surface.tight(*face);
    }
    return nearest;
}

constexpr float kBodyBottom = 0.28f, kBodyTop = 1.50f, kBodyRadius = 0.28f;
// The wall a running hero climbs: get_closest_corner request 1 (0x69BF60).
// Rays 2 long at 0.2 over the feet and, for the surface itself, at 1.2, along
// the actor's z, z - x, z + x, -x and x. Something at 0.2 with nothing at 1.4
// is too low and there is no wall at all (0x69C509), nor when nothing stands
// straight ahead (0x69CE7C). What cannot be crawled on does neither (0x69C3A9,
// 0x69CB37). The closest one to a point 0.5 in front of the
// feet counts, within 0.8 (0x6A6BE3).
std::optional<Hit> run_wall(CollisionSurface surface, const Point& feet, const Point& facing, Point& direction) {
    const Point side{facing[2],0,-facing[0]};
    const auto at = [&](float height) { return Point{feet[0],feet[1]+height,feet[2]}; };
    std::optional<Hit> best;
    float nearest = 0.8f;
    for (int i = 0; i < 5; ++i) {
        const float ahead = i < 3 ? 1.0f : 0.0f, across = i == 0 ? 0.0f : i%2 ? -1.0f : 1.0f;
        const auto ray = offset(scaled(facing,ahead),side,across);
        const float size = std::sqrt(dot(ray,ray));
        const auto toward = scaled(ray,1/size);
        const auto low = cast(surface,at(0.2f),toward,2*size);
        if (low && low->crawlable && !cast(surface,at(1.4f),toward,2*size)) return std::nullopt;
        const auto hit = cast(surface,at(1.2f),toward,2*size);
        if (!hit) {
            if (i == 0) return std::nullopt;
            continue;
        }
        if (!hit->crawlable || hit->normal[1] >= 0.8f) continue;  // 0x69CBE6
        // To the line where the surface meets the floor under the feet.
        const float flat = std::hypot(hit->normal[0],hit->normal[2]);
        if (flat < 1e-3f) continue;
        const auto from = offset(feet,facing,0.5f);
        const auto rel = subtract(offset(at(1.2f),toward,hit->distance),from);
        const float distance = std::fabs(dot(rel,hit->normal))/flat;
        if (distance >= nearest) continue;
        nearest = distance;
        best = hit;
        direction = toward;
    }
    return best;
}

// The capsule he really has. VERIFIED: the collision_capsule in the entities of
// ULTIMATE_SPIDERMAN (+0x4EE4) and VENOM (+0x80C4) is (0,-0.25,0)..(0,0.4,0),
// radius 0.5, and 0x687B70 keeps that radius for Spider-Man; Venom's locomotion
// states set 0.65 (0x68A484). On a web the clips count on it: the arm of
// usmrswgbouncel reaches 0.49 m, to the face of the wall.
constexpr float swing_radius(bool venom) { return venom ? 0.65f : 0.5f; }
// NATIVE crawl geometry: the gap kept off the face and the height above the
// position at which a vertical face is probed.
constexpr float kCrawlGap = 0.17f, kCrawlProbe = 0.75f;

// Vertical walls store an origin below their probe. Slopes and ceilings
// store the contact itself plus the gap along the normal.
Point crawl_contact(const Point& point, const Point& normal) {
    auto origin = offset(point,normal,kCrawlGap);
    if (std::fabs(normal[1]) < 0.25f) origin[1] -= kCrawlProbe;
    return origin;
}
// A steep roof can be continued from a wall. The narrower wall-only
// query is still used for the standing and swing-entry checks.
std::optional<Hit> cast_crawl_face(CollisionSurface surface, const Point& from, const Point& toward, float reach) {
    auto hit = cast(surface,from,toward,reach,false,[](const Triangle& tri) {
        const auto n = normalized(cross(subtract(tri[1],tri[0]),subtract(tri[2],tri[0])));
        return std::fabs(n[1]) < 0.8f;
    });
    return hit && hit->normal[1] >= -0.25f ? hit : std::nullopt;
}
// How far off the surface the actor crawls: set_abs_position of the water exit
// (0x937F20 for Spider-Man, 0x937F18 for Venom). The crawl clips keep their
// hands and feet that far under the actor (usmcrltight 0.42..0.44,
// AlsRootMotionCorpus.spiderman_crawl_clips_surface_plane).
constexpr float crawl_floor_offset(bool venom) { return venom ? 0.5f : 0.42f; }

// A triangle clipped to two parallel planes has at most five vertices.
using WallPolygon = std::array<Point,5>;

std::size_t clip_wall(const WallPolygon& input, std::size_t count, float height,
                      float side, WallPolygon& output) {
    std::size_t size = 0;
    for (std::size_t i = 0; i < count; ++i) {
        const auto& a = input[i];
        const auto& b = input[(i+1)%count];
        const float da = (a[1]-height)*side, db = (b[1]-height)*side;
        if (da >= 0) output[size++] = a;
        if ((da < 0 && db > 0) || (da > 0 && db < 0))
            output[size++] = offset(a,subtract(b,a),da/(da-db));
    }
    return size;
}

void sweep_wall(const Triangle& triangle, const Point& position, const Point& direction,
                float& distance, std::optional<Point>& wall, float radius) {
    WallPolygon polygon{}, clipped{};
    for (std::size_t i = 0; i < triangle.size(); ++i)
        polygon[i] = subtract(triangle[i],position);
    const auto low = clip_wall(polygon,triangle.size(),kBodyBottom,1,clipped);
    const auto count = clip_wall(clipped,low,kBodyTop,-1,polygon);
    for (std::size_t i = 0; i < count; ++i) polygon[i][1] = 0;

    const auto contact = [&](float time, const Point& normal) {
        if (time < distance && dot(normal,direction) < -1e-5f) {
            distance = time;
            wall = normal;
        }
    };
    for (std::size_t i = 0; i < count; ++i) {
        const auto& a = polygon[i];
        const auto& b = polygon[(i+1)%count];
        // Check the projected vertex and the straight portion of its edge.
        const float ahead = dot(a,direction);
        const float side = direction[0]*a[2]-direction[2]*a[0];
        const float radius_squared = radius*radius-side*side;
        if (ahead > 0 && radius_squared >= 0) {
            const float time = std::max(0.0f,ahead-std::sqrt(radius_squared));
            if (time < distance) contact(time,normalized(offset(scaled(a,-1),direction,time)));
        }

        const auto edge = subtract(b,a);
        const float length = std::hypot(edge[0],edge[2]);
        if (length < 1e-5f) continue;
        const auto tangent = scaled(edge,1/length);
        Point normal{tangent[2],0,-tangent[0]};
        float gap = -dot(a,normal);
        if (gap < 0 || (gap == 0 && dot(normal,direction) > 0)) {
            gap = -gap;
            normal = scaled(normal,-1);
        }
        const float approach = -dot(direction,normal);
        if (approach <= 1e-5f) continue;
        const float time = std::max(0.0f,(gap-radius)/approach);
        if (time >= distance) continue;
        const float along = dot(offset(scaled(a,-1),direction,time),tangent);
        if (along >= 0 && along <= length) contact(time,normal);
    }
}

void slide_horizontal(CollisionSurface surface, Point& position,
                      const Point& movement, Point* momentum = nullptr, std::optional<Point>* touched = nullptr,
                      float radius = kBodyRadius) {
    auto remaining = movement;
    remaining[1] = 0;
    for (int contact = 0; contact < 2; ++contact) {
        const float travel = std::hypot(remaining[0],remaining[2]);
        if (travel < 1e-5f) return;
        const auto direction = scaled(remaining,1/travel);
        const auto end = offset(position,remaining,1);
        const auto min_x = std::min(position[0],end[0])-radius;
        const auto max_x = std::max(position[0],end[0])+radius;
        const auto min_z = std::min(position[2],end[2])-radius;
        const auto max_z = std::max(position[2],end[2])+radius;
        const auto low = position[1]+kBodyBottom, high = position[1]+kBodyTop;
        float distance = travel;
        std::optional<Point> wall;
        surface.visit(min_x,max_x,min_z,max_z,[&](const Triangle& triangle) {
            if (max_x < std::min({triangle[0][0],triangle[1][0],triangle[2][0]}) ||
                min_x > std::max({triangle[0][0],triangle[1][0],triangle[2][0]}) ||
                max_z < std::min({triangle[0][2],triangle[1][2],triangle[2][2]}) ||
                min_z > std::max({triangle[0][2],triangle[1][2],triangle[2][2]}) ||
                low > std::max({triangle[0][1],triangle[1][1],triangle[2][1]}) ||
                high < std::min({triangle[0][1],triangle[1][1],triangle[2][1]})) return;
            const auto normal = cross(subtract(triangle[1],triangle[0]),subtract(triangle[2],triangle[0]));
            const float magnitude = dot(normal,normal);
            if (magnitude <= 0 || normal[1]*normal[1] >= 0.64f*0.64f*magnitude) return;
            sweep_wall(triangle,position,direction,distance,wall,radius);
        });
        position = offset(position,direction,distance);
        if (!wall) return;
        if (touched && !*touched) *touched = *wall;
        remaining = scaled(direction,travel-distance);
        remaining = offset(remaining,*wall,-std::min(0.0f,dot(remaining,*wall)));
        if (momentum) *momentum = offset(*momentum,*wall,-std::min(0.0f,dot(*momentum,*wall)));
    }
}

// PC_EXE: g_gravity (0x921E3C) = 9.8 times physics_gravity_normal, whose PC
// default (0x937D30) is 3.75. physics_inode 0x694D80 sets that multiplier for
// the normal (non-swing) state.
constexpr float kGravity = 9.8f*3.75f;
constexpr float kSwingGravity = 9.8f*2.25f;  // PC 0x937D34 via 0x694AF0.

// PC apply_jets horizontal block. Air control pushes 35*scale*dt along the
// stick (0x459136), books the reaction (+0x40) and limits the result to
// max(previous speed, 8) (0x45921C). With the stick neutral the reaction is
// fed back, limited to jets_decay_limit, and decays (0x4592FD). Above
// g_jump_cap_vel (33, 0x91F6E0) a snowballing accumulator (g_base_factor 23,
// g_snow_balling 2.5) wears the horizontal speed down (0x4593E4..0x459484).
// The PC applies the per-frame factors once per game frame, and app::tick
// (0x5D6FC0) advances the game by exactly one frame-limiter step (0x5821D0,
// min step = max step = 1/fps, 0x582100). They are normalised here to the
// 1/30 s step the limiter starts with (0x5AC38D).
// PC physical_interface air resistance (0x4BCCE0): quadratic in the speed
// above drag_min_speed, scaled by a blend of the horizontal and the up/down
// factors, and never allowed to reverse the velocity.
struct AirDrag {
    float drag, min_speed, horz, up, down;
};

AirDrag normal_drag(const JumpProfile& p) { return {p.drag,p.drag_min_speed,p.drag_horz,p.drag_up,p.drag_down}; }
AirDrag swing_drag(const JumpProfile& p) {
    return {p.swing_drag,p.swing_drag_min_speed,p.swing_drag_horz,p.swing_drag_up,p.swing_drag_down};
}

void apply_air_drag(WalkController& body, const AirDrag& profile, float seconds) {
    const Point velocity{body.momentum[0],body.vertical_speed,body.momentum[2]};
    const float speed = std::sqrt(dot(velocity,velocity));
    const float excess = speed-profile.min_speed;
    if (!(excess >= 0.01f) || !(speed > 1e-4f)) return;
    const auto above = scaled(velocity,excess/speed);
    float factor = 0;
    if (speed > 0.001f) {
        const float horizontal = std::hypot(above[0],above[2])/speed;
        factor = (1-horizontal)*(above[1] > 0 ? profile.up : profile.down)+horizontal*profile.horz;
    }
    const float loss = dot(above,above)*profile.drag*factor*seconds;
    const auto next = offset(velocity,velocity,-loss/speed);
    if (dot(next,velocity) <= 0) {
        body.momentum = {};
        body.vertical_speed = 0;
        return;
    }
    body.momentum = {next[0],0,next[2]};
    body.vertical_speed = next[1];
}

void apply_swing_drag(WalkController& body, const JumpProfile& profile, float seconds);

// jump_params[type] for one jump type; the named rows win for their types.
std::pair<float,float> jump_heights(const JumpProfile& p, jump::JumpType type) {
    using J = jump::JumpType;
    switch (type) {
    case J::Run: return {p.run_height,p.run_distance};
    case J::Double: return {p.double_height,p.double_distance};
    case J::DoubleIdle: return {p.double_idle_height,p.double_idle_distance};
    case J::WallRelease: return {p.wall_release_height,p.wall_release_distance};
    case J::WallIdle: return {p.wall_idle_height,p.wall_idle_distance};
    case J::WallCrawl: return {p.wall_crawl_height,p.wall_crawl_distance};
    default: {
        const auto index = static_cast<std::size_t>(type);
        return {p.type_height[index],p.type_distance[index]};
    }
    }
}

struct LaunchAxes {
    Point stick{}, actor_up{0,1,0}, actor_forward{0,0,1}, surface_normal{};
    float swing_time = 0;
    // Type 13 only (0x459770): the actor origin and the zip's target.
    Point actor_origin{}, zip_target{};
    const web_zip::Params* zip = nullptr;
    Point glass_house_target{};  // type 14 only (0x44B300)
};

// One retail jump_state::initiate (0x4599C0) through jump::initiate_launch,
// then apply_force_increment (0x4ECFF0): the force is ADDED to the velocity
// the launcher leaves. The gravity phase is seeded as in 0x459B70. A
// two-phase type launches its phase two here; request_jump runs phase one.
void retail_launch(WalkController& body, const JumpProfile& profile, jump::JumpType type,
                   const LaunchAxes& axes) {
    using J = jump::JumpType;
    const auto traits = jump::jump_type_traits(type);
    if (!body.profiled_jump) body.jump_gravity_multiplier = profile.normal;
    jump::LaunchContext ctx;
    ctx.type = type;
    ctx.phase_two = traits.two_phase;
    ctx.previous_type = static_cast<J>(body.jump_type);
    ctx.actor_up = axes.actor_up;
    ctx.actor_forward = axes.actor_forward;
    ctx.actor_position = type == J::ZipAir ? axes.actor_origin : body.position;
    ctx.zip_target = axes.zip_target;
    ctx.glass_house_target = axes.glass_house_target;
    if (axes.zip) {
        ctx.zip_distance_limit = axes.zip->distance_limit;
        ctx.zip_arc_height = axes.zip->arc_height;
    }
    ctx.stick = axes.stick;
    ctx.velocity = {body.momentum[0],body.vertical_speed,body.momentum[2]};
    if (type == J::OffWall || type == J::WallRelease || type == J::WallIdle || type == J::WallCrawl)
        ctx.velocity = {};
    ctx.surface_normal = axes.surface_normal;
    ctx.gravity_multiplier = body.jump_gravity_multiplier;
    const auto [height,distance] = jump_heights(profile,type);
    ctx.height = height;
    ctx.distance = distance;
    ctx.swing_y_bias = profile.swing_jump_y_bias;
    ctx.swing_vel_mul = profile.swing_jump_vel_mul;
    ctx.swing_nerf_threshold = profile.swing_jump_nerf_threshold;
    ctx.swing_time = axes.swing_time;
    const auto result = jump::initiate_launch(ctx);
    const auto velocity = jump::launch_velocity(result,profile.mass);
    body.momentum = {velocity[0],0,velocity[2]};
    body.vertical_speed = velocity[1];
    body.jump_gravity_multiplier = profile.initial;
    body.jets_reaction = {};
    body.jets_scale = result.air_control_scale;
    body.jets_rate = result.air_control_rate;
    // frame_advance runs apply_jets (0x46A02F) before the per-type rule
    // (0x469AC0), so air control starts on the next frame. Type 18 sets it
    // inside initiate (0x459CEC).
    body.air_control_on = result.air_control_on;
    body.air_control_pending = !result.air_control_on;
    body.passed_jump_apex = false;
    body.jump_released = false;
    body.variable_jump = traits.release_button != jump::ReleaseButton::None;
    body.jump_type = static_cast<std::uint8_t>(type);
    body.time_in_jump = 0;
    body.profiled_jump = true;
    body.grounded = false;
    body.gravity_direction = {0,-1,0};
    body.gravity_turn = 0;
    if (type == J::SuperJumpWall || type == J::InstantSuperJumpWall) {
        // 0x459D95 / 0x459C96: gravity pulls along the actor's -y.
        body.gravity_direction = scaled(axes.actor_up,-1);
        body.launch_origin = body.position;
        body.launch_up = axes.actor_up;
    }
}

// The actor's origin stays where it is when he leaves a surface; in the air
// `position` hangs under it, whichever way he faces.
void let_go(WalkController& body, const TraversalInput& input) {
    if (input.floor_offset > 0 && body.wall_normal)
        body.position = offset(body.crawl_origin(input.venom),{0,1,0},-input.floor_offset);
    body.wall_normal.reset();
}

// hero_inode picks a jump type and jump_state::initiate runs. A two-phase
// type (4..8, 15, 17) of an actor that reports its clip only winds up here;
// step_traversal launches it. INFERENCE: with no clip there is nothing to
// wait for and phase two follows at once.
void request_jump(WalkController& body, const TraversalInput& input, jump::JumpType type, LaunchAxes axes) {
    using J = jump::JumpType;
    const auto& profile = *input.jump_profile;
    const bool wall_family = type == J::OffWall || type == J::WallRelease || type == J::WallIdle || type == J::WallCrawl;
    if (wall_family || type == J::WallRun) ++body.wall_jumps;
    WalkController::WindUp w;
    w.surface_normal = axes.surface_normal;
    if (wall_family) {
        // 0x45A0B7: away from the surface; type 4 stores the negated normal
        // as param 27 (the hero lands on the wall facing it). The actor turns
        // to world up when its y row was the surface normal (0x45A172).
        const auto& n = axes.surface_normal;
        w.on_surface = std::fabs(dot(axes.actor_up,n)) > 1-0.01f;
        w.on_ceiling = w.on_surface && std::fabs(n[1]) > 1-0.01f;
        w.forward = type == J::OffWall ? scaled(n,-1) : n;
        w.up = w.on_surface ? Point{0,1,0} : axes.actor_up;
        w.weightless = 0.5f;  // 0x45A06A
        if (w.on_ceiling) {   // 0x45A1C4..0x45A1F1
            w.forward = axes.actor_forward;
            type = J::WallRelease;
            w.weightless = 0.1f;
        } else if (type == J::WallRelease) {
            w.weightless = 0;  // 0x45A250
        }
    } else {
        w.forward = axes.actor_forward;
        w.up = axes.actor_up;
        if (type == J::WallRun) w.weightless = 0.5f;  // 0x459EBF
    }
    w.type = static_cast<std::uint8_t>(type);
    let_go(body,input);
    axes.actor_up = w.up;
    axes.actor_forward = w.forward;
    if (type == J::WallRun) {
        // Phase one is a jump of its own: initiate_from_wall 0x44A770.
        jump::LaunchContext ctx;
        ctx.type = type;
        ctx.actor_up = axes.surface_normal;
        ctx.actor_forward = w.forward;
        ctx.stick = axes.stick;
        ctx.surface_normal = axes.surface_normal;
        std::tie(ctx.height,ctx.distance) = jump_heights(profile,type);
        const auto result = jump::initiate_launch(ctx);
        const auto velocity = jump::launch_velocity(result,profile.mass);
        body.momentum = {velocity[0],0,velocity[2]};
        body.vertical_speed = velocity[1];
        if (result.facing) w.forward = *result.facing;
        w.up = {0,1,0};
    } else if (wall_family) {
        body.momentum = {};  // cancel_all_velocity 0x45A304
        body.vertical_speed = 0;
    }
    if (!jump::jump_type_traits(type).two_phase || !input.action_done) {
        if (type == J::WallRun) axes.actor_up = {0,1,0};
        retail_launch(body,profile,type,axes);
        return;
    }
    body.wind_up = w;
    if (type != J::SuperJumpRun) body.grounded = false;
    body.profiled_jump = body.charged_leap = body.variable_jump = false;
    body.air_control_on = body.air_control_pending = false;
    body.time_in_jump = 0;
}

// hero_inode::jump_is_eligible 0x6A7110 for a hero on a surface. `forward`
// and `up` are the actor's rows; `origin` its origin.
jump::JumpType wall_jump_type(CollisionSurface surface, const TraversalInput& input, bool web_button,
                              const Point& origin, const Point& forward, const Point& up, const Point& move) {
    using J = jump::JumpType;
    const bool stick = dot(move,move) > 1e-4f;  // 0x8711FC
    if (web_button) {
        if (!input.jump_profile->allow_super_jump) return J::WallIdle;  // 0x6A7412
        if (!stick) return J::SuperJumpWallIdle;                        // 0x6A73FE
        // 0x68A0F0: 7 (0x8A439C) free ahead, and the surface still there
        // (1.5 below, 0x8A4398): jump along it, else off it.
        const auto ahead = offset(origin,forward,7);
        const bool along = line_clear(surface,origin,ahead) &&
            scene_contact(surface,ahead,offset(ahead,up,-1.5f-crawl_floor_offset(input.venom))).has_value();
        return along ? J::SuperJumpWall : J::InstantSuperJumpWall;
    }
    if (input.wall_running) return J::WallRun;                          // 0x6A754F
    if (-forward[1] >= 0.70710677f) return J::WallRelease;              // 0x96C478 = cos 45 (0x855680)
    return stick ? J::WallCrawl : J::WallIdle;                          // 0x6A751A
}

// 0x449DF0: may a jump off a wall start from the running jump type?
bool off_wall_eligible(const WalkController& body) {
    using J = jump::JumpType;
    if (!body.profiled_jump) return true;
    switch (static_cast<J>(body.jump_type)) {
        case J::OffWall: case J::WallIdle: case J::WallRun: case J::WallCrawl:
            return body.air_control_on && body.time_in_jump > 0.2f;  // 0x91F414
        case J::ZipGround: case J::ZipAir: case static_cast<J>(14): return false;
        default: return true;
    }
}

// 0x69FAF0: the surface nearest to a point within `radius`. None when that one
// is a floor (normal.y > 0.7324219, 0x87EB68) or not to be crawled on (0x68A9D0
// at 0x69FC71): by its face's mark, or by the caller's word for the point.
std::optional<Hit> nearest_wall(CollisionSurface surface, const Point& center, float radius,
                                const std::function<bool(const Point&)>* noncrawlable, Point* contact = nullptr) {
    std::optional<Hit> best;
    Point at{};
    const Triangle* face = nullptr;
    float reach = radius;
    surface.visit(center[0]-radius,center[0]+radius,center[2]-radius,center[2]+radius,[&](const Triangle& t) {
        const auto across = cross(subtract(t[1],t[0]),subtract(t[2],t[0]));
        const float area = std::sqrt(dot(across,across));
        // A triangle without area has no plane: every point is "inside" it.
        if (!(area > 1e-4f)) return;
        auto normal = scaled(across,1/area);
        const float side = dot(subtract(center,t[0]),normal);
        if (std::fabs(side) >= reach) return;
        // The closest point of the triangle: the plane's when it is inside,
        // else the closest point of an edge.
        Point closest = offset(center,normal,-side);
        bool inside = true;
        for (std::size_t i = 0; i < 3 && inside; ++i)
            inside = dot(cross(subtract(t[(i+1)%3],t[i]),subtract(closest,t[i])),normal) >= 0;
        if (side < 0) normal = scaled(normal,-1);
        if (!inside) {
            float nearest = std::numeric_limits<float>::max();
            const auto from = closest;
            for (std::size_t i = 0; i < 3; ++i) {
                const auto edge = subtract(t[(i+1)%3],t[i]);
                const float span = dot(edge,edge);
                const float along = span > 0 ? std::clamp(dot(subtract(from,t[i]),edge)/span,0.0f,1.0f) : 0.0f;
                const auto point = offset(t[i],edge,along);
                const auto gap = subtract(center,point);
                const float distance = std::sqrt(dot(gap,gap));
                if (distance < nearest) {
                    nearest = distance;
                    closest = point;
                }
            }
            if (nearest >= reach) return;
        }
        const auto gap = subtract(center,closest);
        const float distance = std::sqrt(dot(gap,gap));
        if (distance >= reach) return;
        reach = distance;
        best = Hit{distance,normal};
        at = closest;
        face = &t;
    });
    if (best && (best->normal[1] > 0.732421875f || !surface.crawlable(*face))) return std::nullopt;
    if (best && noncrawlable && (*noncrawlable)(at)) return std::nullopt;
    if (contact) *contact = at;
    return best;
}

// NATIVE: a step of the crawl never takes the actor's origin through a face.
// Two corners at once with no room for either transition did it (each check
// takes back the step toward one of them, 0x47B8EA).
void keep_out(CollisionSurface surface, WalkController& body, const Point& from, bool venom) {
    for (int i = 0; i < 2; ++i) {
        const auto step = subtract(body.position,from);
        const float length = std::sqrt(dot(step,step));
        if (length < 1e-5f) return;
        const auto way = scaled(step,1/length);
        const auto hit = cast(surface,subtract(body.crawl_origin(venom),step),way,length+0.1f);
        if (!hit) return;
        auto n = hit->normal;
        if (dot(n,way) > 0) n = scaled(n,-1);
        body.position = offset(body.position,n,-dot(step,n));
    }
}

// The surface a hero in the air takes: 0x69FAF0 within 2 of a point 0.5 over
// his origin, going on for 1 to every side of that point, normal within 0.9
// (0x693B00). The crawl then stands him on what is under his origin along that
// normal, looked for from 1.5 out and 10 down (0x4F1601..0x4F1656), at once.
// That ray starts behind the floor or the wall across a narrow alley; retail
// meets no back faces there. These casts take both sides, so it starts at him
// and only goes out when he is already past the surface (0.5 over his origin).
struct Grip { Point point, normal; };
std::optional<Grip> air_grip(CollisionSurface surface, const Point& origin, const std::function<bool(const Point&)>* noncrawlable) {
    Point contact{};
    const auto near = nearest_wall(surface,offset(origin,{0,1,0},0.5f),2.0f,noncrawlable,&contact);
    if (!near) return std::nullopt;
    const auto n = near->normal;
    auto stand = cast(surface,origin,scaled(n,-1),10);
    auto from = origin;
    if (near->distance < 0.5f*n[1] && (!stand || dot(stand->normal,n) < 0.9f)) stand = cast(surface,from = offset(origin,n,1.5f),scaled(n,-1),10);
    if (!stand || dot(stand->normal,n) < 0.9f) return std::nullopt;
    const auto point = offset(from,n,-stand->distance);
    const Point top = std::fabs(n[1]) < 0.99f ? Point{0,1,0} : Point{0,0,1};
    const auto rise = normalized(offset(top,n,-dot(top,n))), side = cross(rise,n);
    for (const auto& way : {side,scaled(side,-1),rise,scaled(rise,-1)}) {
        const auto there = cast(surface,offset(offset(contact,way,1),n,1),scaled(n,-1),2);
        if (!there || dot(there->normal,n) < 0.9f) return std::nullopt;
    }
    return Grip{point,n};
}

void apply_swing_drag(WalkController& body, const JumpProfile& profile, float seconds) {
    apply_air_drag(body,swing_drag(profile),seconds);
}

void apply_jets_horizontal(WalkController& body, Point move, const JumpProfile& profile, float seconds) {
    constexpr float kFrame = 1.0f/30.0f;
    // PC 0x449F30, first thing in apply_jets: the scale follows its ramp.
    body.jets_scale = jump::advance_air_control_scale(body.jets_scale,body.jets_rate,seconds);
    const float frames = seconds/kFrame;
    auto& velocity = body.momentum;
    velocity[1] = 0;
    auto& reaction = body.jets_reaction;
    const auto length = [](const Point& v) { return std::hypot(v[0],v[2]); };
    const auto limit_length = [&](Point& v, float limit) {
        const float l = length(v);
        if (l > limit && l > 0) v = scaled(v,limit/l);
    };
    move[1] = 0;
    // INFERENCE: the neutral-stick test (controller vtable +0x4C) uses the same
    // 0.01 squared dead zone initiate_from_ground applies (PC 0x44ABB5).
    // PC 0x458DF2: the push and the feedback both need jump_state+0x83.
    if (!body.air_control_on) {
    } else if (dot(move,move) > 0.01f) {
        const float previous = length(velocity);
        const auto push = scaled(normalized(move),35.0f*body.jets_scale*seconds);
        velocity = offset(velocity,push,1);
        reaction = offset(scaled(reaction,std::pow(profile.jets_force_feedback,frames)),push,-1);
        limit_length(reaction,profile.jets_force_limit);
        limit_length(velocity,std::max(previous,8.0f));
    } else {
        auto feedback = scaled(reaction,frames);
        reaction = scaled(reaction,std::pow(profile.jets_decay_coeff,frames));
        limit_length(feedback,profile.jets_decay_limit*frames);
        velocity = offset(velocity,feedback,1);
    }
    const float speed = length(velocity);
    if (speed > 33.0f) {
        auto& accumulator = body.jets_cap_accumulator;
        accumulator += (2.5f*0.1f*accumulator+23.0f*0.1f)*seconds;
        velocity = scaled(velocity,std::max(0.0f,speed-accumulator*frames)/speed);
    } else {
        body.jets_cap_accumulator = 0;
    }
}
constexpr float kWebHandHeight = 1.15f;

// `above`: how far over his feet a falling hero still finds ground.
void integrate_height(CollisionSurface surface, WalkController& body, float seconds, float gravity = kGravity,
                      float above = 0.002f) {
    constexpr float step_height = 0.25f;
    auto& position = body.position;
    auto& vertical_speed = body.vertical_speed;
    auto& grounded = body.grounded;
    vertical_speed -= gravity*seconds;
    if (vertical_speed > 0) {
        const float rise = vertical_speed*seconds;
        float clearance = rise;
        for (const auto& rim : {Point{},Point{0.20f,0,0},Point{-0.20f,0,0},
                                Point{0,0,0.20f},Point{0,0,-0.20f}}) {
            // Over himself from the pelvis: leaving a web or a wall his head
            // may already be past the underside of an overhang. Not around
            // him, where a parapet he stands against has its top.
            const float inside = rim == Point{} ? 1.55f-0.78f : 0.0f;
            auto from = offset(position,rim,1);
            from[1] += 1.55f-inside;
            if (const auto ceiling = cast(surface,from,{0,1,0},inside+clearance+0.01f))
                clearance = std::min(clearance,std::max(0.0f,ceiling->distance-inside-0.01f));
        }
        if (clearance < rise) {
            position[1] += clearance;
            vertical_speed = 0;
            grounded = false;
            return;
        }
    }
    const float next_y = position[1] + vertical_speed*seconds;
    auto top = position;
    top[1] += grounded ? step_height : above;
    const auto floor = vertical_speed <= 0
        ? ground_height(surface, top, next_y - (grounded ? step_height : 0.0f)) : std::nullopt;
    if (floor) {
        position[1] = *floor;
        vertical_speed = 0;
        grounded = true;
        body.air_jump_available = true;
    } else {
        const float drop = position[1]-next_y;
        position[1] = next_y;
        grounded = false;
        // NATIVE: a fall does not go through a face too steep to stand on, it
        // slides down it (slide_horizontal only looks along the ground).
        if (above < 0.01f || drop <= 0) return;
        const auto hit = cast(surface,{position[0],next_y+drop+above-kStandingProbe,position[2]},{0,-1,0},drop);
        if (!hit || std::fabs(hit->normal[1]) > 0.732421875f) return;
        const auto n = hit->normal[1] < 0 ? scaled(hit->normal,-1) : hit->normal;
        position = offset(position,n,(drop-hit->distance)*n[1]+0.01f);
        const float into = body.momentum[0]*n[0]+vertical_speed*n[1]+body.momentum[2]*n[2];
        if (into >= 0) return;
        body.momentum[0] -= into*n[0];
        body.momentum[2] -= into*n[2];
        vertical_speed -= into*n[1];
    }
}

// How far over his feet somebody without a skeleton's root (the hero's
// landing_probe) finds ground once he moved along: slide_horizontal lets him
// over whatever is lower than kBodyBottom and up what can be walked on
// (|ny| >= 0.64, so 1.2 of rise a metre). Without it he ended in the rubbish
// bags of a pavement or in a hollow rock.
float fall_probe(const Point& from, const Point& to) {
    const float along = std::hypot(to[0]-from[0],to[2]-from[2]);
    return along > 1e-5f ? kBodyBottom+1.2f*along : 0.002f;
}

Point planar_input(Point movement) {
    movement[1] = 0;
    const auto length = std::hypot(movement[0],movement[2]);
    return length > 1 ? scaled(movement,1/length) : movement;
}

// crawl_state::frame_advance 0x47D710 -> check_exterior_transition 0x47BFF0
// (als_params::crawl_check_exterior) over the district surface, for the top of
// a wall only (U07): a found record with +0x5 set is an "up-righted" floor
// result (types 2, 3, 4; +0x10 = (0,1,0)). The other transitions (corners,
// interior) are not started here. Returns the Crawl_Transition to play.
// crawl_state::frame_advance 0x47D710 asks check_interior_transition
// 0x47B1E0 first (0x47D98B: a surface ahead -- a ceiling over the wall, an
// inside corner, the floor when crawling down) and only when it finds nothing
// check_exterior_transition 0x47BFF0 (0x47D9D8: over an edge). Either one
// found posts 0x4A (0x47D9EF) and the Crawl_Transition starts.
// 0x45A4C0: the actor's z once the clip of a Crawl_Transition is over, set_po(a,
// n) (0x5BD050: x = n x a, z = x x n). Straight at the edge (|z . n| > 0.8) `a`
// is the old y, turned back for the types of 0x45A9C0; at an angle it is the old
// z, or for the types of 0x45A9D0 the whole of camera_root as the clip leaves it.
Point crawl_resume_forward(std::int32_t type, const Point& y, const Point& z, const Point& n) {
    const auto colinear = [](const Point& p, const Point& q) { return std::fabs(dot(normalized(p),normalized(q))) > 1.0f-0.01f; };
    const auto one_of = [type](std::initializer_list<int> types) {
        return std::find(types.begin(),types.end(),type) != types.end();
    };
    Point a;
    if (std::fabs(dot(z,n)) > 0.8f && type != 4) {
        a = one_of({2,3,4,5,7}) ? scaled(y,-1) : y;
        if (colinear(n,a)) a = colinear(z,n) ? y : z;
    } else if (one_of({2,3,4,5,6})) {
        // INFERENCE: camera_root is not sampled here; the clip turns the hero
        // about the edge, so his heading is taken round with it.
        const auto axis = normalized(cross(y,n));
        const float cosine = dot(y,n), sine = std::sqrt(std::max(0.0f,1-cosine*cosine));
        a = offset(offset(scaled(z,cosine),cross(axis,z),sine),axis,dot(axis,z)*(1-cosine));
    } else {
        a = colinear(z,n) ? y : z;
    }
    return cross(normalized(cross(n,a)),n);
}

std::optional<WalkController::Ledge> crawl_transition_check(CollisionSurface surface,
                                                            const Point& position, const Point& wall_normal,
                                                            const Point& delta, bool venom,
                                                            bool interior, std::vector<Point>& cancels) {
    namespace ap = als_params;
    // Actor rows on the wall: y out of the face; z = the frame delta's
    // direction in the face. INFERENCE: the crawl mocomp (0x206) moves the
    // actor along its own z (every crawl clip measured translates along z
    // only, test_als_mocomp), so the delta's direction is the actor's z.
    const auto along = offset(delta,wall_normal,-dot(delta,wall_normal));
    if (!(dot(along,along) > 1e-8f)) return std::nullopt;
    ap::CrawlCheckInput in;
    in.position = position;
    in.y_axis = wall_normal;
    in.z_axis = normalized(along);
    in.x_axis = normalized(cross(in.y_axis,in.z_axis));  // set_po rows: x = y x z
    in.spidey = !venom;  // 0x68A050 != 2 picks the probe table
    // physical_interface 0x4BCC50 (the actor's offset from its ground plane).
    if (!interior) in.floor_offset = crawl_floor_offset(venom);  // the interior check does not read it
    in.frame_delta_valid = true;
    in.frame_delta = delta;
    const auto ray = [&surface](const ap::Vec3& from, const ap::Vec3& to) -> std::optional<ap::CrawlHit> {
        // line_info::check_collision 0x52EE20.
        const auto hit = scene_contact(surface,from,to);
        if (!hit) return std::nullopt;
        ap::CrawlHit h;
        h.position = hit->point;
        h.normal = hit->normal;
        h.noncrawlable = !hit->crawlable;
        h.tight = hit->tight;
        return h;
    };
    const auto result = interior ? ap::crawl_check_interior(in,ray) : ap::crawl_check_exterior(in,ray);
    cancels = result.cancel_motion;
    if (!result.found) return std::nullopt;
    WalkController::Ledge l;
    l.record = result.record;
    if (result.new_axes) {
        // Up-righted floor result (0x47BD76 / 0x47D489 set_abs_po): position
        // unchanged, new rows.
        l.up = (*result.new_axes)[1];
        l.forward = (*result.new_axes)[2];
    } else {
        // No set_abs_po: the actor keeps its rows through the clip.
        l.up = in.y_axis;
        l.forward = in.z_axis;
        l.resume_normal = l.record.field_10;
    }
    l.resume_forward = crawl_resume_forward(l.record.field_0,l.up,l.forward,normalized(l.record.field_10));
    // Transition mocomp activate 0x4A7E40 (als::activate_mocomp, class 0x1F7)
    // with params 7 / 42 / 39 / 51 from the record (0x694180) and param 8 =
    // record +0xC, which is 0 for every floor result (no turn about up).
    Point d = als::crawl_type_uses_positive_vec(l.record.field_0) ? l.record.field_10
                                                                  : scaled(l.record.field_10,-1);  // 0x449830
    d = offset(d,l.up,-dot(d,l.up));                              // 0x4A7FDF
    if (!(dot(d,d) >= 0.01f)) d = l.forward;                      // 0x4A803D
    d = normalized(d);
    const auto t = offset(l.record.field_1c,d,-l.record.field_28);  // 0x4A81D5
    const auto rel = subtract(t,position);
    l.target = offset(position,offset(rel,l.up,-dot(rel,l.up)),1);  // 0x4A8228 / 0x4A829E
    // NATIVE fallback stand point (no ALS to supply the pelvis): the floor
    // `record +0x28` beyond the hit, into the building.
    auto probe = offset(l.record.field_1c,wall_normal,-l.record.field_28);
    probe[1] += 0.5f;
    const auto floor = ground_height(surface,probe,probe[1]-1.5f);
    l.landing = floor ? Point{probe[0],*floor,probe[2]} : l.record.field_1c;
    // NATIVE: with no clip pelvis, crawling resumes off the new surface's hit.
    if (l.resume_normal) l.landing = offset(l.record.field_1c,*l.resume_normal,crawl_floor_offset(venom));
    return l;
}

}  // namespace

void append_box_surface(std::vector<Triangle>& surface, const Point& center,
                        const std::array<Point, 3>& half_axes) {
    std::array<Point, 8> vertices{};
    for (std::size_t i = 0; i < vertices.size(); ++i) {
        vertices[i] = center;
        for (std::size_t axis = 0; axis < 3; ++axis)
            vertices[i] = offset(vertices[i], half_axes[axis], (i >> axis) & 1 ? 1.0f : -1.0f);
    }
    constexpr std::size_t faces[][4]{{0,2,3,1}, {4,5,7,6}, {0,1,5,4},
                                      {2,6,7,3}, {0,4,6,2}, {1,3,7,5}};
    for (const auto& f : faces) {
        surface.push_back({vertices[f[0]], vertices[f[1]], vertices[f[2]]});
        surface.push_back({vertices[f[0]], vertices[f[2]], vertices[f[3]]});
    }
}

std::optional<float> ground_height(CollisionSurface surface,
                                    const Point& top, float bottom, float* normal_y) noexcept {
    std::optional<float> height;
    surface.visit_ground(top[0],top[2],[&](const Triangle& triangle) {
        if (!overlaps_column(triangle, top)) return;
        const auto normal = cross(subtract(triangle[1], triangle[0]), subtract(triangle[2], triangle[0]));
        const float flat = normal[1]*normal[1]/std::max(dot(normal, normal),1e-12f);
        if (flat < 0.7f*0.7f) return;  // 0x5444C1: steeper is no ground
        const auto hit = intersect(triangle, top, {0,-1,0});
        if (hit && top[1]-*hit >= bottom && (!height || top[1]-*hit > *height)) {
            height = top[1]-*hit;
            if (normal_y) *normal_y = std::sqrt(flat);
        }
    });
    return height;
}

bool has_walkable_support(CollisionSurface surface, const Triangle& face) noexcept {
    const auto center = scaled(offset(offset(face[0],face[1],1),face[2],1),1.0f/3.0f);
    const auto supported = [&](Point point) {
        constexpr float tolerance = 0.25f;
        point[1] += tolerance;
        return ground_height(surface,point,point[1]-2*tolerance).has_value();
    };
    return supported(center) && std::all_of(face.begin(),face.end(),[&](const Point& corner) {
        return supported(offset(center,subtract(corner,center),0.70f));
    });
}

bool line_clear(CollisionSurface surface, const Point& start, const Point& end) {
    return !scene_contact(surface,start,end);
}

std::optional<SceneContact> scene_contact(CollisionSurface surface, const Point& start, const Point& end,
                                           const FaceFilter& accept) {
    const auto displacement = subtract(end, start);
    const float length = std::sqrt(dot(displacement, displacement));
    if (length <= 1e-4f) return std::nullopt;
    const auto direction = scaled(displacement,1/length);
    const auto hit = cast(surface,start,direction,length,false,accept);
    if (!hit) return std::nullopt;
    return SceneContact{offset(start,direction,hit->distance),hit->normal,hit->distance/length,hit->crawlable,hit->tight};
}

std::optional<SceneContact> box_entry(const YawBox& box, const Point& start, const Point& end) noexcept {
    const auto c = std::cos(box.yaw), s = std::sin(box.yaw);
    const std::array<Point,3> axes{{{c,0,-s},{0,1,0},{s,0,c}}};
    const auto displacement = subtract(end,start);
    const auto origin = subtract(start,box.center);
    float entry = -1, exit = 1;
    Point normal{};
    for (std::size_t i = 0; i < axes.size(); ++i) {
        const auto coordinate = dot(origin,axes[i]);
        const auto travel = dot(displacement,axes[i]);
        const auto half = box.half_extents[i];
        if (std::abs(travel) < 1e-6f) {
            if (std::abs(coordinate) >= half) return std::nullopt;
            continue;
        }
        const auto side = travel > 0 ? -1.0f : 1.0f;
        const auto near = (side*half-coordinate)/travel;
        const auto far = (-side*half-coordinate)/travel;
        if (near > entry) {
            entry = near;
            normal = scaled(axes[i],side);
        }
        exit = std::min(exit,far);
        if (entry > exit) return std::nullopt;
    }
    // A segment starting inside may move out of the box.
    if (entry < 0) return std::nullopt;
    return SceneContact{offset(start,displacement,entry),normal,entry};
}

void WalkController::separate_from(CollisionSurface surface, const Point& other, float separation) {
    if (std::abs(position[1]-other[1]) >= 1.35f || wall_normal || ledge) return;
    auto away = subtract(position,other);
    away[1] = 0;
    const auto distance = std::hypot(away[0],away[2]);
    if (distance >= separation) return;
    if (!line_clear(surface,offset(position,{0,1,0},0.85f),offset(other,{0,1,0},0.85f))) return;
    away = distance > 1e-4f ? scaled(away,1/distance) : Point{1,0,0};
    auto separated = position;
    slide_horizontal(surface,separated,scaled(away,separation-distance),&momentum);
    if (grounded) {
        auto above = separated;
        above[1] += 0.25f;
        const auto floor = ground_height(surface,above,position[1]-0.25f);
        if (!floor) return;
        separated[1] = *floor;
    }
    position = separated;
}

void WalkController::stop_at_actor(CollisionSurface surface, const Point& previous,
                                   const Point& other, float separation) {
    if (wall_normal || ledge) return;
    auto travel = subtract(position,previous);
    const auto rise = travel[1];
    travel[1] = 0;
    const auto length = std::hypot(travel[0],travel[2]);
    if (length < 1e-5f) return;
    const auto direction = scaled(travel,1/length);
    auto toward = subtract(other,previous);
    toward[1] = 0;
    const float along = dot(toward,direction);
    const float radius_squared = separation*separation;
    const float across_squared = std::max(0.0f,dot(toward,toward)-along*along);
    if (along <= 0 || across_squared >= radius_squared || dot(toward,toward) < radius_squared) return;
    const float contact = along-std::sqrt(radius_squared-across_squared);
    if (contact >= length || std::abs(previous[1]+rise*contact/length-other[1]) >= 1.35f) return;
    auto stop = offset(previous,direction,contact);
    stop[1] += rise*contact/length;
    if (!line_clear(surface,offset(stop,{0,1,0},0.85f),offset(other,{0,1,0},0.85f))) return;
    position[0] = stop[0];
    position[2] = stop[2];
    if (grounded) {
        auto above = stop;
        above[1] += 0.25f;
        if (const auto floor = ground_height(surface,above,stop[1]-0.25f)) position[1] = *floor;
        else grounded = false;
    }
    const auto normal = normalized(subtract(stop,{other[0],stop[1],other[2]}));
    momentum = offset(momentum,normal,-std::min(0.0f,dot(momentum,normal)));
}

Point camera_position(CollisionSurface surface, const Point& target, const Point& requested) {
    const auto travel = subtract(requested,target);
    const auto direction = normalized(travel);
    float range = std::sqrt(dot(travel,travel));
    // SOURCE_CODE: game_camera uses a line segment and 0.30 world-unit
    // clearance. Keep the whole near-plane neighborhood on the target side.
    if (const auto hit = cast(surface,target,direction,range))
        range = std::max(0.04f,hit->distance-0.30f);
    const auto right = normalized(cross({0,1,0},direction));
    const auto up = cross(direction,right);
    const auto sample_range = range;
    for (const auto& axis : {right,up}) {
        for (const float side : {-0.20f,0.20f}) {
            const auto test = offset(offset(target,direction,sample_range),axis,side);
            const auto ray = subtract(test,target);
            const auto length = std::sqrt(dot(ray,ray));
            if (length < 1e-4f) continue;
            if (const auto hit = cast(surface,target,scaled(ray,1/length),length))
                range = std::min(range,std::max(0.04f,hit->distance*sample_range/length-0.30f));
        }
    }
    return offset(target,direction,range);
}

bool WalkController::finish_crawl_transition(CollisionSurface surface, const Point& pelvis) {
    // 0x45A4C0 (actor flag +0x4 bit 2 -> 0x4D0590 "BIP01 PELVIS", 0x45A570):
    // the actor's position becomes the pelvis bone's world position, then
    // 0x4E1100 re-squares it. INFERENCE: the hero carries that flag; without
    // it the actor would stay `record+0x28` below the roof, in the wall plane.
    const bool resume = ledge && ledge->resume_normal.has_value();
    const Point resume_normal = resume ? *ledge->resume_normal : Point{0,1,0};
    const Point resume_forward = resume ? ledge->resume_forward : Point{0,0,1};
    position = pelvis;
    ledge.reset();
    wall_normal.reset();
    crawl_delta = {};
    momentum = {};
    vertical_speed = 0;
    charged_leap = variable_jump = profiled_jump = false;
    air_jump_available = true;
    if (resume) {
        // Message 0x4B: crawl_state resumes on the surface under the pelvis.
        // INFERENCE: its attach is taken as the surface along -normal within
        // 1.5 of the pelvis (the crawl's own probe reach is not traced), and
        // the actor stands off it by this controller's crawl gap; on a
        // vertical face the position sits the probe height below the pelvis.
        const auto n = normalized(resume_normal);
        const auto hit = cast(surface,offset(pelvis,n,0.5f),scaled(n,-1),2.0f);
        grounded = false;
        if (!hit) return false;
        wall_normal = hit->normal;
        crawl_heading = normalized(offset(resume_forward,hit->normal,-dot(resume_forward,hit->normal)));
        position = crawl_contact(offset(pelvis,n,0.5f-hit->distance),hit->normal);
        return true;
    }
    // Message 0x47 (0x45ABC3): the run state takes over and its physics
    // settles the actor on the floor under it. INFERENCE: the settle is taken
    // in one step (the integrator's ground test 0x4BCCE0 is not modelled
    // here). The reach below the pelvis is UNKNOWN; 2.5 is borrowed from the
    // crawl state's compute_curr_ground_plane(1, 2.5) (0x47DA02), not read
    // from the run state.
    if (const auto floor = ground_height(surface,pelvis,pelvis[1]-2.5f)) {
        position[1] = *floor;
        grounded = true;
        return true;
    }
    grounded = false;  // nothing under the pelvis: it falls (message 0x48 path)
    return false;
}

bool WalkController::engage_water_exit(CollisionSurface surface, const std::array<float, 16>& marker, bool venom) {
    const Point y{marker[4], marker[5], marker[6]}, z{marker[8], marker[9], marker[10]};
    const Point at{marker[12], marker[13], marker[14]};
    // 0x694573..0x694680: from 0.6 in front of the marker and 0.1 below it,
    // 2 m along its z (0x937F10, 0x937F14, 0x937F0C).
    const auto wall = cast(surface, offset(offset(at, z, -0.6f), y, -0.1f), normalized(z), 2.0f);
    if (!wall) return false;
    Point actor = offset(offset(at, z, -0.6f), y, -0.1f);
    actor = offset(actor, normalized(z), wall->distance);
    // 0x6946A0..0x6947C8: the top of the quay, 0.6 behind the marker and from
    // 2 m above it, 3 m down (0x937F04, 0x937F08, 0x937F00).
    if (const auto top = cast(surface, offset(offset(at, z, 0.6f), y, 2.0f), scaled(normalized(y), -1), 3.0f)) {
        // 0x6947DC..0x694896: below that top and off the wall; Venom hangs
        // lower and further out (0x937F24 / 0x937F20, 0x937F1C / 0x937F18).
        actor[1] = at[1] + 2.0f * y[1] - top->distance;
        actor = offset(offset(actor, y, venom ? -1.0f : -0.4f), z, venom ? -0.5f : -0.42f);
    } else {
        actor = offset(actor, wall->normal, crawl_floor_offset(venom));
    }
    ledge.reset();
    zip.reset();
    wind_up.reset();
    swing = {};
    momentum = {};
    crawl_delta = {};
    vertical_speed = 0;
    grounded = false;
    charged_leap = variable_jump = profiled_jump = false;
    air_jump_available = true;
    wall_normal = wall->normal;
    crawl_heading = y;  // 0x694927: the actor's z row is the marker's y
    position = {};
    position = subtract(actor, crawl_origin(venom));
    return true;
}

Point WalkController::leave_glass_wall(const JumpProfile& profile, const Point& target) {
    ledge.reset();
    zip.reset();
    wind_up.reset();
    swing = {};
    crawl_delta = {};
    wall_normal.reset();
    charged_leap = false;
    LaunchAxes axes;
    axes.glass_house_target = target;
    retail_launch(*this,profile,jump::JumpType::GlassHouse,axes);
    const Point way{target[0]-position[0],0,target[2]-position[2]};
    return dot(way,way) > 1e-4f ? normalized(way) : Point{0,0,1};  // 0x44B3B2
}

void WalkController::cancel_crawl_motion(const Point& direction) noexcept {
    // actor::cancel_animated_movement 0x4E3970 with a limit of 0: against
    // `direction` only that component goes, otherwise (and for a zero vector)
    // the whole delta; never more than the delta itself (0x4E3A75). What goes
    // is taken from the position (0x4E3AB5) and from the delta (0x4E3AE4).
    const auto part = [&](const Point& delta) {
        const float along = dot(direction,delta);
        if (dot(direction,direction) == 0 || along > 0) return delta;
        const auto p = scaled(direction,along);
        return dot(p,p) > dot(delta,delta) ? delta : p;
    };
    // The step this controller really took can be shorter than the clip's.
    const auto moved = part(crawl_moved);
    position = offset(position,moved,-1);
    crawl_moved = offset(crawl_moved,moved,-1);
    crawl_delta = offset(crawl_delta,part(crawl_delta),-1);
}

bool WalkController::wall_flight() const noexcept {
    using J = jump::JumpType;
    const auto type = static_cast<J>(jump_type);
    return profiled_jump && !grounded && (type == J::SuperJumpWall || type == J::InstantSuperJumpWall);
}

Point WalkController::crawl_origin(bool venom) const noexcept {
    const auto n = wall_normal.value_or(Point{0,1,0});
    auto at = offset(position,n,crawl_floor_offset(venom)-kCrawlGap);
    if (std::fabs(n[1]) < 0.25f) at[1] += kCrawlProbe;
    return at;
}

Point WalkController::origin(const Point& up, float floor_offset) const noexcept {
    return offset(position,up,floor_offset);
}

float WalkController::web_slack() const {
    if (!web_anchor) return 0;
    const auto rope = subtract({position[0],position[1]+kWebHandHeight,position[2]},*web_anchor);
    return std::max(0.0f,web_length-std::sqrt(dot(rope,rope)));
}

static Point surface_stick(const TraversalInput& input, const Point& normal) noexcept {
    if (!input.surface_stick) return crawl_stick(input.movement,input.forward,normal);
    return offset(*input.surface_stick,normal,-dot(*input.surface_stick,normal));
}

Point crawl_stick(const Point& movement, const Point& camera_forward, const Point& wall_normal) noexcept {
    constexpr Point up{0,1,0};
    const auto move = planar_input(movement);
    const auto forward = normalized(planar_input(camera_forward));
    // A horizontal surface (a ceiling) has no "up the wall": the camera-
    // relative stick is already a direction on it. INFERENCE, as above.
    if (std::fabs(wall_normal[1]) > 0.9f) return offset(move,wall_normal,-dot(move,wall_normal));
    const auto right = normalized(cross(up,scaled(wall_normal,-1)));
    const auto along = normalized(cross(right,wall_normal));
    const float rise = dot(move,forward);
    const float side = dot(move,normalized(cross(up,forward)));
    return offset(scaled(along,rise),right,side);
}

void WalkController::step(CollisionSurface surface, Point movement, bool jump, float seconds, float speed) {
    if (!(seconds > 0 && seconds <= 1.0f/30.0f)) return;
    air_jump_fired = false;
    climb_distance = 0;
    if (grounded) air_jump_available = true;
    const auto from = position;
    slide_horizontal(surface,position,scaled(planar_input(movement),speed*seconds));
    if (jump && grounded) {
        vertical_speed = 7.2f;
        grounded = false;
    }
    integrate_height(surface,*this,seconds,kGravity,fall_probe(from,position));
}

void WalkController::step_air_strike(CollisionSurface surface, const JumpProfile& profile,
                                     float floor_offset, bool preparing, float seconds) {
    if (grounded || !(seconds > 0 && seconds <= 1.0f/30.0f)) return;
    air_jump_fired = false;
    // PC 0x447EAA refreshes actor Y for kind 4. 0x49AC80 drives the pose,
    // not the velocity, and 0x4D1AB6 only clears horizontal speed standing.
    // INFERENCE: advance passive physics once per tick without steering.
    // The wind-up holds the original XZ, then the clip rides the remaining
    // momentum. Use the actor's normal gravity outside the jump controller.
    if (!preparing) {
        const float radius = floor_offset > 0 ? swing_radius(false) : kBodyRadius;
        slide_horizontal(surface,position,scaled(momentum,seconds),&momentum,nullptr,radius);
    }
    apply_air_drag(*this,normal_drag(profile),seconds);
    integrate_height(surface,*this,seconds,profile.gravity*profile.normal,
                     floor_offset > 0 ? floor_offset+kStandingProbe : 0.002f);
    if (grounded) {
        momentum = {};
        air_control_on = air_control_pending = false;
    } else if (profiled_jump) {
        time_in_jump += seconds;
    }
}

void WalkController::step_reaction(CollisionSurface surface, const Point& displacement, float seconds, float gravity) {
    if (!(seconds > 0 && seconds <= 1.0f/30.0f)) return;
    air_jump_fired = false;
    climb_distance = 0;
    Point slide{displacement[0],0,displacement[2]};
    if (!grounded) {
        slide[0] += momentum[0]*seconds;
        slide[2] += momentum[2]*seconds;
    }
    const auto start = position;
    const bool stood = grounded;
    slide_horizontal(surface,position,slide,&momentum);
    if (displacement[1] > 0) position[1] += displacement[1];
    integrate_height(surface,*this,seconds,gravity,fall_probe(start,position));
    if (grounded) {
        momentum = {};
        return;
    }
    // NATIVE: doors and other props that close a room in retail can be missing
    // here, and a reaction must not carry the actor out of the level through
    // the gap. A ledge with ground anywhere below it is still open to him.
    constexpr float depth = 2000.0f;
    if (ground_height(surface,position,position[1]-depth) || !ground_height(surface,start,start[1]-depth)) return;
    position[0] = start[0];
    position[2] = start[2];
    momentum = {};
    if (stood) {
        position[1] = start[1];
        vertical_speed = 0;
        grounded = true;
    }
}

float FallTracker::step(const WalkController& before, const WalkController& after) noexcept {
    const auto supported = [](const WalkController& b) {
        return b.wall_normal || b.ledge || b.swing.attached || b.web_anchor || b.zip;
    };
    // A script teleport, respawn or recovery must not turn the previous
    // free fall into a drop from the old part of the city.
    if (!previous_y || *previous_y != before.position[1] || before.grounded || supported(before))
        takeoff_y = before.position[1];
    if (after.grounded || supported(after)) {
        previous_y.reset();
        if (!after.grounded || before.grounded || supported(before) || supported(after)) return 0;
        return std::max(0.0f,takeoff_y-after.position[1]);
    }
    previous_y = after.position[1];
    if (after.air_jump_fired) takeoff_y = after.position[1];
    return 0;
}

void WalkController::step_traversal(CollisionSurface surface, const TraversalInput& given,
                                    float seconds) {
    // The hero's state machine (0x488680, Venom's 0x47DF30) goes from "crawl"
    // to a jump or a zip only while the clip can be cut (0x6A6340), and from
    // "crawl_transition" to nothing: that state leaves by itself.
    auto input = given;
    if (ledge || (wall_normal && !input.interruptable)) input.jump = input.web_zip = false;
    if (!(seconds > 0 && seconds <= 1.0f/30.0f)) return;
    air_jump_fired = false;
    zip_started = zip_fired = false;
    climb_distance = 0;
    if (grounded) air_jump_available = true;
    const bool started_grounded = grounded;
    constexpr Point up{0,1,0};
    constexpr float wall_probe = kCrawlProbe;
    // An actor with no mesh keeps the narrow NATIVE body.
    const float body_radius = input.floor_offset > 0 ? swing_radius(input.venom) : kBodyRadius;
    // The standing test starts 0.1 over the actor's origin in the air too
    // (0x544430): feet that come in under the edge of a box end on top of it.
    const float landing_probe = input.floor_offset > 0 ? input.floor_offset+kStandingProbe : 0.002f;
    const auto forward = normalized(planar_input(input.forward));
    const auto move = planar_input(input.movement);
    const bool web_pressed = !input.venom && input.ability && !web_held;
    web_held = !input.venom && input.ability;
    const bool ability_pressed = input.ability && !ability_held;
    ability_held = input.ability;
    static const JumpProfile kSwingDefaults{};
    const auto& swing_profile = input.jump_profile ? *input.jump_profile : kSwingDefaults;
    if (swing.attached) {
        // Retail swing frame (swing_state 0x47DDD0, gravity 9.8*5, pendulum
        // 0x4F8590), then the swing air resistance (0x4BCCE0 after the
        // constraint) and the district collision.
        SwingInput swing_input;
        swing_input.move = move;
        swing_input.web_held = input.ability;
        swing_input.launch_signal = input.action_done.value_or(true);
        swing_input.boost = input.swing_boost;
        swing_input.horizontal_limit = input.swing_speed_limit;
        swing_input.reel_up = input.swing_reel_up;
        swing_input.swing_category = input.swing_category;
        swing_input.sticky_hang_state = input.sticky_hang_state;
        const Point velocity{momentum[0],vertical_speed,momentum[2]};
        // The pendulum holds the actor's own point (its pelvis), not the feet.
        // `position` stays under it by the floor offset along world up.
        const auto resident = surface.static_geometry();
        auto result = swing.step(&resident,origin(up,input.floor_offset),velocity,swing_input,
                                 input.swing ? *input.swing : SwingParams{},seconds);
        result.position = offset(result.position,up,-input.floor_offset);
        if (swing.contact_mode == 1 && swing.request == SwingRequest::None) {
            // Hanging still on a wall: 0x477DFF places the actor and skips the
            // web, the pendulum and the thrust.
            position = result.position;
            momentum = {};
            vertical_speed = 0;
            web_anchor = swing.pivot;
            if (!result.can_release) return;
        }
        momentum = {result.velocity[0],0,result.velocity[2]};
        vertical_speed = result.velocity[1];
        apply_swing_drag(*this,swing_profile,seconds);
        const auto delta = subtract(result.position,position);
        std::optional<Point> touched;
        const float radius = swing_radius(input.venom);
        slide_horizontal(surface,position,{delta[0],0,delta[2]},&momentum,&touched,radius);
        // physical_interface +0x5C / +0x68, read by the next frame (0x45C3C0).
        // INFERENCE: the capsule is kept upright and as tall as this
        // controller's body.
        if (touched) swing.contact = SwingState::Contact{offset(origin(up,input.floor_offset),*touched,-radius),*touched};
        // Onto the wall. can_go_to(crawl) 0x45C890: within 0.2 s of touching
        // one, with the stick-to-walls button (button 1, 0x6A6A05), from the
        // contact swing_inode kept (0x6A5D3B); or by itself once the web is
        // down to 5 m, with a surface in front (0x47DE83 -> 0x6A5EFD:
        // z . normal < -0.1, normal.y > -0.2). The data plays usmfall2wall.
        {
            std::optional<Point> onto;
            if (input.climb && swing.since_collision < 0.2f) onto = swing.contact_normal;
            else if (result.at_minimum_length) {
                const auto near = air_grip(surface,origin(up,input.floor_offset),input.noncrawlable);
                if (near && dot(swing.body_forward,near->normal) < -0.1f && near->normal[1] > -0.2f) onto = near->normal;
            }
            if (onto && std::fabs((*onto)[1]) < 0.5f) {
                const auto wall = cast(surface,offset(position,up,wall_probe),scaled(*onto,-1),3.0f,true);
                if (wall && std::fabs(wall->normal[1]) < 0.5f) {
                    swing.end();
                    web_anchor.reset();
                    wall_normal = wall->normal;
                    position = crawl_contact(offset(offset(position,up,wall_probe),*onto,-wall->distance),wall->normal);
                    momentum = {};
                    vertical_speed = 0;
                    grounded = false;
                    air_jump_available = true;
                    profiled_jump = charged_leap = variable_jump = false;
                    return;
                }
            }
        }
        const float kept = vertical_speed, wanted = delta[1]/seconds;
        vertical_speed = wanted;
        integrate_height(surface,*this,seconds,0,landing_probe);
        if (!grounded && vertical_speed == wanted) vertical_speed = kept;
        web_anchor = swing.pivot;
        web_length = swing.constraint;
        if (grounded || result.can_release) {
            const float swing_time = swing.swing_time;
            swing.end();
            web_anchor.reset();
            // hero_inode::jump_is_eligible 0x6A757F: coming from "SWING" while
            // not effectively standing (0x4BDE00) the jump type is 11
            // (0x6A758D), launched by initiate_from_swing 0x44ADA0.
            if (!grounded && input.jump_profile) {
                LaunchAxes axes{move,up,forward};
                axes.swing_time = swing_time;
                retail_launch(*this,*input.jump_profile,jump::JumpType::FastSwing,axes);
            }
        }
        return;
    }
    const auto actor_forward = dot(input.actor_forward,input.actor_forward) > 0.25f
        ? normalized(input.actor_forward) : forward;
    bool launched = false;  // a wind-up or a zip launched its jump this step
    if (wind_up) {
        using J = jump::JumpType;
        auto& w = *wind_up;
        const auto type = static_cast<J>(w.type);
        if (!input.jump_profile) {
            wind_up.reset();
        } else if (w.time > 0 && input.action_done.value_or(true)) {
            // 0x469E3E / 0x469CD1 / 0x469B5E: phase two, then +0x83 = 1.
            // Type 17 stays on its surface: the stick is mapped as at the press.
            const auto stick = type == J::SuperJumpWall ? surface_stick(input,w.up) : move;
            LaunchAxes axes{stick,w.up,w.forward,w.surface_normal};
            wind_up.reset();
            retail_launch(*this,*input.jump_profile,type,axes);
            air_control_on = true;
            air_control_pending = false;
            charged_leap = type == J::SuperJumpRun || type == J::SuperJumpWall;
            launched = true;
        } else {
            // The clip's root motion carries the hero; gravity waits for the
            // +0xA4 timer (0x4BD0B0).
            w.time += seconds;
            Point travel = scaled(momentum,seconds);
            if (input.root_motion) travel = offset(travel,*input.root_motion,1);
            slide_horizontal(surface,position,{travel[0],0,travel[2]},&momentum,nullptr,body_radius);
            if (type != J::SuperJumpRun) {
                // 0x459D43..0x459D95: phase one of type 17 already turns gravity
                // to the actor's -y, so the hero stays on the wall.
                const bool weightless = w.weightless > 0 || type == J::SuperJumpWall;
                w.weightless = std::max(0.0f,w.weightless-seconds);
                const auto& p = *input.jump_profile;
                const float speed = vertical_speed;
                vertical_speed += travel[1]/seconds;
                const float moved = vertical_speed;
                integrate_height(surface,*this,seconds,weightless ? 0.0f : p.gravity*p.initial,landing_probe);
                if (vertical_speed == moved) vertical_speed = speed;
                if (grounded) wind_up.reset();  // the ground takes over (run state)
            }
            return;
        }
    }
    if (zip && zip->type == web_zip::ZipType::Crawl) {
        // Mocomp 0x1F8 owns the pose; no physics runs (0x695190).
        auto& z = *zip;
        z.time += seconds;
        if (!z.fired && input.action_fired.value_or(true)) z.fired = zip_fired = true;  // 0x478ABE
        if (input.action_done.value_or(true)) z.pose = web_zip::step_crawl(z.motion,seconds);
        momentum = {};
        vertical_speed = 0;
        grounded = false;
        position = offset(z.pose.position,z.pose.up,-input.floor_offset);
        const auto anchor = z.anchor;
        const auto end = z.fired ? web_zip::crawl_end(z.pose.position,anchor,input.floor_offset)
                                 : web_zip::CrawlEnd::None;
        if (end == web_zip::CrawlEnd::None) return;
        const auto heading = z.pose.forward;
        zip.reset();
        if (end == web_zip::CrawlEnd::Run) {
            const auto floor = ground_height(surface,offset(anchor.point,up,0.25f),anchor.point[1]-0.5f);
            position = {anchor.point[0],floor.value_or(anchor.point[1]),anchor.point[2]};
            grounded = true;
            return;
        }
        // crawl_is_eligible_internals 0x6A6A7D: the zip's surface.
        wall_normal = anchor.normal;
        crawl_heading = normalized(offset(heading,anchor.normal,-dot(heading,anchor.normal)));
        crawl_delta = {};
        position = crawl_contact(anchor.point,anchor.normal);
        return;
    }
    if (zip) {
        // Types 0 and 2: the hero stands or keeps flying under physics until
        // the clip's last ANIM_ACTION is past, then jumps (0x44C9C5).
        auto& z = *zip;
        z.time += seconds;
        if (!z.fired && input.action_fired.value_or(true)) z.fired = zip_fired = true;
        if (z.fired && input.action_done.value_or(true) && input.jump_profile) {
            LaunchAxes axes{move,up,actor_forward};
            axes.actor_origin = origin(up,input.floor_offset);
            axes.zip_target = z.anchor.point;
            axes.zip = input.zip;
            const auto type = z.type == web_zip::ZipType::Ground ? jump::JumpType::ZipGround : jump::JumpType::ZipAir;
            zip.reset();
            retail_launch(*this,*input.jump_profile,type,axes);
            launched = true;
        } else {
            const auto& p = input.jump_profile ? *input.jump_profile : swing_profile;
            if (grounded) momentum = {};
            if (z.fired) {  // 0x478B6C: horizontal speed at most 30
                const float speed = std::hypot(momentum[0],momentum[2]);
                if (speed > web_zip::kSpeedCap) momentum = scaled(momentum,web_zip::kSpeedCap/speed);
            }
            slide_horizontal(surface,position,scaled(momentum,seconds),&momentum,nullptr,body_radius);
            if (!grounded) apply_air_drag(*this,normal_drag(p),seconds);
            integrate_height(surface,*this,seconds,p.gravity*(profiled_jump ? jump_gravity_multiplier : p.normal),landing_probe);
            return;
        }
    }
    if (!launched && input.web_zip && input.zip && input.zip->allow && input.jump_profile && !ledge) {
        // web_zip_inode::is_eligible 0x46C280.
        const web_zip::Ray ray = [&surface](const Point& from, const Point& to) -> std::optional<web_zip::Anchor> {
            const auto hit = scene_contact(surface,from,to);
            if (!hit) return std::nullopt;
            return web_zip::Anchor{hit->point,hit->normal,hit->crawlable};
        };
        Zip z;
        std::optional<web_zip::Anchor> anchor;
        if (wall_normal) {
            const auto& n = *wall_normal;
            Point heading = dot(input.actor_forward,input.actor_forward) > 0.25f ? input.actor_forward
                : std::fabs(n[1]) > 0.25f ? crawl_heading : up;
            heading = normalized(offset(heading,n,-dot(heading,n)));
            const auto from = crawl_origin(input.venom);
            z.type = web_zip::ZipType::Crawl;
            anchor = web_zip::find_anchor_crawling(ray,*input.zip,from,heading,n);
            if (anchor) z.motion = web_zip::begin_crawl(from,heading,n,*anchor,input.zip->speed);
            z.pose = {from,heading,n};
        } else {
            z.type = grounded ? web_zip::ZipType::Ground : web_zip::ZipType::Air;
            anchor = web_zip::find_anchor_standing(ray,*input.zip,origin(up,input.floor_offset),actor_forward,grounded);
        }
        if (anchor) {
            z.anchor = *anchor;
            zip = z;
            zip_started = true;
            wall_normal.reset();
            crawl_delta = {};
            web_anchor.reset();
            if (z.type == web_zip::ZipType::Crawl || grounded) {
                momentum = {};
                vertical_speed = 0;
            }
            if (z.type == web_zip::ZipType::Crawl)
                position = offset(z.pose.position,z.pose.up,-input.floor_offset);
            return;
        }
    }
    if (ledge) {
        // Crawl_Transition (see Ledge). The transition mocomp owns the pose:
        // no gravity, no collision, nothing can drop the transition here.
        const auto before = position;
        if (input.root_motion) {
            // The ALS-driven actor: 0x1F7's frame delta (post 0x49AC80).
            position = offset(position,*input.root_motion,1);
        } else {
            // No ALS: the same homing (0x496E90 with f = 1, capped at the
            // 0x1F7 default movement_speed 5.0, 0x4A5EF9), then the NATIVE end.
            const auto rel = subtract(ledge->target,position);
            const float length = std::sqrt(dot(rel,rel));
            const float travel = 5.0f*seconds;
            if (length <= travel) {
                position = ledge->target;
                finish_crawl_transition(surface,ledge->landing);
            } else {
                position = offset(position,rel,travel/length);
            }
        }
        const auto movement = subtract(position,before);
        climb_distance = std::sqrt(dot(movement,movement));
        return;
    }
    // Once on a wall the crawl state holds (crawl_state only leaves on a jump,
    // a fall message or reaching the ground, 0x47D710); the grab button is
    // what starts a crawl from the ground (0x6A6900 RUN branch). INFERENCE:
    // the viewer's climb key stands in for that button.
    const bool was_crawling = wall_normal.has_value();
    if (!was_crawling) crawl_delta = {};
    // hero_inode::jump_is_eligible 0x6A7110 on a surface: the web button (11)
    // of a hero that may swing or super jump, else the jump button (7).
    const bool web_jump = wall_normal && input.interruptable && !input.jump && ability_pressed && input.jump_profile &&
        (input.jump_profile->allow_super_jump || input.jump_profile->allow_swing);
    if ((input.climb || wall_normal.has_value()) && !input.jump && !web_jump) {
        // crawl_state::frame_advance 0x47D710: the exterior check runs first,
        // from the actor's position, gated by last frame's animated delta
        // (0x47C0DB). Its probes reach 1 m (0x91F5CC t[0]) past the position
        // along z, so it also sees a top the wall probe below has lost.
        // The gate is a distance per frame: a step here is a part of the frame
        // limiter's first one (0x5AC38D), or the slow half of a crawl clip
        // would run into the corner unseen.
        const auto frame_delta = scaled(crawl_delta,1.0f/30.0f/seconds);
        if (was_crawling && dot(frame_delta,frame_delta) >= 1e-4f) {
            for (const bool interior : {true,false}) {  // 0x47D98B, then 0x47D9D8
                std::vector<Point> cancels;
                const auto actor = crawl_origin(input.venom);
                auto t = crawl_transition_check(surface,actor,*wall_normal,frame_delta,input.venom,
                                                interior,cancels);
                // A corner with no room for the transition: the check itself
                // takes the step toward it back, so the hero stays on this
                // face (0x47B8EA, 0x47BF9C, 0x47C94E, 0x47D420, 0x47CC1A).
                for (const auto& direction : cancels) cancel_crawl_motion(direction);
                if (t) {
                    t->target = offset(t->target,subtract(position,actor),1);
                    ledge = std::move(t);
                    crawl_delta = {};
                    momentum = {};
                    vertical_speed = 0;
                    return;
                }
            }
        }
        crawl_moved = {};
        if (wall_normal && std::fabs((*wall_normal)[1]) > 0.25f) {
            // On a surface that is not a vertical wall (a ceiling reached by
            // an interior transition). NATIVE support, as for walls: hold the
            // gap off the surface along its normal; the actor's heading on it
            // is its last step (crawl_heading). The crawl mocomp's root motion
            // drives it when there is one (0x206), else the stick projected
            // on the surface at climb_speed.
            const auto n = *wall_normal;
            const auto toward = scaled(n,-1);
            Point shift = input.surface_stick ? surface_stick(input,n) : offset(move,n,-dot(move,n));
            shift = scaled(shift,climb_speed*seconds);
            if (input.root_motion) shift = offset(*input.root_motion,n,-dot(*input.root_motion,n));
            crawl_delta = shift;
            if (dot(shift,shift) > 1e-10f) crawl_heading = normalized(shift);
            air_jump_available = true;
            momentum = {};
            vertical_speed = 0;
            grounded = false;
            const auto next = offset(position,shift,1);
            if (const auto hit = cast(surface,offset(next,n,0.2f),toward,0.2f+kCrawlGap+0.4f); hit && hit->crawlable) {
                wall_normal = hit->normal;
                const auto from = position;
                position = crawl_contact(offset(offset(next,n,0.2f),toward,hit->distance),hit->normal);
                keep_out(surface,*this,from,input.venom);
                crawl_moved = subtract(position,from);
                climb_distance = std::sqrt(dot(shift,shift));
                return;
            }
            // The surface ends under the step and no transition took it:
            // compute_curr_ground_plane(1, 2.5) (0x47DA02) finds no plane, nor
            // does it take one that cannot be crawled on (0x698B31), so
            // +0x98 stays below 1e-4 and the crawl posts 0x48 (0x47DA3A), the
            // fall. INFERENCE: this controller's probe stands in for that plane.
            let_go(*this,input);
            crawl_delta = {};
            vertical_speed = 0;
            if (input.jump_profile) retail_launch(*this,*input.jump_profile,jump::JumpType::Fall,{{},n,forward});
            return;
        }
        // From the run state (0x6A6B3D) the stick must be pushed (0x6A6B35) and
        // the hero, not the camera, must face the wall (0x6A6BCB).
        const bool from_run = !was_crawling && grounded && input.action_done.has_value();
        // From the air, get_closest_corner 0x6A5CF0: request 2 (0x6A5EFD) wants
        // the surface ahead of him, over or under him; the wall super jumps ask
        // 3 (0x449E50, 0x6A6112), any. The jumps off one wait 0.3 s (0x6A6F56).
        if (!was_crawling && !grounded && input.floor_offset > 0 && input.jump_profile) {
            using J = jump::JumpType;
            const auto type = static_cast<J>(jump_type);
            const bool waits = profiled_jump && time_in_jump < 0.3f &&
                (type == J::OffWall || type == J::WallIdle || type == J::WallRun || type == J::WallCrawl);
            const auto grip = waits || !input.interruptable ? std::nullopt : air_grip(surface,origin(up,input.floor_offset),input.noncrawlable);
            const bool any = profiled_jump && (type == J::SuperJumpWall || type == J::InstantSuperJumpWall);
            if (grip && (any || (dot(actor_forward,grip->normal) < -0.1f && grip->normal[1] > -0.2f) ||
                         std::fabs(grip->normal[1]) > 0.8f)) {
                const auto n = grip->normal;
                wall_normal = n;
                const auto heading = offset(actor_forward,n,-dot(actor_forward,n));
                crawl_heading = dot(heading,heading) > 1e-4f ? normalized(heading) : up;
                crawl_delta = {};
                position = crawl_contact(grip->point,n);
                air_jump_available = true;
                web_anchor.reset();
                charged_leap = variable_jump = profiled_jump = grounded = false;
                momentum = {};
                vertical_speed = 0;
                return;
            }
        }
        const auto facing = from_run && dot(input.actor_forward,input.actor_forward) > 0.25f ? input.actor_forward : forward;
        auto direction = wall_normal ? scaled(*wall_normal,-1) : wall_flight() ? gravity_direction : facing;
        auto wall = from_run || (!was_crawling && !grounded && input.jump_profile) ? std::nullopt : cast_crawl_face(surface,offset(position,up,wall_probe),direction,0.85f);
        if (from_run && input.interruptable && dot(move,move) > 1e-4f) {
            wall = run_wall(surface,position,facing,direction);
            direction = wall ? direction : facing;
        }
        als_params::CrawlParamsRecord onto;
        if (wall && !was_crawling && grounded && input.action_done && std::fabs(wall->normal[1]) < 0.25f &&
            als_params::crawl_run_to_wall({wall->normal,0,facing,offset(offset(position,up,wall_probe),direction,wall->distance),
                                           wall->normal,input.venom},onto)) {
            // 0x6A6900 from the run state: Crawl_Transition with a type 6
            // record. Its clip starts standing; 0x1F7 homes to the wall less
            // record +0x28, projected off the actor's y (0x4A81D5, 0x4A8228),
            // and 0x45A4C0 ends with set_po(old y, wall normal) at the pelvis.
            // run_wall is the closest corner and already checked its +0x80.
            Ledge l;
            l.record = onto;
            l.forward = facing;
            l.resume_normal = wall->normal;
            l.resume_forward = up;
            l.from_ground = true;
            const auto rel = subtract(offset(onto.field_1c,wall->normal,onto.field_28),position);
            l.target = offset(position,offset(rel,up,-dot(rel,up)),1);
            l.landing = offset(offset(position,up,wall_probe),direction,wall->distance);
            ledge = std::move(l);
            wall_normal = up;
            crawl_delta = {};
            air_jump_available = true;
            charged_leap = variable_jump = profiled_jump = grounded = false;
            momentum = {};
            vertical_speed = 0;
            return;
        }
        // INFERENCE: a jump that is moving off the surface does not grab it
        // again (0x6A6D52 asks get_closest_corner 0x6A5CF0 with request 2,
        // whose contact test is not traced).
        const bool leaving = wall && !was_crawling && !grounded && profiled_jump &&
            dot(Point{momentum[0],vertical_speed,momentum[2]},wall->normal) > 0.5f;
        if (wall && !leaving && !from_run) {
            wall_normal = wall->normal;
            air_jump_available = true;
            web_anchor.reset();
            charged_leap = variable_jump = profiled_jump = false;
            momentum = {};
            vertical_speed = 0;
            grounded = false;
            const auto toward = scaled(*wall_normal,-1);
            const auto along = normalized(cross(normalized(cross(up,toward)),*wall_normal));
            const auto contact = crawl_contact(offset(offset(position,up,wall_probe),direction,wall->distance),*wall_normal);
            // Retail: the crawl mocomp (0x206) moves the hero by the crawl
            // clip's root motion along its heading on the wall; the native
            // fallback moves at climb_speed along the crawl stick.
            Point shift = scaled(surface_stick(input,*wall_normal),climb_speed*seconds);
            float rise = dot(move,forward);
            if (input.root_motion) {
                const auto& r = *input.root_motion;
                shift = offset(r,*wall_normal,-dot(r,*wall_normal));
                const float length = std::sqrt(dot(shift,shift));
                rise = length > 1e-6f ? dot(shift,along)/length : 0.0f;
            }
            // The animated frame delta the next exterior check gates on (the
            // clip's, not what collision let through).
            crawl_delta = shift;
            const auto next = offset(contact,shift,1);
            const auto probe = std::fabs((*wall_normal)[1]) < 0.25f ? offset(next,up,wall_probe) : next;
            const auto next_wall = cast_crawl_face(surface,probe,toward,0.55f);
            if (next_wall && !next_wall->crawlable && input.jump_profile) {
                const auto n = *wall_normal;  // 0x698B31, then the fall of 0x47DA3A
                let_go(*this,input);
                crawl_delta = {};
                retail_launch(*this,*input.jump_profile,jump::JumpType::Fall,{{},n,forward});
                return;
            }
            if (next_wall) {
                const auto from = position;
                position = crawl_contact(offset(probe,toward,next_wall->distance),next_wall->normal);
                keep_out(surface,*this,from,input.venom);
                crawl_moved = subtract(position,from);
                wall_normal = next_wall->normal;
                // The distance travelled in the old wall plane.
                const auto moved = subtract(position,contact);
                const auto planar = offset(moved,toward,-dot(moved,toward));
                climb_distance = std::copysign(std::sqrt(dot(planar,planar)),rise < 0 ? -1.0f : 1.0f);
            } else if (rise > 0.05f) {
                // The top: the Crawl_Transition starts from the exterior
                // check above; until it does, keep crawling to the edge.
                if (cast(surface,offset(next,up,0.3f),toward,0.4f,true)) {
                    // Keep crawling to the physical edge when there is no
                    // walkable top. The lost contact then releases the crawl.
                    crawl_moved = subtract(next,position);
                    position = next;
                }
                if (!ledge && !cast(surface,offset(position,up,wall_probe),toward,0.55f,true)) {
                    if (input.jump_profile) {
                        // Jump type 5, jump_wall_release (PC 0x459F94 -> 0x459630).
                        // NATIVE: retail falls from a lost surface (message
                        // 0x48); this keeps the hero clear of the wall top.
                        profiled_jump = false;
                        retail_launch(*this,*input.jump_profile,jump::JumpType::WallRelease,
                                      {move,up,forward,*wall_normal});
                    } else {
                        momentum = scaled(*wall_normal,1.6f);
                        vertical_speed = 1.6f;
                    }
                    let_go(*this,input);
                }
            }
            return;
        }
    }
    const bool wall_jump = wall_normal && (input.jump || web_jump);
    if (wall_jump && !input.jump_profile) {
        momentum = scaled(*wall_normal, 5);
        vertical_speed = 5;
    }
    if (grounded || wall_jump) charged_leap = variable_jump = profiled_jump = false;
    if (wall_jump && input.jump_profile) {
        const auto n = *wall_normal;
        Point heading = dot(input.actor_forward,input.actor_forward) > 0.25f ? input.actor_forward
            : std::fabs(n[1]) > 0.25f ? crawl_heading : up;
        heading = normalized(offset(heading,n,-dot(heading,n)));
        const auto type = wall_jump_type(surface,input,web_jump,crawl_origin(input.venom),heading,n,move);
        // The stick of a wall super jump lies in the surface: types 17 and 18
        // use the ground launcher, whose stick is the controller's
        // (0x44AB80), mapped onto the wall as the crawl does.
        const bool on_wall = type == jump::JumpType::SuperJumpWall || type == jump::JumpType::InstantSuperJumpWall;
        const auto stick = on_wall ? surface_stick(input,n) : move;
        request_jump(*this,input,type,{stick,n,heading,n});
        if (on_wall || type == jump::JumpType::SuperJumpWallIdle) charged_leap = !wind_up;
        launched = true;
        if (wind_up) return;
    }
    wall_normal.reset();
    if (input.venom && input.jump_profile && input.jump_profile->allow_super_jump) {
        // Type 15, jump_super_jump_run (45/120): phase two is the ground
        // launcher (0x44AD40 with an upright actor). The native charge is gone.
        if (ability_pressed && grounded && !launched) {
            request_jump(*this,input,jump::JumpType::SuperJumpRun,{move,up,actor_forward});
            if (wind_up) return;
            charged_leap = true;
        }
    } else if (input.swing && input.swing->allow_swing && input.jump_profile) {
        // Retail: from the ground the web button is jump type 9 (to_swing,
        // Ground launcher); the swing attaches in the air (swing_state
        // activation 0x47DA60 + setup_new_web 0x4783B0).
        // swing_inode::is_eligible 0x4882C0 runs every frame of the run/jump
        // states: no_swing_timer += dt (0x4883FC), then with the web button
        // down find_best_anchor_point (0x488060). The proposal only counts
        // once no_swing_timer > 0.2 (0x44C157).
        // Repeat the search on the initial press too. This extra ground
        // check avoids playing Jump_To_Swing into empty sky. Do not keep
        // the proposal: the real cast has to be valid from its new position.
        swing.no_swing_timer += seconds;
        if ((web_pressed && grounded) || (input.ability && !grounded && swing.no_swing_timer > 0.2f)) {
            SwingAnchorQuery query;
            query.position = origin(up,input.floor_offset);
            query.forward = actor_forward;
            query.stick = move;
            // Without a chase camera (INFERENCE) the planar forward stands in.
            const auto& look = input.camera_look;
            query.camera_look = look[0] != 0 || look[1] != 0 || look[2] != 0 ? look : forward;
            query.velocity = {momentum[0],vertical_speed,momentum[2]};
            query.max_pull_length = grounded ? 15.0f : 10.0f;  // run vs jump, 0x488539
            // find_best_offset_anchor 0x486280 also asks the region entity
            // lists (0x52E870 -> region 0x522C40 -> anchor_query_visitor
            // 0x4901E0, entity flavors 0x19 / 0x1A) after the OBB faces.
            // VERIFIED empty in the shipped game: those flavors are mash
            // classes 20 (anchor) and 21 (line_anchor) of the table 0x95A5F0,
            // and none of the 618 packs stores either (test_web_zip). There
            // is no other source: when nothing qualifies there is no web.
            const auto anchor = find_swing_anchor(surface,query);
            if (grounded && anchor) {
                retail_launch(*this,*input.jump_profile,jump::JumpType::ToSwing,{move,up,forward});
            } else if (anchor) {
                position = swing.begin(query.position,query.velocity,*anchor,up,actor_forward);
                position = offset(position,up,-input.floor_offset);
                web_anchor = swing.pivot;
                web_length = swing.constraint;
                profiled_jump = false;
            }
        }
    }
    // Without the swing rows (no "Spidey" BASE_AI, loco_allow_swing 0: Parker,
    // VENOM) the web button does nothing: swing_inode::is_eligible reads
    // loco_allow_swing (0x958790) at 0x4882FC and returns false on 0
    // (0x488303 -> 0x488660). The former NATIVE tether (find_web_anchor, a
    // roof edge 5 m out, 13 m/s lift) had no retail counterpart and is gone.
    web_retry = input.ability ? std::max(0.0f,web_retry-seconds) : 0;
    if (!input.ability && !swing.attached) web_anchor.reset();
    const bool directional = dot(move,move) > 0.01f;
    // process_flying 0x469EF0: a jump press in the air is type 4 first (off a
    // wall within 2 of the hero, 0x69FAF0, with the stick into it), then the
    // double jump. Heroes with loco_allow_super_jump skip both (0x469F46).
    bool off_wall = false;
    if (input.jump && !started_grounded && !grounded && !wall_jump && !launched && !web_anchor &&
        input.jump_profile && !input.jump_profile->allow_super_jump &&
        input.jump_profile->off_wall_facing_arc > 0 && off_wall_eligible(*this)) {
        // The actor origin plus half its render scale (vtable +0x1D4, 1).
        const auto near = nearest_wall(surface,offset(origin(up,input.floor_offset),up,0.5f),2.0f,input.noncrawlable);
        const float arc = input.jump_profile->off_wall_facing_arc*3.14159265f/180;
        if (near && dot(move,near->normal) <= -std::cos(arc*0.5f)) {  // 0x6A6309
            request_jump(*this,input,jump::JumpType::OffWall,{move,up,actor_forward,near->normal});
            off_wall = launched = true;
            variable_jump = !wind_up;
            if (wind_up) return;
        }
    }
    const auto launch = [&](float height,float distance) {
        // SOURCE_CODE: PC calculate_force_vector derives the horizontal
        // component from the distance and the airtime of the vertical component.
        // The force uses the physics multiplier in effect at take-off: the
        // normal one after a ground activation, the running phase value in the
        // air. PC 0x4599C0 then seeds jump_gravity_initial for apply_jets.
        // PC 0x44ABC2: the force direction is the stick vector with its
        // magnitude. INFERENCE: the scale returned by vtable +0x4C is 1.
        // PC 0x459DF8 / 0x459E8E: jump types 1, 2 and 3 use scale 1.0
        // (0x91F6F4), and frame_advance_jump_type_specifics enables air
        // control on their first frame (0x469EA3).
        (void)height;
        (void)distance;
        retail_launch(*this,*input.jump_profile,jump::JumpType::Run,{move,up,forward});
    };
    if (input.jump && grounded && !launched) {
        // PC_EXE: jump_params (0x958CD0) has no standing ground jump; index 1,
        // jump_run_height/distance, is the ground jump. A standing jump keeps
        // the height and has no horizontal travel.
        if (input.jump_profile)
            launch(input.jump_profile->run_height,directional ? input.jump_profile->run_distance : 0.0f);
        else vertical_speed = 7.2f;  // NATIVE: no BASE_AI jump rows
        jump_launch_speed = vertical_speed;
        charged_leap = false;
        // Retail tutorial text 57 (S02): holding the jump button longer makes
        // Peter jump higher. The PC mechanism is the jump_mario brake below.
        variable_jump = true;
        grounded = false;
    } else if (!input.venom && input.jump && !started_grounded && !wall_jump && !off_wall && !launched &&
               !web_anchor &&
               // Only the type of the jump he is in says no (0x449D90): out of
               // a swing he has another one, whatever he did before it.
               (input.jump_profile && profiled_jump
                    ? jump::can_double_jump(static_cast<jump::JumpType>(jump_type),air_control_on,time_in_jump)
                    : air_jump_available)) {
        // PC process_flying (0x469EF0): type 3 with a neutral stick, else 2.
        air_jump_available = false;
        air_jump_fired = true;
        if (input.jump_profile) {
            retail_launch(*this,*input.jump_profile,jump::double_jump_type(!directional),
                          {move,up,directional ? normalized(move) : forward});
        } else {
            vertical_speed = 7.8f;
            const auto heading = directional ? normalized(move) : forward;
            momentum = offset(momentum,heading,std::max(0.0f,5.0f-dot(momentum,heading)));
        }
    }
    // PC 0x458B46..0x458BA8: types 1, 2, 3, 4, 6, 7, 8 and 19 test the jump
    // button (7), types 15..18 the super-jump button (12).
    const bool super_button = profiled_jump &&
        jump::jump_type_traits(static_cast<jump::JumpType>(jump_type)).release_button == jump::ReleaseButton::SuperJump;
    if (variable_jump && !(super_button ? input.ability : input.jump_held)) {
        jump_released = true;  // PC 0x458BEC: sticky until the next initiate.
        variable_jump = false;
    }
    if (jump_released && profiled_jump && input.jump_profile &&
        vertical_speed > -input.jump_profile->mario_peak) {
        // PC 0x458C82..0x458CDE.
        vertical_speed -= input.jump_profile->mario_power*seconds;
        momentum[0] -= momentum[0]*0.5f*seconds;
        momentum[2] -= momentum[2]*0.5f*seconds;
    }
    static const JumpProfile kPcDefaults{};
    const auto& physics = input.jump_profile ? *input.jump_profile : kPcDefaults;
    if (web_anchor) {
        // Native swing push (the retail swing_state is not ported yet). Its
        // speed is bounded by the retail swing air resistance below, which
        // replaces an invented 24 m/s cap.
        momentum = offset(momentum,move,9*seconds);
        apply_air_drag(*this,swing_drag(physics),seconds);
    }
    const bool retail_air = profiled_jump && !grounded && !web_anchor && input.jump_profile;
    if (wall_flight() && input.jump_profile) {
        // 0x469B96..0x469C1F: once the hero is back at the height it left the
        // wall with, falls toward it, or 0.75 s (0x91F748) have passed, the
        // jump becomes type 0 and gravity turns to world down over 0.5 s.
        const Point velocity{momentum[0],vertical_speed,momentum[2]};
        if (dot(subtract(position,launch_origin),launch_up) < 0 || dot(velocity,launch_up) < 0 || time_in_jump > 0.75f) {
            jump_type = static_cast<std::uint8_t>(jump::JumpType::Fall);
            jump_released = true;
            gravity_from = gravity_direction;
            gravity_turn = 0.5f;
        }
    }
    if (gravity_turn > 0) {
        gravity_turn = std::max(0.0f,gravity_turn-seconds);
        const float t = 1-gravity_turn/0.5f;
        gravity_direction = offset(scaled(gravity_from,1-t),Point{0,-1,0},t);
        const float size = std::sqrt(dot(gravity_direction,gravity_direction));
        gravity_direction = size > 1e-3f ? scaled(gravity_direction,1/size) : Point{0,-1,0};
    }
    if (grounded || web_anchor || !profiled_jump) {
        gravity_direction = {0,-1,0};
        gravity_turn = 0;
    }
    // INFERENCE: apply_jets works in the plane gravity leaves free; while it
    // pulls toward a wall the stick has no jets here.
    if (retail_air && !wall_flight()) apply_jets_horizontal(*this,move,*input.jump_profile,seconds);
    const bool coasting = !grounded && std::hypot(momentum[0],momentum[2]) > 2.5f;
    auto drive = web_anchor || retail_air ? momentum : offset(momentum,move,coasting ? 2.5f : 6.0f);
    // Retail ground locomotion: the walk / run clip's root motion through the
    // 0x20A mocomp (see TraversalInput::root_motion), no stick speed and no
    // separate acceleration code.
    if (grounded && !web_anchor && !retail_air && input.root_motion) {
        const auto& r = *input.root_motion;
        drive = {momentum[0]+r[0]/seconds,momentum[1],momentum[2]+r[2]/seconds};
    }
    float gravity = kGravity;
    if (web_anchor)
        gravity = input.jump_profile ? input.jump_profile->gravity*input.jump_profile->swing : kSwingGravity;
    else if (profiled_jump && input.jump_profile) {
        const auto& profile = *input.jump_profile;
        // PC 0x459B70 seeds the multiplier. PC 0x45958F switches to
        // peak once velocity becomes negative and ramps upward toward fall.
        const float rising = -dot(Point{momentum[0],vertical_speed,momentum[2]},gravity_direction);
        if (!passed_jump_apex && rising < 0) {
            jump_gravity_multiplier = profile.peak;
            passed_jump_apex = true;
        }
        if (passed_jump_apex && jump_gravity_multiplier < profile.fall)
            jump_gravity_multiplier = std::min(profile.fall,jump_gravity_multiplier+profile.gravity_rate*seconds);
        gravity = profile.gravity*jump_gravity_multiplier;
        // The horizontal share of a gravity that pulls toward a wall.
        const Point pull{gravity_direction[0]*gravity*seconds,0,gravity_direction[2]*gravity*seconds};
        momentum = offset(momentum,pull,1);
        drive = offset(drive,pull,1);
        gravity *= -gravity_direction[1];
    }
    if (grounded && !web_anchor && !retail_air && input.floor_offset > 0 && vertical_speed <= 0) {
        // On his feet: the capsule and the standing test (foot_capsule.h).
        grounded = walk_foot_capsule(surface,foot_capsule(input.venom,input.floor_offset,ground_normal_y <= kFlatGround),
                                     input.floor_offset,position,scaled(drive,seconds),seconds,&momentum,&ground_normal_y);
        if (input.support && (!grounded || position[1] < *input.support)) {
            position[1] = *input.support;
            grounded = true;
        }
        vertical_speed = 0;
        if (grounded) air_jump_available = true;
    } else {
        slide_horizontal(surface,position,scaled(drive,seconds),&momentum,nullptr,body_radius);
        if (!grounded && !web_anchor) apply_air_drag(*this,normal_drag(physics),seconds);
        integrate_height(surface,*this,seconds,gravity,landing_probe);
    }
    if (started_grounded && !grounded && !profiled_jump && !web_anchor && input.jump_profile) {
        // Off an edge. The clip's step gave him no velocity of his own
        // (0x4D1A30 below) and jump_state starts with type 0 (0x469951, category
        // Jump_In_Air): jump_fall_height / _distance and 0.4 of the air control.
        momentum = {};
        retail_launch(*this,*input.jump_profile,jump::JumpType::Fall,{move,up,forward});
    }
    if (profiled_jump && !grounded) {
        time_in_jump += seconds;
        if (air_control_pending) air_control_on = true;
        air_control_pending = false;
    }
    if (grounded) air_control_on = air_control_pending = false;
    if (web_anchor) {
        const auto hand = offset(position,up,kWebHandHeight);
        if (!line_clear(surface,hand,*web_anchor)) {
            web_anchor.reset();
            return;
        }
        const auto rope = subtract(hand,*web_anchor);
        const float length = std::sqrt(dot(rope, rope));
        if (length > web_length) {
            const auto radial = scaled(rope,1/length);
            const auto limited = offset(position,radial,web_length-length);
            if (line_clear(surface,offset(position,up,0.06f),offset(limited,up,0.06f)) &&
                line_clear(surface,offset(position,up,1.55f),offset(limited,up,1.55f))) {
                if (limited[1] > position[1]+1e-4f) grounded = false;
                position = limited;
            }
            Point velocity{momentum[0],vertical_speed,momentum[2]};
            velocity = offset(velocity,radial,-std::max(0.0f,dot(velocity,radial)));
            momentum = {velocity[0],0,velocity[2]};
            vertical_speed = velocity[1];
        }
    }
    // A standing actor has no horizontal velocity of its own: 0x4D1A30, run
    // every world frame (0x5584BD), zeroes x and z while physical_interface
    // +0x184 (standing) is set. The clip's root motion is what moves it.
    if (grounded && !web_anchor) momentum = {};
}

}  // namespace openusm::world

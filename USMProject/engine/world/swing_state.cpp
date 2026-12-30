#include "world/swing_state.h"
#include "world/als_params.h"
#include "world/walk_controller.h"
#include "world/web_zip.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>

namespace openusm::world {
namespace {

constexpr float kSampleTime = 1.0f / 30.0f;          // 0x87E6D8
constexpr float kSampleEpsilon = 0.0005f;            // 0x888ED4
constexpr float kMinimumWebLength = 5.0f;            // 0x91F41C
constexpr float kActivationRise = 0.2f;              // 0x91F484 (swing_up)
constexpr float kBreakLength = 5.0f;                 // 0x9585BC, set from 0x91F41C at 0x84A0F0
constexpr float kStickLength = 10.0f;                // 0x91F468
constexpr float kCancelAngleDegrees = 120.0f;        // 0x91F764
constexpr float kHorizontalThrust = 20.0f;           // 0x91F458
constexpr float kThrustSpeedLimit = 15.0f;           // 0x87E728
constexpr float kGroundProbe = 15.0f;                // 0x87E728
constexpr float kPi = 3.14159265358979f;

Point add(const Point& a, const Point& b) { return {a[0]+b[0],a[1]+b[1],a[2]+b[2]}; }
Point sub(const Point& a, const Point& b) { return {a[0]-b[0],a[1]-b[1],a[2]-b[2]}; }
Point mul(const Point& a, float s) { return {a[0]*s,a[1]*s,a[2]*s}; }
float dot3(const Point& a, const Point& b) { return a[0]*b[0]+a[1]*b[1]+a[2]*b[2]; }
Point cross3(const Point& a, const Point& b) {
    return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};
}
// vector3d::normalize as used throughout the swing code: unchanged when the
// squared length is not above 1e-10 (0x86F854).
Point normalize_or_keep(const Point& v) {
    const float l2 = dot3(v,v);
    if (!(l2 > 1e-10f)) return v;
    return mul(v,1.0f/std::sqrt(l2));
}

// ---- anchor search constants -------------------------------------------
constexpr double kDegToRad = 3.14159265358979323846/180.0;
// Statics initialised at startup (the 0x84A0C0 family): 40.01 and 50.01
// degrees in radians, cos/sin of 40.01, cos of 30.01.
const float kSweetAngleLow = static_cast<float>(40.01*kDegToRad);    // 0x9585F4
const float kSweetAngleHigh = static_cast<float>(50.01*kDegToRad);   // 0x958360
const float kSin4001 = static_cast<float>(std::sin(40.01*kDegToRad));  // 0x958368
const float kCos3001 = static_cast<float>(std::cos(30.01*kDegToRad));  // 0x958108
constexpr float kSweetSpeedRange = 20.01f;    // 0x91F438
constexpr float kSweetLengthFar = 55.0f;      // 0x91F430, 0x91F434
constexpr float kSweetLengthUp = 35.0f;       // 0x91F42C
constexpr float kSweetLengthNoStick = 30.01f; // 0x91F428
constexpr float kSweetHeadroom = 2.0f;        // 0x87EB70
constexpr float kSweetFloor = 1.5f;           // 0x87E708
constexpr float kSweetLengthScale = 0.7f;     // 0x87EEDC
constexpr float kMinDistance2 = 81.18010711669922f;   // 0x91F420
constexpr float kMaxDistance2 = 5626.50048828125f;    // 0x91F424
constexpr float kOffsetSearchCap = 25.0f;     // 0x87F1BC (also the voxel grid half size)
constexpr float kGroundProbeDown = 15.0f;     // 0x87E728
constexpr float kGroundRefLift = 1.0f;        // 0x86F840
constexpr float kQueryFloorLift = 5.0f;       // 0x871BD8
constexpr float kWallNormalLimit = 0.5f;      // 0x870D44
constexpr float kWallOffset = 5.0f;           // 0x871BD8
constexpr float kDropNormalLift = 0.2f;       // 0x871BD4
constexpr float kLineOfSightBack = 0.01f;     // 0x870F1C
constexpr float kTargetHeadroom = 3.0f;       // 0x91F7B8
constexpr std::size_t kFirstChecked = 20;     // 0x486C9F (0x14)
constexpr std::size_t kAnchorTrimAt = 99;     // 0x490150 (0x63)
constexpr std::size_t kAnchorKeep = 50;       // 0x4901A5 (0x32)
constexpr int kGridCells = 32;                // 0x87EF08

float clamp_unit(float v) { return v < -1.0f ? -1.0f : (v > 1.0f ? 1.0f : v); }

// Ericson, closest point on a triangle to a point.
Point closest_on_triangle(const Triangle& t, const Point& p) {
    const auto& a = t[0];
    const auto& b = t[1];
    const auto& c = t[2];
    const auto ab = sub(b,a), ac = sub(c,a), ap = sub(p,a);
    const float d1 = dot3(ab,ap), d2 = dot3(ac,ap);
    if (d1 <= 0 && d2 <= 0) return a;
    const auto bp = sub(p,b);
    const float d3 = dot3(ab,bp), d4 = dot3(ac,bp);
    if (d3 >= 0 && d4 <= d3) return b;
    const float vc = d1*d4-d3*d2;
    if (vc <= 0 && d1 >= 0 && d3 <= 0) return add(a,mul(ab,d1/(d1-d3)));
    const auto cp = sub(p,c);
    const float d5 = dot3(ab,cp), d6 = dot3(ac,cp);
    if (d6 >= 0 && d5 <= d6) return c;
    const float vb = d5*d2-d1*d6;
    if (vb <= 0 && d2 >= 0 && d6 <= 0) return add(a,mul(ac,d2/(d2-d6)));
    const float va = d3*d6-d5*d4;
    if (va <= 0 && (d4-d3) >= 0 && (d5-d6) >= 0)
        return add(b,mul(sub(c,b),(d4-d3)/((d4-d3)+(d5-d6))));
    const float denom = 1.0f/(va+vb+vc);
    return add(a,add(mul(ab,vb*denom),mul(ac,vc*denom)));
}

// The occupancy grid of find_best_offset_anchor: 32^3 cells over the sweet
// spot +- 25 (0x48DCE0). is_occupied_if_not_occupy (0x48CEB0) covers the
// floor..ceil cell range of the point on each axis (clamped to 0..31,
// 0x48CD70); any set cell reports occupied, otherwise the cells are set.
// INFERENCE: x is the outer word index, z the inner one, y the bit; the
// order only changes which cells a failing test has already set.
struct AnchorGrid {
    Point min{};
    float scale = 0;  // 32 / 50
    std::array<std::uint32_t, kGridCells*kGridCells> words{};

    bool occupied_or_occupy(const Point& p) {
        int lo[3], hi[3];
        for (std::size_t i = 0; i < 3; ++i) {
            const float f = (p[i]-min[i])*scale;
            lo[i] = std::clamp(static_cast<int>(std::floor(f)),0,kGridCells-1);
            hi[i] = std::clamp(static_cast<int>(std::ceil(f)),0,kGridCells-1);
        }
        const std::uint32_t mask = (1u << lo[1]) | (1u << hi[1]);
        for (int x = lo[0]; x <= hi[0]; ++x)
            for (int z = lo[2]; z <= hi[2]; ++z) {
                auto& word = words[static_cast<std::size_t>(x*kGridCells+z)];
                if (word & mask) return true;
                word |= mask;
            }
        return false;
    }
};

struct AnchorEntry {
    Point point{}, normal{}, visual{};
    float score = 0;
};

bool by_score(const AnchorEntry& a, const AnchorEntry& b) { return a.score < b.score; }  // 0x451CD0

// The finder fields find_best_offset_anchor and accept_swing_point read
// (swing_anchor_finder ctor 0x451C80).
struct AnchorFinder {
    float min_distance2 = kMinDistance2;           // +0x0C
    float max_distance2 = kMaxDistance2;           // +0x10
    float min_height = std::sqrt(kMinDistance2);   // +0x14 = 9.01
    float max_pull = std::sqrt(kMaxDistance2);     // +0x20, replaced by the pull length
};

// accept_swing_point (0x464590). `ground_ref` is the finder's a5.
std::optional<float> accept_swing_point(CollisionSurface surface, const AnchorFinder& f,
                                        const SwingSweetCone& cone, const Point& actor,
                                        float ground_ref, const AnchorEntry& e) {
    if (!swing_cone_contains(cone,e.point)) return std::nullopt;
    const auto reach = sub(e.point,actor);
    const float d2 = dot3(reach,reach);
    if (!(d2 > f.min_distance2) || !(d2 < f.max_distance2)) return std::nullopt;
    if (!(ground_ref+f.min_height < e.point[1])) return std::nullopt;
    const auto lift = mul(e.normal,kDropNormalLift);
    const auto from = add(e.point,lift);
    const auto to = add(Point{e.point[0],ground_ref,e.point[2]},lift);
    float height = 0;
    if (const auto hit = scene_contact(surface,from,to)) {
        height = e.point[1]-hit->point[1];
        if (!(height >= f.min_height)) return std::nullopt;
    } else {
        height = e.point[1]-ground_ref;
        if (!(height > f.min_height)) return std::nullopt;
    }
    if (std::sqrt(d2)-height > f.max_pull) return std::nullopt;
    // 0x451B40: the segment from the actor to the point, pulled back 0.01
    // toward the actor, must be clear.
    const float d = std::sqrt(d2);
    const auto end = d > 0 ? sub(e.point,mul(reach,kLineOfSightBack/d)) : e.point;
    if (!line_clear(surface,actor,end)) return std::nullopt;
    return height;
}

}  // namespace

SwingSweetSpot swing_sweet_spot(const Point& stick, const Point& camera_look, const Point& actor_forward,
                                const Point& velocity, float actor_height) noexcept {
    // PC 0x46AB90.
    SwingSweetSpot out;
    const Point look = normalize_or_keep(camera_look);
    Point dir = stick;
    if (!(std::sqrt(dot3(stick,stick)) >= 1e-4f)) dir = actor_forward;  // 0x46AC42 (0x8711FC)
    out.direction = dir;
    const float dir_length = std::sqrt(dot3(dir,dir));
    out.stick_neutral = !(dir_length > 0.01f);                         // 0x46ACDC (0x870F1C)
    float angle = 0;
    if (!out.stick_neutral) {
        const auto a1 = mul(dir,1.0f/dir_length);
        float alpha = std::acos(clamp_unit(dot3(a1,look)));
        if (alpha > 1.5707963705062866f) alpha = 3.1415927410125732f-alpha;   // 0x87EB28, 0x87E604
        alpha = std::clamp(alpha*0.6366197466850281f,0.0f,1.0f);             // 0x87EEE0
        const float up_weight = 1.0f-(1.0f-alpha)*(1.0f-alpha);
        const float xz = std::sqrt(velocity[0]*velocity[0]+velocity[2]*velocity[2]);
        const float speed = std::min(xz/kSweetSpeedRange,1.0f);
        const float flat_weight = 1.0f-up_weight;
        out.length = ((1.0f-speed)*kSweetLengthFar+kSweetLengthFar*speed)*flat_weight+kSweetLengthUp*up_weight;
        angle = flat_weight*kSweetAngleLow+kSweetAngleHigh*up_weight;
    } else {
        out.length = kSweetLengthNoStick;
        angle = std::asin(clamp_unit(kSin4001));  // 0x48A680
        if (!(angle >= 0)) angle = 0;
    }
    // 0x46AEDB..0x46B13B: keep the rope clear of y = 1.5 (world height; the
    // ground level found under the sweet spot is discarded at 0x46B006).
    const float base = actor_height+kSweetHeadroom;
    const float s = std::sin(angle);
    for (int pass = 0;; ++pass) {
        const float bottom = s*out.length+base-out.length;
        if (bottom >= kSweetFloor) break;
        if (pass == 0) {
            float length = (kSweetFloor-base)/(s-1.0f)*kSweetLengthScale;
            if (!(length >= kSweetLengthUp)) length = kSweetLengthUp;
            else if (length > kSweetLengthFar) length = kSweetLengthFar;
            out.length = length;
            continue;
        }
        float a = std::asin(clamp_unit((out.length+kSweetFloor-base)/out.length));
        if (a > kSweetAngleHigh) a = kSweetAngleHigh;
        else if (!(a >= kSweetAngleLow)) a = kSweetAngleLow;
        angle = a;
        break;
    }
    out.angle = angle;
    return out;
}

SwingSweetCone swing_sweet_cone(float cos_angle, float sin_angle, float length, const Point& position,
                                const Point& actor_forward, const Point& direction) noexcept {
    // PC 0x451D20 (offset ZEROVEC).
    SwingSweetCone cone;
    cone.position = position;
    const float h = std::sqrt(direction[0]*direction[0]+direction[2]*direction[2]);
    Point flat = h >= 0.2f ? Point{direction[0]/h,0,direction[2]/h}
                           : Point{actor_forward[0],0,actor_forward[2]};  // not renormalised
    const auto toward = add(mul(flat,cos_angle),Point{0,sin_angle,0});
    cone.sweet_spot = add(position,mul(toward,length));
    cone.direction = normalize_or_keep(sub(cone.sweet_spot,position));
    cone.cos_limit = kCos3001;  // 0x48632D overwrites the ctor's cos(30 rad)
    return cone;
}

bool swing_cone_contains(const SwingSweetCone& cone, const Point& point) noexcept {
    // PC 0x451F00.
    return dot3(cone.direction,normalize_or_keep(sub(point,cone.position))) > cone.cos_limit;
}

std::optional<SwingAnchor> find_swing_anchor(CollisionSurface surface,
                                             const SwingAnchorQuery& query) {
    // find_best_anchor_point 0x488060 -> find_best_offset_anchor 0x486280.
    surface = surface.static_geometry();
    const auto sweet = swing_sweet_spot(query.stick,
                                        dot3(query.camera_look,query.camera_look) > 0 ? query.camera_look
                                                                                       : query.forward,
                                        query.forward,query.velocity,query.position[1]);
    AnchorFinder finder;
    finder.max_pull = query.max_pull_length;
    const auto cone = swing_sweet_cone(std::cos(sweet.angle),std::sin(sweet.angle),sweet.length,
                                       query.position,query.forward,sweet.direction);
    const auto& actor = query.position;
    const auto gap = sub(actor,cone.sweet_spot);
    const float half = std::min(std::sqrt(dot3(gap,gap)),kOffsetSearchCap);

    // Ground reference a5: 15 m down from the actor, then +1.
    float ground_ref = actor[1]-kGroundProbeDown;
    if (const auto hit = scene_contact(surface,actor,{actor[0],actor[1]-kGroundProbeDown,actor[2]}))
        ground_ref = hit->point[1];
    ground_ref += kGroundRefLift;

    AnchorGrid grid;
    grid.min = sub(cone.sweet_spot,{kOffsetSearchCap,kOffsetSearchCap,kOffsetSearchCap});
    grid.scale = static_cast<float>(kGridCells)/(2*kOffsetSearchCap);

    // Query box: sweet spot +- half, its floor raised to 5 m above the actor.
    Point box_min = sub(cone.sweet_spot,{half,half,half});
    const Point box_max = add(cone.sweet_spot,{half,half,half});
    box_min[1] = actor[1]+kQueryFloorLift;

    std::vector<AnchorEntry> entries;
    entries.reserve(kAnchorTrimAt+1);
    surface.visit(box_min[0],box_max[0],box_min[2],box_max[2],[&](const Triangle& t) {
        bool outside = false;
        for (std::size_t axis = 0; axis < 3 && !outside; ++axis)
            outside = std::max({t[0][axis],t[1][axis],t[2][axis]}) < box_min[axis] ||
                      std::min({t[0][axis],t[1][axis],t[2][axis]}) > box_max[axis];
        if (outside) return;
        auto normal = cross3(sub(t[1],t[0]),sub(t[2],t[0]));
        const float n2 = dot3(normal,normal);
        if (!(n2 > 1e-12f)) return;
        normal = mul(normal,1.0f/std::sqrt(n2));
        // INFERENCE: find_closest_point_on_visible_faces (0x5391F0) returns the
        // closest point on each OBB face the actor can see, i.e. faces whose
        // outward normal points at the actor. A soup triangle is one face with
        // the outward normal (b-a)x(c-a); two_sided_faces flips it instead.
        if (dot3(normal,sub(actor,t[0])) <= 0) {
            if (!query.two_sided_faces) return;
            normal = mul(normal,-1);
        }
        const auto surface_point = closest_on_triangle(t,cone.sweet_spot);
        AnchorEntry e;
        e.visual = surface_point;
        e.normal = normal;
        e.point = surface_point;
        if (normal[1] > -kWallNormalLimit && normal[1] < kWallNormalLimit)
            e.point = add(surface_point,mul(normal,kWallOffset));
        const auto from_sweet = sub(surface_point,cone.sweet_spot);
        e.score = dot3(from_sweet,from_sweet)*(2.0f-dot3(cone.direction,normalize_or_keep(from_sweet)));
        // add_anchor 0x4900B0.
        if (grid.occupied_or_occupy(e.point)) return;
        if (entries.size() >= kAnchorTrimAt) {
            std::stable_sort(entries.begin(),entries.end(),by_score);
            entries.resize(kAnchorKeep);
        }
        entries.push_back(e);
    });
    // INFERENCE: equal scores keep insertion order (retail sort 0x48FBB0 is
    // not stable; ties are not ordered by the data).
    std::stable_sort(entries.begin(),entries.end(),by_score);

    const auto take = [&](std::size_t i) -> std::optional<SwingAnchor> {
        const auto height = accept_swing_point(surface,finder,cone,actor,ground_ref,entries[i]);
        if (!height) return std::nullopt;
        SwingAnchor a;
        a.point = entries[i].point;
        a.normal = entries[i].normal;
        a.visual_point = entries[i].visual;
        a.search_position = actor;
        a.height = *height;
        a.best_distance = std::sqrt(entries[i].score);
        const auto reach = sub(a.point,actor);
        a.target_length = std::min(std::sqrt(dot3(reach,reach)),a.height-kTargetHeadroom);  // 0x4881A4
        return a;
    };
    for (std::size_t i = 0; i < entries.size() && i < kFirstChecked; ++i)
        if (auto a = take(i)) return a;
    for (std::size_t i = kFirstChecked; i < entries.size(); i += 2)
        if (auto a = take(i)) return a;
    return std::nullopt;
}

float swing_body_angle(const Point& body_forward, const Point& body_up) noexcept {
    // PC 0x44BC20 called from 0x44BCD0 with (z row, y row, -Y).
    float angle = std::acos(clamp_unit(-body_forward[1]));
    if (!(-body_up[1] < 0)) angle = -angle;
    constexpr float kTwoPi = 6.2831854820251465f;  // 0x91F4D4
    const float turns = angle/kTwoPi;
    return (turns-std::floor(turns))*kTwoPi;
}

void swing_activate_als_params(const SwingState& swing, als_params::FrameOutput& out) {
    // 0x47DD6F: swing_inode+0x80 * 57.2957763 (0x87E734).
    als_params::add_param(out,als_params::kSwingParam13,swing.anchor_angle_degrees);
}

void swing_frame_als_params(const SwingState& swing, als_params::FrameOutput& out) {
    // update_pendulums 0x45BFAA..0x45C016, then set_desired_params on layer 0.
    if (!swing.als_frame_valid) return;
    als_params::add_param(out,als_params::kSwingButtonHold,swing.swing_time);
    als_params::add_param(out,als_params::kSwingExitAngleA,swing.swing_angle*57.2957763f);
    als_params::add_param(out,12,swing.heading_change);
    als_params::add_param(out,als_params::kSpeed,swing.als_speed);
}

float web_line_extend(float& extension, float rope_length, float seconds, bool fast_swing) noexcept {
    // PC 0x477DDA..0x477EAA.
    if (!(extension < 1.0f)) return -1.0f;
    extension += (fast_swing ? 6.0f : 1.5f)*seconds;  // 0x87EBD4, 0x87E708
    return extension*rope_length;
}

float web_line_sag(float constraint, float hand_to_pivot) noexcept {
    // PC 0x4780C4..0x4780FC: 0.5 (0x870D44), 9 (0x87F024), 1/9 (0x87F020),
    // floor 0.01 (0x870F1C).
    const float sag = (constraint-hand_to_pivot-0.5f)*0.5f+(constraint-9.0f)*0.111111111f;
    return sag < 0.01f ? 0.0f : sag;
}

float swing_render_sag(const SwingState& swing, const Point& hand) noexcept {
    const auto rope = sub(hand,swing.pivot);
    return web_line_sag(swing.constraint,std::sqrt(dot3(rope,rope)));
}

void SwingSamplingWindow::push(float seconds, float value) {
    // PC 0x527040.
    if (reset) {
        reset = false;
        for (std::size_t i = 0; i < 30; ++i) samples[i] = {value*kSampleTime,kSampleTime};
    }
    float remaining = seconds;
    while (!(remaining < kSampleEpsilon)) {
        float room = kSampleTime-samples[current].time;
        if (room <= 0) {
            if (++current == end) current = 0;
            samples[current] = {0,0};
            room = kSampleTime;
        }
        const float take = remaining < room ? remaining : room;
        samples[current].value += value*take;
        samples[current].time += take;
        remaining -= take;
    }
}

float SwingSamplingWindow::average(float duration) const {
    // PC 0x51A0C0.
    if (reset) return 0;
    float left = duration > 1.0f ? 1.0f : duration;
    float sum = 0, weight = 0;
    std::size_t index = current;
    while (left > kSampleEpsilon) {
        const auto& sample = samples[index];
        const float take = sample.time <= left ? sample.time : left;
        sum += sample.value/sample.time*take;
        weight += take;
        left -= take;
        index = index == 0 ? end-1 : index-1;
    }
    return sum/weight;
}

SwingParams swing_params_for(std::string_view actor) {
    SwingParams params;
    // PCPACK_DIRECTORY: ULTIMATE_SPIDERMAN.PCPACK "Spidey" has loco_allow_swing 1;
    // PETER_PARKER/PETER_HOODED "Parker" and VENOM "VENOM" have 0.
    params.allow_swing = actor == "Spidey";
    return params;
}

float swing_ramp(float x, float x0, float x1, float y0, float y1) noexcept {
    // PC 0x48C0C0.
    if (x0 == x1) return y0;
    const float value = (x-x0)*(y1-y0)/(x1-x0)+y0;
    const float low = std::min(y0,y1), high = std::max(y0,y1);
    if (value < low) return low;
    if (value > high) return high;
    return value;
}

Point swing_constrain(const Point& candidate, const Point& pivot, float length, float lenience,
                      float seconds) noexcept {
    // PC 0x4DF7F0. The lenience scale is the world frame time
    // (g_world_ptr+0x170 = wds_time_manager+0x18, written by 0x51E7D0).
    const auto offset = sub(candidate,pivot);
    const float distance = std::sqrt(dot3(offset,offset));
    if (distance <= length) return candidate;
    const float blend = std::clamp(seconds*lenience,0.0f,1.0f);
    const float allowed = length+(distance-length)*blend;
    return add(pivot,mul(offset,allowed/distance));
}

SwingIntegration swing_integrate(const Point& position, const Point& velocity, const Point& impulse,
                                 const Point& gravity_step, bool constrained, const Point& pivot,
                                 float length, float lenience, float seconds) noexcept {
    // PC 0x4F8590. physical_interface+0x38 collects every increment, +0x44
    // half of the type-0 ones (0x4ED0DB, factor 0x870D44 = 0.5); the gravity
    // generator (0x534CE6) applies type 0.
    const auto half = mul(gravity_step,0.5f);
    const auto next_velocity = add(add(velocity,impulse),gravity_step);
    auto candidate = add(position,mul(sub(next_velocity,half),seconds));
    if (constrained) candidate = swing_constrain(candidate,pivot,length,lenience,seconds);
    SwingIntegration out{candidate,next_velocity};
    // 0x4F86E4: only above 1e-4 s (0x8711FC) is the velocity re-derived.
    if (seconds > 1e-4f) out.velocity = add(mul(sub(candidate,position),1.0f/seconds),half);
    return out;
}

float swing_max_anchor_distance(float actor_height) noexcept {
    // PC 0x44C1F0: swing_sweet_upper 25 (0x91F69C), max 72 (0x91F698),
    // min 30 (0x91F694), swing_sweet_lower 0x9591C0 has no writer (0).
    constexpr float upper = 25, lower = 0, farthest = 72, nearest = 30;
    if (!(actor_height < upper)) return farthest;
    if (actor_height < lower) return nearest;
    return (actor_height-lower)/(upper-lower)*(farthest-nearest)+nearest;
}

float swing_initial_length(float distance, float target_length) noexcept {
    // PC 0x47858D..0x4785D0: 0.75 (0x87EA34), 0.25 (0x87E6F0) and the 0.5
    // start_speed (0x91F760).
    if (!(distance > target_length)) return distance;
    return std::max(distance*0.75f+target_length*0.25f,distance-0.5f);
}

Point SwingState::begin(const Point& position, const Point& velocity, const Point& anchor,
                        const Point& search_position, float search_target_length,
                        const Point& actor_up, const Point& actor_forward) {
    attached = true;
    first_frame = true;          // 0x47DE3B returns before any update.
    web_fired = false;           // setup_new_web 0x4783CD
    web_broken = false;          // 0x4783D1
    since_collision = 100.0f;    // 0x4783D5
    contact.reset();
    contact_mode = 0;
    request = SwingRequest::None;
    swing_time = 0;              // _activate
    approach_mode = 1;           // is_eligible (0x4882C0) sets +0x3C = 1
    reel_target = -1.0f;         // 0x47877B
    target_length = search_target_length;  // 0x478442 (+0x2C <- 0x9580F8)
    swing_angle = previous_swing_angle = -1.0f;  // 0x4783E9..0x478408
    als_frame_valid = false;
    web_extension = 0;

    // Facing used for the anchor angle. The x row is up x forward: actor rows
    // are built by oldmath_po::set_po (0x5BD050: x = y x a, z = x x y), so
    // x = y x z for every orthonormal po it produces.
    Point forward = actor_forward;
    if (dot3(forward,forward) < 1e-8f) forward = {velocity[0],0,velocity[2]};
    if (dot3(forward,forward) < 1e-8f) forward = last_forward;
    forward = normalize_or_keep(forward);
    last_forward = forward;
    const auto up = dot3(actor_up,actor_up) > 1e-8f ? normalize_or_keep(actor_up) : Point{0,1,0};
    const auto right = normalize_or_keep(cross3(up,forward));
    body_up = up;
    body_forward = normalize_or_keep(cross3(right,up));

    // 0x47DC9C: direction to the anchor with y forced to 0.01, then the
    // signed angle between it and the velocity in the actor's xz frame
    // (0x4D0320 -> 0x4CCA80 -> 0x5038D0).
    auto to_anchor = sub(anchor,position);
    to_anchor[1] = 0.01f;
    to_anchor = normalize_or_keep(to_anchor);
    const float ax = -dot3(right,to_anchor), az = dot3(forward,to_anchor);
    const float vx = -dot3(right,velocity), vz = dot3(forward,velocity);
    const float cosine = vz*az+vx*ax, sine = vx*az-vz*ax;
    anchor_angle_degrees = std::abs(cosine)+std::abs(sine) == 0 ? 0.0f
        : std::atan2(sine,cosine)*180.0f/kPi;

    // setup_new_web: pivot at the anchor, length from the search position.
    pivot = anchor;
    // A bare point has no search result; the SwingAnchor overload replaces
    // this with the proposed visual point (0x9580E8).
    visual_point = anchor;
    const auto reach = sub(search_position,pivot);
    constraint = swing_initial_length(std::sqrt(dot3(reach,reach)),target_length);
    lenience = 0;  // The new line has not yet measured its own inclination.
    measured_length = constraint;
    pendulum_active = constraint >= 3.0f;  // 0x4785E6 (0x87EBC4)

    // 0x47DBDB: the actor rises 0.2 along its up row; swing_front
    // (0x958054) has no writer and stays 0.
    const auto raised = add(position,mul(up,kActivationRise));
    const auto line = sub(raised,pivot);
    initial_stretch = std::max(0.0f,std::sqrt(dot3(line,line))-constraint);
    return raised;
}

Point SwingState::begin(const Point& position, const Point& velocity, const SwingAnchor& anchor,
                        const Point& actor_up, const Point& actor_forward) {
    const auto moved = begin(position,velocity,anchor.point,anchor.search_position,anchor.target_length,
                             actor_up,actor_forward);
    // update_something_to_swing_to copies the proposed visual point
    // (0x9580E8); fire_new_web splats the web there (0x46B180).
    visual_point = anchor.visual_point;
    return moved;
}

const char* swing_request_category(SwingRequest request) noexcept {
    switch (request) {
    case SwingRequest::None: break;
    case SwingRequest::StickyHangLeft: return "Swing_Sticky_Hang_Left";
    case SwingRequest::StickyHangRight: return "Swing_Sticky_Hang_Right";
    case SwingRequest::PushOffLeft: return "Swing_Sticky_Hang_Left_Push_Off";
    case SwingRequest::PushOffRight: return "Swing_Sticky_Hang_Right_Push_Off";
    case SwingRequest::BounceLeft: return "Swing_Bounce_Left";
    case SwingRequest::BounceRight: return "Swing_Bounce_Right";
    case SwingRequest::ReelUp: return "Swing_Reel_Up";
    case SwingRequest::Swing: return "Swing";
    }
    return nullptr;
}

SwingRows swing_reorient(const Point& position, const Point& velocity, const Point& visual_point,
                         const Point& up, const Point& forward, float swing_time, float seconds) noexcept {
    // get_desired_up_facing 0x44BB80.
    Point want_up = sub(visual_point,position);
    want_up = dot3(want_up,want_up) >= 0.01f ? normalize_or_keep(want_up) : Point{0,1,0};
    const auto reject = [](const Point& v, const Point& n) {  // 0x444A60
        return sub(mul(v,dot3(n,n)),mul(n,dot3(n,v)));
    };
    Point want_forward = reject(velocity,want_up);
    if (dot3(want_forward,want_forward) < 1e-4f) want_forward = reject(forward,want_up);  // 0x44BF54
    want_forward = normalize_or_keep(want_forward);
    const float frame = swing_time < 1.0f ? swing_time*swing_time : 0.5f;  // 0x44BFBE
    const float t = 1-std::pow(1-frame,seconds*30.0f);
    const auto turned = web_zip::reorient(forward,up,want_forward,want_up,t);  // 0x495450
    SwingRows rows;
    rows.up = normalize_or_keep(turned.up);
    rows.forward = normalize_or_keep(reject(turned.forward,rows.up));
    // The actor keeps a frame when the two directions run parallel.
    if (!(dot3(rows.forward,rows.forward) > 0.5f) || !(dot3(rows.up,rows.up) > 0.5f)) return {up,forward};
    return rows;
}

float swing_contact_angle(const Point& normal, const Point& up, const Point& forward) noexcept {
    const auto right = cross3(up,forward);
    const float along_z = dot3(normal,forward), along_x = dot3(normal,right);
    float angle = 0;  // 0x48A720
    if (std::abs(along_z) >= 0.001f) angle = std::atan2(along_x,along_z);
    else if (std::abs(along_x) >= 0.001f) angle = along_x > 0 ? 0.5f*kPi : -0.5f*kPi;
    const float turns = angle/(2*kPi);
    return (turns-std::floor(turns))*360.0f;
}

void SwingState::end() {
    attached = false;
    contact.reset();
    pendulum_active = false;
    als_frame_valid = false;
    no_swing_timer = 0;  // swing state finalize 0x4844A8
}

SwingStepResult SwingState::step(const CollisionSurface* surface, const Point& position,
                                 const Point& velocity, const SwingInput& input,
                                 const SwingParams& params, float seconds) {
    SwingStepResult result{position,velocity};
    als_frame_valid = false;
    request = SwingRequest::None;
    const auto touched = std::exchange(contact,std::nullopt);
    if (!attached || !(seconds > 0)) return result;
    if (dot3(input.body_up,input.body_up) >= 1e-8f) body_up = normalize_or_keep(input.body_up);
    swing_time += seconds;  // swing_inode::frame_advance 0x488040
    Point current_velocity = velocity;
    Point impulse{};

    if (dot3(input.body_forward,input.body_forward) >= 1e-8f) body_forward = normalize_or_keep(input.body_forward);
    const Point forward = body_forward, up = body_up;  // the rows of this frame
    last_forward = forward;

    if (first_frame) {
        first_frame = false;
    } else {
        if (!web_fired && input.launch_signal) {
            // fire_new_web 0x478820.
            web_fired = true;
            result.web_fired = true;
            reel_target = -1.0f;  // 0x4789B0
            if (std::abs(anchor_angle_degrees) > kCancelAngleDegrees) {
                // 0x4789DC cancel_all_velocity, 0x478A19 set_velocity(-Y).
                current_velocity = {0,-1,0};
                result.velocity_cancelled = true;
            }
        }
        since_collision += seconds;  // 0x4779DC
        // update_mode_swinging 0x4779F6: hanging still on a wall.
        if (contact_mode == 1) {
            if (!(dot3(input.move,input.move) > 0.01f)) {  // 0x477DFF
                body_up = {0,1,0};
                const Point along{-hang_axis[0],0,-hang_axis[2]};
                if (dot3(along,along) > 1e-6f) body_forward = normalize_or_keep(along);
                result.position = contact_position;
                result.velocity = {};
                result.can_release = !(params.web_swing_timer > swing_time) &&
                                     (web_broken || !params.allow_swing || !input.web_held);
                return result;
            }
            if (input.sticky_hang_state) {
                request = hang_side >= 0 ? SwingRequest::PushOffLeft : SwingRequest::PushOffRight;  // 0x477A72
                current_velocity = mul(forward,5.0f);  // 0x477AC0
            } else {
                request = SwingRequest::Swing;  // 0x477AFF
                current_velocity = forward;
            }
            contact_mode = 0;
        }
        // 0x45C3C0: the wall touched last frame.
        if (touched && input.swing_category) {
            contact_mode = 0;
            since_collision = 0;
            contact_normal = touched->normal;
            contact_position = add(touched->point,mul(contact_normal,0.58f));  // 0x91F71C
            const float turn = swing_contact_angle(contact_normal,up,forward);
            const auto along = cross3(contact_normal,{0,1,0});
            hang_axis = dot3(along,along) > 1e-4f ? along : forward;  // 0x45C570
            hang_side = dot3(hang_axis,forward);
            if (hang_side >= 0) hang_axis = mul(hang_axis,-1);
            const float out = std::hypot(position[0]-pivot[0],position[2]-pivot[2]);
            const float pace = std::sqrt(dot3(current_velocity,current_velocity));
            if (out < 1.2f && pace < 10.0f) {  // 0x87EB80, 0x91F718
                request = hang_side >= 0 ? SwingRequest::StickyHangLeft : SwingRequest::StickyHangRight;
                contact_mode = 1;
            } else if (pace > 10.0f && turn >= 225 && turn <= 315) {
                request = SwingRequest::BounceLeft;
                contact_mode = 2;
            } else if (pace > 10.0f && turn >= 45 && turn <= 135) {
                request = SwingRequest::BounceRight;
                contact_mode = 2;
            }
        }
        // 0x477B64: before the web moves, applied by the mocomp afterwards.
        const auto next_rows = swing_reorient(position,current_velocity,visual_point,up,forward,swing_time,seconds);

        // clip_web 0x45AF30: a hit on the line from the actor to the pivot
        // closer than 5 m breaks the web, between 5 and 10 m the web wraps
        // around the hit (new pivot, length = distance to it).
        if (pendulum_active && surface) {
            if (const auto hit = scene_contact(*surface,position,pivot)) {
                const auto gap = sub(position,hit->point);
                const float gap2 = dot3(gap,gap);
                if (gap2 < kBreakLength*kBreakLength) {
                    web_broken = true;
                } else if (gap2 < kStickLength*kStickLength) {
                    pivot = hit->point;
                    constraint = std::sqrt(gap2);
                    initial_stretch = 0;
                    visual_point = pivot;
                }
            }
        }

        // update_pendulums 0x45B110.
        const auto rope = sub(pivot,position);
        const float length = std::sqrt(dot3(rope,rope));
        measured_length = length;
        const float vertical = length > 0 ? std::abs(rope[1]/length) : 0.0f;
        if (reel_target < 0) reel_target = measured_length;
        if (approach_mode == 1 && target_length+0.01f > reel_target) approach_mode = 2;
        if (approach_mode == 1 && reel_target > target_length+0.01f) {
            // Ground avoidance: 15 m probe below the actor (0x45B4DF).
            const float band = params.ground_avoidance_height_multiplier*target_length;
            float height = band+1e-4f;
            if (surface) {
                if (const auto ground = scene_contact(*surface,position,
                                                      {position[0],position[1]-kGroundProbe,position[2]}))
                    height = position[1]-ground->point[1];
            }
            float factor = 0;
            if (height <= 0) factor = 1;
            else if (height < band) factor = 1-height/band;
            const float pull = std::clamp(reel_target-target_length,0.1f,20.0f)*4.5f*seconds*factor;
            constraint -= pull;
            measured_length -= pull;
            if (reel_target > pull) reel_target -= pull;
        } else if (reel_target <= 0) {
            // 0x45B70B: the pivot eases toward the visual point (0.8/s).
            const float blend = seconds*0.8f;
            pivot = add(mul(pivot,1-blend),mul(visual_point,blend));
        } else if (vertical > 0.85f && reel_target*1.2f > measured_length) {
            reel_target = 0;
        }
        if (reel_target > length+0.1f) {
            reel_target = (reel_target+length)*0.5f;
            constraint = reel_target;
        }
        lenience = (1-vertical)*params.entry_smoothing*50.0f;  // 0x45B65E
        if (input.reel_out) {
            // Button 14: 11 (0x91F49C) inside reel_buttons_delay, else 10
            // (0x91F4A0), times 1.1 (0x87EB78).
            const float rate = input.reel_out_held < params.reel_buttons_delay ? 11.0f : 10.0f;
            // 1.1 is a double constant, so the product is formed in double.
            const float grow = static_cast<float>(static_cast<double>(rate*seconds)*1.1);
            constraint += grow;
            if (reel_target > 0) reel_target += grow;
        }
        if (input.reel_up && constraint > kMinimumWebLength) {
            const float rate = input.reel_up_held < params.reel_buttons_delay ? 11.0f : 10.0f;
            const float shrink = rate*seconds;
            constraint -= shrink;
            if (reel_target > 0) reel_target -= shrink;
            if (contact_mode != 3) request = SwingRequest::ReelUp;  // 0x45B9AC, every frame there
            contact_mode = 3;
        } else if (contact_mode == 3) {
            request = SwingRequest::Swing;  // 0x45BA49
            contact_mode = 0;
        }
        if (measured_length < kMinimumWebLength) {
            measured_length = kMinimumWebLength;
            constraint = kMinimumWebLength;
        }

        // 0x45BAB7: swing_inode+0x8C from the actor z and y rows; +0x88
        // takes it while negative.
        {
            Point als_up = input.als_up, als_forward = input.als_forward;
            if (dot3(als_up,als_up) < 1e-8f) als_up = up;
            if (dot3(als_forward,als_forward) < 1e-8f) als_forward = forward;
            swing_angle = swing_body_angle(normalize_or_keep(als_forward),normalize_or_keep(als_up));
            if (previous_swing_angle < 0) previous_swing_angle = swing_angle;
        }

        // Horizontal thrust (0x45BAA6..0x45BEAF).
        const float speed = std::sqrt(dot3(current_velocity,current_velocity));
        float lift = 1.0f;
        if (speed < kThrustSpeedLimit) lift = up[1] < 1e-4f ? 0.0f : up[1];
        const float thrust = lift*kHorizontalThrust;
        Point stick = input.move;
        if (!(dot3(stick,stick) > 0.01f)) {
            // 0x45BC81: initial boost along the facing, 0.6 fading to 0 over
            // 2 s (0x91F704, 0x91F700), outside the approach phase.
            if (approach_mode != 1) stick = mul(forward,swing_ramp(swing_time,0,2.0f,0.6f,0));
        } else {
            stick[1] = 0;
            stick = normalize_or_keep(stick);
        }
        if (dot3(stick,stick) > 0.01f) {
            Point toward{up[0]*constraint,0,up[2]*constraint};
            toward = dot3(toward,toward) < 1e-4f ? up : normalize_or_keep(toward);
            const float along = dot3(stick,toward);
            // forward 1.5 (0x91F490), back 0.5 (0x91F494), sideways 1.0 (0x91F498).
            float scale = along > 0 ? swing_ramp(along,0,1,1.0f,1.5f) : swing_ramp(along,0,-1,1.0f,0.5f);
            scale *= swing_ramp(target_length,15,60,1.0f,3.5f);
            auto force = mul(stick,seconds*thrust*scale);
            // 0x444A60 with the up row: up x (force x up).
            force = sub(mul(force,dot3(up,up)),mul(up,dot3(up,force)));
            impulse = add(impulse,mul(force,1.0f/params.mass));
        }

        // Heading window and boost (0x45BEB4..0x45C380).
        for (std::size_t axis = 0; axis < 3; ++axis) heading_window[axis].push(seconds,current_velocity[axis]);
        Point heading{heading_window[0].average(0.3f),heading_window[1].average(0.3f),
                      heading_window[2].average(0.3f)};
        heading = normalize_or_keep(heading);
        // 0x45BEF3..0x45BF82: the heading at the start of the swing (first
        // 0.5 s, 0x91F6FC, y dropped) and the dot of the heading with it
        // pushed into the 0x958610 window, read back with average(0.3).
        if (swing_time <= 0.5f) initial_heading = {heading[0],0,heading[2]};
        heading_change_window.push(seconds,dot3(heading,initial_heading));
        heading_change = heading_change_window.average(0.3f);
        als_speed = std::sqrt(dot3(current_velocity,current_velocity));
        als_frame_valid = true;
        if (dot3(heading,heading) < 1e-4f) heading = forward;
        const auto hang = normalize_or_keep(sub(position,pivot));
        const float angle = std::acos(std::clamp(-hang[1],-1.0f,1.0f));
        const float min_angle = params.boost_min_angle_degrees*0.01745329238f;  // 0x870F14
        const float max_angle = params.boost_max_angle_degrees*0.01745329238f;
        boost_cooldown_timer -= seconds;
        if (boost_cooldown_timer < 0) boost_cooldown_timer = 0;
        if (angle > max_angle) {
            boost_cooldown_timer = 0;
        } else if (input.boost && boost_cooldown_timer <= 0) {
            float strength = params.boost_force;
            if (angle > min_angle && max_angle > min_angle) {
                const float t = (angle-min_angle)/(max_angle-min_angle);
                strength *= 1-t*t;
            }
            impulse = add(impulse,mul(heading,strength/params.mass));
            boost_cooldown_timer = params.boost_cooldown;
        }
        result.at_minimum_length = measured_length <= kMinimumWebLength;  // 0x47DE83
        // 0x477DDA: the web line extension (swinger+0x08, 0x9581D4) grows
        // after update_pendulums, every frame but the first, fired or not.
        // fast_swing (0x95833C) is always false: setup_new_web sets it from
        // 0x91F47C*0.5+0.5 <= 0x91F478, i.e. 3*0.5+0.5 <= 1 (0x47841C).
        (void)web_line_extend(web_extension,measured_length,seconds,false);
        previous_swing_angle = swing_angle;  // end of update_mode_swinging
        body_up = next_rows.up;
        body_forward = next_rows.forward;
    }

    // Gravity generator 0x534C3E: -Y (setup_for_swing 0x694B3F) times
    // g_gravity times the multiplier, type 0.
    const Point gravity_step{0,-params.gravity*params.gravity_multiplier*seconds,0};
    // The initial shortening is a distance per original frame. Projecting
    // all of it on a single 120 Hz substep turns it into four times the
    // intended velocity. Take up only the outstanding part of that distance
    // over 1/30 s, without modifying the target, reel or ground clearance.
    const float slack = initial_stretch*std::max(0.0f,1.0f-swing_time/kSampleTime);
    auto moved = swing_integrate(position,current_velocity,impulse,gravity_step,pendulum_active,
                                 pivot,constraint+slack,lenience,seconds);
    // Include boosts and the pendulum correction in the optional limit.
    // Clamp travel on this step too, keeping the vertical arc and heading.
    if (input.horizontal_limit > 0) {
        const float speed = std::hypot(moved.velocity[0],moved.velocity[2]);
        if (speed > input.horizontal_limit) {
            const float scale = input.horizontal_limit/speed;
            for (std::size_t axis : {0u,2u}) {
                moved.velocity[axis] *= scale;
                moved.position[axis] = position[axis]+moved.velocity[axis]*seconds;
            }
        }
    }
    result.position = moved.position;
    result.velocity = moved.velocity;
    result.can_release = !(params.web_swing_timer > swing_time) &&
                         (web_broken || !params.allow_swing || !input.web_held);
    return result;
}

}  // namespace openusm::world

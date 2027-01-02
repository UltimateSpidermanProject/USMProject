#include "world/spider_camera.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "world/walk_controller.h"

namespace openusm::world::camera {
namespace {

constexpr Point kY{0, 1, 0};

Point operator+(const Point& a, const Point& b) noexcept { return {a[0]+b[0], a[1]+b[1], a[2]+b[2]}; }
Point operator-(const Point& a, const Point& b) noexcept { return {a[0]-b[0], a[1]-b[1], a[2]-b[2]}; }
Point operator*(const Point& a, float s) noexcept { return {a[0]*s, a[1]*s, a[2]*s}; }
Point operator-(const Point& a) noexcept { return {-a[0], -a[1], -a[2]}; }
float dot(const Point& a, const Point& b) noexcept { return a[0]*b[0]+a[1]*b[1]+a[2]*b[2]; }
float length(const Point& a) noexcept { return std::sqrt(dot(a, a)); }
Point cross(const Point& a, const Point& b) noexcept {
    return {a[1]*b[2]-a[2]*b[1], a[2]*b[0]-a[0]*b[2], a[0]*b[1]-a[1]*b[0]};
}
// 0x4016C0: left alone when the squared length is not above 1e-10.
Point unit(const Point& a) noexcept {
    const float squared = dot(a, a);
    return squared > 9.99999944e-11f ? a*(1/std::sqrt(squared)) : a;
}
// 0x48C000. The factor is the share of `b` that stays.
Point lerp(const Point& a, const Point& b, float t) noexcept { return a+(b-a)*t; }

bool on_wall(int loco) noexcept { return loco == kLocoCrawl || loco == kLocoWallRun; }
bool in_air(int loco) noexcept { return loco == kLocoSwing || loco == kLocoFall || loco == kLocoJump; }

// 0x4B46E0: forward and up move toward `old`, `keep` being its share.
void smooth_view(Frame& f, const Frame& old, float keep) noexcept {
    f.forward = unit(lerp(f.forward, old.forward, keep));
    f.up = detail::fix_up(f.forward, unit(lerp(f.up, old.up, keep)));
}

// 0x4B6C30.
void blend_view(Frame& f, const Frame& old, float keep_eye, float keep_direction) noexcept {
    f.eye = lerp(f.eye, old.eye, keep_eye);
    smooth_view(f, old, keep_direction);
}

// 0x4B4540: the eye swings about `origin` until `point` is on the far side,
// keeping the eye's direction from the axis point -> origin inside `cosine`.
void rotate_to_include(Frame& f, const Point& point, const Point& origin, float cosine, float pronto) noexcept {
    const Point away = origin-point;
    if (!(dot(away, away) > 9.99999975e-05f)) return;
    const Point old = f.eye;
    detail::constrain_point(f.eye, origin, away*(1/std::sqrt(dot(away, away))), cosine, 1);
    f.eye = lerp(f.eye, old, pronto);
}

// The radius of another entity: clamp(visual radius / 2, 0.75, 2.5) (0x4B8426).
float other_radius(const Other& other) noexcept { return std::clamp(other.visual_radius*0.5f, 0.75f, 2.5f); }

}  // namespace

namespace detail {

void constrain_normal(Point& v, const Point& axis, float low, float high) noexcept {
    const float d = dot(v, axis);
    const Point side = v-axis*d;
    const float along = std::max(std::min(d, high), low);
    const float squared = dot(side, side);
    if (squared > 9.99999975e-05f)
        v = axis*along+side*(std::sqrt(std::max(0.0f, 1-along*along))/std::sqrt(squared));
}

void constrain_point(Point& point, const Point& origin, const Point& axis, float low, float high) noexcept {
    const Point offset = point-origin;
    const float size = length(offset);
    if (!(size > 9.99999975e-05f)) return;
    Point direction = offset*(1/size);
    constrain_normal(direction, axis, low, high);
    point = origin+direction*size;
}

void include_target(Frame& f, const Point& point, float radius, float cosine) noexcept {
    const Point offset = point-f.eye;
    const float squared = dot(offset, offset);
    if (!(squared > 9.99999975e-05f)) return;
    const float along = squared*cosine*cosine;
    const float outside = std::max(0.0f, std::sqrt(std::max(0.0f, squared-along))-radius);
    const float c = std::min(0.980000019f, std::sqrt(along/(outside*outside+along)));
    const Point direction = offset*(1/std::sqrt(squared));
    constrain_normal(f.forward, direction, c, 1);
    if (direction[1] < 0.999000013f) {
        // The target may drop half as far below the centre as it may rise.
        const Point lift = cross(direction, unit(cross(kY, direction)));
        const float s = std::sqrt(1-c*c);
        constrain_normal(f.forward, lift, -0.5f*s, s);
    }
}

void pull_sphere(Point& point, const Point& center, float radius) noexcept {
    const Point offset = point-center;
    const float squared = dot(offset, offset);
    if (squared > (radius+0.00999999978f)*(radius+0.00999999978f))
        point = center+offset*(radius/std::sqrt(squared));
}

void push_sphere(Point& point, const Point& center, float radius) noexcept {
    const Point offset = point-center;
    const float squared = dot(offset, offset);
    if (squared < (radius-0.00999999978f)*(radius-0.00999999978f) && squared > 0)
        point = center+offset*(radius/std::sqrt(squared));
}

void push_cylinder(Point& point, const Point& center, const Point& axis, float radius) noexcept {
    push_sphere(point, center-axis*dot(center-point, axis), radius);
}

Point rotate(const Point& v, const Point& axis, float angle) noexcept {
    const float c = std::cos(angle), s = std::sin(angle);
    return v*c+axis*(dot(v, axis)*(1-c))+cross(axis, v)*s;
}

Point fix_up(const Point& forward, const Point& up) noexcept {
    const Point flat = unit({forward[0], 0, forward[2]});
    return unit(up-flat*dot(up, flat));
}

}  // namespace detail

float vertical_fov(float horizontal_fov) noexcept {
    return 2*std::atan(std::tan(horizontal_fov*0.5f)/kRetailAspect);
}

float device_axis(float value) noexcept {
    // 0x81D240 stores value * 32767 as an integer; 0x58E7F0 reads it.
    const auto raw = static_cast<int>(value*32767.0f);
    float result = 0;
    if (raw > 7000) result = static_cast<float>(raw-7000)*3.88093285e-05f;
    else if (raw < -7000) result = static_cast<float>(raw+7000)*3.88093285e-05f;
    return std::fabs(result) < 0.100000001f ? 0.0f : result;
}

float mouse_axis(float counts, int sensitivity) noexcept {
    return device_axis(counts*(static_cast<float>(sensitivity)*0.00100000005f+0.00100000005f));
}

void apply_mouse_motion(Input& input, float dx, float dy, float seconds, int sensitivity) noexcept {
    input.mouse_motion = seconds > 0 && (dx != 0 || dy != 0);
    if (!input.mouse_motion) return;
    // Raw mouse counts already measure displacement. Use the PC sensitivity
    // and a 60 Hz reference without a stick dead zone on each input packet.
    const float scale = static_cast<float>(std::clamp(sensitivity,0,100)+1)*0.001f/(60*seconds);
    input.mouse_look = true;
    input.look_x = dx*scale;
    input.look_y = dy*scale;
}

// 0x4B2830 with the bases of the static initialisers 0x84BEB0..: 0.04
// (0x882458) to the 1st, 2nd, 4th, 8th and 16th power, per second.
void SpiderCamera::set_mixes(float seconds) noexcept {
    const auto mix = [seconds](int power) {
        return static_cast<float>(std::pow(std::pow(0.04, power), static_cast<double>(seconds)));
    };
    mix_ = {mix(1), mix(2), mix(4), mix(8), mix(16)};
}

// camera_target_info, 0x4B3DC0.
void SpiderCamera::build_target(const Input& input, float seconds) {
    auto& t = target_;
    t.position = input.camera_root;
    // The visual centre follows the shift from the entity to the target point.
    t.visual_center = input.visual_center;
    t.up = input.up;
    t.facing = input.facing;
    switch (input.hero) {
    case HeroType::SpiderMan: case HeroType::Peter: t.radius = 0.75f; break;
    case HeroType::Venom: t.radius = 1.14999998f; break;
    case HeroType::None: t.radius = std::clamp(input.visual_radius*0.5f, 0.75f, 2.5f); break;
    }
    t.min_look = (t.radius*0.660000026f+0.5f)*2.25f;
    t.max_look = std::min(t.min_look*2, 8.0f);  // 0x881ABC
    const Point before = t.position;
    if (input.loco == kLocoPoleSwing && input.pole) {
        // The closest point of the pole stands for the hero.
        t.up = kY;
        const auto& [a, b] = *input.pole;
        const Point along = b-a;
        const float squared = dot(along, along);
        const float s = squared > 0 ? std::clamp(dot(t.position-a, along)/squared, 0.0f, 1.0f) : 0.0f;
        t.position = a+along*s;
    } else {
        t.position = t.position+t.up*(t.radius*0.699999988f);
    }
    t.visual_center = t.visual_center+(t.position-before);
    t.velocity = {};
    const Point moved = t.position-previous_position_;
    if (dot(moved, moved) < 64) {  // 0x88209C
        t.position = lerp(t.position, previous_position_, mix_.pronto);
        if (dot(t.up, previous_up_) > -0.99000001f) t.up = unit(lerp(t.up, previous_up_, mix_.slow));
        if (seconds != 0) t.velocity = (t.position-previous_position_)*(1/seconds);
    }
}

void SpiderCamera::sync(const Frame& view, const Input& input) {
    mix_ = {};  // nothing earlier to smooth against
    view_ = view;
    previous_position_ = input.camera_root;
    previous_up_ = input.up;
    build_target(input, 0.0333333351f);
    previous_position_ = target_.position;
    previous_up_ = target_.up;
    mode_ = previous_mode_ = Mode::Fixed;
    // The activate calls, from the inside out.
    follow_up_ = kY;
    follow_min_ = 2.25f;
    follow_max_ = 4.5f;
    follow_low_ = -0.5f;
    follow_high_ = 0.7f;
    combat_hold_ = false;
    correct_lock_.reset();
    recenter(0);
    eye_blend_ = direction_blend_ = {};
    skip_eye_ = skip_direction_ = 1;
    steady_eye_ = view.eye;
    steady_forward_ = view.forward;
    look_active_ = false;
    stick_x_ = stick_y_ = 0;
    synced_ = true;
}

void SpiderCamera::place(const Frame& view, const Input& input) {
    sync(view, input);
    correcting_ = false;
}

namespace {
// The point of a triangle nearest to p.
Point closest_on_triangle(const Point& p, const Triangle& t) {
    const Point ab = t[1]-t[0], ac = t[2]-t[0], ap = p-t[0];
    const float d1 = dot(ab, ap), d2 = dot(ac, ap);
    if (d1 <= 0 && d2 <= 0) return t[0];
    const Point bp = p-t[1];
    const float d3 = dot(ab, bp), d4 = dot(ac, bp);
    if (d3 >= 0 && d4 <= d3) return t[1];
    const float vc = d1*d4-d3*d2;
    if (vc <= 0 && d1 >= 0 && d3 <= 0) return t[0]+ab*(d1/(d1-d3));
    const Point cp = p-t[2];
    const float d5 = dot(ab, cp), d6 = dot(ac, cp);
    if (d6 >= 0 && d5 <= d6) return t[2];
    const float vb = d5*d2-d1*d6;
    if (vb <= 0 && d2 >= 0 && d6 <= 0) return t[0]+ac*(d2/(d2-d6));
    const float va = d3*d6-d5*d4;
    if (va <= 0 && d4-d3 >= 0 && d5-d6 >= 0) return t[1]+(t[2]-t[1])*((d4-d3)/((d4-d3)+(d5-d6)));
    const float sum = va+vb+vc;
    if (!(sum > 0)) return t[0];
    return t[0]+ab*(vb/sum)+ac*(vc/sum);
}
}  // namespace

Collision surface_collision(CollisionSurface surface) {
    Collision result;
    result.cast = [surface](const Point& from, const Point& to, CastFilter filter) -> std::optional<Contact> {
        const auto* marks = surface.marks();
        if (filter == CastFilter::Marked && !marks) return std::nullopt;
        FaceFilter accept;
        if (marks) accept = [marks, filter](const Triangle& t) {
            const auto key = face_key(t);
            return !marks->no_camera.count(key) &&
                (filter == CastFilter::All || (marks->eye_path.count(key) != 0) == (filter == CastFilter::Marked));
        };
        const auto hit = scene_contact(surface, from, to, accept);
        if (!hit) return std::nullopt;
        Contact contact{hit->point, hit->normal};
        if (dot(contact.normal, to-from) > 0) contact.normal = contact.normal*-1.0f;
        return contact;
    };
    result.closest = [surface](const Point& eye, float radius) -> std::optional<Contact> {
        std::optional<Contact> nearest;
        float best = radius*radius;
        surface.visit(eye[0]-radius, eye[0]+radius, eye[2]-radius, eye[2]+radius, [&](const Triangle& t) {
            const Point point = closest_on_triangle(eye, t);
            const Point away = eye-point;
            const float squared = dot(away, away);
            if (squared > best) return;
            if (surface.marks() && surface.marks()->no_camera.count(face_key(t))) return;
            Point normal = unit(cross(t[1]-t[0], t[2]-t[0]));
            if (dot(normal, away) < 0) normal = normal*-1.0f;
            best = squared;
            nearest = Contact{point, normal};
        });
        return nearest;
    };
    return result;
}

// request_recenter through the chain: passive and combat (0x4B31C0),
// look-around (0x4B5440), auto-correct (0x4B4FD0), the two smoothers (0x4B3160).
void SpiderCamera::recenter(float seconds) noexcept {
    mouse_hold_ = 0;
    if (seconds == 0) direct_aim_ += 2;
    look_active_ = false;
    correcting_ = true;
    correct_time_ = std::max(seconds, 0.0f);
    if (seconds == 0) skip_eye_ = skip_direction_ = 1;
}

void SpiderCamera::autocorrect(float seconds, const Input& input) {
    build_target(input, 0.0333333351f);
    recenter(seconds);
    if (seconds == 0) {
        previous_position_ = target_.position;
        previous_up_ = target_.up;
    }
}

void SpiderCamera::set_fixed_static(const Point& eye, const Point& look_at) noexcept {
    fixed_ = true;
    fixed_eye_ = eye;
    fixed_forward_ = unit(look_at-eye);
}

void SpiderCamera::enable_look_around(bool enable) noexcept {
    look_enabled_ = enable;
    if (!enable) {
        look_active_ = false;
        mouse_hold_ = 0;
    }
}

const Frame& SpiderCamera::advance(const Input& input, float seconds, const Collision& collision) {
    input_ = &input;
    collision_ = &collision;
    set_mixes(seconds);
    build_target(input, seconds);
    const Point jump = target_.position-previous_position_;
    if (dot(jump, jump) > 256) autocorrect(0, input);  // 0x8823B4
    // The up row starts at world Y every frame (0x4B90B0).
    Frame f{view_.eye, view_.forward, kY};
    shake(seconds, f);
    // The two retail collision passes run before smoothing and shake.
    // Keep the final eye on the playable side of the wall too.
    if (!fixed_ && !input.rider) {
        Point clear;
        if (pull_from_hit(clear,target_.position,f.eye,CastFilter::All)) f.eye = steady_eye_ = clear;
    }
    f.forward = unit(f.forward);
    f.up = detail::fix_up(f.forward, f.up);  // 0x4B96E0
    view_ = f;
    previous_position_ = target_.position;
    previous_up_ = target_.up;
    input_ = nullptr;
    collision_ = nullptr;
    return view_;
}

// 0x4B6CE0: the hero's shake, then the one of every animated actor within 100 m
// of the eye (0x4B6DF2..0x4B6ED5). INFERENCE: the ones retail skips (vt+0x4C)
// are the hero and the hidden.
void SpiderCamera::shake(float dt, Frame& f) {
    f.eye = steady_eye_;
    f.forward = steady_forward_;
    still(dt, f);
    // Viewer safeguard for a script-followed mount. The stick's regular
    // 1.3*r orbit can be inside the armour. Back up on the same sight line
    // before storing the steady eye, so releasing the stick or dismounting
    // carries on from this view. Keep world collision and the scripted aim.
    if (input_->rider && !fixed_) {
        const Point dir = unit(f.forward);
        const auto margin = [&](const Point& center, float radius) {
            const Point offset = center-f.eye;
            const float depth = dot(offset,dir);
            const float side = length(offset-dir*depth);
            // The narrower half angle is vertical. The silhouette fits if
            // depth * sin(angle) - side * cos(angle) >= radius.
            return side*kRetailAspect+radius*std::sqrt(1+kRetailAspect*kRetailAspect)-depth;
        };
        const auto& rider = *input_->rider;
        const Point boss = input_->visual_center-f.eye;
        const float depth = dot(boss,dir);
        const float clearance = input_->visual_radius-depth;
        const float cover = std::max(margin(input_->visual_center,target_.radius),
                                     margin(rider.position,rider.visual_radius));
        const float retreat = std::min(target_.max_look-depth,std::max(clearance,cover*(1-mix_.fast)));
        if (retreat > 0.01f) {
            Point back{};
            pull_from_hit(back,f.eye,f.eye-dir*retreat,CastFilter::All);
            if (dot(f.eye-back,dir) > 0) f.eye = back;
        }
    }
    steady_eye_ = f.eye;
    steady_forward_ = f.forward;
    const auto add = [&f](const Point& v, const Point& from) {
        if (dot(v, v) >= 9.99999994e-09f)  // 0x4B2CC0
            f.eye = f.eye+v*(1.5f/(length(from-f.eye)*0.25f+1));
    };
    add(input_->shake, target_.position);
    for (const auto& other : input_->shakers) {
        const Point away = other.position-f.eye;
        if (dot(away, away) <= 10000) add(other.shake, other.position);  // 0x871B3C
    }
}

// 0x4B2EB0: a hero at rest does not let the view creep.
void SpiderCamera::still(float dt, Frame& f) {
    const Frame old = f;
    fixed_static(dt, f);
    // Do not quantize deliberate one-count turns at low sensitivity as drift.
    if (input_->mouse_motion && look_active_ && !fixed_) return;
    if (!(dot(target_.velocity, target_.velocity) < 9.99999975e-05f)) return;
    const Point moved = f.eye-old.eye, turned = f.forward-old.forward;
    if (dot(moved, moved) < 9.99999975e-05f) f.eye = old.eye;
    if (dot(turned, turned) < 1.00000011e-06f) f.forward = old.forward;
}

// 0x4B4B90.
void SpiderCamera::fixed_static(float dt, Frame& f) {
    if (!fixed_) return smooth_direction(dt, f);
    f = {fixed_eye_, fixed_forward_, kY};
    detail::include_target(f, target_.visual_center, target_.radius, 0.800000012f);
    change_mode(Mode::Fixed);
}

// 0x4B4EB0.
void SpiderCamera::smooth_direction(float dt, Frame& f) {
    const Frame old = f;
    blend_combat(dt, f, direction_blend_, false);
    if (skip_direction_ <= 0 && skip_smoothing_ <= 0) {
        smooth_view(f, old, mix_.med);
        return;
    }
    skip_direction_ = std::max(skip_direction_-1, 0);
    skip_smoothing_ = std::max(skip_smoothing_-1, 0);
}

// 0x4B2FF0: entering the combat camera takes one second to blend in; `eye`
// picks which half of the frame this instance blends (0x4B4C50 or 0x4B4D60).
void SpiderCamera::blend_combat(float dt, Frame& f, CombatBlend& blend, bool eye) {
    if (eye) auto_correct(dt, f);
    else aim(dt, f);
    if (previous_mode_ != mode_) blend.weight = mode_ == Mode::Combat ? 1.0f : 0.0f;
    if (!blend.valid || mode_ != Mode::Combat) blend.weight = 0;
    Frame relative{f.eye-target_.position, f.forward, f.up};
    if (blend.weight > 0) {
        if (eye) {
            // The distance around the hero is interpolated as well, so the eye
            // travels along an arc instead of cutting through him.
            auto& p = relative.eye;
            const auto& q = blend.relative.eye;
            const float now = std::hypot(p[0], p[2]), then = std::hypot(q[0], q[2]);
            const float radius = now+(then-now)*blend.weight;
            p = lerp(p, q, blend.weight);
            const float squared = p[0]*p[0]+p[2]*p[2];
            if (squared > 9.99999944e-11f) {
                p[0] *= radius/std::sqrt(squared);
                p[2] *= radius/std::sqrt(squared);
            }
        } else {
            smooth_view(relative, blend.relative, blend.weight);
        }
        f = {relative.eye+target_.position, relative.forward, relative.up};
        blend.weight -= dt;
    }
    blend.relative = relative;
    blend.valid = true;
}

// 0x4B48E0.
void SpiderCamera::aim(float dt, Frame& f) {
    smooth_eye(dt, f);
    if (look_active_) {
        f.forward = unit(look_point_-f.eye);
        detail::constrain_normal(f.forward, kY, -0.970000029f, 0.970000029f);
        return;
    }
    // Look a little ahead of the hero: velocity * (2, 0, 2) (0x91FCB8) * dt.
    // A second factor for falling, 0x959E90, is never written: it stays zero.
    Point lead{};
    if (!on_wall(input_->loco)) lead = {target_.velocity[0]*2*dt, 0, target_.velocity[2]*2*dt};
    detail::include_target(f, target_.position+lead, 0.100000001f, 0.899999976f);
    if (combat_view_)
        detail::include_target(f, combat_view_->position, combat_view_->visual_radius, 0.879999995f);
    detail::include_target(f, target_.visual_center, target_.radius, 0.800000012f);
    detail::constrain_normal(f.forward, kY, input_->loco == kLocoRun ? -0.5f : -0.970000029f, 0.970000029f);
}

// 0x4B4D80: the eye is smoothed relative to the hero.
void SpiderCamera::smooth_eye(float dt, Frame& f) {
    const Point old = f.eye;
    collide(dt, f);
    if (skip_eye_ <= 0 && skip_smoothing_ <= 0) {
        const Point& p = target_.position;
        f.eye = p+lerp(f.eye-p, old-p, mix_.slow);
        return;
    }
    skip_eye_ = std::max(skip_eye_-1, 0);
}

// 0x4B6AA0: 0.1 back from a hit and at least 0.25 off the surface.
bool SpiderCamera::pull_from_hit(Point& eye, const Point& from, const Point& to, CastFilter filter) const {
    eye = to;
    if (!collision_->cast) return false;
    const auto hit = collision_->cast(from, to, filter);
    if (!hit) return false;
    eye = hit->point-unit(to-from)*0.100000001f;
    const float off = dot(eye-hit->point, hit->normal);
    if (off > 0 && off < 0.25f) eye = eye+hit->normal*(0.25f-off);
    return true;
}

// 0x4B6EF0.
void SpiderCamera::collide(float dt, Frame& f) {
    const Point old = f.eye;
    blend_combat(dt, f, eye_blend_, true);
    const bool crossed = pull_from_hit(f.eye, old, f.eye, CastFilter::Marked);
    if (above_water_) f.eye[1] = std::max(f.eye[1], -2.0f);  // -3 (0x921BB4) + 1
    const Point range = old-target_.position;
    const bool near_hero = dot(range, range) < (target_.max_look+1)*(target_.max_look+1);
    pull_from_hit(f.eye, target_.position, f.eye, crossed && near_hero ? CastFilter::All : CastFilter::Unmarked);
    if (collision_->closest)
        if (const auto near = collision_->closest(f.eye, 0.25f)) f.eye = near->point+near->normal*0.25f;
}

// 0x4B5020.
Point SpiderCamera::behind_hero() const {
    float distance = (target_.min_look+target_.max_look)*0.5f;
    Point direction;
    if (input_->lock_target) {
        direction = unit(target_.position-input_->lock_target->position);
    } else {
        direction = -target_.facing;
        Point axis = target_.up;
        float low = 0, high = 0.699999988f;
        if (on_wall(input_->loco)) {
            low = 0.300000012f;
            high = 1;
        } else if (input_->loco == kLocoRun) {
            low = 0.300000012f;
        } else if (input_->loco == 14) {
            distance = target_.max_look;
            direction = target_.up;
            axis = kY;
            low = 0.699999988f;
        }
        detail::constrain_normal(direction, axis, low, high);
    }
    return target_.position+direction*distance;
}

// 0x4B70C0.
void SpiderCamera::auto_correct(float dt, Frame& f) {
    const std::optional<int> lock = input_->lock_target ? std::optional<int>(input_->lock_id) : std::nullopt;
    if (!correcting_ && lock != correct_lock_) {
        if (lock) recenter(0.5f);
        correct_lock_ = lock;
    }
    if (!correcting_) return look_around(dt, f);
    change_mode(Mode::LookAround);
    const Point eye = behind_hero();
    const Point forward = unit(target_.position-eye);
    if (correct_time_ == 0) {
        correcting_ = false;
        f.eye = eye;
        f.forward = forward;
        return;
    }
    f.forward = unit(lerp(forward, f.forward, mix_.slow));
    f.eye = lerp(eye, f.eye, mix_.slow);
    correct_time_ -= dt;
    if (correct_time_ <= 0) {
        correct_time_ = 0;
        correcting_ = false;
        look_point_ = f.eye+f.forward;
        look_active_ = true;
    }
    skip_smoothing_ = 1;
}

// 0x4B5480.
void SpiderCamera::look_around(float dt, Frame& f) {
    const int loco = input_->loco;
    float x = input_->look_x, y = input_->look_y;
    if (!look_enabled_) look_active_ = false;
    // game_axis thresholds of the two controls: 0.1 and 0.35 (0x50B7C0).
    const bool raw = input_->mouse_motion;
    const bool rest = !raw && std::fabs(x) <= 0.100000001f && std::fabs(y) <= 0.349999994f;
    // High frame rates and slow mouse sweeps can leave gaps between packets.
    // Carry both ends of the orbit with the hero until passive tracking resumes.
    if (!rest || input_->combat_toggle) mouse_hold_ = raw && look_enabled_ ? 0.24f : 0.0f;
    if (look_enabled_ && rest && look_active_ && mouse_hold_ > 0) {
        mouse_hold_ = std::max(0.0f,mouse_hold_-dt);
        const Point travel = target_.velocity*dt;
        f.eye = f.eye+travel;
        look_point_ = look_point_+travel;
        skip_smoothing_ = 1;
        return change_mode(Mode::LookAround);
    }
    if (look_enabled_ && rest && look_active_) {
        stick_x_ = stick_y_ = 0;
        const bool moving = dot(target_.velocity, target_.velocity) > 9.99999975e-05f;
        if ((in_air(loco) || moving) && loco != 13) look_active_ = false;
    }
    if (!look_enabled_ || rest) {
        if (look_active_) return change_mode(Mode::LookAround);
        stick_x_ = stick_y_ = 0;
        return combat(dt, f);
    }
    if (!input_->mouse_look) {
        const auto clip = [&] {
            const float squared = x*x+y*y;
            if (squared > 1) {
                x /= std::sqrt(squared);
                y /= std::sqrt(squared);
            }
        };
        clip();
        // Four fifths of a cubic response.
        const float squared = x*x+y*y;
        x += (x*squared-x)*0.800000012f;
        y += (y*squared-y)*0.800000012f;
        const float dx = x-stick_x_, dy = y-stick_y_, step = dx*dx+dy*dy;
        if (step > 0.0625f) {
            x = stick_x_+dx*(0.25f/std::sqrt(step));
            y = stick_y_+dy*(0.25f/std::sqrt(step));
        }
        clip();
    }
    const auto& t = target_;
    f.eye = f.eye+t.velocity*dt;
    const Point pivot = t.position+t.up*(loco == kLocoRun ? t.radius*1.25f : 0.0f);
    Point look = lerp(pivot, f.eye+f.forward*length(pivot-f.eye), mix_.slow);
    // NATIVE: in the PC viewer a horizontal turn must not tilt the view
    // toward the higher ground pivot or admit a sub-threshold vertical axis.
    const bool ground_look = input_->mouse_look && loco == kLocoRun;
    if (raw) {
        // Keep the current sight line, including pitch in flight. Re-aiming
        // at the hero here would oppose small mouse movements on every tick.
        look = f.eye+f.forward*std::max(0.25f,dot(t.position-f.eye,f.forward));
    } else if (ground_look && std::fabs(y) <= 0.35f) {
        y = 0;
        const float flat = std::hypot(f.forward[0], f.forward[2]);
        if (flat > 1e-5f)
            look[1] = f.eye[1]+f.forward[1]*std::hypot(look[0]-f.eye[0], look[2]-f.eye[2])/flat;
    }
    Point v = f.eye-look;
    v = detail::rotate(v, f.up, -((input_->invert_horizontal ? -1.0f : 1.0f)*x*dt*4));
    float turn = (input_->invert_vertical ? -1.0f : 1.0f)*y*dt*3.5f;
    Point right = unit(cross(f.up, f.forward));
    if (ground_look || raw) {
        // Mouse counts are unbounded. Clamping after rotation can take the
        // eye over a pole and reverse its heading before the floor test.
        const float angle = std::atan2(v[1], std::hypot(v[0], v[2]));
        turn = std::clamp(turn, angle-std::asin(0.97f), angle+std::asin(ground_look ? 0.90f : 0.97f));
        right = unit(cross(kY, -v));
    }
    v = detail::rotate(v, right, -turn);
    float range = length(v);
    if (range < 4) {
        if (range > 0) v = v*(1/range);
        if (on_wall(loco)) {
            const float d = dot(v, t.up);
            if (d > 0) range += (1-std::sqrt(std::max(0.0f, 1-d*d)))*4;
        } else if (turn < 0) {
            range -= turn*4;
        }
        v = v*std::min(4.0f, range);
    }
    f.eye = look+v;
    if (loco == kLocoRun || on_wall(loco)) {
        const float clearance = t.radius*1.29999995f;
        detail::push_sphere(f.eye, input_->entity_position, clearance);
        // The plane the hero stands on (0x4B42E0, intersection 0x5B8F40).
        const float drop = std::max(std::max(input_->floor_offset, 0.100000001f)-0.25f, 0.0f);
        const Point base = input_->entity_position-t.up*drop;
        const Point travel = f.eye-look;
        const float closing = dot(travel, t.up);
        const float part = closing != 0 ? dot(base-look, t.up)/closing : 1.0f;
        if (part > 0 && part < 1) {
            f.eye = look+travel*part;
            detail::push_sphere(f.eye, base, clearance);
        }
    }
    detail::constrain_point(f.eye, look, kY, loco == kLocoRun ? -0.899999976f : -0.970000029f, 0.970000029f);
    look_point_ = look;
    look_active_ = true;
    skip_smoothing_ = 1;
    stick_x_ = x;
    stick_y_ = y;
    change_mode(Mode::LookAround);
}

// 0x4B7F90.
void SpiderCamera::combat(float dt, Frame& f) {
    const auto& input = *input_;
    const int loco = input.loco;
    combat_view_.reset();
    if (input.combat_toggle && combat_enabled_) combat_on_ = !combat_on_;
    // Leaving a wall, a zip or a swing keeps it off until the hero lands.
    if (input.combat_hold || on_wall(loco) || loco == kLocoWebZip || loco == kLocoSwing) combat_hold_ = true;
    else if (combat_hold_ && !in_air(loco)) combat_hold_ = false;
    if (!combat_on_ || !combat_enabled_ || combat_hold_ || input.hero == HeroType::None) return passive(dt, f);

    auto& t = target_;
    if (input.combat_target) {
        const Other& enemy = *input.combat_target;
        const Point offset = enemy.position-t.position;
        if (dot(offset, offset) > 3600) return passive(dt, f);
        change_mode(Mode::Combat);
        f.eye = f.eye+t.velocity*(dt*0.75f);
        skip_smoothing_ = 1;
        const Frame old = f;
        detail::constrain_point(f.eye, t.position, t.up, 0.349999994f, 0.5f);
        t.max_look *= 0.800000012f;
        const float radius = other_radius(enemy);
        const float reach = std::clamp(radius+t.radius, 3.0f, 5.0f);
        const float side = std::clamp((std::hypot(offset[0], offset[2])/reach-1)*1.70000005f-1, -1.0f, 0.699999988f);
        rotate_to_include(f, enemy.position, t.position, side, mix_.pronto);
        f.eye = lerp(f.eye, old.eye, mix_.fast);
        const float gap = std::max(length(offset)-(radius+t.radius), 0.0f)*0.5f+1;
        const float extra = (std::max(radius, t.radius)-t.radius)/(gap*gap)*1.48500001f;
        t.min_look += extra;
        t.max_look += extra;
        detail::pull_sphere(f.eye, t.position, t.max_look);
        detail::push_cylinder(f.eye, t.position, f.up, t.min_look);
        detail::push_cylinder(f.eye, enemy.position, f.up, t.min_look);
        combat_view_ = Other{enemy.position*2-t.position, radius};
        blend_view(f, old, mix_.med, mix_.slow);
        return;
    }

    struct Weighted { Point offset; float weight; };
    std::vector<Weighted> near;
    for (const auto& enemy : input.enemies) {
        const Point offset = enemy.position-t.position;
        const float distance = length(offset);
        if (!(distance < 30)) continue;
        const float weight = std::clamp(1-(distance-10)*0.0500000007f, 0.0f, 1.0f);
        near.push_back({offset*weight, weight});
    }
    if (near.empty()) return passive(dt, f);
    change_mode(Mode::Combat);
    Point average{};
    for (const auto& enemy : near) average = average+enemy.offset;
    average = average*(1/static_cast<float>(near.size()));
    float spread = 0;
    for (const auto& enemy : near) spread = std::max(spread, length(enemy.offset-average)*enemy.weight);
    t.max_look *= std::clamp(spread*0.0649999976f+1.10000002f, 1.10000002f, 1.75f);
    t.min_look = t.max_look*0.75f;
    limit_distance(f, t.max_look);
    detail::push_cylinder(f.eye, t.position, f.up, t.min_look);
    detail::constrain_point(f.eye, t.position, t.up, 0.300000012f, 0.349999994f);
    const float range = length(average);
    const Point center = average+t.position;
    if (range > 3) {
        const Frame old = f;
        rotate_to_include(f, center, t.position, 0.600000024f, mix_.pronto);
        const float keep = std::clamp(std::fabs(range-16.5f)*0.0740740746f, 0.0f, 1.0f);
        blend_view(f, old, keep, keep);
    }
    detail::include_target(f, center, spread, 0.800000012f);
}

// 0x4B5DA0.
void SpiderCamera::limit_distance(Frame& f, float radius) {
    const auto& t = target_;
    detail::pull_sphere(f.eye, t.position, radius);
    Point direction = unit(t.position-f.eye);
    if (length(direction) < 9.99999975e-05f) direction = t.facing;
    // 0x959E5C is lowered by one on every call and tested against zero before
    // that, so in practice the direction is taken whole.
    f.forward = direct_aim_-- != 0 ? direction : unit(lerp(direction, f.forward, mix_.slow));
}

// 0x4B7400.
void SpiderCamera::passive(float, Frame& f) {
    change_mode(Mode::Passive);
    auto& t = target_;
    const int loco = input_->loco;
    const bool zip = loco == kLocoWebZip;
    const bool wall = on_wall(loco) || loco == 14 || (zip && input_->previous_loco == kLocoCrawl);
    const bool air = in_air(loco);
    // The height band: sine of the angle over the hero's own horizon.
    const float low = wall || loco == kLocoRun ? 0.300000012f : 0.0f;
    const float high = wall ? 1.0f : 0.699999988f;
    const auto ease = [&](float& stored, float value) { return stored = value+(stored-value)*mix_.slow; };
    t.min_look = ease(follow_min_, t.min_look);
    t.max_look = ease(follow_max_, t.max_look);
    ease(follow_low_, low);
    ease(follow_high_, high);

    Point up = kY;
    if (air) {
        // Roll into a sideways flight, up to 30 degrees.
        const Point right = cross(f.up, f.forward);
        const float speed = dot(t.velocity, right)*0.0666666701f;
        const float sign = speed < 0 ? -1.0f : speed > 0 ? 1.0f : 0.0f;
        const float s = std::clamp(sign*speed*speed*0.125f, -0.5f, 0.5f);
        up = f.up*std::sqrt(1-s*s)+right*s;
    }
    follow_up_ = unit(lerp(up, follow_up_, mix_.slow));
    f.up = follow_up_;
    if (zip) {
        const Point ahead = t.position+t.facing*5;
        rotate_to_include(f, ahead, t.position, 0.800000012f, mix_.pronto);
        detail::include_target(f, ahead, 0, 0.800000012f);
    }
    detail::constrain_point(f.eye, t.position, t.up, follow_low_, follow_high_);
    if (!wall || t.up[1] < -0.150000006f) detail::push_cylinder(f.eye, t.position, kY, t.min_look);
    limit_distance(f, t.max_look);
    if (air) {
        const Point side = unit(cross(t.position-f.eye, kY));
        if (length(side) > 9.99999975e-05f) detail::constrain_normal(f.forward, side, -0.100000001f, 0.100000001f);
    }
}

}  // namespace openusm::world::camera

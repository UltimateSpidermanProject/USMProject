#include "world/web_zip.h"

#include <algorithm>
#include <cmath>

namespace openusm::world::web_zip {
namespace {

constexpr Point kUp{0, 1, 0};
constexpr float kLineLimit = 100.0f;          // 0x48B410 clamps every line
constexpr float kDegrees = 0.01745329f;       // 0x870F14

Point add(const Point& a, const Point& b, float s = 1) { return {a[0]+b[0]*s, a[1]+b[1]*s, a[2]+b[2]*s}; }
Point sub(const Point& a, const Point& b) { return add(a, b, -1); }
Point scaled(const Point& a, float s) { return {a[0]*s, a[1]*s, a[2]*s}; }
float dot(const Point& a, const Point& b) { return a[0]*b[0]+a[1]*b[1]+a[2]*b[2]; }
float length(const Point& a) { return std::sqrt(dot(a, a)); }
Point cross(const Point& a, const Point& b) {
    return {a[1]*b[2]-a[2]*b[1], a[2]*b[0]-a[0]*b[2], a[0]*b[1]-a[1]*b[0]};
}
Point normalized(const Point& a) {
    const float l = length(a);
    return l > 1e-5f ? scaled(a, 1/l) : Point{};
}

// 0x48B410 then line_info::check_collision.
std::optional<Anchor> cast(const Ray& ray, const Point& start, Point end) {
    const auto d = sub(end, start);
    const float l = length(d);
    if (l > kLineLimit) end = add(start, d, kLineLimit/l);
    return ray(start, end);
}

using Mat = std::array<Point, 3>;  // rows x, y, z
using Quat = std::array<float, 4>;  // x, y, z, w

Mat frame(const Point& forward, const Point& up) { return {cross(up, forward), up, forward}; }

Quat to_quat(const Mat& m) {
    const float trace = m[0][0]+m[1][1]+m[2][2];
    Quat q{};
    if (trace > 0) {
        const float s = std::sqrt(trace+1)*2;
        q = {(m[1][2]-m[2][1])/s, (m[2][0]-m[0][2])/s, (m[0][1]-m[1][0])/s, 0.25f*s};
    } else {
        std::size_t i = m[1][1] > m[0][0] ? 1 : 0;
        if (m[2][2] > m[i][i]) i = 2;
        const std::size_t j = (i+1)%3, k = (i+2)%3;
        const float s = std::sqrt(std::max(0.0f, m[i][i]-m[j][j]-m[k][k]+1))*2;
        q[i] = 0.25f*s;
        q[3] = (m[j][k]-m[k][j])/s;
        q[j] = (m[j][i]+m[i][j])/s;
        q[k] = (m[k][i]+m[i][k])/s;
    }
    return q;
}

Mat to_mat(const Quat& q) {
    const float x = q[0], y = q[1], z = q[2], w = q[3];
    return {Point{1-2*(y*y+z*z), 2*(x*y+w*z), 2*(x*z-w*y)},
            Point{2*(x*y-w*z), 1-2*(x*x+z*z), 2*(y*z+w*x)},
            Point{2*(x*z+w*y), 2*(y*z-w*x), 1-2*(x*x+y*y)}};
}

}  // namespace

std::optional<Point> fit_segment(const Ray& ray, const Point& p, const Point& axis, float half) {
    auto plus = ray(p, add(p, axis, half));
    auto minus = ray(p, add(p, axis, -half));
    if (!plus && !minus) {
        // 0x68AAF0..0x68AD0B: nothing from p itself; look again from 0.15
        // (0x880AE8) behind it, for a surface p sits on. Retail only does so
        // when that start lies in a region (0x52DFF0); the district surface
        // has no outside, so it always does here.
        plus = ray(add(p, axis, -0.15f), add(p, axis, half));
        minus = ray(add(p, axis, 0.15f), add(p, axis, -half));
    }
    if (plus && minus) return std::nullopt;                              // 0x68AD12
    if (plus) return sub(add(plus->point, axis, -half), p);              // 0x68ADA8
    if (minus) return sub(add(minus->point, axis, half), p);             // 0x68AD27
    return Point{};                                                      // 0x68AD9F
}

std::optional<Anchor> correct_target(const Ray& ray, const Anchor& hit) {
    if (hit.point[1] <= -10000.0f) return std::nullopt;  // 0x91F4A4
    // 0x44CC70: world up, or x when the surface is level (is_colinear 0.01).
    Point up = kUp;
    if (std::fabs(dot(hit.normal, up)) > 1-0.01f) up = {1, 0, 0};
    // set_po 0x5BD050 with the normal as y: both tangents.
    const auto side = normalized(cross(hit.normal, up));
    const auto along = cross(side, hit.normal);
    const auto p = add(hit.point, hit.normal, 0.025f);  // 0x87E628
    const auto a = fit_segment(ray, p, side, 0.5f);
    if (!a) return std::nullopt;
    const auto b = fit_segment(ray, p, along, 0.5f);
    if (!b) return std::nullopt;
    const auto shift = add(*a, *b);
    if (!(length(shift) > 0)) return hit;  // 0x44CDAC
    const auto moved = add(p, shift);
    if (!ray(moved, add(moved, hit.normal, -0.1f))) return std::nullopt;  // 0x44CDE2: still on the surface
    return Anchor{add(hit.point, shift), hit.normal, hit.crawlable};
}

std::optional<Anchor> find_anchor_standing(const Ray& ray, const Params& p, const Point& actor,
                                           const Point& forward, bool standing) {
    // 0x45E0CF: straight ahead first. A surface there decides on its own.
    auto start = actor;
    const auto end = add(actor, forward, p.max_length);
    if (const auto hit = cast(ray, start, end)) return correct_target(ray, *hit);
    const auto right = normalized(cross(forward, kUp));  // 0x45E1EC
    const auto above = normalized(cross(right, forward));
    for (int i = 0; i < 6; ++i) {
        Point to = end;
        if (i == 0) to = add(end, above);
        else if (i == 1) to = add(end, above, -1);
        else if (i == 2) to = add(end, right);
        else if (i == 3) to = add(end, right, -1);
        else if (standing) {
            if (i == 4) start = add(actor, kUp);  // 0x45E38D; i = 5 keeps it
            to = add(end, above, i == 4 ? 2.0f : 3.0f);  // 0x87EBC4
        } else {
            const float angle = (i == 4 ? p.angle1 : p.angle2)*kDegrees;
            const auto direction = add(scaled(forward, std::cos(angle)), above, std::sin(angle));
            // 0x45E4C8 stores direction * length as an OFFSET that is added to
            // the straight end (Ld0 + L110), so the line runs past max_length.
            to = add(end, direction, p.max_length);
        }
        if (const auto hit = cast(ray, start, to))
            if (auto anchor = correct_target(ray, *hit)) return anchor;
    }
    if (standing || !(p.max_length > 0 && p.distance_limit > 0)) return std::nullopt;

    // Air assist only after the original rays miss. The viewer supplies a
    // level facing even when a roof is below the hero. First cover the gap
    // below the long rising ray, without extending its horizontal reach.
    const float reach = p.max_length*(1.0f+std::cos(p.angle1*kDegrees));
    if (const auto hit = cast(ray,actor,add(actor,forward,reach)); hit && hit->crawlable)
        return correct_target(ray,*hit);

    // Try the two profile angles downward within a single zip. Don't use a
    // distant roof that the launch's horizontal distance cap would undershoot,
    // or pull the hero onto the same stretch of road directly beneath him.
    for (const float degrees : {p.angle1,p.angle2}) {
        if (!(degrees > 0 && degrees < 90)) continue;
        const float angle = degrees*kDegrees;
        const auto direction = add(scaled(forward,std::cos(angle)),above,-std::sin(angle));
        const auto hit = cast(ray,actor,add(actor,direction,p.max_length));
        if (!hit || !hit->crawlable) continue;
        const float ahead = dot(sub(hit->point,actor),forward);
        if (ahead <= p.floor_offset || ahead > p.distance_limit) continue;
        if (hit->normal[1] > 0.732421875f) {
            const auto below = cast(ray,actor,add(actor,kUp,-p.max_length));
            if (below && std::fabs(dot(sub(below->point,hit->point),hit->normal)) <= p.floor_offset)
                continue;
        }
        if (auto anchor = correct_target(ray,*hit)) return anchor;
    }
    return std::nullopt;
}

std::optional<Anchor> find_anchor_crawling(const Ray& ray, const Params& p, const Point& actor,
                                           const Point& forward, const Point& up) {
    const float reach = p.crawl_max_length;
    const auto stands = [](const Anchor& a) { return a.crawlable || a.normal[1] > 0.732421875f; };  // 0x45D710, 0x87EB68
    // 0x45D6A0: a surface ahead.
    if (const auto hit = cast(ray, actor, add(actor, forward, reach))) {
        if (stands(*hit))
            if (auto anchor = correct_target(ray, *hit)) return anchor;
        // 0x45D772: no room there, so the surface crawled on in front of it.
        const auto from = add(hit->point, hit->normal);
        const auto floor = cast(ray, from, add(from, up, -2));
        if (!floor) return std::nullopt;
        const auto d = sub(floor->point, actor);
        return dot(d, d) > 4 && stands(*floor) ? correct_target(ray, *floor) : std::nullopt;  // 0x871BDC
    }
    // 0x45D893: the same surface, `reach` further on.
    const auto far = add(actor, forward, reach);
    if (const auto hit = cast(ray, add(far, up), add(far, up, -2)); hit && hit->crawlable)  // 0x45D9C1
        if (auto anchor = correct_target(ray, *hit)) return anchor;
    // 0x45D9DF: past its edge. Looking back from out there finds the edge face.
    const auto below = add(actor, up, -1);
    auto edge = cast(ray, add(below, forward, reach), below);
    if (!edge || !edge->crawlable) return std::nullopt;  // 0x45DADA
    // 0x45DAED / 0x45DD60: past an edge face that is a floor turned away from
    // the crawled surface (|up . normal| < 0.35), a top with 1.9 clear over it
    // also does when it cannot be crawled on.
    const bool floor_edge = edge->normal[1] > 0.732421875f && std::fabs(dot(up, edge->normal)) < 0.35f;
    // 0x45DBCD: then the top of that edge, half a metre in (0x91F724).
    const auto in = add(edge->point, edge->normal, -0.5f);
    edge = cast(ray, add(in, up, 2), in);
    if (!edge || length(sub(actor, edge->point)) < 4) return std::nullopt;  // 0x91F720
    if (!edge->crawlable) {
        const auto over = add(edge->point, edge->normal, 0.1f);
        if (!floor_edge || ray(over, add(over, kUp, 1.9f))) return std::nullopt;  // 0x45DD92
    }
    return correct_target(ray, *edge);
}

CrawlMotion begin_crawl(const Point& actor, const Point& forward, const Point& up, const Anchor& anchor, float speed) {
    CrawlMotion m;
    m.start = actor;
    m.target = anchor.point;
    m.from_forward = forward;
    m.from_up = up;
    m.to_up = anchor.normal;
    // 0x4A2A1D: the actor's forward, or its up when it faces into the surface
    // (dot <= -0.3, 0x8813A0), taken into the surface plane (0x490810).
    const auto& source = dot(forward, anchor.normal) > -0.3f ? forward : up;
    m.to_forward = normalized(add(source, anchor.normal, -dot(source, anchor.normal)));
    m.duration = speed > 0 ? length(sub(anchor.point, actor))/speed : 0;  // 0x4A2AB2
    return m;
}

CrawlPose reorient(const Point& f0, const Point& u0, const Point& f1, const Point& u1, float t) {
    // 0x495489..0x49557D: only two unit, orthogonal frames are blended; any
    // other input is copied out unchanged (0x49557F).
    const auto usable = [](const Point& f, const Point& u) {
        return std::fabs(dot(f, f)-1) < 0.01f && std::fabs(dot(u, u)-1) < 0.01f && std::fabs(dot(f, u)) < 0.01f;
    };
    CrawlPose out;
    out.forward = f0;
    out.up = u0;
    if (!usable(f0, u0) || !usable(f1, u1)) return out;
    const auto a = to_quat(frame(f0, u0));
    auto b = to_quat(frame(f1, u1));
    float c = a[0]*b[0]+a[1]*b[1]+a[2]*b[2]+a[3]*b[3];
    if (c < 0) {
        c = -c;
        for (auto& v : b) v = -v;
    }
    float wa = 1-t, wb = t;
    if (c < 0.9999f) {
        const float angle = std::acos(c), s = std::sin(angle);
        wa = std::sin((1-t)*angle)/s;
        wb = std::sin(t*angle)/s;
    }
    Quat q{};
    float norm = 0;
    for (std::size_t i = 0; i < 4; ++i) {
        q[i] = a[i]*wa+b[i]*wb;
        norm += q[i]*q[i];
    }
    norm = 1/std::sqrt(norm);
    for (auto& v : q) v *= norm;
    const auto m = to_mat(q);
    out.up = m[1];
    out.forward = m[2];
    return out;
}

CrawlPose step_crawl(CrawlMotion& m, float seconds) {
    // 0x495AA0..0x495AD6: the clock gains dt / duration but is measured
    // against the duration itself, so the trip lasts duration squared. That
    // is what the code does; at 20 m and 30 m/s it is 0.44 s, not 0.67 s.
    float t = 1;
    if (m.duration > 0) {
        m.clock = std::min(m.duration, m.clock+seconds/m.duration);
        t = m.clock/m.duration;
    }
    auto pose = reorient(m.from_forward, m.from_up, m.to_forward, m.to_up, t);
    pose.position = add(scaled(m.start, 1-t), m.target, t);
    return pose;
}

CrawlEnd crawl_end(const Point& actor, const Anchor& anchor, float floor_offset) noexcept {
    const auto stand = add(anchor.point, anchor.normal, floor_offset);
    const float distance = length(sub(actor, stand));
    if (anchor.normal[1] > 0.5f) return floor_offset+0.1f > distance ? CrawlEnd::Run : CrawlEnd::None;  // 0x44CAFF
    return distance < 1.3f ? CrawlEnd::Crawl : CrawlEnd::None;  // 0x91F6A0
}

bool DelayedButton::update(bool raw, float seconds, float delay) noexcept {
    if (!raw) {
        left = delay;  // 0x50B6A9
        return false;
    }
    if (left > 0) left -= seconds;  // 0x50B66E
    return !(left > 0);
}

bool WebShotButton::update(bool pressed, bool held, bool swing, float seconds) noexcept {
    if (held && swing) {
        remaining = 0;
        consumed = true;
        return false;
    }
    if (!held) consumed = false;
    if (consumed) return false;
    if (pressed) remaining = kButtonDelay;
    if (remaining <= 0) return false;
    // Elapsed time predates a newly observed edge.
    if (!pressed) remaining -= std::max(0.0f,seconds);
    if (held && remaining > 0) return false;
    remaining = 0;
    return true;
}

}  // namespace openusm::world::web_zip

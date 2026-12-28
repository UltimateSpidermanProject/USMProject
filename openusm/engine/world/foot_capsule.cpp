#include "world/foot_capsule.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "world/walk_controller.h"

namespace openusm::world {
namespace {

Point sub(const Point& a, const Point& b) { return {a[0]-b[0],a[1]-b[1],a[2]-b[2]}; }
Point add(const Point& a, const Point& b, float s) { return {a[0]+b[0]*s,a[1]+b[1]*s,a[2]+b[2]*s}; }
float dot(const Point& a, const Point& b) { return a[0]*b[0]+a[1]*b[1]+a[2]*b[2]; }
Point cross(const Point& a, const Point& b) {
    return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};
}

// Kept off the surfaces, so that the next sweep starts free.
constexpr float kSkin = 1e-3f;
constexpr int kContacts = 4;             // 0x604F88
// The per-frame rules are counted in the frame limiter's first step
// (0x5AC38D), as the rest of the jump and swing code does.
constexpr float kFrame = 1.0f/30;

Point closest_on_triangle(const Point& p, const Triangle& t) {
    const auto ab = sub(t[1],t[0]), ac = sub(t[2],t[0]), ap = sub(p,t[0]);
    const float d1 = dot(ab,ap), d2 = dot(ac,ap);
    if (d1 <= 0 && d2 <= 0) return t[0];
    const auto bp = sub(p,t[1]);
    const float d3 = dot(ab,bp), d4 = dot(ac,bp);
    if (d3 >= 0 && d4 <= d3) return t[1];
    const float vc = d1*d4-d3*d2;
    if (vc <= 0 && d1 >= 0 && d3 <= 0) return add(t[0],ab,d1/(d1-d3));
    const auto cp = sub(p,t[2]);
    const float d5 = dot(ab,cp), d6 = dot(ac,cp);
    if (d6 >= 0 && d5 <= d6) return t[2];
    const float vb = d5*d2-d1*d6;
    if (vb <= 0 && d2 >= 0 && d6 <= 0) return add(t[0],ac,d2/(d2-d6));
    const float va = d3*d6-d5*d4;
    if (va <= 0 && d4-d3 >= 0 && d5-d6 >= 0) return add(t[1],sub(t[2],t[1]),(d4-d3)/((d4-d3)+(d5-d6)));
    const float sum = va+vb+vc;
    if (!(sum > 0)) return t[0];
    return add(add(t[0],ab,vb/sum),ac,vc/sum);
}

// Closest points of the segment p..q and the segment a..b.
void closest_segments(const Point& p, const Point& q, const Point& a, const Point& b, Point& on_axis, Point& on_edge) {
    const auto d = sub(q,p), e = sub(b,a), r = sub(p,a);
    const float dd = dot(d,d), ee = dot(e,e), f = dot(e,r), c = dot(d,r), de = dot(d,e);
    float s = 0, t = 0;
    if (ee > 1e-12f) {
        const float denominator = dd*ee-de*de;
        if (denominator > 1e-12f) s = std::clamp((de*f-c*ee)/denominator,0.0f,1.0f);
        t = (de*s+f)/ee;
        if (t < 0) { t = 0; s = dd > 1e-12f ? std::clamp(-c/dd,0.0f,1.0f) : 0.0f; }
        else if (t > 1) { t = 1; s = dd > 1e-12f ? std::clamp((de-c)/dd,0.0f,1.0f) : 0.0f; }
    } else if (dd > 1e-12f) {
        s = std::clamp(-c/dd,0.0f,1.0f);
    }
    on_axis = add(p,d,s);
    on_edge = add(a,e,t);
}

// From the triangle's closest point to the axis p..q; zero when it crosses.
Point separation(const Point& p, const Point& q, const Triangle& t, const Point& normal) {
    const float dp = dot(sub(p,t[0]),normal), dq = dot(sub(q,t[0]),normal);
    if ((dp > 0) != (dq > 0) && dp != dq) {
        const auto through = add(p,sub(q,p),dp/(dp-dq));
        const auto near = sub(through,closest_on_triangle(through,t));
        if (dot(near,near) < 1e-10f) return {};
    }
    Point best = sub(p,closest_on_triangle(p,t));
    const auto keep = [&](const Point& v) { if (dot(v,v) < dot(best,best)) best = v; };
    keep(sub(q,closest_on_triangle(q,t)));
    for (std::size_t i = 0; i < 3; ++i) {
        Point axis, edge;
        closest_segments(p,q,t[i],t[(i+1)%3],axis,edge);
        keep(sub(axis,edge));
    }
    return best;
}

// 0x6035D0: takes the approaching part of `v` away.
void slide(Point& v, const Point& n) {
    if (n[1] < 0) {
        const float flat = std::min(0.0f,v[0]*n[0]+v[2]*n[2]), up = std::min(0.0f,v[1]*n[1]);
        v = {v[0]-n[0]*flat,v[1]-n[1]*up,v[2]-n[2]*flat};
        return;
    }
    v = add(v,n,-std::min(0.0f,dot(v,n)));
}

}  // namespace

FootCapsule foot_capsule(bool venom, float floor_offset, bool steep) noexcept {
    // INFERENCE: a calf bone (the knee) of a standing hero is halfway between
    // his pelvis and the floor, his head bone 0.65 over the pelvis.
    const float knee = 0.5f*floor_offset;
    if (steep) return {(0.5f*knee+floor_offset)/1.5f, floor_offset+0.65f, venom ? 0.5f : 0.3f};  // 0x68A5F0
    return {venom ? (knee+floor_offset)*0.5f : (knee+2.5f*floor_offset)/3.5f, floor_offset+0.65f,
            venom ? 0.65f : 0.5f};
}

Point sweep_foot_capsule(CollisionSurface surface, const FootCapsule& body, const Point& from, const Point& to,
                         Point* momentum, std::optional<Point>* touched) {
    auto at = from, rest = sub(to,from);
    const float reach = std::sqrt(dot(rest,rest))+body.radius+kSkin;
    struct Face { Triangle triangle; Point normal; };
    std::vector<Face> faces;
    const float low = from[1]+body.base-reach, high = from[1]+body.end+reach;
    surface.visit(from[0]-reach,from[0]+reach,from[2]-reach,from[2]+reach,[&](const Triangle& t) {
        if (from[0]+reach < std::min({t[0][0],t[1][0],t[2][0]}) || from[0]-reach > std::max({t[0][0],t[1][0],t[2][0]}) ||
            from[2]+reach < std::min({t[0][2],t[1][2],t[2][2]}) || from[2]-reach > std::max({t[0][2],t[1][2],t[2][2]}) ||
            high < std::min({t[0][1],t[1][1],t[2][1]}) || low > std::max({t[0][1],t[1][1],t[2][1]})) return;
        const auto n = cross(sub(t[1],t[0]),sub(t[2],t[0]));
        const float size = std::sqrt(dot(n,n));
        if (size > 1e-9f) faces.push_back({t,{n[0]/size,n[1]/size,n[2]/size}});
    });
    for (int contact = 0; contact < kContacts; ++contact) {
        const float travel = std::sqrt(dot(rest,rest));
        if (travel < 1e-6f) return at;
        float first = travel;
        std::optional<Point> hit;
        for (const auto& face : faces) {
            // Conservative advancement: both shapes are convex, so along a
            // straight motion their distance is convex too and a face that is
            // not approached any more is never met.
            float moved = 0;
            for (int i = 0; i < 24 && moved < first; ++i) {
                const auto p = add(at,rest,moved/travel);
                const auto gap = separation({p[0],p[1]+body.base,p[2]},{p[0],p[1]+body.end,p[2]},face.triangle,face.normal);
                const float distance = std::sqrt(dot(gap,gap));
                Point n = distance > 1e-5f ? Point{gap[0]/distance,gap[1]/distance,gap[2]/distance}
                        : dot(face.normal,rest) > 0 ? Point{-face.normal[0],-face.normal[1],-face.normal[2]} : face.normal;
                const float approach = -dot(n,rest)/travel;
                if (approach <= 1e-5f) break;
                if (distance <= body.radius+kSkin*1.5f) {
                    first = moved;
                    hit = n;
                    break;
                }
                // A grazing wall can exhaust all iterations before contact.
                // Only the inward component closes the gap to its separating
                // plane. Keep the original stepping over kerbs and slopes.
                const float gap_to_skin = distance-body.radius-kSkin;
                moved += std::fabs(n[1]) < 1e-5f ? gap_to_skin/approach : gap_to_skin;
            }
        }
        at = add(at,rest,first/travel);
        if (!hit) return at;
        if (touched && !*touched) *touched = *hit;
        rest = {rest[0]*(1-first/travel),rest[1]*(1-first/travel),rest[2]*(1-first/travel)};
        slide(rest,*hit);
        // NATIVE: wedged between two surfaces the slide turns back, and he
        // would shake there. He stays.
        if (rest[0]*(to[0]-from[0])+rest[2]*(to[2]-from[2]) < 0) rest[0] = rest[2] = 0;
        if (momentum) slide(*momentum,*hit);
    }
    return at;
}

bool walk_foot_capsule(CollisionSurface surface, const FootCapsule& body, float floor_offset, Point& position,
                       const Point& step, float seconds, Point* momentum, float* normal_y) {
    auto to = add(position,{step[0],0,step[2]},1);
    const auto ground = ground_height(surface,{to[0],to[1]+floor_offset+kStandingProbe,to[2]},to[1]-kStandingSnap,normal_y);
    if (ground) {
        // Down over a kerb his edge still rests on: one frame of retail puts
        // him all the way down and the sweep lifts him again.
        const float drop = to[1]-*ground;
        to[1] = drop > 0 ? to[1]-drop*std::min(1.0f,seconds/kFrame) : *ground;
        if (std::fabs(to[1]-*ground) < 1e-3f) to[1] = *ground;
    }
    position = sweep_foot_capsule(surface,body,position,to,momentum);
    if (ground && std::fabs(position[1]-*ground) < 1e-3f) position[1] = *ground;
    return ground.has_value();
}

}  // namespace openusm::world

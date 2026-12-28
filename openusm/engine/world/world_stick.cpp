#include "world/world_stick.h"

#include <algorithm>
#include <cmath>

namespace openusm::world {
namespace {

constexpr float kEpsilon = 1e-4f;        // 0x8711FC, against squared lengths
constexpr float kTurnRate = 0.025f;      // 0x87E628, a frame
constexpr float kStickRate = 1.75f;      // 0x91F6D4, by the stick's own change
constexpr float kVerticalWall = 0.1f;    // 0x87E63C

float dot(const Point& a, const Point& b) { return a[0]*b[0]+a[1]*b[1]+a[2]*b[2]; }
Point add(const Point& a, const Point& b, float k) { return {a[0]+b[0]*k,a[1]+b[1]*k,a[2]+b[2]*k}; }
Point cross(const Point& a, const Point& b) {
    return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};
}
// 0x48A850: to that length; a null vector stays (1e-10).
Point resized(const Point& v, float length) {
    const float square = dot(v,v);
    if (!(square > 1e-10f)) return v;
    const float k = length/std::sqrt(square);
    return {v[0]*k,v[1]*k,v[2]*k};
}
Point flattened(const Point& v, const Point& n) { return add(v,n,-dot(v,n)); }  // 0x48B2B0
Point turned(const Point& v, const Point& axis, float sine, float cosine) {
    return add(add({v[0]*cosine,v[1]*cosine,v[2]*cosine},cross(axis,v),sine),axis,dot(axis,v)*(1-cosine));
}

}  // namespace

Point WorldStick::update(float x, float y, const Point& look, const Point& up, bool surface, float seconds) noexcept {
    float length = std::hypot(x,y);
    if (!(length > kEpsilon)) {  // 0x457C95
        *this = {};
        return {};
    }
    if (length > 1) {
        x /= length;
        y /= length;
        length = 1;
    }
    const float change = std::hypot(x-last_x,y-last_y);  // +0x40C
    Point forward = look, plane{0,1,0};
    if (surface && std::fabs(up[1]) < kVerticalWall) {  // 0x457EF8: up the face
        forward = {0,1,0};
        plane = up;
    }
    forward = resized(flattened(forward,plane),1);
    const auto right = resized(cross(plane,forward),1);

    // 0x457A40: the turn of the surface since the last frame carries the
    // direction along. Its angle is asin of the sine, so at most 90 degrees.
    if (dot(last_up,last_up) >= kEpsilon) {
        const auto axis = cross(last_up,up);
        const float square = dot(axis,axis);
        if (square >= 1e-6f) {
            const float sine = std::min(1.0f,std::sqrt(square));
            direction = turned(direction,resized(axis,1),sine,std::sqrt(1-sine*sine));
        }
    }
    // 0x457B70: and so does the turn of the stick itself, about `up`.
    if (dot(direction,direction) >= kEpsilon && last_x*last_x+last_y*last_y >= kEpsilon && x*x+y*y >= kEpsilon) {
        const float before = std::hypot(last_x,last_y);
        const float sine = std::clamp((last_y*x-y*last_x)/(before*length),-1.0f,1.0f);
        if (std::fabs(sine) >= 1e-6f) direction = turned(direction,up,sine,std::sqrt(1-sine*sine));
    }
    direction = resized(flattened(direction,up),length);

    // 0x4494F0: where the stick points now; the direction moves toward it.
    const auto f = resized(flattened(forward,up),1), r = resized(flattened(right,up),1);
    const auto target = add({f[0]*y,f[1]*y,f[2]*y},r,x);
    auto delta = add(target,direction,-1);
    const float limit = std::max(kTurnRate*seconds*60,kStickRate*change);
    if (dot(delta,delta) > limit*limit) delta = resized(delta,limit);
    direction = resized(add(direction,delta,1),1);
    last_x = x;
    last_y = y;
    last_up = up;
    return {direction[0]*length,direction[1]*length,direction[2]*length};
}

Point ledge_up(const WalkController::Ledge& ledge, float progress) noexcept {
    const auto& up = ledge.up;
    // A flat top squares the actor's rows at once (0x47D489), but the clip
    // still starts from the wall, whose normal is the ledge's -forward.
    const bool squared = !ledge.resume_normal && !ledge.from_ground && up[1] > 0.9f;
    const Point from = squared ?
        Point{-ledge.forward[0],-ledge.forward[1],-ledge.forward[2]} : up;
    const Point ahead = squared ? up : ledge.forward;
    const Point to = ledge.resume_normal ? *ledge.resume_normal : Point{0,1,0};
    float angle = std::atan2(dot(to,ahead),dot(to,from));
    if (std::fabs(angle) > 3.0f) angle = 3.14159265f;  // round a thin wall, over its edge
    angle *= std::clamp(progress,0.0f,1.0f);
    return resized(add({from[0]*std::cos(angle),from[1]*std::cos(angle),from[2]*std::cos(angle)},ahead,std::sin(angle)),1);
}

}  // namespace openusm::world

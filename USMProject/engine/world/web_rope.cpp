#include "world/web_rope.h"

#include "world/walk_controller.h"

#include <algorithm>
#include <cmath>

namespace openusm::world {
namespace {

Point add(const Point& a, const Point& b) { return {a[0]+b[0],a[1]+b[1],a[2]+b[2]}; }
Point sub(const Point& a, const Point& b) { return {a[0]-b[0],a[1]-b[1],a[2]-b[2]}; }
Point mul(const Point& a, float s) { return {a[0]*s,a[1]*s,a[2]*s}; }
float dot(const Point& a, const Point& b) { return a[0]*b[0]+a[1]*b[1]+a[2]*b[2]; }
float length(const Point& a) { return std::sqrt(dot(a,a)); }
Point cross(const Point& a, const Point& b) {
    return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};
}

}  // namespace

Point WebGrip::hand() const noexcept {
    const auto reach = sub(wrist,elbow);
    const auto size = length(reach);
    if (size < 1e-4f) return wrist;  // clip without a forearm track
    return add(wrist,mul(reach,std::min(0.25f,0.075f/size)));
}

void WebGrip::clear_forearm(std::vector<Point>& curve) const {
    const auto arm = sub(elbow,wrist);
    const auto size = length(arm);
    if (size < 1e-4f || curve.size() < 2) return;
    const auto axis = mul(arm,1/size);
    // A taut line can span metres in its first sample. Only subdivide the
    // bit pointing back down the arm. The loose tail is already sampled finely.
    const auto way = sub(curve[1],curve.front());
    const auto span = length(way);
    constexpr float radius = 0.085f, step = 0.035f;
    if (span > step && dot(way,axis) > span*0.5f) {
        const auto count = static_cast<std::size_t>(std::ceil(std::min(span,1.25f*size+radius+step)/step))-1;
        curve.insert(curve.begin()+1,count,Point{});
        for (std::size_t i = 1; i <= count; ++i)
            curve[i] = add(curve.front(),mul(way,step*static_cast<float>(i)/span));
    }
    // Push only the rendered points out of the forearm capsule. When the
    // line hangs straight along it, choose the side away from the torso.
    auto side = sub(outside,mul(axis,dot(outside,axis)));
    if (length(side) < 1e-4f)
        side = cross(axis,std::abs(axis[1]) < 0.9f ? Point{0,1,0} : Point{0,0,1});
    side = mul(side,1/length(side));
    bool guiding = false;
    for (std::size_t i = 1; i < curve.size(); ++i) {
        const auto local = sub(curve[i],wrist);
        const auto along = dot(local,axis);
        if (along <= -radius || along >= size+radius) continue;
        const auto centre = mul(axis,along);
        const auto beyond = along-std::clamp(along,0.0f,size);
        const auto away = sub(local,centre);
        const auto width = length(away);
        if (width*width+beyond*beyond >= radius*radius) {
            guiding = false;
            continue;
        }
        auto dir = width < 0.001f ? side : mul(away,1/width);
        // When a curl crosses the axis, neighbouring samples must go
        // around the arm. Opposite radii would draw straight through it.
        if (guiding && dot(side,dir) < 0.5f) {
            const auto tangent = cross(axis,side);
            dir = add(mul(side,0.5f),mul(tangent,dot(dir,tangent) < 0 ? -0.8660254f : 0.8660254f));
        }
        side = dir;
        guiding = true;
        curve[i] = add(wrist,add(centre,mul(dir,std::sqrt(radius*radius-beyond*beyond))));
    }
}

std::vector<Point> web_tube_curve(const std::vector<Point>& controls, int samples) {
    const auto count = controls.size();
    if (count < 2 || samples < 2) return controls;
    std::vector<Point> points;
    points.reserve(count+2);
    points.push_back(sub(mul(controls[0],2),controls[1]));
    points.insert(points.end(),controls.begin(),controls.end());
    points.push_back(sub(mul(controls[count-1],2),controls[count-2]));
    std::vector<Point> out;
    out.reserve((count-1)*static_cast<std::size_t>(samples)+1);
    for (std::size_t piece = 0; piece+3 < points.size(); ++piece) {
        for (int j = 0; j < samples; ++j) {
            // 0x5C2513..0x5C25C5: 1/6, 0.5, 2/3.
            const float t = static_cast<float>(j)/static_cast<float>(samples-1), t2 = t*t, t3 = t2*t;
            const std::array<float,4> weight{(1-t3)/6+(t2-t)*0.5f,t3*0.5f-t2+2.0f/3,
                                             (t-t3+t2)*0.5f+1.0f/6,t3/6};
            Point p{};
            for (std::size_t k = 0; k < 4; ++k) p = add(p,mul(points[piece+k],weight[k]));
            if (out.empty() || length(sub(p,out.back())) > 1e-5f) out.push_back(p);
        }
    }
    return out;
}

std::vector<Point> swing_line_controls(const SwingState& swing, const Point& hand) {
    const Point& anchor = swing.visual_point;
    const auto middle = mul(add(mul(hand,3),mul(anchor,2)),0.2f);
    const Point down{0,swing_render_sag(swing,hand),0};
    return {hand,sub(mul(add(hand,middle),0.5f),down),sub(mul(add(middle,anchor),0.5f),down),anchor};
}

void cut_web_curve(std::vector<Point>& curve, float max_length) {
    if (max_length < 0) return;
    float along = 0;
    for (std::size_t i = 1; i < curve.size(); ++i) {
        const auto piece = sub(curve[i],curve[i-1]);
        const float size = length(piece);
        if (along+size > max_length) {
            curve[i] = add(curve[i-1],mul(piece,(max_length-along)/size));
            curve.resize(i+1);
            return;
        }
        along += size;
    }
}

void WebDangler::set_position(std::size_t index, const Point& to) {
    auto& p = particles.at(index);
    p.previous = p.position;
    p.position = to;
    p.moved = true;
}

void WebDangler::frame_advance(CollisionSurface surface, float seconds) {
    if (!(seconds > 0)) return;
    for (auto& p : particles) {
        if (p.fixed) continue;
        if (!p.moved) p.previous = p.position;
        p.moved = false;
        p.velocity = add(p.velocity,mul(gravity,seconds));
        p.position = add(p.position,mul(p.velocity,seconds));
    }
    for (int pass = 0; pass < iterations; ++pass) {
        for (std::size_t i = 1; i < particles.size(); ++i) {
            auto& a = particles[i-1];
            auto& b = particles[i];
            auto along = sub(a.position,b.position);
            const float size = length(along), half = (size-b.rest)*0.5f;
            if (size > 1e-5f) along = mul(along,1/size);  // 0x88B1CC
            const float share_a = a.fixed ? 0.0f : b.fixed ? 2.0f : 1.0f;
            const float share_b = b.fixed ? 0.0f : a.fixed ? 2.0f : 1.0f;
            a.position = sub(a.position,mul(along,half*share_a));
            b.position = add(b.position,mul(along,half*share_b));
        }
    }
    for (auto& p : particles) {
        p.velocity = mul(sub(p.position,p.previous),1/seconds);
        const float speed = length(p.velocity);
        if (drag > 0.0001f && speed > 0.0001f)  // 0x57E25F..0x57E304
            p.velocity = mul(p.velocity,1-std::min(drag*seconds,speed)/speed);
    }
    if (!collide) return;
    // 0x57E5BC..0x57E72C: a 0.1 m ball that keeps 0.9 of its speed along the
    // surface and bounces back 0.2 of the rest. NATIVE: the way of the step is
    // tested with a ray, not the ball where it ends (0x533660).
    constexpr float radius = 0.1f;
    for (auto& p : particles) {
        if (p.fixed) continue;
        const auto way = sub(p.position,p.previous);
        const float size = length(way);
        if (size < 1e-5f) continue;
        const auto hit = scene_contact(surface,p.previous,add(p.position,mul(way,radius/size)));
        if (!hit) continue;
        const auto into = mul(hit->normal,dot(p.velocity,hit->normal));
        p.position = add(hit->point,mul(hit->normal,radius));
        p.velocity = add(mul(sub(p.velocity,into),0.9f),mul(into,-0.2f));
    }
}

WebDangler released_web(const std::vector<Point>& controls, const Point& velocity) {
    WebDangler web;
    web.collide = true;  // 0x481823
    const auto count = controls.size();
    if (count < 2) return web;
    for (std::size_t i = 0; i < count; ++i) {
        const std::size_t from = count-1-i;
        WebDangler::Particle p;
        p.position = p.previous = controls[from];
        p.velocity = mul(velocity,static_cast<float>(from)/static_cast<float>(count-1));  // 0x5806E6
        p.fixed = i == 0;
        if (i) p.rest = length(sub(p.position,web.particles[i-1].position));  // 0x5807DD
        web.particles.push_back(p);
    }
    return web;
}

void WebTail::place(const Point& hand) {
    // 0x466450 with a length of 1 (0x48747C): every piece 1/9 m (0x5809D6).
    rope.particles.assign(points,{});
    constexpr float piece = 1.0f/(points-1);
    for (std::size_t i = 0; i < points; ++i) {
        auto& p = rope.particles[i];
        p.position = p.previous = shape[i] = {hand[0],hand[1]-piece*static_cast<float>(i),hand[2]};
        p.rest = i ? piece : 0;
        p.fixed = i == 0;
    }
}

void WebTail::advance(CollisionSurface surface, const Point& hand, const Point& velocity, float seconds,
                      std::minstd_rand& random) {
    if (rope.particles.empty()) place(hand);
    // It streams away from where he goes: 20 down less his velocity, of which
    // at most 20 counts (0x47A629..0x47A6CC).
    const float speed = length(velocity);
    auto pull = sub({0,-20,0},speed > 20 ? mul(velocity,20/speed) : velocity);
    if (length(pull) < 0.0001f) pull = {0,-1,0};
    rope.gravity = pull;
    rope.drag = 5;         // 0x91F798
    rope.iterations = 16;  // 0x91F794
    rope.set_position(0,hand);
    rope.frame_advance(surface,seconds);

    const auto roll = [&](float range) { return std::uniform_real_distribution<float>(0,range)(random); };
    const float next = speed/25 > 0.9999f ? 1.0f : speed/25;  // 0x91F790
    if ((!(blend < 1) && next < 1) || curl < 0) {  // 0x47A781..0x47A7C3
        const float pick = roll(1);  // three weights of 0.33 (0x91F784)
        curl = pick < 0.33f ? 0 : pick < 0.66f ? 1 : pick < 0.99f ? 2 : -1;
        if (curl >= 0) {
            turns = 1+roll(2);
            axis = {roll(2)-1,roll(2)-1,roll(2)-1};
            const float size = length(axis);
            axis = size < 0.0001f ? Point{0,0,1} : mul(axis,1/size);
        }
    }
    blend = next;
    for (std::size_t i = 0; i < points; ++i) shape[i] = rope.particles[i].position;
    if (!(blend < 1)) return;

    // 0x47A8AE..0x47A9A5: a frame with y along the pull and z near `axis`.
    const auto y = mul(pull,1/length(pull));
    auto x = cross(y,axis);
    for (const Point& other : {Point{0,0,1},Point{1,0,0}})
        if (length(x) < 0.01f) x = cross(y,axis = other);
    x = mul(x,1/length(x));
    axis = cross(x,y);
    std::array<Point,points-1> goal{};
    bool shaped = curl >= 0;
    constexpr float circle = 6.28318531f;
    if (curl == 0) {  // 0x47AC0D: a step, then one loop of four points, again and again
        auto base = add(hand,mul(y,0.1f));
        int straight = 0, around = 0;
        for (auto& g : goal) {
            g = base;
            if (straight < 1) {
                ++straight;
                base = add(base,mul(y,0.1f));
            } else if (around <= 3) {
                const float angle = circle*static_cast<float>(around++)/3;
                g = add(base,add(mul(x,std::abs(std::cos(angle)-1)*0.1f),mul(y,std::sin(angle)*0.1f)));
            } else {
                straight = around = 0;
            }
        }
    } else if (shaped) {  // 0x47A9BD: a corkscrew, wide in the middle (1) or at the end (2)
        const float each = circle*turns/static_cast<float>(goal.size());
        float grow = 1.0f/static_cast<float>(goal.size()+1), angle = 0, wide = 0;
        const float radius = curl == 1 ? 0.2f : 0.1f;
        if (curl == 1) grow *= 2;
        auto base = hand;
        for (auto& g : goal) {
            angle += each;
            wide += grow;
            if (curl == 1 && wide >= 1) {
                wide = 1;
                grow = -std::abs(grow);
            } else if (curl == 1 && wide <= 0) {
                wide = 0;
                grow = std::abs(grow);
            }
            base = add(base,mul(y,0.05f));
            const float r = radius*wide*wide;
            g = add(base,add(mul(x,std::sin(angle)*r),mul(axis,std::cos(angle)*r)));
        }
    }
    if (!shaped) return;
    for (std::size_t i = 0; i < goal.size(); ++i)  // 0x47AED0: the faster, the more rope
        shape[i+1] = add(goal[i],mul(sub(shape[i+1],goal[i]),blend));
}

void SwingWebs::step(CollisionSurface surface, const SwingState& swing, const Point& hand,
                     const Point& velocity, float seconds) {
    for (auto& web : hanging) web.frame_advance(surface,seconds);  // 0x44C660
    if (swing.attached) {
        if (!swinging) {
            tail.curl = -1;  // fire_new_web 0x4789A0
            tail.place(hand);  // NATIVE: retail keeps the unseen tail on his hand
        }
        line = swing_line_controls(swing,hand);
        tail.advance(surface,hand,velocity,seconds,random);
    } else if (swinging) {  // cleanup_from_swing 0x48441B
        auto& web = hanging[next];
        web = released_web(line,velocity);
        next = (next+1)%hanging.size();
    }
    swinging = swing.attached;
}

}  // namespace openusm::world

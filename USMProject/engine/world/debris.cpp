#include "world/debris.h"

#include <algorithm>
#include <cmath>

namespace openusm::world::debris {

namespace {

Vec3 add(const Vec3& a, const Vec3& b, float k = 1) { return {a[0] + b[0] * k, a[1] + b[1] * k, a[2] + b[2] * k}; }
float dot(const Vec3& a, const Vec3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Vec3 cross(const Vec3& a, const Vec3& b) {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
Vec3 scaled(const Vec3& a, float k) { return {a[0] * k, a[1] * k, a[2] * k}; }
Vec3 unit(const Vec3& a) {
    const float length = std::sqrt(dot(a, a));
    return length > 1e-6f ? scaled(a, 1 / length) : a;
}

// A point of the piece's own space (from the box centre) in the world.
Vec3 turned(const Body& b, const Vec3& p) {
    return add(add(scaled(b.axes[0], p[0]), b.axes[1], p[1]), b.axes[2], p[2]);
}

// The inverse inertia of a solid box of mass 1 on a world vector.
Vec3 inverse_inertia(const Body& b, const Vec3& v) {
    Vec3 out{};
    for (std::size_t i = 0; i < 3; ++i) {
        const float u = std::max(b.shape.half[(i + 1) % 3], 0.02f), w = std::max(b.shape.half[(i + 2) % 3], 0.02f);
        out = add(out, b.axes[i], dot(v, b.axes[i]) * 3.0f / (u * u + w * w));
    }
    return out;
}

void turn(Body& b, float dt) {
    const float speed = std::sqrt(dot(b.spin, b.spin));
    if (speed < 1e-5f) return;
    const auto n = scaled(b.spin, 1 / speed);
    const float s = std::sin(speed * dt), c = std::cos(speed * dt);
    for (auto& axis : b.axes) axis = add(add(scaled(axis, c), cross(n, axis), s), n, dot(n, axis) * (1 - c));
    b.axes[0] = unit(b.axes[0]);
    b.axes[1] = unit(add(b.axes[1], b.axes[0], -dot(b.axes[1], b.axes[0])));
    b.axes[2] = add(b.axes[2], b.axes[0], -dot(b.axes[2], b.axes[0]));
    b.axes[2] = unit(add(b.axes[2], b.axes[1], -dot(b.axes[2], b.axes[1])));
}

void step_body(Body& b, float dt, const Trace& trace) {
    if (b.resting) return;
    b.velocity[1] -= kGravity * dt;
    if (const float speed = std::sqrt(dot(b.spin, b.spin)); speed > kMaxTurn) b.spin = scaled(b.spin, kMaxTurn / speed);
    // The centre against walls and floors.
    const auto next = add(b.position, b.velocity, dt);
    if (const auto wall = trace(b.position, next)) {
        const float into = dot(b.velocity, wall->normal);
        if (into < 0) b.velocity = add(b.velocity, wall->normal, -into);
        b.position = add(wall->point, wall->normal, 0.01f);
    } else {
        b.position = next;
    }
    turn(b, dt);
    b.contacts = 0;
    float sunk = 0;
    Vec3 out{0, 1, 0};
    struct Touch {
        Vec3 arm{}, normal{};
    };
    std::array<Touch, 8> touches;
    for (int corner = 0; corner < 8; ++corner) {
        const Vec3 local{(corner & 1 ? 1.0f : -1.0f) * b.shape.half[0], (corner & 2 ? 1.0f : -1.0f) * b.shape.half[1],
                         (corner & 4 ? 1.0f : -1.0f) * b.shape.half[2]};
        const auto arm = turned(b, local);
        const auto at = add(b.position, arm);
        const auto hit = trace({at[0], std::max(b.position[1], at[1]), at[2]}, {at[0], at[1] - 0.02f, at[2]});
        if (!hit) continue;
        touches[b.contacts++] = {arm, hit->normal};
        if (const float depth = dot(add(hit->point, at, -1), hit->normal); depth > sunk) {
            sunk = depth;
            out = hit->normal;
        }
    }
    for (int pass = 0; pass < 8; ++pass) {
        for (std::size_t i = 0; i < b.contacts; ++i) {
            const auto& [arm, n] = touches[i];
            const auto speed = add(b.velocity, cross(b.spin, arm));
            const float into = dot(speed, n);
            if (into >= 0) continue;
            const auto lever = cross(arm, n);
            const float push = -into / (1 + dot(lever, inverse_inertia(b, lever)));
            b.velocity = add(b.velocity, n, push);
            b.spin = add(b.spin, inverse_inertia(b, lever), push);
            const auto slide = add(speed, n, -into);
            const float sliding = std::sqrt(dot(slide, slide));
            if (sliding < 1e-4f) continue;
            const auto t = scaled(slide, -1 / sliding);
            const auto side = cross(arm, t);
            const float hold = std::min(sliding / (1 + dot(side, inverse_inertia(b, side))), push * kFriction);
            b.velocity = add(b.velocity, t, hold);
            b.spin = add(b.spin, inverse_inertia(b, side), hold);
        }
    }
    if (sunk > 0) b.position = add(b.position, out, sunk);
    // 0x7ABDAC. The retail figure is smoothed over the frames before.
    if (dot(b.velocity, b.velocity) + dot(b.spin, b.spin) > kRestSpeedSquared) b.calm = 0;
    else b.calm += dt;
    if (b.calm >= kRestSeconds && b.contacts >= kRestContacts) b.resting = true;
}

}  // namespace

Pose Body::pose() const noexcept {
    Pose out{};
    for (std::size_t row = 0; row < 3; ++row)
        for (std::size_t i = 0; i < 3; ++i) out[row * 4 + i] = axes[row][i];
    const auto origin = add(position, turned(*this, shape.center), -1);
    for (std::size_t i = 0; i < 3; ++i) out[12 + i] = origin[i];
    out[15] = 1;
    return out;
}

const Prop* Debris::find(std::uint32_t id) const noexcept {
    const auto found = std::find_if(props_.begin(), props_.end(), [&](const auto& p) { return p.id == id; });
    return found == props_.end() ? nullptr : &*found;
}

void Debris::remove(std::uint32_t id) {
    props_.erase(std::remove_if(props_.begin(), props_.end(), [&](const auto& p) { return p.id == id; }), props_.end());
}

bool Debris::start(std::uint32_t id, const std::vector<Shape>& shapes, const Vec3& velocity, float spread, float seconds,
                   int priority, const std::function<int()>& rand) {
    remove(id);
    Prop prop;
    prop.id = id;
    prop.priority = priority;
    prop.seconds = seconds < 0 ? kDefaultSeconds : seconds;
    // 0x4F7DAB: room for the slot and for its bodies.
    for (;;) {
        std::size_t slots = 0, bodies = 0;
        Prop* weakest = nullptr;
        for (auto& p : props_) {
            if (!p.moving) continue;
            ++slots;
            bodies += p.bodies.size();
            if (!weakest || p.priority < weakest->priority || (p.priority == weakest->priority && p.seconds < weakest->seconds))
                weakest = &p;
        }
        prop.moving = slots < kSlots && bodies + shapes.size() <= kBodies;
        if (prop.moving || !weakest || weakest->priority == 3) break;
        weakest->moving = false;
    }
    for (const auto& shape : shapes) {
        Body body;
        body.shape = shape;
        for (std::size_t row = 0; row < 3; ++row)
            for (std::size_t i = 0; i < 3; ++i) body.axes[row][i] = shape.pose[row * 4 + i];
        body.position = add({shape.pose[12], shape.pose[13], shape.pose[14]}, turned(body, shape.center));
        const auto draw = [&] { return static_cast<float>(rand() - 0x4000) * 6.103515625e-05f * spread; };
        if (prop.moving) {
            for (const std::size_t axis : {2u, 1u, 0u}) body.velocity[axis] = velocity[axis] + draw();
            for (const std::size_t axis : {2u, 1u, 0u}) body.spin[axis] = draw();
        }
        prop.bodies.push_back(body);
    }
    const bool started = prop.moving;
    props_.push_back(std::move(prop));
    return started;
}

void Debris::step(float dt, const Trace& trace) {
    for (auto& prop : props_) {
        if (!prop.moving) continue;
        // NATIVE: sixtieths at most, so a slow frame does not throw a piece
        // through the floor.
        const int steps = std::clamp(static_cast<int>(std::ceil(dt * 60.0f)), 1, 8);
        for (int i = 0; i < steps; ++i)
            for (auto& body : prop.bodies) step_body(body, dt / static_cast<float>(steps), trace);
        prop.seconds -= dt;
        if (prop.seconds < 0) prop.moving = false;
    }
}

}  // namespace openusm::world::debris

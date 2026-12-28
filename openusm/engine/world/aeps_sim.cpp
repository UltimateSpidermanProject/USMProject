#include "world/aeps_sim.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

namespace openusm::world::aeps {
namespace {

using format::aeps::Op;
using format::aeps::Value;
using format::aeps::Vec4;
namespace A = format::aeps;

Vec3 add(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 sub(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 mul(Vec3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }

// Random source of the value samplers: the CRT rand() imported at 0x86F2E8,
// scaled by 3.0518509e-05 = 1/32767 (0x87E690). VERIFIED call and scale;
// INFERENCE that the import is the MSVC CRT rand (LCG 214013 / 2531011).
int crt_rand(std::uint32_t& s) {
    s = s * 214013u + 2531011u;
    return static_cast<int>((s >> 16) & 0x7FFF);
}
float unit(std::uint32_t& s) { return static_cast<float>(crt_rand(s)) * 3.0518509e-05f; }

// 1dBu / 3dBu bulge (0x74EFB0 / 0x74F080): u < 0.5 ? 2u(1-u) : 1 - 2u(1-u).
// VERIFIED (fcom 0.5 at 0x74EFE0, both arms read).
float bulge(float u) {
    const float k = 2.0f * u * (1.0f - u);
    return u < 0.5f ? k : 1.0f - k;
}

// Rejection-sampled shapes loop at most 100 times (cmp 0x64, 0x752B06) and
// keep the last draw when they run out. VERIFIED.
constexpr int kMaxRejections = 100;

Vec3 sample3(const Value& v, std::uint32_t& rs) {
    const float* f = v.f.data();
    switch (v.cls) {
    case A::k1dPt: return {f[0], 0.0f, 0.0f};
    case A::k3dPt: case A::k4dPt: return {f[0], f[1], f[2]};  // 0x74F150 copy
    case A::k1dBx: { const float u = unit(rs); return {f[0] + u * (f[1] - f[0]), 0, 0}; }  // 0x74EEE0
    case A::k3dBx: {  // 0x74EF50: per component min f[i], max f[i+3]
        Vec3 o;
        float* c = &o.x;
        for (int i = 0; i < 3; ++i) { const float u = unit(rs); c[i] = f[i] + u * (f[i + 3] - f[i]); }
        return o;
    }
    case A::k1dBu: { const float u = bulge(unit(rs)); return {f[0] + u * (f[1] - f[0]), 0, 0}; }
    case A::k3dBu: {
        Vec3 o;
        float* c = &o.x;
        for (int i = 0; i < 3; ++i) { const float u = bulge(unit(rs)); c[i] = f[i] + u * (f[i + 3] - f[i]); }
        return o;
    }
    case A::kSphe: {  // 0x752870 {centre, radius}: cube rejection
        const float r = f[3];
        Vec3 p;
        for (int n = 0; n < kMaxRejections; ++n) {
            p = {(unit(rs) * 2.0f - 1.0f) * r, (unit(rs) * 2.0f - 1.0f) * r, (unit(rs) * 2.0f - 1.0f) * r};
            if (p.x * p.x + p.y * p.y + p.z * p.z <= r * r) break;
        }
        return add(p, {f[0], f[1], f[2]});
    }
    case A::kSpSu: {  // 0x753040: normalise((2u-1) x3) * radius + centre
        Vec3 p{unit(rs) * 2.0f - 1.0f, unit(rs) * 2.0f - 1.0f, unit(rs) * 2.0f - 1.0f};
        const float len = std::sqrt(p.x * p.x + p.y * p.y + p.z * p.z);
        if (len > 0.0f) p = mul(p, 1.0f / len);
        return add(mul(p, f[3]), {f[0], f[1], f[2]});
    }
    case A::kDisc: {  // 0x753490 {centre, U, V, radius}: square rejection
        const float r = f[9];
        float a = 0.0f, b = 0.0f;
        for (int n = 0; n < kMaxRejections; ++n) {
            a = (unit(rs) * 2.0f - 1.0f) * r;
            b = (unit(rs) * 2.0f - 1.0f) * r;
            if (a * a + b * b <= r * r) break;
        }
        return {f[0] + f[3] * a + f[6] * b, f[1] + f[4] * a + f[7] * b, f[2] + f[5] * a + f[8] * b};
    }
    case A::kCrcl: {  // 0x753830: angle = u * 2pi (0x87EE00); centre + r(U cos + V sin)
        // INFERENCE: which of cos/sin multiplies U (both orders give the circle).
        const float t = unit(rs) * 6.2831855f;
        const float c = std::cos(t), s = std::sin(t), r = f[9];
        return {f[0] + r * (f[3] * c + f[6] * s), f[1] + r * (f[4] * c + f[7] * s),
                f[2] + r * (f[5] * c + f[8] * s)};
    }
    case A::kLine: {  // 0x7531C0: p0 + d * u
        const float u = unit(rs);
        return {f[0] + f[3] * u, f[1] + f[4] * u, f[2] + f[5] * u};
    }
    case A::kXHSp: case A::kYHSp: case A::kZHSp: {
        // 0x752A40 / 0x752C40 / 0x752E40: the named axis in [0, r], the other
        // two in [-r, r], ball rejection, then + centre. VERIFIED for XHSp;
        // INFERENCE that Y/Z only swap the axis.
        const float r = f[3];
        const int axis = static_cast<int>(v.cls - A::kXHSp);
        Vec3 p;
        for (int n = 0; n < kMaxRejections; ++n) {
            float c[3];
            for (int i = 0; i < 3; ++i) {
                const float u = unit(rs);
                c[i] = (i == axis) ? u * r : (u * 2.0f - 1.0f) * r;
            }
            p = {c[0], c[1], c[2]};
            if (p.x * p.x + p.y * p.y + p.z * p.z <= r * r) break;
        }
        return add(p, {f[0], f[1], f[2]});
    }
    default: return {};
    }
}

const Value* slot(const Op& op, std::size_t i) {
    return i < op.slots.size() && op.slots[i].cls != 0 ? &op.slots[i] : nullptr;
}

Vec3 to_world(const Instance& in, Vec3 p) {
    return add(in.origin, add(add(mul(in.axis_x, p.x), mul(in.axis_y, p.y)), mul(in.axis_z, p.z)));
}
Vec3 rotate(const Instance& in, Vec3 p) {
    return add(add(mul(in.axis_x, p.x), mul(in.axis_y, p.y)), mul(in.axis_z, p.z));
}

// Inverse of to_world for orthonormal axes.
Vec3 to_local(const Instance& in, Vec3 p) {
    const Vec3 d = sub(p, in.origin);
    return {d.x * in.axis_x.x + d.y * in.axis_x.y + d.z * in.axis_x.z,
            d.x * in.axis_y.x + d.y * in.axis_y.y + d.z * in.axis_y.z,
            d.x * in.axis_z.x + d.y * in.axis_z.y + d.z * in.axis_z.z};
}

// The store takes no particle past the emitter's capacity (store +0x9C =
// emitter +0: 0x766268, 0x751ABB). VERIFIED.
void spawn(Instance& in, const A::Emitter& em, EmitterState& es, const Op& op, float dt) {
    const float rate = op.keys.size() > 2 ? op.keys[2] : 0.0f;
    const float mult = op.keys.size() > 3 ? op.keys[3] : 1.0f;
    int n = srca_count(dt, rate, mult, es.carry);
    while (n-- > 0 && es.particles.size() < em.capacity) {
        // 0x766200: every present slot is sampled in slot order; the
        // slot -> channel map and defaults below are VERIFIED for the
        // channels kept. INFERENCE: the exact interleave of the rand()
        // calls between slots (only the stream order is affected).
        Vec3 s[16];
        for (std::size_t i = 0; i < 16; ++i) {
            if (const Value* v = slot(op, i)) s[i] = sample3(*v, in.crt_rand);
        }
        Particle p;
        // slot0 -> ch0 (0x751330); a store in the system's space (+0xA1)
        // keeps it as sampled, 0x76652C.
        p.position = slot(op, 0) ? s[0] : Vec3{};
        if (!em.local) p.position = to_world(in, p.position);
        p.angle = slot(op, 5) ? s[5].x : 1.0f;                            // slot5 -> ch6, default 1
        p.age = 0.0f;                                                     // ch9 = 0
        p.life = slot(op, 8) ? s[8].x : 1.0f;                             // slot8 -> ch10, default 1
        p.velocity = slot(op, 10) ? (em.local ? s[10] : rotate(in, s[10])) : Vec3{};  // slot10 -> ch12 (0x765550)
        p.spin = slot(op, 11) ? s[11].x : 0.0f;                           // slot11 -> ch13, default 0
        p.seed = slot(op, 15) ? s[15].x : 0.0f;                           // slot15 -> ch20, default 0.0 (0x871780)
        // 0x76657F..0x7667A9. VERIFIED. INFERENCE: the system scale that
        // multiplies ch1, ch2 and ch7 is 1 (every effect starts unscaled).
        p.size = slot(op, 1) ? s[1].x : 1.0f;
        p.width = slot(op, 2) ? s[2].x : 1.0f;
        p.colour = slot(op, 3) ? s[3] : Vec3{1, 1, 1};
        p.alpha = slot(op, 4) ? s[4].x : 1.0f;
        p.height = slot(op, 6) ? s[6].x : 1.0f;
        p.frame = slot(op, 7) ? s[7].x : 0.0f;
        es.particles.push_back(p);
    }
}

// ch12 -= unit(d) * k / max(|d|^2, 0.001): 0x7647B3..0x76484A and
// 0x764A90..0x764B2A, d from the attractor to the particle. VERIFIED.
void attract(Particle& p, Vec3 d, float k) {
    const float square = std::fmax(d.x * d.x + d.y * d.y + d.z * d.z, 0.001f);  // 0x87E67C
    p.velocity = sub(p.velocity, mul(d, k / (square * std::sqrt(square))));
}

bool in_window(const Op& op, float t) {
    // 0x75221A..0x752236: run while keys[0] <= t <= keys[1].
    if (op.keys.size() < 2) return true;
    return op.keys[0] <= t && t <= op.keys[1];
}

void update(const Instance& in, const A::Emitter& em, EmitterState& es, const Op& op, float dt, std::vector<char>& dead) {
    const auto placed = [&](Vec3 p) { return em.local ? p : to_world(in, p); };
    switch (op.cls) {
    case A::kMove:  // 0x7656F0: ch0 += ch12 * dt; ch6 += dt * ch13. VERIFIED
        for (Particle& p : es.particles) {
            p.position = add(p.position, mul(p.velocity, dt));
            p.angle += dt * p.spin;
        }
        break;
    case A::kLife:  // 0x765680: ch9 += dt / ch10; >= 1 -> 0.9999 and kill (0x751D70). VERIFIED
        for (std::size_t i = 0; i < es.particles.size(); ++i) {
            Particle& p = es.particles[i];
            p.age += dt / p.life;
            if (p.age >= 1.0f) { p.age = 0.9999f; dead[i] = 1; }
        }
        break;
    case A::kForc:  // 0x767130: ch12 += keys[2..4] * dt. VERIFIED
        if (op.keys.size() >= 5) {
            const Vec3 f{op.keys[2], op.keys[3], op.keys[4]};
            for (Particle& p : es.particles) p.velocity = add(p.velocity, mul(f, dt));
        }
        break;
    case A::kVlDr:  // 0x767340: ch12 *= 1 + x + x^2/2 + x^3/6, x = -dt*keys[2]. VERIFIED
        if (op.keys.size() >= 3) {
            const float x = -dt * op.keys[2];
            const float k = ((x * (1.0f / 6.0f) + 0.5f) * x + 1.0f) * x + 1.0f;
            for (Particle& p : es.particles) p.velocity = mul(p.velocity, k);
        }
        break;
    case A::kAFIO:  // 0x766D20: ch4 fades in up to keys[2], holds keys[3], fades out after keys[4]. VERIFIED
        if (op.keys.size() >= 5)
            for (Particle& p : es.particles) {
                const float rise = op.keys[2], full = op.keys[3], fall = op.keys[4];
                p.alpha = p.age < rise ? p.age * (full / rise) : p.age < fall ? full
                        : p.age < 1.0f ? (1.0f - p.age) * (full / (1.0f - fall)) : 0.0f;
            }
        break;
    case A::kLnSc:  // 0x766EF0: ch1 += keys[2] * dt. VERIFIED
        if (op.keys.size() >= 3) for (Particle& p : es.particles) p.size += op.keys[2] * dt;
        break;
    case A::kLScW:  // 0x766FB0: the same on ch2. VERIFIED
        if (op.keys.size() >= 3) for (Particle& p : es.particles) p.width += op.keys[2] * dt;
        break;
    case A::kLScH:  // 0x767070: the same on ch7. VERIFIED
        if (op.keys.size() >= 3) for (Particle& p : es.particles) p.height += op.keys[2] * dt;
        break;
    case A::kPAtr:  // 0x7646F0: a point keys[2..4], strength keys[5]. VERIFIED
        if (op.keys.size() >= 6) {
            const Vec3 at = placed({op.keys[2], op.keys[3], op.keys[4]});
            for (Particle& p : es.particles) attract(p, sub(p.position, at), op.keys[5] * dt);
        }
        break;
    case A::kLAtr:  // 0x7648A0: the line keys[2..4] - keys[5..7], strength keys[8]. VERIFIED
        if (op.keys.size() >= 9) {
            const Vec3 at = placed({op.keys[2], op.keys[3], op.keys[4]});
            Vec3 along = sub(placed({op.keys[5], op.keys[6], op.keys[7]}), at);
            const float length = std::sqrt(along.x * along.x + along.y * along.y + along.z * along.z);
            if (length > 0.0f) along = mul(along, 1.0f / length);
            for (Particle& p : es.particles) {
                const Vec3 d = sub(p.position, at);
                const float t = d.x * along.x + d.y * along.y + d.z * along.z;
                attract(p, sub(d, mul(along, t)), op.keys[8] * dt);
            }
        }
        break;
    case A::kWPRf:  // 0x7674B0: bounces off the plane of normal keys[2..4] through keys[5..7]. VERIFIED
        // The plane is not transformed: a store in world space meets it in
        // the world (y = 0, the street, in the shipped effects).
        if (op.keys.size() >= 9) {
            Vec3 n{op.keys[2], op.keys[3], op.keys[4]};
            const float length = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
            if (length > 0.0f) n = mul(n, 1.0f / length);
            const auto along = [&](Vec3 v) { return v.x * n.x + v.y * n.y + v.z * n.z; };
            const float plane = along({op.keys[5], op.keys[6], op.keys[7]});
            for (Particle& p : es.particles)
                if (const float speed = along(p.velocity); along(p.position) < plane && speed < 0.0f)
                    p.velocity = sub(p.velocity, mul(n, speed * (1.0f + op.keys[8])));
        }
        break;
    case A::kClSh:  // 0x7671B0: ch3 between two colours while ch9 is in [keys[2], keys[6]]. VERIFIED
        if (op.keys.size() >= 10) {
            const float from = op.keys[2], to = op.keys[6];
            for (Particle& p : es.particles) {
                if (p.age < from || p.age > to || to == from) continue;
                const float t = (p.age - from) / (to - from);
                const auto mixed = [&](std::size_t k) {
                    return std::clamp(op.keys[k] + (op.keys[k + 4] - op.keys[k]) * t, 0.0f, 1.0f);
                };
                p.colour = {mixed(3), mixed(4), mixed(5)};
            }
        }
        break;
    default:
        // The rest: UNKNOWN, not ported. AngT needs the
        // camera and runs in build_billboards.
        break;
    }
}

float ftol(float v) { return std::trunc(v); }  // 0x822160 (_ftol): truncation

}  // namespace

int srca_count(float dt, float rate, float multiplier, float& carry) {
    // 0x766C20 (SrcA vt+0x30). VERIFIED.
    const float f = dt * rate + carry;
    const int n = static_cast<int>(ftol(f));
    carry = f - static_cast<float>(n);
    return n * static_cast<int>(ftol(multiplier));
}

Vec4 life_table(const Vec4* t, float age) {
    // 0x75B870: clamp to [0, 0.99] (0x87EB44), x = age * 15 (0x8A5A68),
    // linear between rows i and i+1. VERIFIED.
    if (age < 0.0f) age = 0.0f;
    if (age > 0.99f) age = 0.99f;
    const float x = age * 15.0f;
    const int i = static_cast<int>(ftol(x));
    const float k = x - static_cast<float>(i);
    const Vec4& a = t[i];
    const Vec4& b = t[i + 1];
    return {a.x + k * (b.x - a.x), a.y + k * (b.y - a.y), a.z + k * (b.z - a.z), a.w + k * (b.w - a.w)};
}

std::uint32_t temper_seed(std::uint32_t v) {
    // 0x75B7C0, VERIFIED.
    v ^= v >> 11;
    v ^= (v & 0xFF3A58ADu) << 7;
    v ^= (v & 0xFFFFDF8Cu) << 15;
    return v;
}

void start(Instance& in, const format::aeps::System* system, Vec3 origin, std::uint32_t seed) {
    in.system = system;
    in.origin = origin;
    in.time = 0.0f;
    in.crt_rand = seed;
    in.emitters.assign(system ? system->emitters.size() : 0, EmitterState{});
}

void advance(Instance& in, float dt) {
    if (!in.system) return;
    if (dt < 0.0f) dt = 0.0f;
    in.time += dt;
    for (std::size_t e = 0; e < in.emitters.size(); ++e) {
        EmitterState& es = in.emitters[e];
        const A::Emitter& em = in.system->emitters[e];
        const auto& ops = em.ops;
        // The system step (0x74BC6F..0x74BE6B): an emitter runs on its own
        // clock from +4; at +8 it stops and its particles go at once. The
        // frame that starts it covers the time since +4. VERIFIED.
        const float t = in.time - em.start;
        if (in.time >= em.end) {
            es.active = false;
            es.particles.clear();
            continue;
        }
        if (!es.active && t < 0.0f) continue;
        float step = std::exchange(es.active, true) ? dt : t;
        if (step > 0.3f) step = 0.3f;  // 0x752145..0x752152. VERIFIED
        // 0x752191: ops with +0x28 == 0 are spawners (vt+0x20), run first;
        // the rest are updaters (vt+0x1C) run over the store. VERIFIED.
        for (const Op& op : ops) {
            if (op.field28 == 0 && op.cls == A::kSrcA && in_window(op, t)) spawn(in, em, es, op, step);
        }
        std::vector<char> dead(es.particles.size(), 0);
        for (const Op& op : ops) {
            if (op.field28 != 0 && in_window(op, t)) update(in, em, es, op, step, dead);
        }
        // 0x751CA0 removes killed particles after the pass.
        std::size_t w = 0;
        for (std::size_t i = 0; i < es.particles.size(); ++i) {
            if (!dead[i]) es.particles[w++] = es.particles[i];
        }
        es.particles.resize(w);
    }
}

bool finished(const Instance& in) {
    if (!in.system || in.time >= in.ends) return true;
    if (live_particles(in) != 0) return false;
    for (const auto& em : in.system->emitters) {
        if (in.time >= em.end) continue;
        for (const Op& op : em.ops) {
            if (op.cls == A::kSrcA && op.keys.size() >= 2 && in.time - em.start <= op.keys[1]) return false;
        }
    }
    return true;
}

std::size_t live_particles(const Instance& in) {
    std::size_t n = 0;
    for (const auto& e : in.emitters) n += e.particles.size();
    return n;
}

void build_billboards(const Instance& in, Vec3 right, Vec3 up, std::vector<Billboard>& out) {
    if (!in.system) return;
    // The AEPS LCG 0x93AD40 is reseeded from every particle's ch20 before
    // its copies are drawn, so a local state reproduces it exactly.
    std::uint32_t lcg = 0;
    auto step = [&lcg]() {
        lcg = lcg * 0x41C64E6Du + 0x3039u;  // VERIFIED (0x75D31C..0x75D32C)
        return lcg;
    };
    // Position jitter random (0x75BDC0 >> 16, scaled by 1/65536 at 0x8B5544).
    auto jitter = [&](const Vec4& amp) {
        Vec3 r;
        r.x = (2.0f * static_cast<float>(step() >> 16) * 1.52587890625e-05f - 1.0f) * amp.x;
        r.y = (2.0f * static_cast<float>(step() >> 16) * 1.52587890625e-05f - 1.0f) * amp.y;
        r.z = (2.0f * static_cast<float>(step() >> 16) * 1.52587890625e-05f - 1.0f) * amp.z;
        return r;
    };
    for (std::size_t e = 0; e < in.emitters.size(); ++e) {
        const A::Emitter& em = in.system->emitters[e];
        // AngT 0x765A00: ch6 = atan2(ch12 . camera up, ch12 . camera right)
        // - pi/2, plus the camera's roll (0 here). VERIFIED.
        bool turn_to_velocity = false;
        for (const Op& op : em.ops) turn_to_velocity |= op.cls == A::kAngT && in_window(op, in.time - em.start);
        const auto angle_of = [&](const Particle& p) {
            if (!turn_to_velocity) return p.angle;
            const Vec3 v = em.local ? rotate(in, p.velocity) : p.velocity;
            const float x = v.x * right.x + v.y * right.y + v.z * right.z, y = v.x * up.x + v.y * up.y + v.z * up.z;
            return x == 0.0f && y == 0.0f ? p.angle : std::atan2(y, x) - 1.5707964f;  // 0x87EB28
        };
        if (em.shader_class <= 3) {
            // One quad per particle: up' = up cos - right sin, right' = right
            // cos + up sin, half extents ch1 (class 2: ch2 across, ch7 up),
            // colour ch3 * tint (class 0: the tint alone) and alpha ch4.
            // Class 3 picks cell ch8 of a strip of frame_columns; the row
            // moves v by whole textures. VERIFIED. The tint is white, as below.
            for (const Particle& p : in.emitters[e].particles) {
                const float ang = angle_of(p), ca = std::cos(ang), sa = std::sin(ang);
                const float across = em.shader_class == 2 ? p.width : p.size;
                const float high = em.shader_class == 2 ? p.height : p.size;
                const Vec3 R = mul(add(mul(right, ca), mul(up, sa)), across);
                const Vec3 U = mul(sub(mul(up, ca), mul(right, sa)), high);
                const Vec3 at = em.local ? to_world(in, p.position) : p.position;
                Billboard q;
                q.corner[0] = add(sub(at, R), U);
                q.corner[1] = add(add(at, R), U);
                q.corner[2] = sub(add(at, R), U);
                q.corner[3] = sub(sub(at, R), U);
                float u0 = 0.0f, u1 = 1.0f, v0 = 0.0f;
                if (em.shader_class == 3 && em.frame_columns > 0.0f) {  // 0x757A4E..0x757AC2
                    const float f = std::fmin(std::fmax(p.frame, 0.0f), em.last_frame);
                    v0 = ftol(f / em.frame_columns);
                    u0 = (ftol(f) - ftol(v0 * em.frame_columns)) / em.frame_columns;
                    u1 = u0 + 1.0f / em.frame_columns;
                }
                q.u[0] = q.u[3] = u0;
                q.u[1] = q.u[2] = u1;
                q.v[0] = q.v[1] = v0;
                q.v[2] = q.v[3] = v0 + 1.0f;
                const Vec3 rgb = em.shader_class == 0 ? Vec3{1, 1, 1} : p.colour;
                q.rgba[0] = rgb.x; q.rgba[1] = rgb.y; q.rgba[2] = rgb.z; q.rgba[3] = p.alpha;
                q.emitter = static_cast<int>(e);
                out.push_back(q);
            }
            continue;
        }
        if (!em.has_particle_shader) continue;  // classes 4..6: in no pack
        const A::ParticleShader& s = em.particle;
        // 0x75AFED: +0x18 == 0 lays the quads along the shader's own axes
        // (ripples, splashes, muzzle flashes). VERIFIED. They are those of the
        // system for a store in its space; INFERENCE: of the world otherwise.
        const auto fixed = [&](const Vec4& a) { const Vec3 v{a.x, a.y, a.z}; return em.local ? rotate(in, v) : v; };
        const Vec3 across = s.faces_camera ? right : fixed(s.fixed_right);
        const Vec3 along = s.faces_camera ? up : fixed(s.fixed_up);
        const int copies = static_cast<int>(ftol(s.copies));  // +0x520, <= 0 draws nothing
        const std::uint32_t frames = s.frame_count ? s.frame_count : 1u;
        for (const Particle& p : in.emitters[e].particles) {
            std::uint32_t bits;
            std::memcpy(&bits, &p.seed, 4);
            lcg = temper_seed(bits);  // per particle, before the copy loop
            // Seconds since birth: ch9 * ch10 * [+0x52C] + [+0x528].
            const float t = p.age * p.life * s.time_scale + s.time_offset;
            for (int c = 0; c < copies; ++c) {
                // Colour row (top 3 bits) * life table over age.
                const Vec4 rc = s.colour[step() >> 29];
                const Vec4 lc = life_table(s.colour_life.data(), p.age);
                // Size row * life table + bias; z/w are the pivot.
                const Vec4 rz = s.size[step() >> 29];
                const Vec4 lz = life_table(s.size_life.data(), p.age);
                const Vec4 size{rz.x * lz.x + s.size_bias.x, rz.y * lz.y + s.size_bias.y,
                                rz.z * lz.z + s.size_bias.z, rz.w * lz.w + s.size_bias.w};
                Vec3 pos = em.local ? to_world(in, p.position) : p.position;
                if (s.jitter == 1) {
                    // 0x76006C..0x760244 (variants with +0x14 == 1): offset +
                    // (velocity + jitter) * t + accel * t^2, clamped. VERIFIED.
                    // The result is then multiplied by the node scale
                    // (0x760273), so it is a position in the system's own
                    // space; the shipped clamps are +-100, which would leave
                    // nothing in most of the city as world positions. INFERENCE.
                    pos = to_local(in, pos);
                    const auto& b = s.jitter_block;
                    const Vec3 j0 = jitter(b[0]);
                    const Vec3 j1 = jitter(b[2]);
                    pos = add(pos, j0);
                    pos = add(pos, mul(add({b[1].x, b[1].y, b[1].z}, j1), t));
                    pos = add(pos, mul({b[3].x, b[3].y, b[3].z}, t * t));
                    pos.x = std::fmax(b[4].x, std::fmin(b[5].x, pos.x));
                    pos.y = std::fmax(b[4].y, std::fmin(b[5].y, pos.y));
                    pos.z = std::fmax(b[4].z, std::fmin(b[5].z, pos.z));
                    pos = to_world(in, pos);
                }
                Vec3 r = across, u = along;
                if (s.rotate == 1) {
                    // Two LCG steps, one row for both x and y (0x75D715..0x75D772).
                    step();
                    const Vec4& rr = s.rotation[step() >> 29];
                    const float ang = (t * rr.y + rr.x) * 0.017453292f - s.angle_factor * angle_of(p);
                    // INFERENCE: sign convention of the in-plane rotation.
                    const float ca = std::cos(ang), sa = std::sin(ang);
                    r = add(mul(across, ca), mul(along, sa));
                    u = sub(mul(along, ca), mul(across, sa));
                }
                std::uint32_t frame = 0;
                if (s.animated_frames == 1) {
                    step();
                    const Vec4& fr = s.frame[step() >> 29];
                    const std::uint32_t f = static_cast<std::uint32_t>(static_cast<std::int32_t>(ftol(t * fr.y + fr.x)));
                    frame = (f + (frames << 16)) % frames;  // 0x75DB34..0x75DB4E. VERIFIED
                }
                // Quad: corner0 = centre - R*pivot.x + U*pivot.y, then +R,
                // +R-U, -U (variant 0x75C1E0). Width/height are size.xy times
                // node scale (+0x7C..) / shader +0x28. INFERENCE: the node scale
                // equals shader +0x28 (always 0.005), so a size of 1 is one
                // world unit; the node scale's writer was not traced.
                const Vec3 R = mul(r, size.x);
                const Vec3 U = mul(u, size.y);
                Billboard q;
                q.corner[0] = add(sub(pos, mul(R, size.z)), mul(U, size.w));
                q.corner[1] = add(q.corner[0], R);
                q.corner[2] = sub(q.corner[1], U);
                q.corner[3] = sub(q.corner[0], U);
                // UV strip 0x9716B8: entry i = (i/frames, 0), entry 16+i =
                // (i/frames, 1); corners use frame, frame+1, frame+17, frame+16.
                const float u0 = static_cast<float>(frame) / static_cast<float>(frames);
                const float u1 = static_cast<float>(frame + 1) / static_cast<float>(frames);
                q.u[0] = u0; q.v[0] = 0.0f;
                q.u[1] = u1; q.v[1] = 0.0f;
                q.u[2] = u1; q.v[2] = 1.0f;
                q.u[3] = u0; q.v[3] = 1.0f;
                // Tint node +0x88 is taken as opaque white. INFERENCE.
                q.rgba[0] = rc.x * lc.x;
                q.rgba[1] = rc.y * lc.y;
                q.rgba[2] = rc.z * lc.z;
                q.rgba[3] = rc.w * lc.w;
                q.emitter = static_cast<int>(e);
                out.push_back(q);
            }
        }
    }
}

}  // namespace openusm::world::aeps

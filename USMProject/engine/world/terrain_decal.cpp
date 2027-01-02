#include "world/terrain_decal.h"

#include <cmath>
#include <cstring>

namespace openusm::world::decal {
namespace {

Vec3 add(const Vec3& a, const Vec3& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
Vec3 sub(const Vec3& a, const Vec3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
Vec3 scale(const Vec3& a, float s) { return {a[0] * s, a[1] * s, a[2] * s}; }
float dot(const Vec3& a, const Vec3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
// 0x401870 (out = a x b).
Vec3 cross(const Vec3& a, const Vec3& b) {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
// 0x4016C0: normalised in place only when |v|^2 > 1e-10 (0x86F854); a
// shorter vector (and NaN) is left as it is.
Vec3 normalise(const Vec3& v) {
    const float length2 = dot(v, v);
    if (!(length2 > kNormaliseEpsilon)) return v;
    return scale(v, 1.0f / std::sqrt(length2));
}

constexpr Vec3 kUp{0, 1, 0};        // 0x91FEBC
constexpr Vec3 kX{1, 0, 0};         // 0x91FEB0
constexpr Vec3 kZ{0, 0, 1};         // 0x91FEC8
constexpr Matrix kIdentity{{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}};  // 0x91FF50

// angle = _CIacos(n . up) and c = n x up, computed once before the entity
// is spawned (0x4EB519..0x4EB5D2).
struct SurfaceFrame {
    float angle;
    Vec3 c;
};
SurfaceFrame surface_frame(const Vec3& normal) {
    return {std::acos(dot(normal, kUp)), cross(normal, kUp)};
}

}  // namespace

std::optional<std::uint32_t> us_decal3d_mode(const std::uint8_t* material, std::size_t size) noexcept {
    if (!material || size < kDecalModeOffset + 4) return std::nullopt;
    std::uint32_t mode = 0;
    std::memcpy(&mode, material + kDecalModeOffset, sizeof(mode));
    return mode;
}

std::array<std::array<Vec3, 2>, 4> probe_segments(const Vec3& p, float h) {
    // 0x4CE2EC..0x4CE352: A = p + (h,h,h), B = p - (h,h,h); 0x4CE400..:
    // C = (p.x - h, p.y + h, p.z + h), D = (p.x + h, p.y - h, p.z - h).
    const Vec3 a{p[0] + h, p[1] + h, p[2] + h}, b{p[0] - h, p[1] - h, p[2] - h};
    const Vec3 c{p[0] - h, p[1] + h, p[2] + h}, d{p[0] + h, p[1] - h, p[2] - h};
    std::array<std::array<Vec3, 2>, 4> out{};
    out[0] = {{a, b}};
    out[1] = {{b, a}};
    out[2] = {{c, d}};
    out[3] = {{d, c}};
    return out;
}

std::optional<SurfaceHit> probe_surface(const Vec3& position, float half_extent, const SegmentQuery& query) {
    if (!query) return std::nullopt;
    for (const auto& segment : probe_segments(position, half_extent))
        if (auto hit = query(segment[0], segment[1])) return hit;
    return std::nullopt;
}

Matrix rotation(const Vec3& axis, float angle) {
    // 0x5BD4D0 (sin/cos from 0x588DB0), axis normalised by 1/|axis|.
    const float inv = 1.0f / std::sqrt(dot(axis, axis));
    const float x = axis[0] * inv, y = axis[1] * inv, z = axis[2] * inv;
    const float c = std::cos(angle), s = std::sin(angle), t = 1.0f - c;
    return {{x * x * t + c,     x * y * t - z * s, x * z * t + y * s, 0,
             x * y * t + z * s, y * y * t + c,     y * z * t - x * s, 0,
             x * z * t - y * s, y * z * t + x * s, z * z * t + c,     0,
             0,                 0,                 0,                 1}};
}

Matrix multiply(const Matrix& a, const Matrix& b) {
    Matrix out{};
    for (std::size_t r = 0; r < 4; ++r)
        for (std::size_t col = 0; col < 4; ++col) {
            float sum = 0;
            for (std::size_t k = 0; k < 4; ++k) sum += a[r * 4 + k] * b[k * 4 + col];
            out[r * 4 + col] = sum;
        }
    return out;
}

Vec3 transform_point(const Matrix& m, const Vec3& p) {
    // 0x501B20: row vector times the matrix, divided by w unless w == 0.
    float w = m[3] * p[0] + m[7] * p[1] + m[11] * p[2] + m[15];
    w = w == 0.0f ? w : 1.0f / w;
    return {{(m[0] * p[0] + m[4] * p[1] + m[8] * p[2] + m[12]) * w,
             (m[1] * p[0] + m[5] * p[1] + m[9] * p[2] + m[13]) * w,
             (m[2] * p[0] + m[6] * p[1] + m[10] * p[2] + m[14]) * w}};
}

SupportAxes support_axes(const Vec3& normal) {
    // 0x4EB6E8..0x4EB7AC: fabs(angle) compared with 0.01 (fcom / test ah,41h:
    // <= 0.01 and NaN take the flat axes). c is used unnormalised.
    const auto frame = surface_frame(normal);
    if (std::fabs(frame.angle) > kFlatAngle) return {cross(frame.c, normal), frame.c};
    return {kX, kZ};
}

std::array<Vec3, 4> support_corners(const Vec3& hit, const Vec3& normal, float radius) {
    // 0x4EB7AC..0x4EB9A2. The order does not matter: all four must hit.
    const auto axes = support_axes(normal);
    const auto t = scale(axes.tangent, radius), b = scale(axes.bitangent, radius);
    return {{sub(add(hit, b), t), add(add(hit, b), t), sub(sub(hit, b), t), add(sub(hit, b), t)}};
}

Matrix orientation(const Vec3& normal, const Vec3& direction) {
    const auto frame = surface_frame(normal);
    Matrix m = kIdentity;
    // 0x4EBDE6: the angle against the DOUBLE 0.01 (0x882D68).
    if (static_cast<double>(frame.angle) > 0.01) {
        // 0x4EBDF7..0x4EBE2F: a zero c (normal = -up) turns about X.
        const bool zero_c = dot(frame.c, frame.c) == 0.0f;
        m = rotation(zero_c ? kX : frame.c, frame.angle);
    }
    // 0x4EBE6E: the direction, normalised, against the zero global 0x95A764
    // (BSS, never stored; INFERENCE: (0,0,0)) with operator!= 0x48A990.
    auto d = normalise(direction);
    if (d == Vec3{0, 0, 0}) return m;
    // 0x4EBF20: v = M applied to -Z (the negated 0x91FEC8..0x91FED0).
    const auto v = transform_point(m, {-0.0f, -0.0f, -1.0f});
    const float spin = std::acos(dot(d, v));
    if (!(std::fabs(spin) > kFlatAngle)) return m;  // 0x4EBF85
    const float dn = std::fabs(dot(d, normal));
    Vec3 axis;
    if (dn < kFlatAngle) {
        // 0x4EBFE2: direction in the surface plane.
        // Both lie in the plane, so the axis is +-n. INFERENCE: opposite ones,
        // whose product is only rounding, take that limit too. The game's
        // direction (hand minus foot) is never that exact, the viewer's is.
        axis = cross(d, v);
        axis = dot(axis, axis) > 1e-6f ? normalise(axis) : normal;
    } else if (dn == 1.0f) {
        // 0x4EBFF9: along the normal, spin about the normal itself.
        axis = normal;
    } else {
        // 0x4EBFFF..0x4EC054: d is replaced by its projection on n x v,
        // normalised; the spin angle stays the one of the unprojected d.
        const auto w = cross(normal, v);
        d = normalise(scale(w, dot(d, w)));
        axis = normalise(cross(d, v));
    }
    // 0x4EC08C: |axis|^2 must be > 0. 0x4BAB00 composes M then R
    // (INFERENCE: argument order of 0x415A30 as for root x pose).
    if (dot(axis, axis) > 0.0f) m = multiply(m, rotation(axis, spin));
    return m;
}

std::uint8_t fade_alpha(float remaining, float lifetime) {
    const float x = 1.0f - remaining / lifetime;
    const float x2 = x * x;
    const float value = (1.0f - x2 * x2) * 255.0f + 0.5f;
    // 0x822160 (_ftol2) truncates toward zero; the byte keeps the low 8 bits.
    return static_cast<std::uint8_t>(static_cast<std::int32_t>(value) & 0xFF);
}

CreateResult Pool::create(std::uint32_t name, const Vec3& position, float lifetime, const Vec3& direction,
                          float radius, const SegmentQuery& query) {
    CreateResult result;
    if (!std::isfinite(lifetime) || (lifetime <= 0 && lifetime != kPermanentLifetime)) {
        result.outcome = Outcome::InvalidLifetime;
        return result;
    }
    const auto hit = probe_surface(position, kProbeHalfExtent, query);
    if (!hit) return result;
    // d. too close to a live decal (0x4EB648..0x4EB6E2).
    for (const auto& slot : slots_) {
        if (!slot.active) continue;
        const auto delta = sub(slot.position, hit->point);
        if (radius * radius + radius * radius > dot(delta, delta)) {
            result.outcome = Outcome::TooClose;
            return result;
        }
    }
    // f. every corner must stand on the world (0x4EBD04..0x4EBD6B).
    const auto reach = scale(hit->normal, kSupportReach);
    for (const auto& corner : support_corners(hit->point, hit->normal, radius)) {
        if (!query(add(corner, reach), sub(corner, reach))) {
            result.outcome = Outcome::Unsupported;
            return result;
        }
    }
    Decal decal;
    decal.name = name;
    decal.radius = radius;
    decal.position = add(hit->point, scale(hit->normal, kSurfaceLift));
    decal.transform = orientation(hit->normal, direction);
    decal.transform[12] = decal.position[0];
    decal.transform[13] = decal.position[1];
    decal.transform[14] = decal.position[2];
    // i. slot choice (0x4EC1D8..0x4EC211).
    std::optional<std::size_t> chosen;
    float best = kNoCandidate;
    for (std::size_t i = 0; i < slots_.size(); ++i) {
        if (!slots_[i].active) {
            chosen = i;
            break;
        }
        if (!slots_[i].permanent && (!chosen || slots_[i].remaining < best)) {
            best = slots_[i].remaining;
            chosen = i;
        }
    }
    if (!chosen) {
        result.outcome = Outcome::NoCapacity;
        return result;
    }
    result.evicted = slots_[*chosen].active;
    decal.active = true;
    decal.remaining = decal.lifetime = lifetime;
    decal.permanent = lifetime == kPermanentLifetime;
    // INFERENCE: a new entity renders with alpha 255 until the next frame
    // advance writes the fade byte (the same value at remaining == lifetime).
    decal.alpha = 255;
    slots_[*chosen] = decal;
    result.outcome = Outcome::Placed;
    result.slot = chosen;
    return result;
}

void Pool::frame_advance(float dt) {
    if (!(dt > 0) || !std::isfinite(dt)) return;
    for (auto& slot : slots_) {
        if (slot.permanent) continue;  // +0xD: no count down, no fade
        if (slot.active) slot.remaining -= dt;
        if (!slot.active) continue;    // no entity behind an inactive slot
        if (slot.remaining < 0.0f) {
            slot.active = false;       // 0x5D6F70 destroys the entity
            continue;
        }
        slot.alpha = fade_alpha(slot.remaining, slot.lifetime);
    }
}

std::size_t Pool::live() const noexcept {
    std::size_t n = 0;
    for (const auto& slot : slots_) n += slot.active ? 1u : 0u;
    return n;
}

}  // namespace openusm::world::decal

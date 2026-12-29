#include "format/pcmesh_geometry.h"

#include <cmath>
#include <cstring>
#include <new>
#include <stdexcept>

namespace openusm::format {
namespace {

/// Below this the triangle has no usable orientation. The value is a squared
/// area divided by four, so it is scale-free: the same test works for a 5-metre
/// prop and a 13,000-metre city block without a magic metre constant.
constexpr double kMinArea = 1e-12;

/// Squares are computed in double. The vertex data is float32 and the positions
/// run to thousands of units, so a float32 cross product loses the low bits of
/// a near-degenerate triangle and reports it as a clean zero-area one.
void face_normal(const float* p0, const float* p1, const float* p2,
                 double out[3]) noexcept {
    // Every float is widened EXPLICITLY. `-Wdouble-promotion` is on, and it is
    // right to be: the positions run to thousands of units in float32, and a
    // float32 cross product quietly loses the low bits of a near-degenerate
    // triangle and reports it as cleanly zero-area.
    const double q0[3] = {static_cast<double>(p0[0]), static_cast<double>(p0[1]),
                          static_cast<double>(p0[2])};
    const double q1[3] = {static_cast<double>(p1[0]), static_cast<double>(p1[1]),
                          static_cast<double>(p1[2])};
    const double q2[3] = {static_cast<double>(p2[0]), static_cast<double>(p2[1]),
                          static_cast<double>(p2[2])};
    const double e1[3] = {q1[0] - q0[0], q1[1] - q0[1], q1[2] - q0[2]};
    const double e2[3] = {q2[0] - q0[0], q2[1] - q0[1], q2[2] - q0[2]};
    out[0] = e1[1] * e2[2] - e1[2] * e2[1];
    out[1] = e1[2] * e2[0] - e1[0] * e2[2];
    out[2] = e1[0] * e2[1] - e1[1] * e2[0];
}

}  // namespace

Winding classify_triangle(const float* p0, const float* p1, const float* p2,
                          const float* normal) noexcept {
    if (p0 == nullptr || p1 == nullptr || p2 == nullptr) {
        return Winding::kDegenerate;
    }
    double n[3];
    face_normal(p0, p1, p2, n);
    const double len2 = n[0] * n[0] + n[1] * n[1] + n[2] * n[2];
    if (len2 <= 0.0 || len2 * 0.25 <= kMinArea) {
        return Winding::kDegenerate;
    }
    if (normal == nullptr) {
        // No verified normal for this layout, so only degeneracy is a claim the
        // bytes support. Returning a winding here would be inventing one.
        return Winding::kDegenerate;
    }
    for (int i = 0; i < 3; ++i) {
        if (normal[i] != normal[i]) {
            return Winding::kDegenerate;
        }
    }
    const double nn[3] = {static_cast<double>(normal[0]), static_cast<double>(normal[1]),
                          static_cast<double>(normal[2])};
    const double d = n[0] * nn[0] + n[1] * nn[1] + n[2] * nn[2];
    if (d == 0.0) {
        return Winding::kDegenerate;
    }
    return d < 0.0 ? Winding::kAntiparallelToNormal : Winding::kParallelToNormal;
}

Result<std::vector<Triangle>> expand_indices(const std::uint16_t* indices,
                                             std::size_t count,
                                             std::uint32_t primitive,
                                             std::uint32_t vertex_count) noexcept try {
    if (indices == nullptr) {
        return Error::ReadFailed;
    }
    // 6 is a triangle fan. The corpus contains ZERO of them, so accepting it
    // would be an untested code path -- and a fan's parity rule differs from a
    // strip's, which is exactly the sort of thing that is cheap to get wrong.
    if (primitive != 4 && primitive != 5) {
        return Error::UnknownClassId;
    }
    if (vertex_count == 0) {
        return Error::BadSize;
    }

    std::vector<Triangle> out;
    if (primitive == 4) {
        out.reserve(count / 3);
        for (std::size_t i = 0; i + 2 < count; i += 3) {
            const std::uint32_t a = indices[i];
            const std::uint32_t b = indices[i + 1];
            const std::uint32_t c = indices[i + 2];
            if (a >= vertex_count || b >= vertex_count || c >= vertex_count) {
                return Error::OffsetOutOfRange;
            }
            // A triangle LIST still needs the degenerate test: a list carries
            // its own explicit degenerates too, and the corpus has 92 of them.
            if (a == b || b == c || a == c) {
                continue;
            }
            out.push_back(Triangle{{a, b, c}});
        }
        return out;
    }

    // STRIP. Triangle t spans (t, t+1, t+2) and its geometric orientation
    // alternates with t's parity, so odd triangles swap corners 1 and 2 to
    // yield a consistently wound list.
    if (count < 3) {
        return out;
    }
    out.reserve(count);
    for (std::size_t t = 0; t + 2 < count; ++t) {
        const std::uint32_t a = indices[t];
        std::uint32_t b = indices[t + 1];
        std::uint32_t c = indices[t + 2];
        if (a >= vertex_count || b >= vertex_count || c >= vertex_count) {
            return Error::OffsetOutOfRange;
        }
        if ((t & 1u) != 0u) {
            const std::uint32_t tmp = b;
            b = c;
            c = tmp;
        }
        // Degenerate triangles are the sub-primitive separator. `0xFFFF` never
        // occurs in the corpus, so a renderer that does not skip them emits
        // garbage between every pair of sub-primitives.
        if (a == b || b == c || a == c) {
            continue;
        }
        out.push_back(Triangle{{a, b, c}});
    }
    return out;
} catch (const std::bad_alloc&) {
    return Error::OutOfMemory;
} catch (const std::length_error&) {
    return Error::OutOfMemory;
}

}  // namespace openusm::format
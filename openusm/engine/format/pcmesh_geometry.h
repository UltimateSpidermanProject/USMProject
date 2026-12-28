// ---------------------------------------------------------------------------
// openusm - PCMESH triangle topology: winding and strip expansion
//
// WHAT THIS ESTABLISHES, AND HOW
// -------------------------------
// P2.7R measured triangle winding over real PCMESH geometry. The measurement
// uses the vertex NORMAL that P2.7 already VERIFIED (float3 @12, strides 60/64)
// as its reference, so it needs no convexity assumption, no closed-manifold
// assumption and no object centroid, and it works on skinned meshes where a
// centroid argument would be meaningless.
//
// For a triangle (i0,i1,i2):
//     Nface = (P1 - P0) x (P2 - P0)
//     s     = sign(dot(Nface, N))
//
// De-alternating the strips first, the result over 1,851,423 non-degenerate
// triangles is:
//
//     1,843,062 NEGATIVE  = 99.5484 %
//         8,361 POSITIVE  =  0.4516 %
//
// So the authored index order produces a face normal ANTIPARALLEL to the stored
// vertex normal: vertices run CLOCKWISE as seen from the normal side. The
// residue is characterised rather than waved away: of 673 (mesh, vertex-
// definition) pairs, 415 are 100 % consistent, 257 have isolated exceptions with
// the correct sense dominating, and exactly **1** pair is inverted. There is no
// second convention, only a ~0.5 % authoring error rate spread across many
// meshes.
//
// CORROBORATION FROM THE RETAIL SOURCE (read-only, cited as provenance only).
// The PC path never re-orders an index: `ngl.cpp:482-499` loads with a bare
// `memcpy`, `ngl_vertexdef.cpp:123` forwards the primitive value with an
// identity `static_cast`, and `ngl_dx_draw.cpp:62` passes it straight to
// `DrawIndexedPrimitive`. There is therefore no code available to compensate
// for winding, because no code interprets it -- the data IS the convention.
// Every geometry pass then pins the cull mode explicitly to `D3DCULL_CW`
// (`us_person.cpp:1212, 1251, 1458, 1584, 1631`; `us_outline.cpp:99`); the only
// `D3DCULL_CCW` sites are outline-shell expansion passes, a deliberately
// two-sided silhouette rather than a mesh correction. `D3DRS_SHADEMODE` is never
// used, so culling is the only mechanism.
//
// The culling-mode DEFAULT is initialised by undecompiled retail code
// (`RenderState_t::Init`, `0x00774E40`), so the source establishes the
// convention only by INFERENCE from a render state -- which is why the corpus
// measurement above, not the source, is what makes this `VERIFIED`.
//
// STRIPS, AND WHY THIS FILE EXISTS
// --------------------------------
// A raw strip unroll alternates geometric orientation every triangle, and the
// raw corpus figure is 54.83 % / 56.41 % negative -- consistent with a raw
// unroll and NOT a convention. Two things a renderer must therefore do:
//
//   1. DE-ALTERNATE: for odd t, swap corners 1 and 2. Only then is 99.57 % of
//      the triangles consistently wound.
//   2. SKIP DEGENERATES: 1,576,284 triangles have zero area, and 483,163 of
//      them (stride 64) repeat a vertex exactly. The patterns `(i,i,i+1)` and
//      `(i,i+1,i+1)` occur 187,253 times EACH -- the canonical strip-restart
//      pair. Since `0xFFFF` never occurs (P2.7), **the degenerate triangle IS
//      the sub-primitive separator**, and a renderer that unrolls a strip
//      without skipping degenerates produces garbage.
//
// INDEPENDENCE: retail paths and addresses appear in comments as PROVENANCE
// only. No retail header, type, macro or symbol is used, included or linked.
// ---------------------------------------------------------------------------
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "core/result.h"

namespace openusm::format {

/// The orientation of a triangle's index order, as measured against the stored
/// vertex normal.
enum class Winding : std::uint8_t {
    kAntiparallelToNormal = 0,  ///< cross(e1,e2) . N < 0 -- the measured case
    kParallelToNormal,          ///< cross(e1,e2) . N > 0 -- never observed
    kDegenerate,                ///< zero area; has no orientation
};

/// The corpus-wide convention: index order runs CLOCKWISE as seen from the
/// normal side. `kAntiparallelToNormal` is what 99.5484 % of 1,851,423
/// non-degenerate triangles measure, after de-alternation.
inline constexpr Winding kMeasuredWinding = Winding::kAntiparallelToNormal;

/// One triangle, already de-alternated and already stripped of degenerates.
struct Triangle {
    std::uint32_t v[3] = {0, 0, 0};
};

/// Expands an index array into triangles, applying BOTH rules above.
///
/// `primitive` is the on-disk PCMESH value: 4 = triangle list, 5 = triangle
/// strip. A value of 6 (triangle fan) is refused rather than guessed at -- the
/// corpus contains zero of them, so an implementation would be untested.
///
/// The output is already consistent: every triangle returned has the SAME
/// measured winding, so a caller never has to think about parity.
[[nodiscard]] Result<std::vector<Triangle>> expand_indices(
    const std::uint16_t* indices, std::size_t count, std::uint32_t primitive,
    std::uint32_t vertex_count) noexcept;

/// Classifies one triangle by its positions and the stored normal at `normal`.
///
/// `normal` may be null, in which case only degeneracy is reported -- used for
/// layouts where P2.7 found no verified normal.
[[nodiscard]] Winding classify_triangle(const float* p0, const float* p1,
                                        const float* p2,
                                        const float* normal) noexcept;

/// The strip-restart separator test: a degenerate triangle that repeats a
/// vertex separates two sub-primitives, because `0xFFFF` is not used.
[[nodiscard]] constexpr bool is_strip_separator(const Triangle& t) noexcept {
    return t.v[0] == t.v[1] || t.v[1] == t.v[2] || t.v[0] == t.v[2];
}

}  // namespace openusm::format
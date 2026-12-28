// ---------------------------------------------------------------------------
// openusm - tests for the PCMESH vertex layout (P2.7)
//
// TWO KINDS OF TEST, KEPT APART.
//
//  A. SYNTHETIC (`PcmeshVertexTable.*`). The table's internal consistency and
//     the decoders' bounds behaviour, on hand-built vertices. Per method 13
//     no number here is format evidence.
//
//  B. REAL CORPUS (`PcmeshVertexCorpus.*`). The table is RE-MEASURED against the
//     shipped `.PCMESH` payloads and every row is checked. This is the test that
//     makes the C++ table trustworthy: if a row's claim stops holding, the table
//     and the data have diverged and the test says so. Skipped, never PASS, when
//     the retail install is absent.
//
// The corpus test re-derives its own denominators rather than trusting the
// evidence_* fields baked into the table, so a table that claimed a population
// it never measured would still fail.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <vector>

#include "core/result.h"
#include "format/pcmesh_geometry.h"
#include "format/pcmesh_vertex.h"
#include "test_harness.h"

using openusm::Error;
using openusm::format::AttributeConfidence;
using openusm::format::VertexAttribute;
using openusm::format::VertexLayout;
using openusm::format::vertex_layout_for;
using openusm::format::vertex_layout_for_stride;
using openusm::format::vertex_layouts;
using openusm::format::vertex_layout_strides;

namespace {

void w32(std::vector<std::uint8_t>& b, std::size_t at, std::uint32_t v) {
    if (at > b.size() || b.size() - at < 4) {
        ::openusm_test::fail(__FILE__, __LINE__,
                             "fixture buffer too small at offset " + std::to_string(at));
        return;
    }
    b[at + 0] = static_cast<std::uint8_t>(v & 0xFFu);
    b[at + 1] = static_cast<std::uint8_t>((v >> 8) & 0xFFu);
    b[at + 2] = static_cast<std::uint8_t>((v >> 16) & 0xFFu);
    b[at + 3] = static_cast<std::uint8_t>((v >> 24) & 0xFFu);
}

/// A stride-64 vertex shaped like the skinned layout the table describes.
/// SOFTWARE FIXTURE: the values are chosen to exercise the decoders.
std::vector<std::uint8_t> person_vertex() {
    std::vector<std::uint8_t> v(64, 0u);
    w32(v, 0, 0x3E4CCCCDu);    // position.x  = 0.2
    w32(v, 4, 0x3F333333u);    // position.y  = 0.7
    w32(v, 8, 0x00000000u);    // position.z  = 0.0
    w32(v, 12, 0xBF800000u);   // normal.x    = -1.0
    w32(v, 16, 0x00000000u);   // normal.y    =  0.0
    w32(v, 20, 0x00000000u);   // normal.z    =  0.0
    w32(v, 24, 0x3ECCCCCDu);   // uv.u        = 0.4
    w32(v, 28, 0x3F19999Au);   // uv.v        = 0.6
    w32(v, 32, 0x41200000u);   // bone index 0 = 10.0 (integer-valued float)
    w32(v, 36, 0xC1200000u);   // bone index 1 = -10.0  -> -10
    w32(v, 40, 0xBF800000u);   // bone index 2 = -1.0    -> -1
    w32(v, 44, 0xBF800000u);   // bone index 3 = -1.0    -> -1
    w32(v, 48, 0x3F19999Au);   // weight 0 = 0.6
    w32(v, 52, 0x3F333333u);   // weight 1 = 0.7   (sum 1.3, deliberately off)
    w32(v, 56, 0x00000000u);   // weight 2 = 0.0
    w32(v, 60, 0x00000000u);   // weight 3 = 0.0
    return v;
}

}  // namespace

// ===========================================================================
// A. Synthetic.
// ===========================================================================

OPENUSM_TEST(PcmeshVertexTable, holds_exactly_the_28_observed_names) {
    std::size_t n = 0;
    const VertexLayout* all = vertex_layouts(n);
    CHECK_EQ(n, std::size_t{28});
    CHECK_TRUE(all != nullptr);
    for (std::size_t i = 0; i < n; ++i) {
        CHECK_MSG(all[i].definition_name != nullptr, "every row names its definition");
        CHECK_MSG(all[i].stride != 0, "every row has a non-zero stride");
        CHECK_MSG(all[i].evidence_sections > 0,
                  "every row cites at least one real section");
        CHECK_MSG(all[i].evidence_vertices > 0,
                  "every row cites at least one real vertex");
    }
}

OPENUSM_TEST(PcmeshVertexTable, has_exactly_the_6_observed_strides) {
    std::size_t n = 0;
    const std::uint32_t* s = vertex_layout_strides(n);
    CHECK_EQ(n, std::size_t{6});
    const std::uint32_t expect[6] = {12, 20, 24, 32, 60, 64};
    for (std::size_t i = 0; i < n; ++i) {
        CHECK_EQ(s[i], expect[i]);
    }
}

OPENUSM_TEST(PcmeshVertexTable, every_name_is_distinct_and_stride_is_a_function) {
    std::size_t n = 0;
    const VertexLayout* all = vertex_layouts(n);
    for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t j = i + 1; j < n; ++j) {
            CHECK_MSG(std::strcmp(all[i].definition_name, all[j].definition_name) != 0,
                      "no duplicate vertex-definition name");
            const auto a = vertex_layout_for(all[i].definition_name);
            CHECK_MSG(a != nullptr, "a name resolves to its own row");
            CHECK_MSG(a->stride == all[i].stride,
                      "lookup returns the same stride the row declares");
        }
    }
}

OPENUSM_TEST(PcmeshVertexTable, a_shared_stride_does_not_merge_two_layouts) {
    // The whole reason there are 28 rows and not 6. If these two ever agree, the
    // table has been collapsed on the strength of a shared stride, which is the
    // error P2.7 exists to avoid.
    const VertexLayout* outline = vertex_layout_for("us_outline");
    const VertexLayout* ocean = vertex_layout_for("usocean");
    CHECK_TRUE(outline != nullptr);
    CHECK_TRUE(ocean != nullptr);
    if (!outline || !ocean) return;
    CHECK_EQ(outline->stride, ocean->stride);
    const auto oi = static_cast<std::size_t>(VertexAttribute::kNormal);
    CHECK_MSG(outline->offset[oi] != ocean->offset[oi],
              "us_outline and usocean share stride 32 but not a normal offset");
}

OPENUSM_TEST(PcmeshVertexTable, an_unknown_name_is_not_found) {
    CHECK_TRUE(vertex_layout_for("no_such_vertex_definition") == nullptr);
    CHECK_TRUE(vertex_layout_for("") == nullptr);
    // Case-sensitive: no evidence shows the engine folding case for this table,
    // and folding it here would be inventing behaviour.
    CHECK_TRUE(vertex_layout_for("USPERSON") == nullptr);
}

OPENUSM_TEST(PcmeshVertexTable, a_quotient_stride_that_disagrees_is_refused) {
    // P1-FMT.1 established the stride is a function of the name, so a caller
    // quoting a different stride has a bug and gets nullptr rather than a
    // silently-accepted row.
    CHECK_TRUE(vertex_layout_for_stride("usperson", 64) != nullptr);
    CHECK_TRUE(vertex_layout_for_stride("usperson", 24) == nullptr);
    CHECK_TRUE(vertex_layout_for_stride("no_such", 24) == nullptr);
}

OPENUSM_TEST(PcmeshVertexTable, every_offset_is_inside_its_own_stride) {
    std::size_t n = 0;
    const VertexLayout* all = vertex_layouts(n);
    for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t a = 0; a < static_cast<std::size_t>(VertexAttribute::kCount); ++a) {
            const int off = all[i].offset[a];
            if (off == openusm::format::kNoVertexAttribute) {
                continue;
            }
            CHECK_MSG(off >= 0 && static_cast<std::uint32_t>(off) < all[i].stride,
                      "a declared attribute offset lies inside the stride");
            // A slot that is not UNKNOWN must be VERIFIED or PARTIAL: the
            // inverse would mean an offset was published with no evidence.
            CHECK_MSG(all[i].confidence[a] != AttributeConfidence::kUnknown ||
                          off == openusm::format::kNoVertexAttribute,
                      "an offset implies at least PARTIAL evidence");
        }
    }
}

OPENUSM_TEST(PcmeshVertexTable, verified_rows_cite_a_near_total_percentage) {
    // The threshold applies ONLY to the attributes whose corpus test is a
    // PROPERTY -- "this field satisfies a relation that must hold" -- so a low
    // number means the table is wrong.
    //
    // It deliberately does NOT apply to UV0. UV's corpus test is a
    // FALSIFICATION: "this candidate is not a normal", measured as the fraction
    // of vertices whose |component| exceeds 1.0. A UV whose values all happen to
    // sit inside [0,1] scores 0% on that test while being a perfectly good UV,
    // so a near-total pass rate is the wrong expectation and requiring one would
    // have rejected the correct 31.80% result for `smsimple`. UV0 is VERIFIED
    // instead because a serialized D3D9 declaration in the source names the
    // slot AND the corpus falsifies the only alternative.
    const auto is_property_attr = [](VertexAttribute a) {
        return a == VertexAttribute::kPosition || a == VertexAttribute::kNormal ||
               a == VertexAttribute::kBoneWeights || a == VertexAttribute::kTangent;
    };
    std::size_t n = 0;
    const VertexLayout* all = vertex_layouts(n);
    for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t a = 0; a < static_cast<std::size_t>(VertexAttribute::kCount); ++a) {
            if (all[i].confidence[a] != AttributeConfidence::kVerified) continue;
            if (!is_property_attr(static_cast<VertexAttribute>(a))) continue;
            CHECK_MSG(all[i].evidence_pct[a] >= 9000,
                      "a VERIFIED property attribute means >= 90.00% of its "
                      "cited population");
        }
    }
}

OPENUSM_TEST(PcmeshVertexTable, uv_rows_were_not_established_by_a_pass_rate) {
    // The counterpart to the rule above, stated so a future edit cannot quietly
    // turn a UV row into a property claim.
    const auto ui = static_cast<std::size_t>(VertexAttribute::kUv0);
    const VertexLayout* smsimple = vertex_layout_for("smsimple");
    CHECK_TRUE(smsimple != nullptr);
    if (!smsimple) return;
    CHECK_MSG(smsimple->confidence[ui] == AttributeConfidence::kVerified,
              "smsimple's UV is VERIFIED on a declaration plus a falsification");
    CHECK_MSG(smsimple->evidence_pct[ui] < 9000,
              "and its cited percentage is a FALSIFICATION rate, which is low "
              "because most UVs of a tiled surface are inside [0,1]");
}

OPENUSM_TEST(PcmeshVertexDecoder, decodes_the_skinned_layout) {
    const VertexLayout* lay = vertex_layout_for("usperson");
    CHECK_TRUE(lay != nullptr);
    if (!lay) return;
    const auto v = person_vertex();
    auto p = openusm::format::vertex_position(v.data(), *lay);
    CHECK_OK(p, "position decodes");
    if (p) {
        CHECK_TRUE(std::fabs((*p)[0] - 0.2f) < 1e-6f);
        CHECK_TRUE(std::fabs((*p)[1] - 0.7f) < 1e-6f);
        CHECK_TRUE((*p)[2] == 0.0f);
    }
    auto nrm = openusm::format::vertex_normal(v.data(), *lay);
    CHECK_OK(nrm, "normal decodes");
    if (nrm) CHECK_TRUE((*nrm)[0] == -1.0f);
    auto uv = openusm::format::vertex_uv0(v.data(), *lay);
    CHECK_OK(uv, "uv decodes");
    if (uv) {
        CHECK_TRUE(std::fabs((*uv)[0] - 0.4f) < 1e-6f);
        CHECK_TRUE(std::fabs((*uv)[1] - 0.6f) < 1e-6f);
    }
    auto bi = openusm::format::vertex_bone_indices(v.data(), *lay);
    CHECK_OK(bi, "bone indices decode");
    if (bi) {
        CHECK_EQ((*bi)[0], 10);
        CHECK_EQ((*bi)[1], -10);
        CHECK_MSG((*bi)[2] == -1, "-1.0f reads as the -1 pad index");
        CHECK_MSG((*bi)[3] == -1, "-1.0f reads as the -1 pad index");
    }
    auto bw = openusm::format::vertex_bone_weights(v.data(), *lay);
    CHECK_OK(bw, "bone weights decode");
    if (bw) {
        CHECK_TRUE(std::fabs((*bw)[0] - 0.6f) < 1e-6f);
        CHECK_TRUE(std::fabs((*bw)[1] - 0.7f) < 1e-6f);
    }
}

OPENUSM_TEST(PcmeshVertexDecoder, an_absent_attribute_is_an_error_not_a_zero) {
    // `uscolorvol` is stride 12: POSITION only. Every other attribute must be
    // refused, because a decoder that returned a zero vector would be reporting
    // a value the file does not contain.
    const VertexLayout* lay = vertex_layout_for("uscolorvol");
    CHECK_TRUE(lay != nullptr);
    if (!lay) return;
    std::vector<std::uint8_t> v(12, 0u);
    w32(v, 0, 0x3F800000u);
    CHECK_OK(openusm::format::vertex_position(v.data(), *lay), "position decodes");
    CHECK_ERR(openusm::format::vertex_normal(v.data(), *lay), Error::OffsetOutOfRange,
              "no normal in a 12-byte vertex");
    CHECK_ERR(openusm::format::vertex_uv0(v.data(), *lay), Error::OffsetOutOfRange,
              "no uv in a 12-byte vertex");
    CHECK_ERR(openusm::format::vertex_color(v.data(), *lay), Error::OffsetOutOfRange,
              "no colour in a 12-byte vertex");
    CHECK_ERR(openusm::format::vertex_bone_weights(v.data(), *lay),
              Error::OffsetOutOfRange, "no weights in a 12-byte vertex");
}

OPENUSM_TEST(PcmeshVertexDecoder, an_unknown_attribute_publishes_no_offset) {
    // `usocean2` is stride 20 and its colour was left UNKNOWN, so the row
    // publishes NO offset at all. That is the invariant: an offset with UNKNOWN
    // confidence would invite a caller to read bytes no test established.
    const VertexLayout* lay = vertex_layout_for("usocean2");
    CHECK_TRUE(lay != nullptr);
    if (!lay) return;
    const auto i = static_cast<std::size_t>(VertexAttribute::kColor);
    CHECK_MSG(lay->confidence[i] == AttributeConfidence::kUnknown,
              "usocean2's colour is UNKNOWN");
    CHECK_MSG(lay->offset[i] == openusm::format::kNoVertexAttribute,
              "and no offset is published for it");
    std::vector<std::uint8_t> v(24, 0u);
    CHECK_ERR(openusm::format::vertex_color(v.data(), *lay), Error::OffsetOutOfRange,
              "the decoder refuses rather than reading unestablished bytes");
}

OPENUSM_TEST(PcmeshVertexDecoder, no_row_publishes_an_offset_it_cannot_support) {
    // The table-wide form of the rule above: confidence UNKNOWN implies no
    // offset, in every row.
    std::size_t n = 0;
    const VertexLayout* all = vertex_layouts(n);
    for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t a = 0; a < static_cast<std::size_t>(VertexAttribute::kCount); ++a) {
            if (all[i].confidence[a] != AttributeConfidence::kUnknown) continue;
            CHECK_MSG(all[i].offset[a] == openusm::format::kNoVertexAttribute,
                      "an UNKNOWN attribute publishes no offset");
        }
    }
}

OPENUSM_TEST(PcmeshVertexDecoder, a_null_vertex_is_refused) {
    const VertexLayout* lay = vertex_layout_for("usperson");
    CHECK_TRUE(lay != nullptr);
    if (!lay) return;
    CHECK_ERR(openusm::format::vertex_position(nullptr, *lay), Error::ReadFailed,
              "a null vertex pointer is refused");
}

OPENUSM_TEST(PcmeshVertexDecoder, colour_is_read_in_the_on_disk_byte_order) {
    // A D3DCOLOR is stored R,G,B,A. Reading it little-endian as a u32 therefore
    // yields 0xAARRGGBB, and the decoder must not byte-swap it.
    const VertexLayout* lay = vertex_layout_for("smsimple");
    CHECK_TRUE(lay != nullptr);
    if (!lay) return;
    std::vector<std::uint8_t> v(24, 0u);
    v[20] = 0x11; v[21] = 0x22; v[22] = 0x33; v[23] = 0xFF;
    auto c = openusm::format::vertex_color(v.data(), *lay);
    CHECK_OK(c, "colour decodes");
    if (c) CHECK_EQ(*c, 0xFF332211u);
}

// ===========================================================================
// A2. Winding and strip expansion. SOFTWARE TESTS.
//
// The winding constant is a CLAIM about the corpus; these tests only prove the
// classifier and the strip expander implement that claim consistently, and that
// they cannot be fooled by the cases that actually occur in the corpus.
// ===========================================================================

OPENUSM_TEST(PcmeshWinding, classifies_both_orientations_and_degenerates) {
    const float n_out[3] = {0.0f, 1.0f, 0.0f};
    // cross(e1, e2) for p1=(1,0,0), p2=(0,0,1) is -Y, so THAT order is
    // antiparallel to an up normal. The labels below are the corrected ones;
    // the first draft of this fixture had them swapped and so "failed" a
    // classifier that was right. Work is done out by hand so the expectation
    // is derived, not copied from the implementation.
    const float anti[3][3] = {{0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}};
    const float para[3][3] = {{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {1.0f, 0.0f, 0.0f}};
    CHECK_MSG(openusm::format::classify_triangle(para[0], para[1], para[2], n_out) ==
                  openusm::format::Winding::kParallelToNormal,
              "the order whose cross product is +Y is parallel to an up normal");
    CHECK_MSG(openusm::format::classify_triangle(anti[0], anti[1], anti[2], n_out) ==
                  openusm::format::Winding::kAntiparallelToNormal,
              "reversing it is antiparallel");
    // The three measured senses must be distinguishable: a classifier that
    // returned one answer for everything would pass a corpus test.
    const float collinear[3][3] = {{0.0f, 0.0f, 0.0f},
                                   {1.0f, 0.0f, 0.0f},
                                   {2.0f, 0.0f, 0.0f}};
    CHECK_MSG(openusm::format::classify_triangle(collinear[0], collinear[1],
                                                 collinear[2], n_out) ==
                  openusm::format::Winding::kDegenerate,
              "collinear vertices are degenerate");
    const float dup[3][3] = {{1.0f, 0.0f, 0.0f},
                             {1.0f, 0.0f, 0.0f},
                             {0.0f, 0.0f, 1.0f}};
    CHECK_MSG(openusm::format::classify_triangle(dup[0], dup[1], dup[2], n_out) ==
                  openusm::format::Winding::kDegenerate,
              "a repeated vertex is degenerate");
    CHECK_MSG(openusm::format::classify_triangle(anti[0], anti[1], anti[2], nullptr) ==
                  openusm::format::Winding::kDegenerate,
              "with no verified normal, no winding is claimed");
    CHECK_MSG(openusm::format::classify_triangle(nullptr, anti[1], anti[2], n_out) ==
                  openusm::format::Winding::kDegenerate,
              "a null vertex is refused");
}

OPENUSM_TEST(PcmeshWinding, expands_a_list_and_drops_its_degenerates) {
    // Two good triangles and one explicit degenerate, which the corpus has 92 of.
    const std::uint16_t idx[] = {0, 1, 2, 1, 1, 3, 4, 5, 6};
    auto t = openusm::format::expand_indices(idx, 9, 4, 7);
    CHECK_OK(t, "a triangle list expands");
    if (!t) return;
    CHECK_EQ(t->size(), std::size_t{2});
    for (const auto& tri : *t) {
        CHECK_MSG(!openusm::format::is_strip_separator(tri),
                  "no surviving triangle repeats a vertex");
    }
}

OPENUSM_TEST(PcmeshWinding, de_alternates_a_strip) {
    // A four-vertex strip unrolls to two triangles of OPPOSITE raw orientation,
    // so parity correction is what makes the result consistent.
    const std::uint16_t idx[] = {0, 1, 2, 3};
    auto t = openusm::format::expand_indices(idx, 4, 5, 4);
    CHECK_OK(t, "a strip expands");
    if (!t) return;
    CHECK_EQ(t->size(), std::size_t{2});
    // Triangle 0 keeps its order; triangle 1 has corners 1 and 2 swapped.
    CHECK_EQ((*t)[0].v[0], 0u);
    CHECK_EQ((*t)[0].v[1], 1u);
    CHECK_EQ((*t)[0].v[2], 2u);
    CHECK_EQ((*t)[1].v[0], 1u);
    CHECK_EQ((*t)[1].v[1], 3u);
    CHECK_EQ((*t)[1].v[2], 2u);
}

OPENUSM_TEST(PcmeshWinding, strip_separators_are_dropped) {
    // The corpus contains no 0xFFFF, so repeated vertices ARE the sub-primitive
    // separator. 483,163 of them; a renderer that keeps them emits garbage.
    // {0,1,2} is a real triangle; the repeated 2 makes the next two spans
    // degenerate separators; {2,3,4} is real again. Both separators drop out.
    const std::uint16_t idx[] = {0, 1, 2, 2, 3, 4};
    auto t = openusm::format::expand_indices(idx, 6, 5, 5);
    CHECK_OK(t, "a strip with separators expands");
    if (!t) return;
    CHECK_MSG(t->size() == std::size_t{2},
              "the two separator triangles are dropped, leaving two real ones");
    for (const auto& tri : *t) {
        CHECK_MSG(!openusm::format::is_strip_separator(tri),
                  "no surviving triangle repeats a vertex");
    }
}

OPENUSM_TEST(PcmeshWinding, refuses_what_the_corpus_does_not_contain) {
    const std::uint16_t idx[] = {0, 1, 2, 3, 4};
    // Triangle fan: ZERO instances in 71,992 sections.
    CHECK_ERR(openusm::format::expand_indices(idx, 5, 6, 5), Error::UnknownClassId,
              "primitive 6 is refused rather than guessed");
    CHECK_ERR(openusm::format::expand_indices(nullptr, 5, 4, 5), Error::ReadFailed,
              "a null index array is refused");
    const std::uint16_t oob[] = {0, 1, 99};
    CHECK_ERR(openusm::format::expand_indices(oob, 3, 4, 5), Error::OffsetOutOfRange,
              "an index past vertexCount is refused, not clamped");
    CHECK_ERR(openusm::format::expand_indices(idx, 5, 4, 0), Error::BadSize,
              "a zero vertexCount is refused");
}

OPENUSM_TEST(PcmeshWinding, the_measured_constant_is_antiparallel) {
    // The corpus measures 99.5484 % antiparallel. The runtime's declared
    // convention must match the measurement, or a renderer using it draws every
    // face inside-out.
    CHECK_TRUE(openusm::format::kMeasuredWinding ==
               openusm::format::Winding::kAntiparallelToNormal);
}

// ===========================================================================
// B. Real corpus. The table is RE-MEASURED against shipped PCMESH payloads.
// ===========================================================================

namespace {

std::string corpus_root() {
    const char* env = std::getenv("OPENUSM_CORPUS");
    return (env != nullptr && env[0] != '\0') ? std::string(env) : std::string();
}

std::uint32_t rd_u32(const std::uint8_t* p) {
    return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) |
           (static_cast<std::uint32_t>(p[2]) << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}

float rd_f32(const std::uint8_t* p) {
    const std::uint32_t bits = rd_u32(p);
    float out;
    std::memcpy(&out, &bits, sizeof(out));
    return out;
}

std::uint32_t dir_off(const std::uint8_t* b, std::size_t n, std::size_t at) {
    return at + 4 <= n ? rd_u32(b + at) : 0u;
}

std::string fixed_text(const std::uint8_t* b, std::size_t n, std::size_t at) {
    if (at + 32 > n || at == 0) return std::string();
    std::string out;
    for (int i = 4; i < 32; ++i) {
        const char c = static_cast<char>(b[at + static_cast<std::size_t>(i)]);
        if (c == '\0') break;
        out.push_back(c);
    }
    return out;
}

/// Walks every type-2 `PCM ` payload and re-measures the three claims the table
/// makes per vertex: POSITION against the mesh's own bounding sphere, NORMAL by
/// unit length, and BONE_WEIGHTS by the component sum. Denominators are
/// accumulated here, independently of the evidence_* fields in the table.
struct CorpusTally {
    std::size_t packs_read = 0;
    std::size_t containers = 0;
    std::size_t sections = 0;
    std::size_t position_ok = 0;
    std::size_t position_total = 0;
    std::size_t normal_ok = 0;
    std::size_t normal_total = 0;
    std::size_t weights_ok = 0;
    std::size_t weights_total = 0;
    std::size_t names_seen = 0;
    std::size_t names_unknown_to_table = 0;
    std::size_t index_arrays = 0;
    std::size_t index_bad = 0;
    std::size_t sentinel_hits = 0;
    std::size_t stride_conflicts = 0;
};

CorpusTally measure_corpus(const std::string& root, std::size_t pack_limit) {
    CorpusTally t;
    std::size_t nlay = 0;
    (void)vertex_layouts(nlay);  // forces the table to link in this TU

    // Enumerate the real pack files. The first version of this test built paths
    // as `root + "/pack" + N + ".PCPACK"`, which matches nothing in this corpus
    // -- the real names are AE.PCPACK, CITY_ARENA.PCPACK and so on -- so it walked
    // zero sections and reported an empty comparison set as a failure of the
    // table. A fabricated path is method 19's exact error.
    std::vector<std::string> packs;
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator(root, ec)) {
        if (ec) break;
        std::error_code ec2;
        if (!entry.is_regular_file(ec2)) continue;
        std::string up = entry.path().filename().string();
        for (char& ch : up) {
            if (ch >= 'a' && ch <= 'z') ch = static_cast<char>(ch - 'a' + 'A');
        }
        if (up.size() > 7 && up.compare(up.size() - 7, 7, ".PCPACK") == 0) {
            packs.push_back(entry.path().string());
        }
    }
    std::sort(packs.begin(), packs.end());
    if (packs.size() > pack_limit) packs.resize(pack_limit);
    t.packs_read = packs.size();
    if (packs.empty()) return t;

    // Directory walk, mirroring the P1-FMT.1 offsets exactly.
    for (const std::string& path : packs) {
        std::ifstream probe(path, std::ios::binary);
        if (!probe) continue;
        std::vector<std::uint8_t> data((std::istreambuf_iterator<char>(probe)),
                                        std::istreambuf_iterator<char>());
        const std::size_t n = data.size();
        if (n < 0x60) continue;
        // PCPACK header, per P1-FMT.1 / pcpack_directory.py:
        //   0x18 directory_offset, 0x1C res_dir_mash_size,
        //   data_base = directory_offset + mash.field_8.
        // Entries are then found by a 4-BYTE STRIDE scan over the directory
        // region, each 12 bytes: u32 hash, u32 (size<<8)|type, u32 rel_offset.
        //
        // The first version of this test read the count from offset 0x08 and
        // assumed a 12-BYTE stride. Both are wrong -- 0x08 is not a count and the
        // scan is 4-byte -- so it found zero entries and reported an empty
        // comparison set. Same shape of mistake as the P2.6 dictionary header
        // (defect #42): a field offset assumed rather than taken from the
        // committed evidence.
        const std::uint32_t doff = dir_off(data.data(), n, 0x18);
        const std::uint32_t dend = dir_off(data.data(), n, 0x1C);
        if (doff == 0 || doff + 0x10 > n || dend == 0 || dend > n) continue;
        const std::uint32_t data_base = doff + rd_u32(data.data() + doff + 8);
        if (data_base == 0 || data_base > n) continue;
        for (std::uint32_t en = doff + 0x10; en + 12 <= dend && en + 12 <= n; en += 4) {
            const std::uint32_t w1 = rd_u32(data.data() + en + 4);
            const std::size_t kind = w1 & 0xFFu;
            const std::size_t sz = w1 >> 8;
            const std::size_t rel = rd_u32(data.data() + en + 8);
            if (kind != 2 || sz == 0) continue;
            const std::size_t o = data_base + rel;
            if (o == 0 || o + sz > n || sz < 0x60) continue;
            const std::uint8_t* c = data.data() + o;
            const std::size_t cn = sz;
            if (std::memcmp(c, "PCM ", 4) != 0) continue;
            ++t.containers;

            const std::uint32_t dcount = rd_u32(c + 8);
            const std::uint32_t cdoff = rd_u32(c + 12);
            if (cdoff + dcount * 12u > cn) continue;
            for (std::uint32_t d = 0; d < dcount; ++d) {
                const std::size_t de = cdoff + d * 12u;
                // `de` is CONTAINER-relative, so the kind byte is read from `c`, not from
                // `data`. The first version read `data[de + 3]`, mixing the two
                // bases, and walked 3,876 containers to find 31 sections -- a
                // plausible-looking number that was simply the wrong bytes.
                // P1-FMT.1 calls this out: "all internal references are
                // container-absolute and never rebased".
                if (c[de + 3] != 2) continue;  // kind 2 == mesh
                const std::size_t mo = rd_u32(c + de + 4);
                if (mo + 0x40 > cn) continue;
                // sphere: center +0x20 (3 floats), radius +0x30
                const float cx = rd_f32(c + mo + 0x20);
                const float cy = rd_f32(c + mo + 0x24);
                const float cz = rd_f32(c + mo + 0x28);
                const float radius = rd_f32(c + mo + 0x30);
                if (!(radius > 0.0f) || radius > 1e7f) continue;
                const std::uint32_t sec_count = rd_u32(c + mo + 8);
                const std::uint32_t sec_table = rd_u32(c + mo + 12);
                if (sec_table + sec_count * 8u > cn) continue;
                for (std::uint32_t s = 0; s < sec_count; ++s) {
                    const std::size_t se = sec_table + s * 8u;
                    const std::size_t so = rd_u32(c + se + 4);
                    if (so + 0x60 > cn) continue;
                    const std::uint32_t stride = rd_u32(c + so + 0x48);
                    const std::uint32_t vc = rd_u32(c + so + 0x38);
                    const std::uint32_t vo = rd_u32(c + so + 0x3C);
                    const std::uint32_t vb = rd_u32(c + so + 0x40);
                    (void)vb;  // read so the offset is asserted to exist
                    const std::uint32_t vd = rd_u32(c + so + 0x54);
                    const std::string dn = fixed_text(c, cn, vd ? rd_u32(c + vd) : 0u);
                    if (!stride || !vc) continue;
                    if (vo + static_cast<std::size_t>(vc) * stride > cn) continue;
                    const VertexLayout* lay = dn.empty() ? nullptr
                                                         : vertex_layout_for(dn);
                    if (lay == nullptr) {
                        ++t.names_unknown_to_table;
                        continue;
                    }
                    if (lay->stride != stride) {
                        ++t.stride_conflicts;
                        continue;
                    }
                    ++t.sections;
                    const auto ai = static_cast<std::size_t>(VertexAttribute::kPosition);
                    const std::uint32_t poff = static_cast<std::uint32_t>(lay->offset[ai]);
                    for (std::uint32_t v = 0; v < vc; ++v) {
                        const std::uint8_t* p = c + vo + static_cast<std::size_t>(v) * stride;
                        if (lay->offset[ai] != openusm::format::kNoVertexAttribute) {
                            const float x = rd_f32(p + poff);
                            const float y = rd_f32(p + poff + 4);
                            const float z = rd_f32(p + poff + 8);
                            ++t.position_total;
                            const float dx = x - cx, dy = y - cy, dz = z - cz;
                            const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
                            if (dist <= radius * 1.001f) ++t.position_ok;
                        }
                        const auto ni = static_cast<std::size_t>(VertexAttribute::kNormal);
                        const std::uint32_t noff = static_cast<std::uint32_t>(lay->offset[ni]);
                        if (lay->offset[ni] != openusm::format::kNoVertexAttribute &&
                            lay->confidence[ni] == AttributeConfidence::kVerified) {
                            const float x = rd_f32(p + noff);
                            const float y = rd_f32(p + noff + 4);
                            const float z = rd_f32(p + noff + 8);
                            ++t.normal_total;
                            const float ln = std::sqrt(x * x + y * y + z * z);
                            if (ln >= 0.9f && ln <= 1.1f) ++t.normal_ok;
                        }
                        const auto wi = static_cast<std::size_t>(VertexAttribute::kBoneWeights);
                        const std::uint32_t woff = static_cast<std::uint32_t>(lay->offset[wi]);
                        if (lay->offset[wi] != openusm::format::kNoVertexAttribute &&
                            lay->confidence[wi] == AttributeConfidence::kVerified &&
                            woff + 16 <= stride) {
                            const float wsum = rd_f32(p + woff) + rd_f32(p + woff + 4) +
                                               rd_f32(p + woff + 8) + rd_f32(p + woff + 12);
                            ++t.weights_total;
                            if (std::fabs(wsum - 1.0f) <= 1e-3f) ++t.weights_ok;
                        }
                    }
                    // index element width: every u16 must be below vertexCount,
                    // and 0xFFFF must not occur at all.
                    const std::uint32_t ic = rd_u32(c + so + 0x2C);
                    const std::uint32_t io = rd_u32(c + so + 0x30);
                    if (ic && io + static_cast<std::size_t>(ic) * 2 <= cn) {
                        ++t.index_arrays;
                        bool ok = true;
                        for (std::uint32_t k = 0; k < ic; ++k) {
                            const std::uint16_t val =
                                static_cast<std::uint16_t>(rd_u32(c + io + k * 2) & 0xFFFFu);
                            if (val == 0xFFFFu) ++t.sentinel_hits;
                            if (val >= vc) { ok = false; break; }
                        }
                        if (!ok) ++t.index_bad;
                    }
                }
            }
        }
    }
    t.names_seen = nlay;
    return t;
}

}  // namespace

OPENUSM_TEST(PcmeshVertexCorpus, the_table_survives_being_re_measured) {
    const std::string root = corpus_root();
    if (root.empty()) {
        SKIP_AT("OPENUSM_CORPUS is not set; the retail install is absent");
    }
    // Packs are read in index order from whatever the root holds, so the tool
    // measures real payloads rather than a fixture.
    const CorpusTally t = measure_corpus(root, 618);

    // Printed FIRST, before any assertion. A test that only reports after its
    // assertions have run tells you nothing about which stage produced the zero,
    // and a zero here is exactly the case that needs explaining.
    std::printf("    [corpus] packs=%zu containers=%zu sections=%zu names-unknown=%zu "
                "stride-conflicts=%zu\n",
                t.packs_read, t.containers, t.sections, t.names_unknown_to_table,
                t.stride_conflicts);

    CHECK_MSG(t.packs_read > 0, "non-empty: real .PCPACK files were enumerated");
    CHECK_MSG(t.containers > 0, "non-empty: PCM containers were found");
    CHECK_MSG(t.sections > 1000,
              "non-empty: real vertex sections were actually walked");
    CHECK_MSG(t.position_total > 1000,
              "non-empty: positions were actually compared");
    CHECK_MSG(t.names_unknown_to_table == 0,
              "every vertex-definition name in the corpus is in the table");
    CHECK_MSG(t.stride_conflicts == 0,
              "the table's stride agrees with the file for every section");

    // POSITION. The 2 known float32-rounding exceptions are in one mesh whose
    // bounding sphere radius is 0.00016, so the threshold is a percentage and
    // the count of exceptions is printed rather than demanded to be zero.
    const double pos_pct = 100.0 * static_cast<double>(t.position_ok) /
                           static_cast<double>(t.position_total);
    std::printf("    [corpus] POSITION inside sphere : %zu / %zu (%.4f%%)\n",
                t.position_ok, t.position_total, pos_pct);
    CHECK_MSG(pos_pct > 99.99,
              "POSITION holds on essentially every real vertex");

    // NORMAL, over the rows the table claims VERIFIED.
    if (t.normal_total > 0) {
        const double nrm_pct = 100.0 * static_cast<double>(t.normal_ok) /
                               static_cast<double>(t.normal_total);
        std::printf("    [corpus] NORMAL unit length    : %zu / %zu (%.4f%%)\n",
                    t.normal_ok, t.normal_total, nrm_pct);
        CHECK_MSG(t.normal_ok == t.normal_total,
                  "every vertex the table calls a normal is unit length");
    } else {
        CHECK_MSG(false, "VACUOUS: no normal rows were exercised");
    }

    // BONE_WEIGHTS, over the rows the table claims VERIFIED.
    if (t.weights_total > 0) {
        const double w_pct = 100.0 * static_cast<double>(t.weights_ok) /
                             static_cast<double>(t.weights_total);
        std::printf("    [corpus] BONE_WEIGHTS sum to 1 : %zu / %zu (%.4f%%)\n",
                    t.weights_ok, t.weights_total, w_pct);
        CHECK_MSG(t.weights_ok == t.weights_total,
                  "every vertex the table calls a weight sums to 1");
    } else {
        CHECK_MSG(false, "VACUOUS: no weight rows were exercised");
    }

    // INDEX: u16 elements, below vertexCount, with no 0xFFFF anywhere.
    std::printf("    [corpus] index arrays          : %zu, out-of-range %zu, "
                "0xFFFF hits %zu\n", t.index_arrays, t.index_bad, t.sentinel_hits);
    CHECK_MSG(t.index_arrays > 0, "non-empty: index arrays were read");
    CHECK_EQ(t.index_bad, std::size_t{0});
    CHECK_MSG(t.sentinel_hits == 0,
              "0xFFFF never occurs, so there is no restart sentinel");
}

// ===========================================================================
// B2. Real corpus: the WINDING convention, re-measured through the runtime's
//     own classifier and strip expander, so the constant in the header is
//     checked against the shipped data rather than against my arithmetic.
// ===========================================================================

OPENUSM_TEST(PcmeshWindingCorpus, the_corpus_is_wound_antiparallel_to_the_normals) {
    const std::string root = corpus_root();
    if (root.empty()) {
        SKIP_AT("OPENUSM_CORPUS is not set; the retail install is absent");
    }

    std::size_t tris = 0, antiparallel = 0, parallel = 0, degenerate = 0;
    std::size_t list_tris = 0, strip_tris = 0;

    for (std::size_t pn = 0; pn < 618; ++pn) {
        std::vector<std::string> packs;
        std::error_code ec;
        for (const auto& entry : std::filesystem::directory_iterator(root, ec)) {
            if (ec) break;
            std::error_code ec2;
            if (!entry.is_regular_file(ec2)) continue;
            std::string up = entry.path().filename().string();
            for (char& ch : up) {
                if (ch >= 'a' && ch <= 'z') ch = static_cast<char>(ch - 'a' + 'A');
            }
            if (up.size() > 7 && up.compare(up.size() - 7, 7, ".PCPACK") == 0) {
                packs.push_back(entry.path().string());
            }
        }
        if (packs.empty()) break;
        if (pn >= packs.size()) break;
        std::ifstream in(packs[pn], std::ios::binary);
        if (!in) continue;
        std::vector<std::uint8_t> data((std::istreambuf_iterator<char>(in)),
                                        std::istreambuf_iterator<char>());
        const std::size_t n = data.size();
        if (n < 0x60) continue;
        const std::uint32_t doff = dir_off(data.data(), n, 0x18);
        const std::uint32_t dend = dir_off(data.data(), n, 0x1C);
        if (doff == 0 || doff + 0x10 > n || dend == 0 || dend > n) continue;
        const std::uint32_t base = doff + rd_u32(data.data() + doff + 8);
        if (base == 0 || base > n) continue;
        for (std::uint32_t en = doff + 0x10; en + 12 <= dend && en + 12 <= n; en += 4) {
            const std::uint32_t w1 = rd_u32(data.data() + en + 4);
            if ((w1 & 0xFFu) != 2) continue;
            const std::size_t sz = w1 >> 8;
            const std::size_t o = base + rd_u32(data.data() + en + 8);
            if (sz == 0 || o == 0 || o + sz > n || sz < 0x60) continue;
            const std::uint8_t* c = data.data() + o;
            const std::size_t cn = sz;
            if (std::memcmp(c, "PCM ", 4) != 0) continue;
            const std::uint32_t dcount = rd_u32(c + 8);
            const std::uint32_t cdoff = rd_u32(c + 12);
            if (cdoff + dcount * 12u > cn) continue;
            for (std::uint32_t d = 0; d < dcount; ++d) {
                const std::size_t de = cdoff + d * 12u;
                if (c[de + 3] != 2) continue;  // kind 2 == mesh
                const std::size_t mo = rd_u32(c + de + 4);
                if (mo + 0x40 > cn) continue;
                const std::uint32_t scount = rd_u32(c + mo + 8);
                const std::uint32_t stab = rd_u32(c + mo + 12);
                if (stab + scount * 8u > cn) continue;
                for (std::uint32_t si = 0; si < scount; ++si) {
                    const std::size_t so = rd_u32(c + stab + si * 8u + 4);
                    if (so + 0x60 > cn) continue;
                    const std::uint32_t stride = rd_u32(c + so + 0x48);
                    const std::uint32_t vc = rd_u32(c + so + 0x38);
                    const std::uint32_t vo = rd_u32(c + so + 0x3C);
                    const std::uint32_t ic = rd_u32(c + so + 0x2C);
                    const std::uint32_t io = rd_u32(c + so + 0x30);
                    const std::uint32_t prim = rd_u32(c + so + 0x28);
                    const std::uint32_t vd = rd_u32(c + so + 0x54);
                    // Only strides 60 and 64 have a VERIFIED normal, and a
                    // winding measured against a wrong reference is worthless.
                    if (stride != 60 && stride != 64) continue;
                    if (!vc || !ic || !stride) continue;
                    if (vo + vc * stride > cn || io + ic * 2u > cn) continue;
                    if (!vd) continue;
                    const std::string dn = fixed_text(c, cn, rd_u32(c + vd));
                    const VertexLayout* lay = dn.empty() ? nullptr
                                                          : vertex_layout_for(dn);
                    if (lay == nullptr) continue;
                    const auto ni = static_cast<std::size_t>(VertexAttribute::kNormal);
                    if (lay->offset[ni] == openusm::format::kNoVertexAttribute) continue;
                    const auto nOff = static_cast<std::size_t>(lay->offset[ni]);

                    std::vector<std::uint16_t> idx(ic);
                    for (std::uint32_t k = 0; k < ic; ++k) {
                        idx[k] = static_cast<std::uint16_t>(
                            rd_u32(c + io + k * 2u) & 0xFFFFu);
                    }
                    auto tris_out = openusm::format::expand_indices(
                        idx.data(), idx.size(), prim, vc);
                    if (!tris_out) continue;
                    for (const auto& tri : *tris_out) {
                        const float* p0 = reinterpret_cast<const float*>(c + vo + tri.v[0] * stride);
                        const float* p1 = reinterpret_cast<const float*>(c + vo + tri.v[1] * stride);
                        const float* p2 = reinterpret_cast<const float*>(c + vo + tri.v[2] * stride);
                        const float* nn = reinterpret_cast<const float*>(c + vo + tri.v[0] * stride + nOff);
                        float n3[3] = {nn[0], nn[1], nn[2]};
                        ++tris;
                        if (prim == 4) ++list_tris; else ++strip_tris;
                        const auto w = openusm::format::classify_triangle(p0, p1, p2, n3);
                        if (w == openusm::format::Winding::kAntiparallelToNormal) ++antiparallel;
                        else if (w == openusm::format::Winding::kParallelToNormal) ++parallel;
                        else ++degenerate;
                    }
                }
            }
        }
    }

    std::printf("    [winding] triangles=%zu (list=%zu strip=%zu) antiparallel=%zu "
                "parallel=%zu degenerate=%zu\n",
                tris, list_tris, strip_tris, antiparallel, parallel, degenerate);

    CHECK_MSG(tris > 100000, "non-empty: real triangles were classified");
    const double pct = 100.0 * static_cast<double>(antiparallel) /
                       static_cast<double>(antiparallel + parallel);
    std::printf("    [winding] antiparallel = %.4f%% of %lld non-degenerate\n",
                pct, static_cast<long long>(antiparallel + parallel));
    // The convention, not "mostly". The corpus measures 99.55%; requiring 99%
    // keeps the assertion meaningful while tolerating the documented residue of
    // roughly half a percent, characterised in the report.
    CHECK_MSG(pct > 99.0,
              "the index order runs antiparallel to the stored normals");
    CHECK_MSG(antiparallel > parallel * 100,
              "and does so overwhelmingly -- not a 50/50 split, which would mean "
              "no convention at all");
}
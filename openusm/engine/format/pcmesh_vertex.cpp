#include "format/pcmesh_vertex.h"

#include <cmath>
#include <cstring>
#include <tuple>

namespace openusm::format {
namespace {

using Conf = AttributeConfidence;
using Attr = VertexAttribute;

constexpr std::size_t kAttrCount = static_cast<std::size_t>(Attr::kCount);

/// Builds one layout row. `e` pairs an attribute with (offset, confidence, pct).
template <typename... E>
constexpr VertexLayout make_layout(const char* name, std::uint32_t stride,
                                  std::uint32_t sections, std::uint32_t verts,
                                  std::uint32_t meshes, E... e) {
    VertexLayout v;
    v.definition_name = name;
    v.stride = stride;
    // An explicit loop, not std::array::fill: `fill` is not constexpr in C++17,
    // so using it makes the whole table a runtime object instead of a constant
    // one -- which loses the compile-time guarantee that these rows cannot be
    // mutated by accident.
    for (std::size_t i = 0; i < kAttrCount; ++i) {
        v.offset[i] = kNoVertexAttribute;
        v.confidence[i] = Conf::kUnknown;
        v.evidence_pct[i] = 0;
    }
    v.evidence_sections = sections;
    v.evidence_vertices = verts;
    v.evidence_meshes = meshes;
    ((v.offset[static_cast<std::size_t>(std::get<0>(e))] = std::get<1>(e),
      v.confidence[static_cast<std::size_t>(std::get<0>(e))] = std::get<2>(e),
      v.evidence_pct[static_cast<std::size_t>(std::get<0>(e))] = std::get<3>(e)),
     ...);
    return v;
}

// ===========================================================================
// THE 28 OBSERVED NAMES.
//
// A stride is a FUNCTION of the name (0 of 28 names carry two strides), but a
// stride is NOT a function of the layout: stride 24 carries a colour for 12 of
// its 13 names, stride 32 puts its normal at offset 20 for `us_outline` and at
// offset 12 for `usocean`, and stride 64 has no colour at all. Merging names
// because they share a stride is exactly the error this table is arranged to
// avoid, so each name has its own row.
// ===========================================================================

// ---- stride 12: POSITION only. 691 sections. ------------------------------
constexpr VertexLayout kStr12a = make_layout(
    "uscolorvol", 12, 285, 3033, 280,
    std::tuple<Attr, int, Conf, std::uint32_t>{Attr::kPosition, 0, Conf::kVerified, 10000});
constexpr VertexLayout kStr12b = make_layout(
    "uslod", 12, 406, 7307, 316,
    std::tuple<Attr, int, Conf, std::uint32_t>{Attr::kPosition, 0, Conf::kVerified, 10000});

// ---- stride 20: ONE section in the whole corpus. --------------------------
// Offset 4 matches the D3DCOLOR signature in 100% of its 339 vertices and
// takes exactly ONE distinct value: it is a constant, not evidence of a colour.
// That is reported rather than promoted.
// PC 0x939710 is the USOcean2 declaration (0x403270 creates VS 0x970714 with
// it): POSITION FLOAT3 @0, TEXCOORD0 FLOAT2 @12, END. The "offset 4" constant
// above is position.y, 0.0 in every vertex. The UV measured on oceanmesh000
// is u = -0.0722*x + k, v = 0.0722*z + k (material +0x108 = 0.0722).
constexpr VertexLayout kStr20 = make_layout(
    "usocean2", 20, 1, 339, 1,
    std::tuple<Attr, int, Conf, std::uint32_t>{Attr::kPosition, 0, Conf::kVerified, 10000},
    std::tuple<Attr, int, Conf, std::uint32_t>{Attr::kUv0, 12, Conf::kVerified, 10000});

// ---- stride 24: POSITION @0, UV0 @12, COLOR @20. 60,972 sections. ---------
// POSITION: 2,591,326 / 2,591,328 (99.9999%). The 2 exceptions are both in one
// mesh, `fdr000`, whose bounding sphere radius is 0.00016 -- float32 rounding,
// not a misplaced field. Documented in docs/research/pcmesh-vertex-semantics.md.
// UV0: not the normal. 15.15% - 68.26% of vertices have a component beyond 1.0,
// which a unit vector cannot. `mod_mesh_static_layout.h:30` independently
// declares uv at 12 for stride 24 with no normal.
// COLOR: 97.5700% corpus-wide with 89,210 distinct values, so it is not the
// constant-zero artefact the counter-example is made of.
// A row whose colour confidence is kUnknown publishes NO offset at all. An
// offset with UNKNOWN confidence would invite a caller to read bytes that no
// test established, which is precisely what this table exists to prevent.
#define STR24(NAME, SEC, VERT, MESH, UVPCT, COLPCT, COLCONF)                       \
    make_layout(NAME, 24, SEC, VERT, MESH,                                          \
                std::tuple<Attr, int, Conf, std::uint32_t>{Attr::kPosition, 0,      \
                                                           Conf::kVerified, 10000},\
                std::tuple<Attr, int, Conf, std::uint32_t>{Attr::kUv0, 12,          \
                                                           Conf::kVerified, UVPCT},\
                std::tuple<Attr, int, Conf, std::uint32_t>{                         \
                    Attr::kColor, COLCONF == Conf::kUnknown                         \
                                   ? kNoVertexAttribute                             \
                                   : 20,                                           \
                    COLCONF, COLCONF == Conf::kUnknown ? 0u : COLPCT})

constexpr VertexLayout kStr24[13] = {
    STR24("smsimple", 23804, 1209211, 9051, 3180, 9938, Conf::kVerified),
    STR24("smtranslucent", 6680, 165053, 5488, 3026, 7780, Conf::kPartial),
    STR24("us_decal3d", 113, 8514, 10, 3783, 10000, Conf::kVerified),
    // PC 0x91E2BC: D3DDECLTYPE_D3DCOLOR, D3DDECLUSAGE_COLOR, offset 20.
    STR24("us_frontend", 189, 3728, 45, 10000, 10000, Conf::kVerified),
    STR24("usbuildingsimple", 14797, 319939, 6702, 5606, 10000, Conf::kVerified),
    STR24("usfloor", 71, 5633, 47, 6599, 10000, Conf::kVerified),
    STR24("usm_building", 5177, 85194, 5057, 6367, 10000, Conf::kVerified),
    STR24("usmsimplemorphable", 15, 848, 4, 519, 10000, Conf::kVerified),
    STR24("usmsimplemorphableinterior", 8, 1267, 6, 10000, 10000, Conf::kVerified),
    STR24("ussimpleinterior", 2333, 529164, 829, 2244, 9902, Conf::kVerified),
    STR24("ussimpleprop", 196, 68097, 59, 1515, 9993, Conf::kVerified),
    STR24("usstreet", 7116, 170211, 3850, 6826, 9976, Conf::kVerified),
    STR24("ustranslucentinterior", 473, 24469, 292, 2435, 5521, Conf::kPartial),
};
#undef STR24

// ---- stride 32: 536 sections, and FOUR different layouts inside it. --------
// This is the clearest evidence in the checkpoint that a shared stride does not
// imply a shared layout.
constexpr VertexLayout kStr32grunge = make_layout(
    "us_grunge", 32, 384, 30269, 104,
    std::tuple<Attr, int, Conf, std::uint32_t>{Attr::kPosition, 0, Conf::kVerified, 10000},
    std::tuple<Attr, int, Conf, std::uint32_t>{Attr::kUv0, 12, Conf::kPartial, 2263},
    // Offset 20 is the damage map's UV: vertex_damage_uv.
    std::tuple<Attr, int, Conf, std::uint32_t>{Attr::kColor, 28, Conf::kPartial, 7630});
constexpr VertexLayout kStr32grungeM = make_layout(
    "us_grunge_morphable", 32, 40, 3136, 14,
    std::tuple<Attr, int, Conf, std::uint32_t>{Attr::kPosition, 0, Conf::kVerified, 10000},
    std::tuple<Attr, int, Conf, std::uint32_t>{Attr::kUv0, 12, Conf::kPartial, 10000},
    std::tuple<Attr, int, Conf, std::uint32_t>{Attr::kColor, 28, Conf::kPartial, 10000});
// us_outline / usoutlineinterior: NORMAL at 20, not at 12. 100.0000% unit.
constexpr VertexLayout kStr32outline = make_layout(
    "us_outline", 32, 60, 9214, 31,
    std::tuple<Attr, int, Conf, std::uint32_t>{Attr::kPosition, 0, Conf::kVerified, 10000},
    std::tuple<Attr, int, Conf, std::uint32_t>{Attr::kUv0, 12, Conf::kPartial, 2249},
    std::tuple<Attr, int, Conf, std::uint32_t>{Attr::kNormal, 20, Conf::kVerified, 10000});
constexpr VertexLayout kStr32outlineI = make_layout(
    "usoutlineinterior", 32, 5, 411, 5,
    std::tuple<Attr, int, Conf, std::uint32_t>{Attr::kPosition, 0, Conf::kVerified, 10000},
    std::tuple<Attr, int, Conf, std::uint32_t>{Attr::kUv0, 12, Conf::kPartial, 10000},
    std::tuple<Attr, int, Conf, std::uint32_t>{Attr::kNormal, 20, Conf::kVerified, 10000});
// usocean: 3 sections, 12 vertices. The normal test passes 100% but on a
// population of 12, which is PARTIAL by policy, never VERIFIED.
constexpr VertexLayout kStr32ocean = make_layout(
    "usocean", 32, 3, 12, 3,
    std::tuple<Attr, int, Conf, std::uint32_t>{Attr::kPosition, 0, Conf::kPartial, 10000},
    std::tuple<Attr, int, Conf, std::uint32_t>{Attr::kNormal, 12, Conf::kPartial, 10000});
// PC vertex declaration 0x91E168: float3 POSITION @0, float2 TEXCOORD0 @12 (the
// wall map), D3DCOLOR @20, float2 TEXCOORD1 @24 (the window map). VERIFIED.
constexpr VertexLayout kStr32glass = make_layout(
    "usbuildingglass", 32, 44, 1542, 32,
    std::tuple<Attr, int, Conf, std::uint32_t>{Attr::kPosition, 0, Conf::kVerified, 10000},
    std::tuple<Attr, int, Conf, std::uint32_t>{Attr::kUv0, 12, Conf::kVerified, 10000},
    std::tuple<Attr, int, Conf, std::uint32_t>{Attr::kColor, 20, Conf::kVerified, 10000});

// ---- stride 60: POSITION @0, NORMAL @12, UV0 @48, COLOR @56. --------------
// The P2.7R tangent test read +24 as UV and compared against an incorrect
// UV pair. Leave the two extra vectors unnamed here. CROSS_VERSION:
// ngl_xbox_vertex_stream expands the packed triples and copies UV/color
// to +48. PCPACK_DIRECTORY: all four corners of the PC Bugle sign have
// their expected UV coordinates at +48.
constexpr VertexLayout kStr60shiny = make_layout(
    "smshiny", 60, 134, 15307, 69,
    std::tuple<Attr, int, Conf, std::uint32_t>{Attr::kPosition, 0, Conf::kVerified, 10000},
    std::tuple<Attr, int, Conf, std::uint32_t>{Attr::kNormal, 12, Conf::kVerified, 10000},
    std::tuple<Attr, int, Conf, std::uint32_t>{Attr::kUv0, 48, Conf::kPartial, 10000},
    std::tuple<Attr, int, Conf, std::uint32_t>{Attr::kColor, 56, Conf::kPartial, 9946});
constexpr VertexLayout kStr60shinyI = make_layout(
    "usshinyinterior", 60, 38, 5340, 13,
    std::tuple<Attr, int, Conf, std::uint32_t>{Attr::kPosition, 0, Conf::kVerified, 10000},
    std::tuple<Attr, int, Conf, std::uint32_t>{Attr::kNormal, 12, Conf::kVerified, 10000},
    std::tuple<Attr, int, Conf, std::uint32_t>{Attr::kUv0, 48, Conf::kPartial, 10000},
    std::tuple<Attr, int, Conf, std::uint32_t>{Attr::kColor, 56, Conf::kPartial, 9963});

// ---- stride 64: the skinned layout. 9,620 sections. ----------------------
// This reproduces `us_person.cpp:435-442`'s D3DVERTEXELEMENT9 array exactly:
//   POSITION f3 @0, NORMAL f3 @12, TEXCOORD f2 @24, BLENDINDICES f4 @32,
//   BLENDWEIGHT f4 @48.
// Two independent lines of evidence agree, which is the strongest result here:
// source (a serialized declaration) and corpus (sphere, unit length, component
// magnitude, weight sum). NO COLOUR: the declaration has none, and offset 60
// matches the colour signature only because weight[3] is 0.0 in 92.96% of
// vertices -- an explained coincidence, so it is not a colour.
constexpr VertexLayout kStr64person = make_layout(
    "usperson", 64, 5336, 1360568, 332,
    std::tuple<Attr, int, Conf, std::uint32_t>{Attr::kPosition, 0, Conf::kVerified, 10000},
    std::tuple<Attr, int, Conf, std::uint32_t>{Attr::kNormal, 12, Conf::kVerified, 10000},
    std::tuple<Attr, int, Conf, std::uint32_t>{Attr::kUv0, 24, Conf::kVerified, 1422},
    std::tuple<Attr, int, Conf, std::uint32_t>{Attr::kBoneIndices, 32, Conf::kVerified, 10000},
    std::tuple<Attr, int, Conf, std::uint32_t>{Attr::kBoneWeights, 48, Conf::kVerified, 10000});
constexpr VertexLayout kStr64personM = make_layout(
    "uspersonmorphable", 64, 641, 160286, 52,
    std::tuple<Attr, int, Conf, std::uint32_t>{Attr::kPosition, 0, Conf::kVerified, 10000},
    std::tuple<Attr, int, Conf, std::uint32_t>{Attr::kNormal, 12, Conf::kVerified, 10000},
    std::tuple<Attr, int, Conf, std::uint32_t>{Attr::kUv0, 24, Conf::kPartial, 437},
    std::tuple<Attr, int, Conf, std::uint32_t>{Attr::kBoneIndices, 32, Conf::kVerified, 10000},
    std::tuple<Attr, int, Conf, std::uint32_t>{Attr::kBoneWeights, 48, Conf::kVerified, 10000});
constexpr VertexLayout kStr64nick = make_layout(
    "uspersonmorphable_nickfurye", 64, 4, 148, 1,
    std::tuple<Attr, int, Conf, std::uint32_t>{Attr::kPosition, 0, Conf::kVerified, 10000},
    std::tuple<Attr, int, Conf, std::uint32_t>{Attr::kNormal, 12, Conf::kVerified, 10000},
    std::tuple<Attr, int, Conf, std::uint32_t>{Attr::kUv0, 24, Conf::kPartial, 0},
    std::tuple<Attr, int, Conf, std::uint32_t>{Attr::kBoneIndices, 32, Conf::kVerified, 10000},
    std::tuple<Attr, int, Conf, std::uint32_t>{Attr::kBoneWeights, 48, Conf::kVerified, 10000});
constexpr VertexLayout kStr64solid = make_layout(
    "uspersonsolid", 64, 3639, 383343, 214,
    std::tuple<Attr, int, Conf, std::uint32_t>{Attr::kPosition, 0, Conf::kVerified, 10000},
    std::tuple<Attr, int, Conf, std::uint32_t>{Attr::kNormal, 12, Conf::kVerified, 10000},
    std::tuple<Attr, int, Conf, std::uint32_t>{Attr::kUv0, 24, Conf::kPartial, 0},
    std::tuple<Attr, int, Conf, std::uint32_t>{Attr::kBoneIndices, 32, Conf::kVerified, 10000},
    std::tuple<Attr, int, Conf, std::uint32_t>{Attr::kBoneWeights, 48, Conf::kVerified, 10000});

constexpr std::uint32_t kStrides[] = {12, 20, 24, 32, 60, 64};

}  // namespace

const char* vertex_attribute_name(VertexAttribute a) noexcept {
    switch (a) {
        case Attr::kPosition: return "POSITION";
        case Attr::kNormal: return "NORMAL";
        case Attr::kUv0: return "UV0";
        case Attr::kColor: return "COLOR";
        case Attr::kBoneIndices: return "BONE_INDICES";
        case Attr::kBoneWeights: return "BONE_WEIGHTS";
        case Attr::kTangent: return "TANGENT";
        case Attr::kCount: break;
    }
    return "unknown";
}

const char* attribute_confidence_name(AttributeConfidence c) noexcept {
    switch (c) {
        case Conf::kVerified: return "VERIFIED";
        case Conf::kPartial: return "PARTIAL";
        case Conf::kUnknown: break;
    }
    return "UNKNOWN";
}

const VertexLayout* vertex_layouts(std::size_t& count) noexcept {
    // One contiguous block so enumeration is a walk, not 28 searches.
    static const VertexLayout kAll[] = {
        kStr12a, kStr12b, kStr20,
        kStr24[0], kStr24[1], kStr24[2], kStr24[3], kStr24[4], kStr24[5],
        kStr24[6], kStr24[7], kStr24[8], kStr24[9], kStr24[10], kStr24[11],
        kStr24[12],
        kStr32grunge, kStr32grungeM, kStr32outline, kStr32outlineI,
        kStr32ocean, kStr32glass,
        kStr60shiny, kStr60shinyI,
        kStr64person, kStr64personM, kStr64nick, kStr64solid,
    };
    count = sizeof(kAll) / sizeof(kAll[0]);
    return kAll;
}

const std::uint32_t* vertex_layout_strides(std::size_t& count) noexcept {
    count = sizeof(kStrides) / sizeof(kStrides[0]);
    return kStrides;
}

const VertexLayout* vertex_layout_for(std::string_view name) noexcept {
    std::size_t n = 0;
    const VertexLayout* all = vertex_layouts(n);
    for (std::size_t i = 0; i < n; ++i) {
        if (name == all[i].definition_name) {
            return &all[i];
        }
    }
    return nullptr;
}

const VertexLayout* vertex_layout_for_stride(std::string_view name,
                                             std::uint32_t stride) noexcept {
    const VertexLayout* v = vertex_layout_for(name);
    // The stride is checked rather than ignored: P1-FMT.1 established that the
    // stride is a function of the name, so a caller quoting a stride that
    // disagrees with the table has a bug worth surfacing.
    if (v == nullptr || v->stride != stride) {
        return nullptr;
    }
    return v;
}

// --- decoders ---------------------------------------------------------------

namespace {

float rd_f32(const std::uint8_t* p) noexcept {
    std::uint32_t bits = static_cast<std::uint32_t>(p[0]) |
                         (static_cast<std::uint32_t>(p[1]) << 8) |
                         (static_cast<std::uint32_t>(p[2]) << 16) |
                         (static_cast<std::uint32_t>(p[3]) << 24);
    float out;
    std::memcpy(&out, &bits, sizeof(out));
    return out;
}

/// The single gate every decoder goes through. An attribute that is absent, or
/// present but not verified, is an ERROR -- never a zero, never a read from a
/// neighbouring offset. A decoder that guessed would recreate exactly the failure
/// this file documents.
Result<int> slot_for(const std::uint8_t* vertex, const VertexLayout& layout,
                     VertexAttribute a) noexcept {
    if (vertex == nullptr) {
        return Error::ReadFailed;
    }
    const auto i = static_cast<std::size_t>(a);
    if (layout.offset[i] == kNoVertexAttribute) {
        return Error::OffsetOutOfRange;
    }
    if (layout.confidence[i] == Conf::kUnknown) {
        return Error::ValidationFailed;
    }
    const auto off = static_cast<std::size_t>(layout.offset[i]);
    // Every offset in the table is inside its own stride by construction, but
    // the check is kept because it is the only thing standing between a typo in
    // a future row and an out-of-bounds read.
    if (off + 4 > layout.stride) {
        return Error::OffsetOutOfRange;
    }
    return static_cast<int>(off);
}

}  // namespace

Result<std::array<float, 3>> vertex_position(const std::uint8_t* vertex,
                                              const VertexLayout& layout) noexcept {
    const auto s = slot_for(vertex, layout, Attr::kPosition);
    if (!s) return s.error();
    const auto* p = vertex + static_cast<std::size_t>(*s);
    return std::array<float, 3>{rd_f32(p), rd_f32(p + 4), rd_f32(p + 8)};
}

Result<std::array<float, 3>> vertex_normal(const std::uint8_t* vertex,
                                            const VertexLayout& layout) noexcept {
    const auto s = slot_for(vertex, layout, Attr::kNormal);
    if (!s) return s.error();
    const auto* p = vertex + static_cast<std::size_t>(*s);
    return std::array<float, 3>{rd_f32(p), rd_f32(p + 4), rd_f32(p + 8)};
}

Result<std::array<float, 2>> vertex_uv0(const std::uint8_t* vertex,
                                         const VertexLayout& layout) noexcept {
    const auto s = slot_for(vertex, layout, Attr::kUv0);
    if (!s) return s.error();
    const auto* p = vertex + static_cast<std::size_t>(*s);
    return std::array<float, 2>{rd_f32(p), rd_f32(p + 4)};
}

std::optional<std::array<float, 2>> vertex_window_uv(const std::uint8_t* vertex,
                                                     const VertexLayout& layout) noexcept {
    if (!layout.definition_name || std::string_view(layout.definition_name) != "usbuildingglass") return std::nullopt;
    return std::array<float, 2>{rd_f32(vertex + 24), rd_f32(vertex + 28)};
}

std::optional<std::array<float, 2>> vertex_damage_uv(const std::uint8_t* vertex,
                                                     const VertexLayout& layout) noexcept {
    if (!layout.definition_name || std::string_view(layout.definition_name).rfind("us_grunge", 0) != 0) return std::nullopt;
    return std::array<float, 2>{rd_f32(vertex + 20), rd_f32(vertex + 24)};
}

Result<std::uint32_t> vertex_color(const std::uint8_t* vertex,
                                   const VertexLayout& layout) noexcept {
    const auto s = slot_for(vertex, layout, Attr::kColor);
    if (!s) return s.error();
    const auto* p = vertex + static_cast<std::size_t>(*s);
    return static_cast<std::uint32_t>(p[0]) |
           (static_cast<std::uint32_t>(p[1]) << 8) |
           (static_cast<std::uint32_t>(p[2]) << 16) |
           (static_cast<std::uint32_t>(p[3]) << 24);
}

Result<std::array<std::int32_t, 4>> vertex_bone_indices(
    const std::uint8_t* vertex, const VertexLayout& layout) noexcept {
    const auto s = slot_for(vertex, layout, Attr::kBoneIndices);
    if (!s) return s.error();
    if (static_cast<std::size_t>(*s) + 16 > layout.stride) {
        return Error::OffsetOutOfRange;
    }
    const auto* p = vertex + static_cast<std::size_t>(*s);
    // Stored as FLOAT and read as int: measured, 100.0000% of 1,904,345 stride-64
    // vertices carry integer-valued floats here in [0, 19] or exactly -1.0, and
    // exactly 20-21 distinct values corpus-wide.
    std::array<std::int32_t, 4> indices{};
    for (std::size_t i = 0; i < indices.size(); ++i) {
        const double value = rd_f32(p + 4*i);
        if (!std::isfinite(value) || std::trunc(value) != value ||
            value < -2147483648.0 || value > 2147483647.0) return Error::ValidationFailed;
        indices[i] = static_cast<std::int32_t>(value);
    }
    return indices;
}

Result<std::array<float, 4>> vertex_bone_weights(const std::uint8_t* vertex,
                                                 const VertexLayout& layout) noexcept {
    const auto s = slot_for(vertex, layout, Attr::kBoneWeights);
    if (!s) return s.error();
    if (static_cast<std::size_t>(*s) + 16 > layout.stride) {
        return Error::OffsetOutOfRange;
    }
    const auto* p = vertex + static_cast<std::size_t>(*s);
    return std::array<float, 4>{rd_f32(p), rd_f32(p + 4), rd_f32(p + 8),
                                rd_f32(p + 12)};
}

}  // namespace openusm::format

// Tests for the terrain decal pool (engine/world/terrain_decal, U16).
// Synthetic cases pin the retail rules of 0x4EB470 / 0x4CE1E0; the corpus
// cases (OPENUSM_CORPUS) check the Venom data the port relies on.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>
#include <vector>

#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/pc_script.h"
#include "format/pcmesh.h"
#include "format/pcmesh_decode.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "test_harness.h"
#include "world/terrain_decal.h"

namespace {

using namespace openusm::world::decal;

bool near(float a, float b, float eps = 1e-4f) { return std::fabs(a - b) <= eps; }
bool near3(const Vec3& a, const Vec3& b, float eps = 1e-4f) {
    return near(a[0], b[0], eps) && near(a[1], b[1], eps) && near(a[2], b[2], eps);
}

// A square y = height plane, |x|,|z| <= half; segments crossing it hit with
// normal +y. Counts the queries made.
struct Plane {
    float height = 0, half = 100;
    mutable int queries = 0;
    SegmentQuery query() const {
        return [this](const Vec3& a, const Vec3& b) -> std::optional<SurfaceHit> {
            ++queries;
            const float da = a[1] - height, db = b[1] - height;
            if ((da > 0) == (db > 0) || da == db) return std::nullopt;
            const float t = da / (da - db);
            const Vec3 p{a[0] + (b[0] - a[0]) * t, height, a[2] + (b[2] - a[2]) * t};
            if (std::fabs(p[0]) > half || std::fabs(p[2]) > half) return std::nullopt;
            return SurfaceHit{p, {0, 1, 0}};
        };
    }
};

}  // namespace

OPENUSM_TEST(TerrainDecal, pool_constants_are_the_retail_ones) {
    CHECK_EQ(kPoolSlots, std::size_t{30});      // (0x95AF30 - 0x95AD50) / 16
    CHECK_EQ(kProbeHalfExtent, 0.5f);           // push 0x3F000000
    CHECK_EQ(kSupportReach, 0.1f);              // 0x8820A4
    CHECK_EQ(kPermanentLifetime, -1.0f);        // 0x871934
    CHECK_EQ(kVenomLandLifetime, 30.0f);
    CHECK_EQ(kVenomClawLifetime, 60.0f);
}

OPENUSM_TEST(TerrainDecal, probe_tries_both_cube_diagonals_both_ways) {
    const auto s = probe_segments({1, 2, 3}, 0.5f);
    CHECK_TRUE(near3(s[0][0], {1.5f, 2.5f, 3.5f}) && near3(s[0][1], {0.5f, 1.5f, 2.5f}));
    CHECK_TRUE(near3(s[1][0], s[0][1]) && near3(s[1][1], s[0][0]));
    CHECK_TRUE(near3(s[2][0], {0.5f, 2.5f, 3.5f}) && near3(s[2][1], {1.5f, 1.5f, 2.5f}));
    CHECK_TRUE(near3(s[3][0], s[2][1]) && near3(s[3][1], s[2][0]));
    // Only the third segment answers: the probe keeps trying until it does.
    int calls = 0;
    const SegmentQuery third = [&](const Vec3&, const Vec3&) -> std::optional<SurfaceHit> {
        return ++calls == 3 ? std::optional<SurfaceHit>(SurfaceHit{{7, 8, 9}, {0, 1, 0}}) : std::nullopt;
    };
    const auto hit = probe_surface({0, 0, 0}, 0.5f, third);
    CHECK_TRUE(hit.has_value());
    CHECK_EQ(calls, 3);
    CHECK_TRUE(near3(hit->point, {7, 8, 9}));
    // Nothing anywhere: no surface after exactly four tries.
    calls = 0;
    const SegmentQuery none = [&](const Vec3&, const Vec3&) -> std::optional<SurfaceHit> {
        ++calls;
        return std::nullopt;
    };
    CHECK_FALSE(probe_surface({0, 0, 0}, 0.5f, none).has_value());
    CHECK_EQ(calls, 4);
}

OPENUSM_TEST(TerrainDecal, fade_is_one_minus_fourth_power_truncated) {
    CHECK_EQ(fade_alpha(30, 30), std::uint8_t{255});
    CHECK_EQ(fade_alpha(0, 30), std::uint8_t{0});      // 0 * 255 + 0.5 -> 0
    CHECK_EQ(fade_alpha(15, 30), std::uint8_t{239});   // (1 - 0.0625) * 255 + 0.5 = 239.56
    CHECK_EQ(fade_alpha(3, 30), std::uint8_t{88});     // x = 0.9: (1 - 0.6561) * 255 + 0.5 = 88.19
    std::uint8_t last = 0;
    for (int i = 0; i <= 300; ++i) {
        const auto a = fade_alpha(static_cast<float>(i) * 0.1f, 30);
        CHECK_TRUE(a >= last);
        last = a;
    }
}

OPENUSM_TEST(TerrainDecal, rotation_matrix_turns_row_vectors_by_minus_angle) {
    const auto m = rotation({0, 0, 2}, 1.5707963f);  // axis normalised inside
    CHECK_TRUE(near(m[1], -1.0f) && near(m[4], 1.0f) && near(m[15], 1.0f));
    CHECK_TRUE(near3(transform_point(m, {1, 0, 0}), {0, -1, 0}));
}

OPENUSM_TEST(TerrainDecal, orientation_puts_local_up_on_the_surface_normal) {
    // Floor: identity.
    const auto floor = orientation({0, 1, 0}, {0, 0, 0});
    CHECK_TRUE(near3(transform_point(floor, {0, 1, 0}), {0, 1, 0}));
    CHECK_TRUE(near3(transform_point(floor, {1, 0, 0}), {1, 0, 0}));
    // Wall facing +x and a 45 degree slope.
    CHECK_TRUE(near3(transform_point(orientation({1, 0, 0}, {0, 0, 0}), {0, 1, 0}), {1, 0, 0}));
    const float h = std::sqrt(0.5f);
    CHECK_TRUE(near3(transform_point(orientation({0, h, h}, {0, 0, 0}), {0, 1, 0}), {0, h, h}));
    // Ceiling: c = 0, the turn is about X by pi.
    CHECK_TRUE(near3(transform_point(orientation({0, -1, 0}, {0, 0, 0}), {0, 1, 0}), {0, -1, 0}));
}

OPENUSM_TEST(TerrainDecal, a_direction_spins_local_minus_z_onto_it) {
    const auto m = orientation({0, 1, 0}, {3, 0, 0});  // normalised inside
    CHECK_TRUE(near3(transform_point(m, {0, 0, -1}), {1, 0, 0}));
    CHECK_TRUE(near3(transform_point(m, {0, 1, 0}), {0, 1, 0}));
    // NULL_VECTOR (what concrete_landing passes): no spin.
    // A mark on a wall keeps facing out of it, even spun by exactly 180 degrees.
    for (const Vec3& n : {Vec3{0, 0, -1}, Vec3{0, 0, 1}, Vec3{1, 0, 0}, Vec3{-1, 0, 0}})
        for (const Vec3& up : {Vec3{0, 1, 0}, Vec3{0, -1, 0}}) {
            const auto wall = orientation(n, up);
            CHECK_TRUE(near3(transform_point(wall, {0, 1, 0}), n));
            CHECK_TRUE(transform_point(wall, {0, 0, -1})[1] * up[1] > 0.99f);
        }
    const auto none = orientation({0, 1, 0}, {0, 0, 0});
    CHECK_TRUE(near3(transform_point(none, {0, 0, -1}), {0, 0, -1}));
    // A direction already along -Z: angle 0, no spin either.
    const auto same = orientation({0, 1, 0}, {0, 0, -1});
    CHECK_TRUE(near3(transform_point(same, {1, 0, 0}), {1, 0, 0}));
}

OPENUSM_TEST(TerrainDecal, support_corners_use_unnormalised_c) {
    auto corners = support_corners({0, 0, 0}, {0, 1, 0}, 2);
    for (const auto& c : corners) CHECK_TRUE(near(std::fabs(c[0]), 2) && near(c[1], 0) && near(std::fabs(c[2]), 2));
    // Wall +x: the square lies in the wall (y/z).
    corners = support_corners({0, 0, 0}, {1, 0, 0}, 1);
    for (const auto& c : corners) CHECK_TRUE(near(c[0], 0) && near(std::fabs(c[1]), 1) && near(std::fabs(c[2]), 1));
    // 45 degrees: |c| = sin 45, so the square shrinks to 0.707 r per axis.
    const float h = std::sqrt(0.5f);
    corners = support_corners({0, 0, 0}, {h, h, 0}, 1);
    for (const auto& c : corners) {
        const float length = std::sqrt(c[0] * c[0] + c[1] * c[1] + c[2] * c[2]);
        CHECK_TRUE(near(length, 1.0f, 1e-3f));  // sqrt(2) * 0.707
    }
}

OPENUSM_TEST(TerrainDecal, create_places_lifted_and_rejects_neighbours) {
    Plane plane;
    Pool pool;
    const auto first = pool.create(1, {0, 0.3f, 0}, 30, {0, 0, 0}, 1.0f, plane.query());
    CHECK_TRUE(first.outcome == Outcome::Placed);
    CHECK_EQ(*first.slot, std::size_t{0});
    const auto& d = pool.slots()[0];
    // The decal sits where the probe's first diagonal (+h,+h,+h) ->
    // (-h,-h,-h) meets the floor, not under the requested point: from
    // y = 0.3 that is 0.8 of the way down, x = z = 0.5 - 0.8.
    CHECK_TRUE(near3(d.position, {-0.3f, 0.01f, -0.3f}));
    CHECK_TRUE(near(d.transform[13], 0.01f) && near(d.transform[5], 1.0f));
    CHECK_FALSE(d.permanent);
    CHECK_EQ(d.remaining, 30.0f);
    // 1.4 < sqrt(2) * r: too close. 1.42 > sqrt(2): placed.
    CHECK_TRUE(pool.create(1, {1.4f, 0.3f, 0}, 30, {0, 0, 0}, 1.0f, plane.query()).outcome == Outcome::TooClose);
    CHECK_TRUE(pool.create(1, {1.42f, 0.3f, 0}, 30, {0, 0, 0}, 1.0f, plane.query()).outcome == Outcome::Placed);
    CHECK_EQ(pool.live(), std::size_t{2});
    // Nothing under the probe.
    CHECK_TRUE(pool.create(1, {0, 5, 0}, 30, {0, 0, 0}, 1.0f, plane.query()).outcome == Outcome::NoSurface);
}

OPENUSM_TEST(TerrainDecal, a_corner_off_the_edge_is_unsupported) {
    Plane plane;
    plane.half = 3;
    Pool pool;
    // Hit at x = 2.5; corners at 2.5 +- 1: x = 3.5 hangs off the edge.
    CHECK_TRUE(pool.create(1, {2.5f, 0.2f, 0}, 30, {0, 0, 0}, 1.0f, plane.query()).outcome == Outcome::Unsupported);
    // Positive control: the same decal fits further in.
    CHECK_TRUE(pool.create(1, {1.5f, 0.2f, 0}, 30, {0, 0, 0}, 1.0f, plane.query()).outcome == Outcome::Placed);
}

OPENUSM_TEST(TerrainDecal, full_pool_evicts_the_shortest_remaining_non_permanent) {
    Plane plane;
    plane.half = 1000;
    Pool pool;
    for (std::size_t i = 0; i < kPoolSlots; ++i) {
        const float lifetime = i == 4 ? kPermanentLifetime : 10.0f + static_cast<float>(i);
        const auto r = pool.create(1, {static_cast<float>(i) * 5, 0.2f, 0}, lifetime, {0, 0, 0}, 1, plane.query());
        CHECK_TRUE(r.outcome == Outcome::Placed && *r.slot == i && !r.evicted);
    }
    CHECK_TRUE(pool.slots()[4].permanent);
    // Slot 0 has the least time left (10), slot 4 is permanent (-1 < 10 but skipped).
    const auto r = pool.create(2, {0, 0.2f, 50}, 5, {0, 0, 0}, 1, plane.query());
    CHECK_TRUE(r.outcome == Outcome::Placed && r.evicted);
    CHECK_EQ(*r.slot, std::size_t{0});
    CHECK_EQ(pool.slots()[0].name, std::uint32_t{2});
    // Now slot 0 (5 s) is the shortest.
    const auto again = pool.create(3, {0, 0.2f, 80}, 7, {0, 0, 0}, 1, plane.query());
    CHECK_EQ(*again.slot, std::size_t{0});
}

OPENUSM_TEST(TerrainDecal, a_full_pool_keeps_permanent_marks_and_rejects_zero_lifetime) {
    Plane plane;
    plane.half = 1000;
    Pool pool;
    const auto query = plane.query();
    CHECK_EQ(pool.create(1,{0,0.2f,0},0,{0,0,0},1,query).outcome,Outcome::InvalidLifetime);
    for (std::size_t i = 0; i < kPoolSlots; ++i)
        CHECK_EQ(pool.create(1,{static_cast<float>(i)*5,0.2f,0},kPermanentLifetime,{0,0,0},1,query).outcome,Outcome::Placed);
    CHECK_EQ(pool.create(2,{0,0.2f,40},5,{0,0,0},1,query).outcome,Outcome::NoCapacity);
    CHECK_EQ(pool.slots()[0].name,std::uint32_t{1});
}

OPENUSM_TEST(TerrainDecal, frame_advance_counts_down_fades_and_expires) {
    Plane plane;
    Pool pool;
    pool.create(1, {0, 0.2f, 0}, 1.0f, {0, 0, 0}, 1, plane.query());
    pool.create(1, {10, 0.2f, 0}, kPermanentLifetime, {0, 0, 0}, 1, plane.query());
    pool.frame_advance(0.5f);
    CHECK_EQ(pool.slots()[0].alpha, fade_alpha(0.5f, 1.0f));
    CHECK_EQ(pool.slots()[0].alpha, std::uint8_t{239});
    pool.frame_advance(0.5f);  // remaining == 0: kept (strictly < 0 expires)
    CHECK_TRUE(pool.slots()[0].active);
    CHECK_EQ(pool.slots()[0].alpha, std::uint8_t{0});
    pool.frame_advance(0.01f);
    CHECK_FALSE(pool.slots()[0].active);
    // The permanent one never counts down or fades.
    CHECK_TRUE(pool.slots()[1].active);
    CHECK_EQ(pool.slots()[1].remaining, kPermanentLifetime);
    CHECK_EQ(pool.slots()[1].alpha, std::uint8_t{255});
    CHECK_EQ(pool.live(), std::size_t{1});
}

// ---------------------------------------------------------------------------
// Corpus
// ---------------------------------------------------------------------------
namespace {

struct Pack {
    std::vector<std::uint8_t> bytes;
    openusm::format::PcPackDirectory dir;
};

std::optional<Pack> open_pack(const std::string& path) {
    auto bytes = openusm::fs::read_file(path);
    if (!bytes) return std::nullopt;
    Pack p;
    p.bytes = std::move(*bytes);
    auto dir = openusm::format::parse_pcpack_directory(p.bytes.data(), p.bytes.size());
    if (!dir) return std::nullopt;
    p.dir = std::move(*dir);
    return p;
}

std::optional<openusm::format::PcPackPayloadView> generic(const Pack& p, const char* name, std::uint32_t type) {
    const auto hash = openusm::retail_hash(name);
    for (const auto& r : p.dir.generic_entries)
        if (r.name_hash == hash && r.key_type == type && r.payload_size)
            if (auto v = openusm::format::pcpack_payload_view(p.bytes.data(), p.bytes.size(), r)) return *v;
    return std::nullopt;
}

std::uint32_t le32(const std::uint8_t* d) {
    std::uint32_t v = 0;
    std::memcpy(&v, d, 4);
    return v;
}

}  // namespace

// The decal entity's mesh: three us_decal3d sections (VENOM.PCPACK), one of
// them flat in its local XZ plane, so local +Y is the side the orientation
// turns onto the surface normal; the others stand up from it.
OPENUSM_TEST(TerrainDecalCorpus, venom_land_decal_mesh_is_us_decal3d_with_a_flat_section) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the Venom decal mesh");
    const auto pack = open_pack(std::string(root) + "/VENOM.PCPACK");
    CHECK_TRUE(pack.has_value());
    const auto payload = generic(*pack, kVenomLandDecal, 21u);
    CHECK_TRUE(payload.has_value());  // positive control: the mesh exists
    const auto parsed = openusm::format::parse_pcmesh(payload->data, payload->size);
    CHECK_OK(parsed, "fx_decal_land PCMESH");
    CHECK_EQ(parsed->meshes.size(), std::size_t{1});
    const auto mesh = openusm::format::decode_pcmesh_mesh(payload->data, payload->size, *parsed, 0);
    CHECK_OK(mesh, "fx_decal_land geometry");
    CHECK_EQ(mesh->sections.size(), std::size_t{3});
    float radius = 0;
    std::memcpy(&radius, &mesh->mesh_raw_words[12], 4);  // mesh bounding sphere radius, +0x30
    CHECK_TRUE(radius > 0.5f);
    std::size_t flat = 0, colour = 0;
    for (const auto& section : mesh->sections) {
        std::optional<std::uint32_t> mode;
        for (const auto& m : parsed->materials) {
            if (m.name.text() != section.material_name.text() || m.directory_index >= parsed->directory.size()) continue;
            const auto span = parsed->directory[m.directory_index].object_span();
            if (span.offset <= payload->size && span.size <= payload->size - span.offset)
                mode = us_decal3d_mode(payload->data + span.offset, span.size);
        }
        CHECK_TRUE(mode.has_value() && *mode <= 2u);
        if (mode == kDecalColourMode) ++colour;
        float low = 1e9f, high = -1e9f, spread = 0;
        for (std::size_t i = section.first_vertex; i < section.first_vertex + section.vertex_count; ++i) {
            const auto& p = mesh->vertices[i].position;
            low = std::min(low, p[1]);
            high = std::max(high, p[1]);
            spread = std::max({spread, std::fabs(p[0]), std::fabs(p[2])});
        }
        std::printf("    [corpus] fx_decal_land section %s mode=%d vertices=%zu y=%.3f..%.3f spread=%.3f\n",
                    std::string(section.material_name.text()).c_str(), mode ? static_cast<int>(*mode) : -1,
                    section.vertex_count,
                    static_cast<double>(low), static_cast<double>(high), static_cast<double>(spread));
        if (high - low < 0.05f * spread) ++flat;
    }
    std::printf("    [corpus] fx_decal_land radius=%.3f flat_sections=%zu colour_sections=%zu\n",
                static_cast<double>(radius), flat, colour);
    CHECK_TRUE(flat >= 1);
    CHECK_TRUE(colour >= 1);
    std::set<std::string> shaders;
    for (const auto& m : parsed->materials) shaders.insert(std::string(m.shader.text()));
    CHECK_TRUE(shaders.count("us_decal3d") == 1);
}

// The three Venom clips that raise TERRAIN_FX (frame, bone), with FOOTSTEP
// records as the control that the record scan matches anything at all.
OPENUSM_TEST(TerrainDecalCorpus, venom_terrain_fx_events) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the Venom clip events");
    auto bytes = openusm::fs::read_file(std::string(root) + "/VENOM.PCPACK");
    CHECK_TRUE(bytes.has_value());
    const auto& d = *bytes;
    const auto terrain = openusm::retail_hash("TERRAIN_FX");
    const auto footstep = openusm::retail_hash("FOOTSTEP_L");
    std::vector<std::pair<unsigned, std::uint32_t>> found;
    std::size_t footsteps = 0;
    for (std::size_t i = 0; i + 12 <= d.size(); i += 4) {
        // Event record (read_fakeroot_events): u16 frame, u8 ordinal,
        // u8 argument count, u32 name, u32 target.
        const auto name = le32(&d[i + 4]);
        const unsigned frame = static_cast<unsigned>(d[i]) | (static_cast<unsigned>(d[i + 1]) << 8u);
        if (frame > 500 || d[i + 2] > 64) continue;
        if (name == footstep) ++footsteps;
        if (name == terrain && d[i + 3] == 0) found.emplace_back(frame, le32(&d[i + 8]));
    }
    std::printf("    [corpus] FOOTSTEP_L records=%zu TERRAIN_FX records=%zu\n", footsteps, found.size());
    CHECK_TRUE(footsteps > 10);
    CHECK_EQ(found.size(), std::size_t{3});
    const auto toe = openusm::retail_hash("BIP01 L TOE0"), hand = openusm::retail_hash("BIP01 R PROPHAND");
    CHECK_TRUE(found[0].first == 2 && found[0].second == toe);    // venbigjmplnd
    CHECK_TRUE(found[1].first == 2 && found[1].second == toe);    // venbigjmplnd2slide
    CHECK_TRUE(found[2].first == 19 && found[2].second == hand);  // venfacepound
}

// The Venom hero script: concrete_landing pushes ("fx_decal_land", pos, 30,
// NULL_VECTOR) for create_decal (library class 0 slot 55), and damageEffect
// pushes "fx_venomclaw" and 60 for two more.
OPENUSM_TEST(TerrainDecalCorpus, venom_script_create_decal_arguments) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for the Venom script");
    const auto pack = open_pack(std::string(root) + "/VENOM.PCPACK");
    CHECK_TRUE(pack.has_value());
    const auto payload = generic(*pack, "venom", 15u);
    CHECK_TRUE(payload.has_value());
    const auto script = openusm::format::parse_pc_script(payload->data, payload->size);
    CHECK_OK(script, "venom script");
    CHECK_TRUE(script->functions.size() > 10);  // positive control
    const auto num = [](const openusm::format::PcScriptInstruction& in) {
        const std::uint32_t bits = (std::uint32_t{in.arguments[0]} << 16) | in.arguments[1];
        float value = 0;
        std::memcpy(&value, &bits, 4);
        return value;
    };
    const auto calls = [&](const char* function, const char* text, float lifetime) {
        const auto hash = openusm::retail_hash(function);
        for (const auto& f : script->functions) {
            if (f.full_name != hash) continue;
            const auto code = openusm::format::decode_pc_script_function(*script, f);
            if (!code) return 0;
            int matched = 0;
            bool named = false, timed = false;
            for (const auto& in : *code) {
                if (in.opcode == 29 && in.argument_type == 3 && in.arguments[0] < script->strings.size())
                    named = script->strings[in.arguments[0]] == text;
                if (in.opcode == 29 && in.argument_type == 1) timed = num(in) == lifetime;
                if (in.opcode == 4 && in.argument_type == 10 && in.arguments[0] == 0 && in.arguments[1] == 55) {
                    matched += named && timed ? 1 : 0;
                    named = timed = false;
                }
            }
            return matched;
        }
        return -1;
    };
    CHECK_EQ(calls("concrete_landing(vector3d)", kVenomLandDecal, kVenomLandLifetime), 1);
    CHECK_EQ(calls("damageEffect(entity)", kVenomClawDecal, kVenomClawLifetime), 2);
    CHECK_EQ(calls("default_landing(vector3d)", kVenomLandDecal, kVenomLandLifetime), 0);
}

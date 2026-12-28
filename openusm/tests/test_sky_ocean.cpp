// Tests for engine/world/sky_ocean: the retail sky-dome selection and the
// USOcean2 vertex/pixel shader port. Expected values are derived from the
// shader arithmetic recovered from USM.exe (see sky_ocean.h); the corpus test
// reads oceanmesh's material from CITY_ARENA when OPENUSM_CORPUS is set.

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "core/file_system.h"
#include "core/retail_string_hash.h"
#include "format/pcmesh.h"
#include "format/pcpack_directory.h"
#include "format/pcpack_payload.h"
#include "test_harness.h"
#include "world/sky_ocean.h"

namespace {

using namespace openusm::world::sky_ocean;

bool near(float a, float b, float eps = 1e-5f) { return std::fabs(a - b) <= eps; }
#define CHECK_FLOAT(a, b) CHECK_MSG(near((a), (b)), std::to_string(a) + " vs " + std::to_string(b))

OceanMaterial synthetic_material() {
    OceanMaterial m;
    m.uv_scale = 0.0722f;
    m.surface_height = -3.0f;
    for (std::size_t t = 0; t < kTimesOfDay; ++t) {
        m.horizon_color[t] = {0.1f * static_cast<float>(t + 1), 0.2f, 0.3f, 1.0f};
        m.down_color[t] = {0.9f, 0.8f, 0.7f, 1.0f};
        m.specular_color[t] = {0.5f, 0.5f, 0.5f, 1.0f};
    }
    return m;
}

// Builds a PCMESH-like payload holding one USOcean2 material object.
std::vector<std::uint8_t> synthetic_payload(std::size_t object_offset) {
    std::vector<std::uint8_t> bytes(0x400, 0);
    const char* names[kOceanMapCount]{"ocean_frames", "s_ocean_specfunc_d", "s_ocean_specfunc",
                                      "s_ocean_specfunc_r", "s_ocean_specfunc_s", "s_ocean_mask"};
    for (std::size_t slot = 0; slot < kOceanMapCount; ++slot) {
        const std::uint32_t at = static_cast<std::uint32_t>(0x200 + 32 * slot);
        const auto hash = openusm::retail_hash(names[slot]);
        std::memcpy(&bytes[at], &hash, 4);
        std::memcpy(&bytes[at + 4], names[slot], std::strlen(names[slot]));
        std::memcpy(&bytes[object_offset + 0x18 + 8 * slot], &at, 4);
    }
    for (std::size_t t = 0; t < kTimesOfDay; ++t) {
        const float a[4]{0.25f, 0.5f, 0.75f, 1.0f};
        std::memcpy(&bytes[object_offset + 0x48 + 16 * t], a, 16);
        std::memcpy(&bytes[object_offset + 0x88 + 16 * t], a, 16);
        std::memcpy(&bytes[object_offset + 0xC8 + 16 * t], a, 16);
    }
    const float scale = 0.0722f, height = -3.0f;
    std::memcpy(&bytes[object_offset + 0x108], &scale, 4);
    std::memcpy(&bytes[object_offset + 0x10C], &height, 4);
    return bytes;
}

}  // namespace

OPENUSM_TEST(SkyOcean, sky_dome_follows_time_of_day) {
    CHECK_EQ(std::string(sky_entity_name(0)), std::string("sky_day"));
    CHECK_EQ(std::string(sky_entity_name(1)), std::string("sky_night"));
    CHECK_EQ(std::string(sky_entity_name(2)), std::string("sky_rainy"));
    CHECK_EQ(std::string(sky_entity_name(3)), std::string("sky_sunset"));
    CHECK_TRUE(sky_entity_name(4) == nullptr);
    for (std::size_t tod = 0; tod < kTimesOfDay; ++tod) {
        std::size_t visible = 0;
        for (std::size_t dome = 0; dome < kTimesOfDay; ++dome) visible += sky_dome_visible(dome, tod);
        CHECK_EQ(visible, std::size_t{1});
        CHECK_TRUE(sky_dome_visible(tod, tod));
    }
    CHECK_FLOAT(kFarEntityFarPlane, 12000.0f);
    // The specular map slot is +0x20 + 8*tod (stage 1, jump table 0x40D724).
    CHECK_EQ(ocean_specular_map(0), std::size_t{1});
    CHECK_EQ(ocean_specular_map(3), std::size_t{4});
}

OPENUSM_TEST(SkyOcean, constants_follow_the_camera_and_keep_uv_world_fixed) {
    const auto m = synthetic_material();
    const Vec3 camera{100.0f, 40.0f, -250.0f};
    const auto c = ocean_constants(m, 1, camera);
    CHECK_FLOAT(c.node_translation[0], 100.0f);
    CHECK_FLOAT(c.node_translation[1], 0.0f);
    CHECK_FLOAT(c.node_translation[2], -250.0f);
    CHECK_FLOAT(c.local_camera[1], 40.0f);
    CHECK_FLOAT(c.surface_y, -3.0f);
    CHECK_FLOAT(c.horizon[0], 0.2f);  // TOD 1 picks +0x58
    // frac(-0.0722*100) = frac(-7.22) = 0.78; frac(0.0722*-250) = frac(-18.05) = 0.95.
    CHECK_MSG(near(c.uv_offset_u, 0.78f, 1e-4f), std::to_string(c.uv_offset_u));
    CHECK_MSG(near(c.uv_offset_v, 0.95f, 1e-4f), std::to_string(c.uv_offset_v));
    // A world point keeps its texture coordinate (mod 1) wherever the camera
    // is: mesh u = -s*x_local + k, the node moves by the camera.
    const float k = 3.0f;
    const auto uv_at = [&](float world_x, float cam_x) {
        const auto cc = ocean_constants(m, 0, {cam_x, 10.0f, 0.0f});
        const float local_x = world_x - cam_x;
        const auto out = ocean_vertex(cc, {local_x, 0, 0}, -m.uv_scale * local_x + k, 0);
        return out.u0 - std::floor(out.u0);
    };
    CHECK_MSG(near(uv_at(37.0f, 0.0f), uv_at(37.0f, 123.5f), 1e-3f), "world-fixed u");
}

OPENUSM_TEST(SkyOcean, vertex_shader_matches_the_retail_arithmetic) {
    const auto m = synthetic_material();
    const auto c = ocean_constants(m, 0, {0.0f, 30.0f, 0.0f});
    // Directly below the camera: |dir.y| = 1, r9 = 0, r10 = rsq(0.1*30 + 1)
    // = 0.5, so oD0 = (c8 + c7)/2 and oD0.w = c8.w.
    const auto below = ocean_vertex(c, {0, 0, 0}, 0.5f, 0.25f);
    CHECK_FLOAT(below.position[1], -3.0f);
    CHECK_FLOAT(below.diffuse[0], 0.5f * (m.horizon_color[0][0] + m.down_color[0][0]));
    CHECK_FLOAT(below.diffuse[3], 1.0f);
    CHECK_FLOAT(below.u1, 0.5f);
    CHECK_FLOAT(below.v1, 0.5f);
    // Mask: u = (1600 - x)/3500, v = (z + 1900)/4400 in world space.
    const auto corner = ocean_vertex(ocean_constants(m, 0, {200.0f, 30.0f, 100.0f}), {1400.0f, 0, -2000.0f}, 0, 0);
    CHECK_FLOAT(corner.mask_u, 0.0f);
    CHECK_FLOAT(corner.mask_v, 0.0f);
    // A grazing vertex: dir = (-1, 0, 0) at the camera height 0.
    const auto flat = ocean_constants(m, 0, {0.0f, 0.0f, 0.0f});
    const auto edge = ocean_vertex(flat, {10.0f, 0, 0}, 0, 0);
    // r10 = (1 - 1)*rsq(1) = 0 -> c8; alpha c8.w*(1 - 1) = 0.
    CHECK_FLOAT(edge.diffuse[0], m.horizon_color[0][0]);
    CHECK_FLOAT(edge.diffuse[3], 0.0f);
    // oT1: r11 = (1, 0); r0.x = 1*1*0.5 + 0.5 = 1; oT1 = (1, 0.5).
    CHECK_FLOAT(edge.u1, 1.0f);
    CHECK_FLOAT(edge.v1, 0.5f);
    // Half way: dir.y = 0.6 at 10 units up, 0.8 across; camera y = 10.
    const auto mid = ocean_vertex(ocean_constants(m, 0, {0.0f, 6.0f, 0.0f}), {8.0f, 0, 0}, 0, 0);
    const float r9 = std::pow(1.0f - 0.6f, 4.0f);
    const float r10 = (1.0f - r9) / std::sqrt(0.6f + 1.0f);
    CHECK_MSG(near(mid.diffuse[1], m.horizon_color[0][1] + (m.down_color[0][1] - m.horizon_color[0][1]) * r10, 1e-4f),
              std::to_string(mid.diffuse[1]));
}

OPENUSM_TEST(SkyOcean, pixel_shader_and_alpha_test) {
    const Rgba frames{0.5f, 0.5f, 0.5f, 0.5f}, spec{1, 1, 1, 1}, diffuse{1, 0.5f, 0, 0.25f}, specular{0.2f, 0.2f, 0.2f, 1};
    const auto px = ocean_pixel(frames, spec, {0, 0, 0, 1}, diffuse, specular);
    CHECK_TRUE(px.has_value());
    if (px) {
        CHECK_FLOAT((*px)[0], 0.5f + 0.5f * 0.2f);
        CHECK_FLOAT((*px)[2], 0.1f);
        CHECK_FLOAT((*px)[3], 0.75f);
    }
    // A zero mask alpha fails ALPHAFUNC GREATER 0.
    CHECK_FALSE(ocean_pixel(frames, spec, {1, 1, 1, 0}, diffuse, specular).has_value());
}

OPENUSM_TEST(SkyOcean, parses_a_synthetic_material) {
    const auto bytes = synthetic_payload(0x40);
    const auto m = parse_ocean_material(bytes.data(), bytes.size(), 0x40, 0x120);
    CHECK_TRUE(m.has_value());
    if (!m) return;
    CHECK_EQ(m->map_names[kOceanFrames], std::string("ocean_frames"));
    CHECK_EQ(m->map_names[kOceanMask], std::string("s_ocean_mask"));
    CHECK_EQ(m->map_names[ocean_specular_map(2)], std::string("s_ocean_specfunc_r"));
    CHECK_FLOAT(m->uv_scale, 0.0722f);
    CHECK_FLOAT(m->surface_height, -3.0f);
    CHECK_FLOAT(m->down_color[3][2], 0.75f);
    // A truncated object and a hash that disagrees with its text are refused.
    CHECK_FALSE(parse_ocean_material(bytes.data(), bytes.size(), 0x40, 0x100).has_value());
    auto bad = bytes;
    bad[0x200] ^= 1;
    CHECK_FALSE(parse_ocean_material(bad.data(), bad.size(), 0x40, 0x120).has_value());
}

OPENUSM_TEST(SkyOcean, corpus_oceanmesh_material) {
    const char* root = std::getenv("OPENUSM_CORPUS");
    if (!root || !*root) SKIP_AT("set OPENUSM_CORPUS for CITY_ARENA's oceanmesh");
    using namespace openusm;
    const auto bytes = fs::read_file(std::string(root) + "/CITY_ARENA.PCPACK");
    CHECK_OK(bytes, "CITY_ARENA");
    const auto dir = format::parse_pcpack_directory(bytes->data(), bytes->size());
    CHECK_OK(dir, "CITY_ARENA directory");
    std::size_t meshes = 0;
    std::optional<OceanMaterial> material;
    for (const auto& row : dir->tl_entries) {
        // OceanMeshFileName 0x91E1F4 -> "oceanmesh".
        if (row.tl_type != 2 || row.name_hash != retail_hash("oceanmesh") || !row.payload_size) continue;
        ++meshes;
        const auto view = format::pcpack_payload_view(bytes->data(), bytes->size(), row);
        CHECK_OK(view, "oceanmesh payload");
        const auto parsed = format::parse_pcmesh(view->data, view->size);
        CHECK_OK(parsed, "oceanmesh");
        for (const auto& m : parsed->materials) {
            if (m.shader.text() != "usocean2" || m.directory_index >= parsed->directory.size()) continue;
            const auto span = parsed->directory[m.directory_index].object_span();
            material = parse_ocean_material(view->data, view->size, span.offset, span.size);
        }
    }
    CHECK_EQ(meshes, std::size_t{1});
    CHECK_TRUE(material.has_value());
    if (!material) return;
    CHECK_EQ(material->map_names[kOceanFrames], std::string("ocean_frames"));
    CHECK_EQ(material->map_names[1], std::string("s_ocean_specfunc_d"));
    CHECK_EQ(material->map_names[2], std::string("s_ocean_specfunc"));
    CHECK_EQ(material->map_names[3], std::string("s_ocean_specfunc_r"));
    CHECK_EQ(material->map_names[4], std::string("s_ocean_specfunc_s"));
    CHECK_EQ(material->map_names[kOceanMask], std::string("s_ocean_mask"));
    CHECK_MSG(near(material->uv_scale, 0.0722f, 1e-4f), std::to_string(material->uv_scale));
    CHECK_FLOAT(material->surface_height, -3.0f);
    CHECK_MSG(near(material->horizon_color[0][0], 0.79216f, 1e-4f), std::to_string(material->horizon_color[0][0]));
    CHECK_MSG(near(material->specular_color[3][1], 0.78824f, 1e-4f), std::to_string(material->specular_color[3][1]));
}

#include "world/sky_ocean.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "core/retail_string_hash.h"

namespace openusm::world::sky_ocean {
namespace {

bool read_u32(const std::uint8_t* data, std::size_t size, std::size_t offset, std::uint32_t& out) {
    if (offset > size || size - offset < 4) return false;
    std::memcpy(&out, data + offset, 4);
    return true;
}

bool read_rgba(const std::uint8_t* data, std::size_t size, std::size_t offset, Rgba& out) {
    if (offset > size || size - offset < sizeof(out)) return false;
    std::memcpy(out.data(), data + offset, sizeof(out));
    return std::all_of(out.begin(), out.end(), [](float c) { return std::isfinite(c); });
}

float saturate(float x) noexcept { return std::clamp(x, 0.0f, 1.0f); }

}  // namespace

const char* sky_entity_name(std::size_t tod) noexcept {
    // 0x956388 sky_day, 0x95638C sky_night, 0x956390 sky_rainy, 0x956394
    // sky_sunset (string_hash ctor sites, hash_globals). VERIFIED.
    static constexpr const char* kNames[kTimesOfDay]{"sky_day", "sky_night", "sky_rainy", "sky_sunset"};
    return tod < kTimesOfDay ? kNames[tod] : nullptr;
}

std::optional<OceanMaterial> parse_ocean_material(const std::uint8_t* payload, std::size_t payload_size,
                                                  std::size_t object_offset, std::size_t object_size) {
    // The last field read is the float at +0x10C.
    if (!payload || object_offset > payload_size || object_size > payload_size - object_offset ||
        object_size < 0x110)
        return std::nullopt;
    const auto* object = payload + object_offset;
    OceanMaterial material;
    for (std::size_t slot = 0; slot < kOceanMapCount; ++slot) {
        // Fixup 0x4105C0 rebases +0x18, +0x20, ..., +0x40: each is a pointer
        // to a PCMESH fixedString (u32 hash, 28-byte NUL-terminated text).
        std::uint32_t at = 0, hash = 0;
        if (!read_u32(object, object_size, 0x18 + 8 * slot, at) || at == 0 ||
            !read_u32(payload, payload_size, at, hash) || payload_size - at < 32)
            return std::nullopt;
        const auto* text = reinterpret_cast<const char*>(payload + at + 4);
        const auto* end = static_cast<const char*>(std::memchr(text, 0, 28));
        if (!end || end == text) return std::nullopt;
        std::string name(text, static_cast<std::size_t>(end - text));
        if (retail_hash(name) != hash) return std::nullopt;
        material.map_hashes[slot] = hash;
        material.map_names[slot] = std::move(name);
    }
    for (std::size_t tod = 0; tod < kTimesOfDay; ++tod) {
        // 0x40CCE6 (day): +0x48, +0x88, +0xC8; each later TOD adds 0x10.
        if (!read_rgba(object, object_size, 0x48 + 16 * tod, material.horizon_color[tod]) ||
            !read_rgba(object, object_size, 0x88 + 16 * tod, material.down_color[tod]) ||
            !read_rgba(object, object_size, 0xC8 + 16 * tod, material.specular_color[tod]))
            return std::nullopt;
    }
    // 0x40CE73 fld [material+0x108]; 0x40CE79 [material+0x10C] -> c9.z.
    std::memcpy(&material.uv_scale, object + 0x108, 4);
    std::memcpy(&material.surface_height, object + 0x10C, 4);
    if (!std::isfinite(material.uv_scale) || !std::isfinite(material.surface_height)) return std::nullopt;
    return material;
}

OceanConstants ocean_constants(const OceanMaterial& material, std::size_t tod, const Vec3& camera) noexcept {
    if (tod >= kTimesOfDay) tod = 0;
    OceanConstants c;
    // Draw 0x408A0E: the node is the identity translated by (cam.x, 0, cam.z).
    c.node_translation = {camera[0], 0.0f, camera[2]};
    // c4 (0x40CE58..0x40CF46): the camera position taken into the node's
    // space through its inverse (0x4199D0, 0x413920).
    c.local_camera = {camera[0] - c.node_translation[0], camera[1] - c.node_translation[1],
                      camera[2] - c.node_translation[2]};
    // c9.xy (0x40CE70..0x40CEDB): frac(-s*cam.x) and frac(s*cam.z), with
    // floor from msvcr71 (IAT 0x86F2C4). The mesh carries u = -s*x + k and
    // v = s*z + k (measured on oceanmesh000), so the waves stay fixed in the
    // world while the mesh follows the camera.
    const float s = material.uv_scale;
    const float su = -s * camera[0];
    const float sv = s * camera[2];
    c.uv_offset_u = su - std::floor(su);
    c.uv_offset_v = sv - std::floor(sv);
    c.surface_y = material.surface_height;  // c9.z (0x40CE79, 0x40CEE4)
    c.horizon = material.horizon_color[tod];
    c.down = material.down_color[tod];
    c.specular = material.specular_color[tod];
    return c;
}

OceanVertex ocean_vertex(const OceanConstants& c, const Vec3& local, float u, float v) noexcept {
    // c10 (0x40CEFC..0x40D05D, 0x40D0C9..0x40D128): the mask origin moved
    // into the node's space and the reciprocal extents.
    const float c10x = kMaskX0 - c.node_translation[0];
    const float c10y = kMaskZ0 - c.node_translation[2];
    const float c10z = 1.0f / (kMaskX1 - kMaskX0);
    const float c10w = 1.0f / (kMaskZ1 - kMaskZ0);
    // c11 = (0.1, 0.25, 2, 10) (0x40D065); c91 = (0, 0.5, 1, 2) (0x772727).
    constexpr float c11x = 0.1f, c91x = 0.0f, c91y = 0.5f, c91z = 1.0f;

    OceanVertex out;
    // mov r0, v0 / mov r0.y, c9.z / dp4 oPos, r0, c0..c3.
    out.position = {local[0] + c.node_translation[0], c.surface_y + c.node_translation[1],
                    local[2] + c.node_translation[2]};
    // add oT0.xy, v1, c9.
    out.u0 = u + c.uv_offset_u;
    out.v0 = v + c.uv_offset_v;
    // add r2.xy, r0.xz, -c10.xy / mul oT2.xy, r2, c10.zw.
    out.mask_u = (local[0] - c10x) * c10z;
    out.mask_v = (local[2] - c10y) * c10w;
    // add r3, c4, -v0 / dp3 / rsq / mul: the unit vector to the camera.
    std::array<float, 3> r3{c.local_camera[0] - local[0], c.local_camera[1] - local[1],
                            c.local_camera[2] - local[2]};
    const float len2 = r3[0] * r3[0] + r3[1] * r3[1] + r3[2] * r3[2];
    // INFERENCE: rsq(0) is infinite on the GPU; a vertex at the eye keeps 0.
    if (len2 > 0) {
        const float inv = 1.0f / std::sqrt(len2);
        for (auto& x : r3) x *= inv;
    }
    // r5.x = max(c4.y*c11.x, c91.x) + c91.z; r6.x = rsq(r5.x).
    const float r6 = 1.0f / std::sqrt(std::max(c.local_camera[1] * c11x, c91x) + c91z);
    // r9 = (1 - |r3.y|)^4; r10 = (1 - r9) * r6; oD0 = c8 + (c7 - c8) * r10.
    float r9 = c91z - std::fabs(r3[1]);
    r9 *= r9;
    r9 *= r9;
    const float r10 = (c91z - r9) * r6;
    for (std::size_t i = 0; i < 4; ++i)
        out.diffuse[i] = saturate((c.down[i] - c.horizon[i]) * r10 + c.horizon[i]);
    // r9 = r9^8 (three squarings); oD0.w = c8.w * (1 - r9).
    r9 *= r9;
    r9 *= r9;
    r9 *= r9;
    out.diffuse[3] = saturate(c.horizon[3] * (c91z - r9));
    // r11.xy = -r3.xz; r0.x = (|r11.xy|^2)^2 * 0.5 + 0.5; oT1 = r11*r0.x*0.5 + 0.5.
    const float rx = -r3[0], ry = -r3[2];
    float r0x = rx * rx + ry * ry;
    r0x = r0x * r0x * c91y + c91y;
    out.u1 = rx * r0x * c91y + c91y;
    out.v1 = ry * r0x * c91y + c91y;
    return out;
}

std::optional<Rgba> ocean_pixel(const Rgba& t0, const Rgba& t1, const Rgba& t2, const Rgba& v0,
                                const Rgba& v1) noexcept {
    // mul r0, t0.w, v1 / mul r0.xyz, r0, t1 / mad_sat r0.xyz, t0, v0, r0.
    Rgba r0{};
    for (std::size_t i = 0; i < 3; ++i) r0[i] = saturate(t0[i] * v0[i] + t0[3] * v1[i] * t1[i]);
    // add r0.w, v0.w, t0.w / mul r0.w, r0.w, t2.w (ps.1.1 registers hold
    // [-1, 1]; the sum of two [0, 1] values is clamped there).
    const float a = std::min(v0[3] + t0[3], 1.0f) * t2[3];
    // ALPHATESTENABLE, ALPHAFUNC GREATER (5), ALPHAREF 0 (0x40CC2F..0x40CC8D).
    if (!(a > 0.0f)) return std::nullopt;
    r0[3] = saturate(a);
    return r0;
}

}  // namespace openusm::world::sky_ocean

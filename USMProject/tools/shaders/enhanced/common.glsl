// Shared by every shader of the remastered picture (tools/vulkan_enhanced.inl).
// NATIVE: a new lighting model over the retail materials. The retail picture is
// drawn by viewport.vert / viewport.frag and does not use this file.
#extension GL_EXT_nonuniform_qualifier : require
#extension GL_EXT_scalar_block_layout : require
#ifdef RAYS
#extension GL_EXT_ray_query : require
#endif

#include "../comic.glsl"
// frame.h MaterialFlag
const uint kTextured = 1u, kVertexTint = 2u, kWindowMap = 4u, kCharacter = 8u, kInk = 16u, kHighlight = 32u,
           kSilhouette = 64u, kAlphaTest = 128u, kVertexAlpha = 256u, kLevelLight = 512u, kElectroPower = 1024u, kOcean = 2048u,
           kBuildingLight = 32768u, kWindowUv = 65536u, kLodSteps = 131072u,
           kClampU = 262144u, kClampV = 524288u, kFrontOnly = 1048576u;
// frame.h Surface
const uint kPlain = 0u, kGround = 1u, kGlass = 2u, kMetal = 3u, kFoliage = 4u, kPerson = 5u, kSymbiote = 6u,
           kWater = 7u, kGlow = 8u, kSky = 9u, kFar = 10u, kFall = 12u, kLampSprite = 13u,
           kCarPaint = 14u, kCarGlass = 15u, kCarMatte = 16u;

struct DrawInfo {
    vec4 tint, light_direction, light_color, texgen;
    uint diffuse, secondary, tertiary, flags;
    uint first, surface, additive, spare;
    float extrusion, spare1, spare2, spare3;
};
// xyz and radius; rgb and mist; direction and cosine of the half opening;
// metres from `place` to the lens, light in the air, glow at the lens, spare
struct PointLight { vec4 place, color, axis, shape; };

layout(set = 0, binding = 0, scalar) readonly buffer Draws { DrawInfo draws[]; };
layout(set = 0, binding = 1, scalar) uniform Scene {
    mat4 camera, inverse_camera, previous;  // without the sub-pixel jitter
    vec4 eye;            // w: seconds
    vec4 sun;            // towards the light; w: angular radius
    vec4 sun_color;      // w: exposure
    vec4 sky_color;      // ambient from above; w: wetness
    vec4 ground_color;   // ambient from below; w: night, 0..1
    vec4 haze;           // rgb; w: density per metre
    vec4 size;           // render width, height and their inverses
    vec4 full;           // window width, height and their inverses
    vec4 jitter;         // this frame's, in clip units; zw: previous
    vec4 view_right, view_up;
    vec4 rim;            // on bodies: the light of the place as painted; w: how much of their own hue it keeps
    vec4 fog_color, fog_range;
    vec4 mode;           // level, frame number, history valid, light count
    vec4 more;           // rays, interior, time of day, steam
    PointLight lights[128];
    uvec4 light_tiles[144];  // 16 x 9 parts of the picture: the lights that may touch each
    vec4 lamp_far;       // where real lamps give way to the retail sprites, in metres; zw: Frame::pen
    vec4 lod_steps[4];
    vec4 building_light[512];
    mat4 cascades[2];    // sun shadow maps when there are no rays; side by side
} S;
layout(set = 0, binding = 2, scalar) readonly buffer Vertices { float vertex_data[]; };
layout(set = 0, binding = 3, scalar) readonly buffer Indices { uint index_data[]; };
#ifdef RAYS
layout(set = 0, binding = 4) uniform accelerationStructureEXT world_rays;
#endif
layout(set = 0, binding = 5) uniform samplerCube sky_cube;
layout(set = 0, binding = 6) uniform sampler2D tex[];

const float kPi = 3.14159265;

vec3 to_linear(vec3 c) { return pow(max(c, vec3(0.0)), vec3(2.2)); }
vec3 to_gamma(vec3 c) { return pow(max(c, vec3(0.0)), vec3(1.0 / 2.2)); }
float luma(vec3 c) { return dot(c, vec3(0.2126, 0.7152, 0.0722)); }

float hash12(vec2 p) {
    vec3 q = fract(vec3(p.xyx) * 0.1031);
    q += dot(q, q.yzx + 33.33);
    return fract((q.x + q.y) * q.z);
}
vec2 hash22(vec2 p) {
    vec3 q = fract(vec3(p.xyx) * vec3(0.1031, 0.1030, 0.0973));
    q += dot(q, q.yzx + 33.33);
    return fract((q.xx + q.yz) * q.zy);
}
float value_noise(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash12(i), hash12(i + vec2(1, 0)), f.x), mix(hash12(i + vec2(0, 1)), hash12(i + vec2(1, 1)), f.x), f.y);
}
// The suits' painted shine: a grey film over the colours unless the sun is out.
float suit_shine() { return mix(0.55, 0.12, max(S.ground_color.w, smoothstep(0.0, 0.4, S.sky_color.w))); }
// A body's paint under the retail tint. The level light's half (0x41C847) is given
// back: here the lamps themselves light it.
vec3 body_tint(DrawInfo d, vec3 level) {
    return (d.flags & kLevelLight) != 0u ? clamp(d.tint.rgb * 2.0, 0.0, 1.0) * (1.0 + 0.35 * level) : clamp(d.tint.rgb, 0.0, 1.0);
}
// What the edge of a body takes from the place and from the lamps around it.
vec3 body_rim(vec3 paint, vec3 n, vec3 view, vec3 lamps) {
    vec3 own = to_gamma(paint);
    // A matte dark texel takes some coloured light without turning into
    // a silver highlight. Keep a small edge light on black linework.
    float response = mix(0.18, 0.65, smoothstep(0.02, 0.25, luma(paint)));
    return response * comic_rim(n, view) * (to_linear(comic_rim_color(own, S.rim.rgb, S.rim.w)) +
                                          to_linear(comic_rim_color(own, to_gamma(min(lamps, vec3(1.0))), 0.5)) * 0.35);
}
float fbm(vec2 p) { return value_noise(p) * 0.55 + value_noise(p * 2.13 + 7.1) * 0.29 + value_noise(p * 4.41 + 3.7) * 0.16; }
// Interleaved gradient noise, moved every frame: even under temporal averaging.
float dither(vec2 pixel, float shift) {
    pixel += 5.588238 * mod(S.mode.y + shift * 17.0, 64.0);
    return fract(52.9829189 * fract(dot(pixel, vec2(0.06711056, 0.00583715))));
}
vec3 basis(vec3 n, vec3 local) {
    float s = n.z >= 0.0 ? 1.0 : -1.0, a = -1.0 / (s + n.z), b = n.x * n.y * a;
    return vec3(1.0 + s * n.x * n.x * a, s * b, -s * n.x) * local.x + vec3(b, s + n.y * n.y * a, -n.y) * local.y + n * local.z;
}
vec3 world_at(vec2 uv, float depth) {
    uv -= vec2(S.jitter.x, -S.jitter.y) * 0.5;
    vec4 p = S.inverse_camera * vec4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, depth, 1.0);
    return p.xyz / p.w;
}
vec3 sky_light(vec3 direction, float level) { return textureLod(sky_cube, direction * vec3(1, 1, 1), level).rgb; }

vec4 pick(uint slot, vec2 uv) { return texture(tex[nonuniformEXT(slot)], uv); }
vec4 pick_at(uint slot, vec2 uv, float level) { return textureLod(tex[nonuniformEXT(slot)], uv, level); }
vec3 building_light(float at, int row) {
    float texel = clamp(at * 256.0 - 0.5, 0.0, 255.0);
    int low = int(texel);
    return mix(S.building_light[row * 256 + low].rgb, S.building_light[row * 256 + min(low + 1, 255)].rgb, texel - float(low));
}

// Something seen in a mirror or through water: the retail paint, not lit yet.
struct Hit { bool found; float distance; vec3 color, normal; uint surface; float window, glow; bool ink; };

#ifdef RAYS
// Vertex: x y z, color, u v, normal (9 words).
uint corner(uint draw, uint at) { return draws[draw].spare == 0u ? index_data[at] : at; }  // the tubes have no indices
vec2 hit_uv(uint draw, uint primitive, vec2 at) {
    uint base = draws[draw].first + primitive * 3u;
    vec2 uv = vec2(0.0);
    vec3 w = vec3(1.0 - at.x - at.y, at);
    for (uint k = 0u; k < 3u; ++k) {
        uint v = corner(draw, base + k) * 9u;
        uv += w[k] * vec2(vertex_data[v + 4u], vertex_data[v + 5u]);
    }
    return uv;
}
bool cut_out(uint draw, uint primitive, vec2 at) {
    return textureLod(tex[nonuniformEXT(draws[draw].diffuse)], hit_uv(draw, primitive, at), 1.0).a < 0.35;
}
// 1 when nothing stands between the two points.
float clear_way(vec3 origin, vec3 direction, float reach) {
    rayQueryEXT q;
    rayQueryInitializeEXT(q, world_rays, gl_RayFlagsTerminateOnFirstHitEXT, 0xffu, origin, 0.0, direction, reach);
    while (rayQueryProceedEXT(q)) {
        if (rayQueryGetIntersectionTypeEXT(q, false) != gl_RayQueryCandidateIntersectionTriangleEXT) continue;
        uint draw = uint(rayQueryGetIntersectionInstanceCustomIndexEXT(q, false) + rayQueryGetIntersectionGeometryIndexEXT(q, false));
        if (!cut_out(draw, uint(rayQueryGetIntersectionPrimitiveIndexEXT(q, false)), rayQueryGetIntersectionBarycentricsEXT(q, false)))
            rayQueryConfirmIntersectionEXT(q);
    }
    return rayQueryGetIntersectionTypeEXT(q, true) == gl_RayQueryCommittedIntersectionNoneEXT ? 1.0 : 0.0;
}
// Which way is up for the camera on the other side of the mirror: the ink sphere
// of a person turns with it, as the retail one turns with the screen.
vec3 mirror_up = vec3(0.0, 1.0, 0.0);
// The material as retail_paint() has it, with people inked and outlined.
Hit look(vec3 origin, vec3 direction, float reach) {
    Hit hit;
    hit.found = hit.ink = false;
    hit.distance = reach;
    hit.window = hit.glow = 0.0;
    rayQueryEXT q;
    rayQueryInitializeEXT(q, world_rays, gl_RayFlagsNoneEXT, 1u, origin, 0.0, direction, reach);  // 2: the distant districts
    while (rayQueryProceedEXT(q)) {
        if (rayQueryGetIntersectionTypeEXT(q, false) != gl_RayQueryCandidateIntersectionTriangleEXT) continue;
        uint draw = uint(rayQueryGetIntersectionInstanceCustomIndexEXT(q, false) + rayQueryGetIntersectionGeometryIndexEXT(q, false));
        if (!cut_out(draw, uint(rayQueryGetIntersectionPrimitiveIndexEXT(q, false)), rayQueryGetIntersectionBarycentricsEXT(q, false)))
            rayQueryConfirmIntersectionEXT(q);
    }
    if (rayQueryGetIntersectionTypeEXT(q, true) == gl_RayQueryCommittedIntersectionNoneEXT) return hit;
    uint draw = uint(rayQueryGetIntersectionInstanceCustomIndexEXT(q, true) + rayQueryGetIntersectionGeometryIndexEXT(q, true));
    uint base = draws[draw].first + uint(rayQueryGetIntersectionPrimitiveIndexEXT(q, true)) * 3u;
    vec2 at = rayQueryGetIntersectionBarycentricsEXT(q, true);
    vec3 w = vec3(1.0 - at.x - at.y, at), p[3], paint = vec3(0.0), third = vec3(0.0);
    vec2 uv = vec2(0.0);
    for (uint k = 0u; k < 3u; ++k) {
        uint v = corner(draw, base + k) * 9u;
        p[k] = vec3(vertex_data[v], vertex_data[v + 1u], vertex_data[v + 2u]);
        paint += w[k] * unpackUnorm4x8(floatBitsToUint(vertex_data[v + 3u])).bgr;
        uv += w[k] * vec2(vertex_data[v + 4u], vertex_data[v + 5u]);
        third += w[k] * vec3(vertex_data[v + 6u], vertex_data[v + 7u], vertex_data[v + 8u]);
    }
    hit.found = true;
    hit.distance = rayQueryGetIntersectionTEXT(q, true);
    hit.normal = normalize(cross(p[1] - p[0], p[2] - p[0]));
    if (dot(hit.normal, direction) > 0.0) hit.normal = -hit.normal;
    hit.surface = draws[draw].surface;
    DrawInfo d = draws[draw];
    float level = clamp(log2(1.0 + hit.distance * 0.10), 0.0, 5.0);
    vec4 base_color = pick_at(d.diffuse, uv, level);
    vec3 color = base_color.rgb;
    if ((d.flags & kCharacter) != 0u) {
        vec3 n = normalize(third + hit.normal * 1e-4), shine = vec3(0.0);
        vec3 right = normalize(cross(mirror_up, direction) + vec3(1e-5)), up = cross(direction, right);
        float edge = dot(n, -direction);
        if ((d.flags & (kInk | kHighlight)) != 0u) {
            vec4 sphere = pick_at(d.secondary, vec2(0.5) + vec2(0.5, -0.5) * vec2(dot(n, right), dot(n, up)), 0.0);
            if ((d.flags & kInk) != 0u) color *= sphere.a;
            if ((d.flags & kHighlight) != 0u) shine = sphere.rgb;
        }
        // A floor shows the side the level light never reaches: it keeps some.
        vec3 lit = (d.flags & kLevelLight) != 0u ? clamp(dot(n, d.light_direction.xyz), 0.5, 1.0) * d.light_color.rgb : vec3(0.0);
        color *= body_tint(d, lit);
        hit.color = (d.flags & kElectroPower) != 0u ? to_linear(min(color + shine, vec3(1.0)))
            : to_linear(color) + to_linear(shine) * (hit.surface == kSymbiote ? 0.10 : suit_shine());
        float line = 1.0 - smoothstep(0.24, 0.36, edge);  // the outline hull is not in the ray structures
        hit.color *= 1.0 - line;
        hit.ink = line > 0.5;
        hit.normal = edge > 0.0 ? n : normalize(n - direction * edge);
        return hit;
    }
    if ((d.flags & kVertexTint) != 0u) color *= (d.flags & kBuildingLight) != 0u ? paint.rrr : paint;
    color *= min(d.tint.rgb, vec3(1.0));
    bool ramp = (d.flags & kBuildingLight) != 0u;
    float height = origin.y + direction.y * hit.distance;
    if (ramp) color *= building_light(height * 0.02, 0);
    if ((d.flags & kWindowMap) != 0u) {
        vec3 pane = pick_at(d.secondary, (d.flags & kWindowUv) != 0u ? third.xy : uv * 0.2, level).rgb;
        if (ramp) pane *= building_light(height * 0.01, 1);
        hit.window = 1.0 - base_color.a;
        hit.glow = hit.window * S.ground_color.w * smoothstep(0.30, 0.75, luma(pane));
        color = mix(pane, color, base_color.a);
    }
    hit.color = to_linear(color);
    return hit;
}
#endif

vec3 haze_color(vec3 direction) {
    float toward = pow(max(dot(direction, S.sun.xyz), 0.0), 6.0);
    return S.haze.rgb + S.sun_color.rgb * 0.10 * toward;
}
float haze_amount(float distance, float height) {
    // Thicker near the street.
    float low = exp(-max(height, 0.0) * 0.012);
    return 1.0 - exp(-max(distance - 35.0, 0.0) * S.haze.w * mix(0.35, 1.0, low));  // near things stay clean
}

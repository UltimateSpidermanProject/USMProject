#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
layout(location = 0) in vec2 uv;
layout(set = 1, binding = 0) uniform sampler2D normals;
layout(set = 1, binding = 1) uniform sampler2D depths;
layout(set = 1, binding = 2) uniform sampler2D sun_maps;  // without rays only
layout(location = 0) out vec4 result;  // sun, open sky, near contact, 1
#ifndef RAYS
// Without ray tracing: two shadow maps, and contact darkening from depth.
float sun_map(vec3 place, vec3 n, vec2 pixel) {
    if (S.more.y > 0.5) return 1.0;
    for (int k = 0; k < 2; ++k) {
        vec3 p = (S.cascades[k] * vec4(place + n * (k == 0 ? 0.06 : 0.35), 1.0)).xyz;
        if (any(greaterThan(abs(p.xy), vec2(0.97)))) continue;
        vec2 at = vec2(p.x * 0.5 + 0.5, 0.5 - p.y * 0.5);
        float lit = 0.0, turn = dither(pixel, 4.0) * 6.2831853;
        for (int i = 0; i < 8; ++i) {
            float r = sqrt((float(i) + 0.5) / 8.0) * (k == 0 ? 1.8 : 1.2) / 2048.0, a = turn + float(i) * 2.399963;
            vec2 s = at + vec2(cos(a), sin(a)) * r;
            lit += textureLod(sun_maps, vec2((s.x + float(k)) * 0.5, s.y), 0.0).r <= p.z + (k == 0 ? 0.0002 : 0.0004) ? 1.0 : 0.0;
        }
        return lit / 8.0;
    }
    return 1.0;
}
float screen_occlusion(vec3 place, vec3 n, vec2 pixel) {
    float hidden = 0.0, turn = dither(pixel, 1.0) * 6.2831853;
    float reach = clamp(0.9 / max(length(place - S.eye.xyz), 0.5), 0.004, 0.10);
    for (int i = 0; i < 12; ++i) {
        float r = (float(i) + dither(pixel, 2.0)) / 12.0, a = turn + float(i) * 2.399963;
        vec2 at = uv + vec2(cos(a), sin(a)) * r * reach * vec2(S.size.y / S.size.x, 1.0);
        float depth = textureLod(depths, at, 0.0).r;
        if (depth <= 0.0) continue;
        vec3 to = world_at(at, depth) - place;
        float l = length(to);
        hidden += max(dot(n, to / max(l, 1e-3)) - 0.08, 0.0) * smoothstep(1.8, 0.2, l);
    }
    return clamp(1.0 - hidden * 0.21, 0.0, 1.0);
}
#endif
void main() {
    float depth = textureLod(depths, uv, 0.0).r;
    vec4 packed = textureLod(normals, uv, 0.0);
    if (depth <= 0.0) { result = vec4(1.0); return; }
    vec3 n = normalize(packed.xyz), place = world_at(uv, depth);
    float far = length(place - S.eye.xyz);
    vec2 pixel = gl_FragCoord.xy;
#ifdef RAYS
    vec3 origin = place + n * (0.015 + far * 0.0007);
    float sun = 0.0;
    if (dot(n, S.sun.xyz) > 0.0 && S.more.y < 0.5) {
        float r = sqrt(dither(pixel, 0.0)) * S.sun.w, a = dither(pixel, 3.0) * 6.2831853;
        sun = clear_way(origin, normalize(basis(S.sun.xyz, vec3(cos(a) * r, sin(a) * r, 1.0))), 700.0);
    } else if (S.more.y > 0.5) sun = 1.0;
    const int count = 1;
    float open = 0.0;
    for (int i = 0; i < count; ++i) {
        vec2 u = vec2(dither(pixel, 5.0 + float(i) * 2.0), dither(pixel.yx + 31.0, 6.0 + float(i) * 2.0));
        float r = sqrt(u.x), a = u.y * 6.2831853;
        vec3 direction = basis(n, vec3(cos(a) * r, sin(a) * r, sqrt(max(1.0 - u.x, 0.0))));
        // Near things hide more than far ones.
        Hit hit;
        rayQueryEXT q;
        rayQueryInitializeEXT(q, world_rays, gl_RayFlagsOpaqueEXT, 1u, origin, 0.0, direction, 6.0);
        while (rayQueryProceedEXT(q)) {}
        open += rayQueryGetIntersectionTypeEXT(q, true) == gl_RayQueryCommittedIntersectionNoneEXT ? 1.0 :
                smoothstep(0.0, 6.0, rayQueryGetIntersectionTEXT(q, true));
    }
    result = vec4(sun, open / float(count), 1.0, 1.0);
#else
    result = vec4(dot(n, S.sun.xyz) > 0.0 ? sun_map(place, n, pixel) : 0.0, screen_occlusion(place, n, pixel), 1.0, 1.0);
#endif
}

#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
layout(location = 0) in vec2 uv;
layout(set = 1, binding = 0) uniform sampler2D source;
layout(set = 1, binding = 1) uniform sampler2D normals;
layout(set = 1, binding = 2) uniform sampler2D depths;
layout(push_constant) uniform Pass { vec4 a, b, c, d; } pass;  // a.xy: pixel step, b: view bounds in pixels
layout(location = 0) out vec4 result;
// Averages the noisy rays along one axis without crossing an edge.
void main() {
    float depth = textureLod(depths, uv, 0.0).r;
    vec4 middle = textureLod(source, uv, 0.0);
    if (depth <= 0.0) { result = middle; return; }
    vec4 receiver = textureLod(normals, uv, 0.0);
    vec3 n = receiver.xyz, place = world_at(uv, depth);
    uint surface = uint(receiver.w + 0.001);
    bool body = surface == kPerson || surface == kSymbiote;
    float far = length(place - S.eye.xyz);
    vec4 sum = middle;
    vec2 weight = vec2(1.0);
    for (int i = -3; i <= 3; ++i) {
        if (i == 0) continue;
        vec2 offset = pass.a.xy * float(i);
        vec2 pixel = gl_FragCoord.xy + offset;
        if (any(lessThan(pixel, pass.b.xy)) || any(greaterThanEqual(pixel, pass.b.zw))) continue;
        vec2 at = uv + offset * S.size.zw;
        float other = textureLod(depths, at, 0.0).r;
        if (other <= 0.0) continue;
        vec4 sample_normal = textureLod(normals, at, 0.0);
        if (body && uint(sample_normal.w + 0.001) != surface) continue;
        float same = exp(-abs(dot(world_at(at, other) - place, n)) * 40.0 / (0.6 + far * 0.12)) *
                     pow(max(dot(n, sample_normal.xyz), 0.0), 16.0);
        vec4 s = textureLod(source, at, 0.0);
        // Filter character shadows across the full kernel. The city keeps
        // its tighter edge and the depth/normal test still protects contours.
        float spatial = exp(-float(i * i) * 0.11);
        vec2 w = vec2(body ? spatial : abs(i) <= 1 ? 0.45 : 0.0, spatial) * same;
        sum.xy += s.xy * w;
        weight += w;
    }
    result = vec4(sum.xy / weight, middle.zw);
}

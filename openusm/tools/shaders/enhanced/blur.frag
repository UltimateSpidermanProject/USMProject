#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
layout(location = 0) in vec2 uv;
layout(set = 1, binding = 0) uniform sampler2D source;
layout(set = 1, binding = 1) uniform sampler2D normals;
layout(set = 1, binding = 2) uniform sampler2D depths;
layout(push_constant) uniform Pass { vec4 a, b, c, d; } pass;  // a.xy: step in pixels
layout(location = 0) out vec4 result;
// Averages the noisy rays along one axis without crossing an edge.
void main() {
    float depth = textureLod(depths, uv, 0.0).r;
    vec4 middle = textureLod(source, uv, 0.0);
    if (depth <= 0.0) { result = middle; return; }
    vec3 n = textureLod(normals, uv, 0.0).xyz, place = world_at(uv, depth);
    float far = length(place - S.eye.xyz);
    vec4 sum = middle;
    vec2 weight = vec2(1.0);
    for (int i = -3; i <= 3; ++i) {
        if (i == 0) continue;
        vec2 at = uv + pass.a.xy * float(i) * S.size.zw;
        float other = textureLod(depths, at, 0.0).r;
        if (other <= 0.0) continue;
        float same = exp(-abs(dot(world_at(at, other) - place, n)) * 40.0 / (0.6 + far * 0.12)) *
                     pow(max(dot(n, textureLod(normals, at, 0.0).xyz), 0.0), 16.0);
        vec4 s = textureLod(source, at, 0.0);
        // Shadows keep their drawn edge: only the nearest neighbours count.
        vec2 w = vec2(abs(i) <= 1 ? 0.45 : 0.0, exp(-float(i * i) * 0.11)) * same;
        sum.xy += s.xy * w;
        weight += w;
    }
    result = vec4(sum.xy / weight, middle.zw);
}

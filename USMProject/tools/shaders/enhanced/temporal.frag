#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
// Averages jittered frames into a sharper full-size picture (upscaling + AA).
layout(location = 0) in vec2 uv;
layout(set = 1, binding = 0) uniform sampler2D current;
layout(set = 1, binding = 1) uniform sampler2D motions;
layout(set = 1, binding = 2) uniform sampler2D depths;
layout(set = 1, binding = 3) uniform sampler2D history;
layout(location = 0) out vec4 result;
layout(push_constant) uniform Pass { vec4 bounds, b, c, d; } mask_data; // scaled cast area
vec3 squash(vec3 c) { c = clamp(c, vec3(0.0), vec3(24.0)); return c / (1.0 + luma(c)); }
vec3 stretch(vec3 c) { return c / max(1.0 - luma(c), 1e-3); }
vec3 old_picture(vec2 at) {  // Catmull-Rom: keeps ink lines crisp
    vec2 p = at * S.full.xy, c = floor(p - 0.5) + 0.5, f = p - c;
    vec2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f)), w1 = 1.0 + f * f * (-2.5 + 1.5 * f);
    vec2 w2 = f * (0.5 + f * (2.0 - 1.5 * f)), w3 = f * f * (-0.5 + 0.5 * f), w12 = w1 + w2;
    vec2 a = (c - 1.0) * S.full.zw, b = (c + w2 / w12) * S.full.zw, d = (c + 2.0) * S.full.zw;
    vec4 sum = vec4(textureLod(history, vec2(b.x, a.y), 0.0).rgb, 1.0) * (w12.x * w0.y) +
               vec4(textureLod(history, vec2(a.x, b.y), 0.0).rgb, 1.0) * (w0.x * w12.y) +
               vec4(textureLod(history, b, 0.0).rgb, 1.0) * (w12.x * w12.y) +
               vec4(textureLod(history, vec2(d.x, b.y), 0.0).rgb, 1.0) * (w3.x * w12.y) +
               vec4(textureLod(history, vec2(b.x, d.y), 0.0).rgb, 1.0) * (w12.x * w3.y);
    return max(sum.rgb / sum.a, vec3(0.0));
}
void main() {
    vec2 there = uv + vec2(S.jitter.x, -S.jitter.y) * 0.5;  // where this frame put the point
    vec2 base = floor(there * S.size.xy) + 0.5, best = there;
    vec3 sum = vec3(0.0), mean = vec3(0.0), square = vec3(0.0), low = vec3(1e9), high = vec3(-1e9);
    float weight = 0.0, near = -1.0, sharp = 0.0;
    vec4 box = mask_data.bounds;
    bool masked = box.z > 0.0;
    bool covered = all(greaterThanEqual(base - 1.0, box.xy)) && all(lessThan(base + 1.0, box.zw));
    for (int y = -1; y <= 1; ++y) for (int x = -1; x <= 1; ++x) {
        vec2 p = base + vec2(x, y), at = p * S.size.zw;
        vec3 c = squash(textureLod(current, at, 0.0).rgb);
        vec2 off = p - there * S.size.xy;
        float w = exp(-dot(off, off) * 2.3);
        sum += c * w; weight += w; sharp = max(sharp, w);
        mean += c; square += c * c; low = min(low, c); high = max(high, c);
        float d = textureLod(depths, at, 0.0).r;
        covered = covered && d > 0.0;
        if (d > near) { near = d; best = at; }
    }
    vec3 now = sum / weight;
    // alpha is unused by TAA and bloom. Never retain a previous panel's
    // silhouette or reuse its colours behind a moving, transparent camera.
    if (masked) { result = vec4(stretch(now), covered ? 1.0 : 0.0); return; }
    vec2 back = uv + textureLod(motions, best, 0.0).xy;
    bool lost = S.mode.z < 0.5 || any(lessThan(back, vec2(0.0))) || any(greaterThan(back, vec2(1.0)));
    if (lost) { result = vec4(stretch(now), 1.0); return; }
    mean /= 9.0;
    vec3 spread = sqrt(max(square / 9.0 - mean * mean, vec3(0.0))) * 1.25;
    vec3 before = clamp(squash(old_picture(back)), max(low, mean - spread), min(high, mean + spread));
    float speed = length((back - uv) * S.full.xy);
    float keep = mix(0.93, 0.80, clamp(speed * 0.05, 0.0, 1.0));
    result = vec4(stretch(mix(now, before, clamp(keep + (1.0 - sharp) * 0.05, 0.0, 0.97))), 1.0);
}

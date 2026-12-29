#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "beams.glsl"
#include "material.glsl"
// Smoke, webs, beacons, glass, decals: drawn over the lit picture.
// The film pass tests depth without writing it. Reject obscured layers
// before sampling the particle atlas, especially in S03's smoke plumes.
layout(early_fragment_tests) in;
layout(set = 1, binding = 0) uniform sampler2D depths;
layout(location = 0) out vec4 pixel;
void main() {
    DrawInfo d = draws[draw];
    Paint p = retail_paint(d);
    float distance = length(world - S.eye.xyz);
    if (d.spare == 1u) {  // smoke and sparks melt into what they touch
        p.alpha *= smoothstep(0.25, 1.4, distance);  // and never slap the lens
        if (p.alpha <= 0.0) discard;
        float behind = textureLod(depths, gl_FragCoord.xy * S.size.zw, 0.0).r;
        if (behind > 0.0) p.alpha *= clamp((length(world_at(gl_FragCoord.xy * S.size.zw, behind) - S.eye.xyz) - distance) * 1.8 + 0.12, 0.0, 1.0);
        if (p.alpha <= 0.0) discard;
    }
    vec3 paint = to_linear(p.color);
    if (d.surface == kMetal && d.spare == 2u) {  // webs catch the light
        vec3 to = normalize(S.eye.xyz - world);
        float along = pow(max(dot(to, S.sun.xyz) * 0.5 + 0.5, 0.0), 3.0);
        float bead = 0.75 + 0.5 * hash12(floor(world.xy * 14.0) + floor(world.z * 14.0));
        pixel = vec4((paint * (S.sky_color.rgb + S.sun_color.rgb * 0.55) + S.sun_color.rgb * along * 0.18) * bead, p.alpha);
        return;
    }
    if (d.surface == kLampSprite)  // painted light: a real lamp takes its place up close
        p.alpha *= smoothstep(S.lamp_far.x, S.lamp_far.y, distance);
    if (d.surface == kFall && d.additive == 0u) {  // jets: white where they break, lit by sky, sun and lamps
        vec3 to = (S.eye.xyz - world) / max(distance, 1e-3), n = normalize(cross(dFdx(world), dFdy(world)));
        if (dot(smooth_normal, smooth_normal) > 0.5) n = normalize(smooth_normal);  // a round jet, not its facets
        if (dot(n, to) < 0.0) n = -n;
        // Threads of water that thin out and break as they come down.
        float side = texcoord.x * 22.0, down = world.y * 1.6 + S.eye.w * 3.4, wide = fwidth(side);
        float thread = value_noise(vec2(side, down)) * 0.6 + value_noise(vec2(side * 2.6, down * 2.3 + 5.0)) * 0.4;
        thread = mix(smoothstep(0.30, 0.72, thread), 0.45, smoothstep(0.15, 0.60, wide));
        n = normalize(n + vec3(n.z, 0.0, -n.x) * (thread - 0.5) * 0.7);
        vec3 light = S.sky_color.rgb * 0.80 + S.ground_color.rgb * 0.20 + S.sun_color.rgb * (0.25 + 0.35 * max(dot(n, S.sun.xyz), 0.0));
        uvec4 near_lights = lights_here(gl_FragCoord.xy * S.size.zw);
        int counted = 0;
        for (uint word = 0u; word < 4u; ++word) for (uint bits = near_lights[word]; bits != 0u && counted < 16; bits &= bits - 1u, ++counted) {
            int i = int(word * 32u) + findLSB(bits);
            vec3 from_lamp = world - S.lights[i].place.xyz;
            float l = length(from_lamp), r = S.lights[i].place.w;
            if (l < r) light += S.lights[i].color.rgb * pow(1.0 - l / r, 2.0) * 0.6 * beam_share(i, from_lamp / max(l, 1e-3), l);
        }
        float crest = clamp(smoothstep(0.30, 0.75, p.color.r) + thread * 0.45, 0.0, 1.0), edge = pow(1.0 - max(dot(n, to), 0.0), 3.0);
        vec3 body = mix(paint, vec3(0.62, 0.83, 0.98), 0.15 + 0.65 * crest) * light;
        body = mix(body, sky_light(reflect(-to, n), 2.0), 0.10 + 0.45 * edge);
        float cover = clamp(p.alpha * (0.12 + 0.88 * crest + 0.25 * edge), 0.0, 1.0);
        pixel = vec4(mix(body, haze_color(-to), haze_amount(distance, world.y)), cover);
        return;
    }
    if (d.additive != 0u) {
        // The retail blend adds on the screen's scale: the same step in light is
        // small over a dark ground. Only bright sprites go past white (bloom).
        vec3 step_up = clamp(p.color * p.alpha, 0.0, 1.0);
        if (d.surface == kFall) step_up = mix(vec3(luma(step_up)) * vec3(0.80, 0.95, 1.05), step_up, 0.25);  // clear water, not cyan
        vec3 added = to_linear(step_up + 0.12) - to_linear(vec3(0.12));
        float push = d.spare == 1u ? 1.0 + (0.9 + S.ground_color.w * 0.8) * smoothstep(0.25, 0.9, luma(step_up)) : 1.0;
        pixel = vec4(added * push, exp(-distance * S.haze.w * 0.6));
        return;
    }
    vec3 light = S.sky_color.rgb * 0.75 + S.ground_color.rgb * 0.25 + S.sun_color.rgb * 0.42;
    paint *= mix(light, vec3(1.0), 0.15);
    pixel = vec4(mix(paint, haze_color((world - S.eye.xyz) / max(distance, 1e-3)), haze_amount(distance, world.y)), clamp(p.alpha, 0.0, 1.0));
}

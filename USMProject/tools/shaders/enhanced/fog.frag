#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "beams.glsl"
// Shafts of light: how much of the air along the ray the sun reaches.
layout(location = 0) in vec2 uv;
layout(set = 1, binding = 0) uniform sampler2D depths;
layout(location = 0) out vec4 result;
// A halo needs a visible source. Checking only the depth of the halo pixel
// lets a hidden bulb glow around a building, or on the far side of a car.
bool lens_visible(vec3 lens, float away) {
    vec4 clip = S.camera * vec4(S.eye.xyz + lens, 1.0);
    if (clip.w <= 0.0) return false;
    vec2 at = 0.5 + (clip.xy / clip.w + S.jitter.xy) * vec2(0.5, -0.5);
    if (any(lessThan(at, vec2(0.0))) || any(greaterThan(at, vec2(1.0)))) return false;
    float depth = textureLod(depths, at, 0.0).r;
    return depth <= 0.0 || away <= length(world_at(at, depth) - S.eye.xyz) + 0.15;
}
void main() {
    float depth = textureLod(depths, uv, 0.0).r;
    vec3 to = world_at(uv, max(depth, 1e-6)) - S.eye.xyz;
    float reach = depth <= 0.0 ? 160.0 : min(length(to), 160.0);
    vec3 direction = normalize(to);
    const int steps = 8;
    float shift = dither(gl_FragCoord.xy, 9.0), stride = reach / float(steps);
    vec3 light = vec3(0.0);
    float phase = 0.10 + 1.5 * pow(max(dot(direction, S.sun.xyz), 0.0), 8.0);
    for (int i = 0; i < steps; ++i) {
        vec3 at = S.eye.xyz + direction * (float(i) + shift) * stride;
        float sun = 0.0;
        float thick = S.haze.w * exp(-max(at.y, 0.0) * 0.012);
#ifdef RAYS
        // A ray only where the shaft could be seen.
        if (S.more.y < 0.5 && luma(S.sun_color.rgb) * phase * thick * stride > 0.0012) sun = clear_way(at, S.sun.xyz, 300.0);
#endif
        light += S.sun_color.rgb * sun * phase * thick * stride;
    }
    // Lamps: the air around bulbs, beams with their shadows, the glare of a lens.
    uvec4 near_lights = lights_here(uv);
    for (uint word = 0u; word < 4u; ++word) for (uint bits = near_lights[word]; bits != 0u; bits &= bits - 1u) {
        int i = int(word * 32u) + findLSB(bits);
        vec3 color = S.lights[i].color.rgb, to_lamp = S.lights[i].place.xyz - S.eye.xyz;
        vec4 shape = S.lights[i].shape;
        if (S.lights[i].color.w > 0.0) {
            float closest = clamp(dot(to_lamp, direction), 0.0, reach);
            float clear_air = 1.0 - haze_amount(closest, S.eye.y + closest * direction.y);
            light += color * clear_air * S.lights[i].color.w * air_bulb(to_lamp, direction, reach, S.lights[i].place.w) * 0.011;
        }
        if (shape.y > 0.0) {
            vec3 inside;
            float air = air_beam(i, S.eye.xyz, direction, reach, shift, inside);
            if (air > 0.0) {
                air *= 0.72 + 0.56 * value_noise(inside.xz * 0.55 + vec2(S.eye.w * 0.22, inside.y * 0.7 - S.eye.w * 0.10));
#ifdef RAYS
                if (luma(color) * shape.y * air > 0.012) air *= mix(0.12, 1.0, lamp_clear(inside, i, vec3(0.0)));
#endif
                light += color * shape.y * air * (1.0 - haze_amount(length(inside - S.eye.xyz), inside.y));
            }
        }
        if (shape.z > 0.0) {
            vec3 lens = to_lamp + S.lights[i].axis.xyz * shape.x;
            // The perpendicular distance to an infinite line is identical
            // for a source ahead of the eye and its reflection behind it.
            float along = dot(lens, direction);
            if (along <= 0.0) continue;
            float away = length(lens), side = length(lens - direction * along) / max(away, 0.5);
            float seen = S.lights[i].axis.w < kAllAround ? 1.0 : 0.06 + 0.94 * pow(max(dot(-lens / max(away, 0.1), S.lights[i].axis.xyz), 0.0), 3.0);
            float radius = clamp(0.38 / max(away, 0.5), 0.010, 0.065);
            float edge = max(1.0 - side / radius, 0.0);
            if (edge > 0.0 && away < reach + 0.15 && lens_visible(lens, away)) {
                float clear_air = 1.0 - haze_amount(away, S.eye.y + lens.y);
                light += color * shape.z * seen * edge * edge * (0.00010 / (side * side + 0.00010) + 0.09) * smoothstep(0.6, 3.0, away) * clear_air / (1.0 + away * away * 0.0008);
            }
        }
    }
    result = vec4(light, 1.0);
}

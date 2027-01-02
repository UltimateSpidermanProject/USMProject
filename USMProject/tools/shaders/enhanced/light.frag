#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "beams.glsl"
// The picture's light: a drawn sun with an inked edge, soft sky light, mirrors.
layout(location = 0) in vec2 uv;
layout(set = 1, binding = 0) uniform sampler2D paints;
layout(set = 1, binding = 1) uniform sampler2D normals;
layout(set = 1, binding = 2) uniform sampler2D depths;
layout(set = 1, binding = 3) uniform sampler2D visibility;
layout(location = 0) out vec4 pixel;

float ink_step(float edge, float value, float width) { return smoothstep(edge - width, edge + width, value); }

#include "seen.glsl"
#include "lighting_passes.glsl" // opt-in lighting
void main() {
    float depth = textureLod(depths, uv, 0.0).r;
    vec4 paint = textureLod(paints, uv, 0.0), packed = textureLod(normals, uv, 0.0);
    float code = packed.w;
    uint surface = uint(code + 0.001);
    float gloss = fract(code + 0.001);
    if (depth <= 0.0) { pixel = vec4(paint.rgb, 1.0); return; }  // the sky and the far city
    if (surface == kSky || surface == kFar) { pixel = vec4(paint.rgb, 1.0); return; }
    vec3 n = normalize(packed.xyz), place = world_at(uv, depth), away = S.eye.xyz - place;
    float far = length(away);
    vec3 view = away / max(far, 1e-3);
    vec4 seen = textureLod(visibility, uv, 0.0);
    bool body = surface == kPerson || surface == kSymbiote;
    bool car = surface == kCarPaint || surface == kCarGlass;

    float facing = dot(n, S.sun.xyz);
    // Two tones with an inked edge on people, three on the city.
    float lambert = 0.45 * max(facing, 0.0) + 0.55 * (0.55 * ink_step(0.05, facing, 0.05) + 0.45 * ink_step(0.55, facing, 0.08));
    // Preserve filtered penumbrae on people instead of thresholding
    // their self-shadow samples into a speckled second ink pass.
    float shade = body ? seen.x : ink_step(0.5, seen.x, 0.42);
    vec3 sun = S.sun_color.rgb * lambert * shade;
    float open = mix(seen.y, 1.0, 0.12);
    if (body) open = mix(open, 1.0, 0.35);
    vec3 ambient = mix(S.ground_color.rgb, S.sky_color.rgb, n.y * 0.5 + 0.5) * open;
    // Sunlit streets throw warm light back on the walls.
    ambient += S.sun_color.rgb * S.ground_color.rgb * 0.22 * (1.0 - abs(n.y)) * open;

    vec3 lamps = vec3(0.0), lamp_shine = vec3(0.0);
    vec3 lamp_rim = vec3(0.0), best = vec3(0.0);
    float best_luma = 0.0;
    int best_lamp = -1;
    uvec4 near_lights = lights_here(uv);
    for (uint word = 0u; word < 4u; ++word) for (uint bits = near_lights[word]; bits != 0u; bits &= bits - 1u) {
        int i = int(word * 32u) + findLSB(bits);
        vec3 to = S.lights[i].place.xyz - place;
        float l = length(to), reach = S.lights[i].place.w;
        if (l >= reach) continue;
        float fall = 1.0 - l / reach;
        vec3 d = to / max(l, 1e-3);
        fall *= beam_share(i, -d, l);
        if (fall <= 0.0) continue;
        float turned = dot(n, d), on = max(S.lights[i].axis.w < kAllAround ? turned * 0.8 + 0.2 : turned * 0.93 + 0.07, 0.0) * fall * fall;
        vec3 color = S.lights[i].color.rgb, part = color * (body ? ink_step(0.16, turned, 0.05) * fall * fall : on);
        if (!body) part *= 1.0 + 3.0 * S.lights[i].color.w * fall * fall;  // a pool of light under each street lamp
        if (render_stage_enabled(2u)) part=shared_lamp_light(color,on,fall,turned,S.lights[i].color.w); // same pool on walls and bodies
        lamps += part;
        lamp_rim += color * fall * max(turned + 0.25, 0.0);
        if (!body) lamp_shine += color * pow(max(dot(reflect(-view, n), d), 0.0), car ? 260.0 : 48.0) * fall;
        float strength = luma(part);
        if (strength > best_luma) { best_luma = strength; best = part; best_lamp = i; }
    }
#ifdef RAYS
    // The lamp that counts most throws a shadow.
    if (best_luma > 0.03 && far < 90.0) {
        vec2 u = vec2(dither(gl_FragCoord.xy, 12.0), dither(gl_FragCoord.yx, 13.0)) - 0.5;
        lamps -= best * (1.0 - lamp_clear(place + n * (0.03 + far * 0.0008), best_lamp, vec3(u.x, 0.0, u.y) * 0.22));
    }
#endif
    vec3 light = sun + ambient + lamps;
    if (render_stage_enabled(8u) && is_ink_surface(surface)) light=two_tone_light(sun+ambient,facing,seen.x,open)+lamps; // two tones
    if (body)  // comic.glsl: the same drawing as in a comic panel, with shadows and lamps
        light = comic_body_light(n, S.sun.xyz, S.sun_color.rgb, S.sky_color.rgb, S.ground_color.rgb, S.ground_color.w, shade, open) +
                mix(vec3(luma(lamps)), lamps, render_stage_enabled(2u) ? 1.0 : 0.55); // shared palette
    vec3 color = paint.rgb * light;
    // The blue part of Electro's sphere emits its own light in the dark.
    if (body && paint.a > 0.0 && paint.a < 0.95) color = mix(color, paint.rgb, paint.a);
    bool pool = surface == kWater && paint.a > 0.0;  // a fountain or a pond: alpha is its foam
    if (pool) color = mix(under_water(place, n, view, far, color, shade), color, paint.a);

    float fresnel = pow(1.0 - max(dot(n, view), 0.0), 5.0);
    if (body) color += body_rim(paint.rgb, n, view, lamp_rim) * (1.0 - paint.a) * mix(0.60, 1.0, max(shade * (1.0 - S.ground_color.w), open * 0.5));
    if (car) {
        // Varnish over the drawing: a clear mirror that grows towards the edges
        // and small hard lights, added on top. The drawn black stays black.
        bool pane = surface == kCarGlass;
        float edge = 1.0 - max(dot(n, view), 0.0), ink = smoothstep(0.004, 0.05, luma(paint.rgb));
        float amount = ((pane ? 0.10 : 0.045) + (pane ? 0.70 : 0.42) * edge * edge * edge * edge) * gloss * mix(0.25, 1.0, ink);
        vec3 there = min(mirror(place, n, view, 0.06, far), vec3(2.5));
        color = color * (1.0 - amount * 0.5) + there * amount;
        float spark = ink_step(0.42, pow(max(dot(reflect(-view, n), S.sun.xyz), 0.0), 220.0), 0.22);
        color += (S.sun_color.rgb * shade * spark * 0.55 + lamp_shine * 0.9) * gloss * mix(0.4, 1.0, ink);
    } else if (gloss > 0.02) {
        float base = surface == kGlass ? 0.10 : surface == kWater ? (pool ? 0.10 : 0.0204) : surface == kMetal ? 0.16 : surface == kPerson && gloss < 0.3 ? 0.0 : 0.12;  // a wet suit is still cloth
        float amount = (base + (1.0 - base) * fresnel) * gloss;
        float rough = surface == kGlass || surface == kWater ? 0.03 : surface == kSymbiote ? 0.35 : 1.0 - gloss;
        // USOcean2 keeps the same reflection query. Water (IOR 1.33)
        // reflects ~2% head-on, with broader highlights under rain.
        bool sea = surface == kWater && !pool;
        if (sea) rough = mix(0.07, 0.18, S.sky_color.w);
        vec3 seen_there = surface == kSymbiote || surface == kPerson ? sky_light(reflect(-view, n), 3.0)
                                                                      : mirror(place, n, view, rough, far);
        if (surface == kGlass) color = mix(color, paint.rgb * light, gloss);
        amount += (1.0 - amount) * mirror_body * 0.80 * gloss * gloss;
        if (surface == kSymbiote) color += seen_there * (paint.rgb * 4.0 + 0.02) * fresnel * gloss;  // ink, not oil: black stays black
        else color = mix(color, seen_there, clamp(amount, 0.0, 0.92));
        float spark = pow(max(dot(reflect(-view, n), S.sun.xyz), 0.0), mix(24.0, 420.0, gloss));
        if (sea) {
            float glint = ink_step(0.50, spark, 0.16);
            spark = mix(spark, glint, 0.63 * (1.0 - smoothstep(32.0, 105.0, far)));
        }
        color += S.sun_color.rgb * shade * (surface == kSymbiote ? ink_step(0.62, spark, 0.08) * (paint.rgb * 1.5 + 0.01) * (1.0 - S.ground_color.w) : vec3(spark * gloss * 1.6)) + lamp_shine * (pool ? 0.35 : gloss);
    }
    if (!pool && !body) color += paint.rgb * paint.a * (surface == kGlow ? 1.6 : 2.4);
    if (render_stage_enabled(4u)) color*=1.0-0.66*surface_ink(surface,far,depth,n); // edge coverage
    float haze = haze_amount(far, place.y);
    color = mix(color, haze_color(-view), haze);
    if (render_stage_enabled(16u)) color=blend_far_color(color,surface,far); // blend the two city passes
    if (any(isnan(color)) || any(isinf(color))) color = vec3(0.0);
    pixel = vec4(clamp(color, vec3(0.0), vec3(12.0)), 1.0);
}

#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "material.glsl"
layout(location = 0) out vec4 paint_out;    // linear paint, glow
layout(location = 1) out vec4 normal_out;   // normal, surface + gloss
layout(location = 2) out vec2 motion_out;   // where this point was, in uv

vec2 pass_motion() {
    vec2 a = now.xy / now.w, b = before.w > 0.0 ? before.xy / before.w : a;
    return (b - a) * vec2(0.5, -0.5);
}
// Relief from the drawing itself: dark lines sink (Mikkelsen's surface gradient).
vec3 relief(vec3 n, uint slot, vec2 uv, float depth_metres) {
    vec2 ux = dFdx(uv), uy = dFdy(uv);
    float h = luma(pick(slot, uv).rgb);
    float hx = luma(textureGrad(tex[nonuniformEXT(slot)], uv + ux, ux, uy).rgb) - h;
    float hy = luma(textureGrad(tex[nonuniformEXT(slot)], uv + uy, ux, uy).rgb) - h;
    vec3 px = dFdx(world), py = dFdy(world), r1 = cross(py, n), r2 = cross(n, px);
    float det = dot(px, r1);
    vec3 slope = sign(det) * (hx * r1 + hy * r2) * depth_metres;
    return normalize(abs(det) * n - slope);
}
vec2 ripple(vec2 p) {
    float h = value_noise(p);
    return vec2(h - value_noise(p + vec2(0.3, 0.0)), h - value_noise(p + vec2(0.0, 0.3)));
}
void main() {
    DrawInfo d = draws[draw];
    Paint p = retail_paint(d);
    uint surface = d.surface;
    if ((d.flags & kSilhouette) != 0u) surface = kPlain;
    motion_out = pass_motion();
    vec3 to_eye = S.eye.xyz - world;
    float distance = length(to_eye);
    vec3 view = to_eye / max(distance, 1e-3);
    vec3 flat_normal = normalize(cross(dFdx(world), dFdy(world)));
    if (dot(flat_normal, view) < 0.0) flat_normal = -flat_normal;
    vec3 n = flat_normal;
    if (surface == kPerson || surface == kSymbiote) {
        n = normalize(smooth_normal);
        if (dot(n, n) < 0.5 || any(isnan(n))) n = flat_normal;
    }
    // Vehicles: the round panels of the model, not its triangles. Their drawing
    // is flat paint, so no relief is taken from it.
    bool car = surface == kCarPaint || surface == kCarGlass || surface == kCarMatte;
    if (car && dot(smooth_normal, smooth_normal) > 0.25) {
        vec3 round_normal = normalize(smooth_normal);
        if (dot(round_normal, flat_normal) < 0.0) round_normal = -round_normal;
        n = normalize(mix(flat_normal, round_normal, smoothstep(0.25, 0.55, dot(round_normal, flat_normal))));
    }
    float gloss = 0.0;
    vec3 paint = p.color;
    if (surface == kLampSprite) {  // painted light: a real lamp takes its place up close
        p.alpha *= smoothstep(S.lamp_far.x, S.lamp_far.y, distance);
        surface = kPlain;
    }
    if (surface == kSky || surface == kFar) {
        paint = to_linear(paint);
        if (surface == kFar) {
            // The far city is plain boxes: light their faces and give them windows.
            vec3 f = normalize(cross(dFdx(world), dFdy(world)));
            if (dot(f, view) < 0.0) f = -f;
            float lit = 0.0;
            vec3 pane = vec3(0.0);
            if ((d.flags & kLodSteps) != 0u && abs(f.y) < 0.4) {
                vec2 wall = vec2(abs(f.x) > abs(f.z) ? world.z : world.x, world.y) / vec2(5.2, 3.9);
                vec2 cell = fract(wall), id = floor(wall), wide = fwidth(wall);
                float sharp = 1.0 - smoothstep(0.25, 0.75, max(wide.x, wide.y));
                float inside = smoothstep(0.18, 0.26, cell.x) * smoothstep(0.82, 0.74, cell.x) *
                               smoothstep(0.24, 0.32, cell.y) * smoothstep(0.84, 0.76, cell.y);
                inside = mix(0.34, inside, sharp);
                float seed = hash12(id + floor(world.xz / 60.0) * 7.0);
                float on = mix(0.38, step(0.62, seed), sharp) * S.ground_color.w;
                pane = mix(vec3(1.0, 0.70, 0.34), vec3(0.72, 0.86, 1.0), step(0.93, seed)) * on * inside * 1.1;
                paint *= 1.0 - inside * 0.35 * (1.0 - S.ground_color.w * 0.5);
                lit = inside * pow(1.0 - max(dot(f, view), 0.0), 3.0) * 0.5;
            }
            float sun = max(dot(f, S.sun.xyz), 0.0);
            vec3 light = S.sun_color.rgb * (0.10 + 0.52 * smoothstep(0.02, 0.10, sun) * (0.5 + 0.5 * sun)) + S.sky_color.rgb * 0.75;
            paint = paint * light + pane + S.sky_color.rgb * lit;
            paint = mix(paint, haze_color(-view), haze_amount(distance, world.y) * 0.85);
        }
        paint_out = vec4(paint, p.alpha);
        if (S.fog_range.w>0.5) paint_out.a=surface==kFar?1.0:0.0; // sky exclusion
        normal_out = vec4(0.0, 1.0, 0.0, float(surface));
        return;
    }
    bool detailed = (d.flags & kTextured) != 0u && distance < 90.0 && S.mode.x > 1.5;
    if (detailed && !car && surface != kPerson && surface != kSymbiote && surface != kWater) {
        float fade = 1.0 - smoothstep(35.0, 90.0, distance);
        n = normalize(mix(flat_normal, relief(flat_normal, d.diffuse, texcoord, surface == kGround ? 0.020 : 0.035), fade * (1.0 - p.window)));
    }
    if (p.window > 0.05 && !car) {
        gloss = p.window * 0.92;
        surface = kGlass;
        n = flat_normal;
    }
    if (surface == kMetal) gloss = 0.40;
    if (surface == kCarPaint) gloss = 0.60;
    if (surface == kCarGlass) gloss = 0.80;
    float foam = 0.0;
    if (surface == kWater && (d.flags & kOcean) == 0u) {
        vec4 drawn = pick(d.diffuse, texcoord);
        if (drawn.a < 0.35) discard;  // around a puddle
        // Fountains and ponds: short ripples on level water, streaks that run down a fall.
        float steep = 1.0 - smoothstep(0.45, 0.80, abs(flat_normal.y)), t = S.eye.w, calm = 1.0 / (1.0 + distance * 0.04);
        vec3 across = normalize(cross(abs(flat_normal.y) < 0.95 ? vec3(0.0, 1.0, 0.0) : vec3(0.0, 0.0, 1.0), flat_normal)), along = cross(flat_normal, across);
        vec2 w = steep > 0.5 ? vec2(dot(world, across) * 2.0, world.y * 0.7 + t * 1.7) : world.xz;
        vec2 slope = ripple(w * 2.3 + vec2(t * 0.50, -t * 0.36)) * 0.12;
        if (distance < 60.0) slope += ripple(w * 6.1 + vec2(-t * 0.8, t * 1.1)) * 0.07;
        n = normalize(flat_normal + (across * slope.x + along * slope.y) * calm * mix(1.0, 2.5, steep));
        gloss = 0.90;
        // The drawn wave crests stay as foam; the drawn blue gives way to the basin.
        float crest = smoothstep(0.30, 0.75, drawn.r) * p.alpha;
        foam = clamp(max(crest * 0.85, 0.35 * steep), 0.01, 1.0);
    } else if (surface == kWater) {
        // Two trains of waves over the retail frames.
        vec2 w = world.xz;
        float t = S.eye.w;
        vec2 slope = vec2(value_noise(w * 0.35 + t * 0.5) - value_noise(w * 0.35 + vec2(0.4, 0.0) + t * 0.5),
                          value_noise(w * 0.35 + t * 0.5) - value_noise(w * 0.35 + vec2(0.0, 0.4) + t * 0.5)) * 0.9 +
                     vec2(value_noise(w * 1.7 - t) - value_noise(w * 1.7 + vec2(0.4, 0.0) - t),
                          value_noise(w * 1.7 - t) - value_noise(w * 1.7 + vec2(0.0, 0.4) - t)) * 0.35;
        n = normalize(vec3(slope.x, 1.0, slope.y) * vec3(1.0 / (1.0 + distance * 0.02), 1.0, 1.0 / (1.0 + distance * 0.02)));
        gloss = 0.85;
    }
    if (surface == kSymbiote) {  // it never holds still
        vec3 q = world * 9.0 + vec3(0.0, -S.eye.w * 0.9, S.eye.w * 0.35);
        vec2 flow = vec2(value_noise(q.xy) - value_noise(q.xy + vec2(0.35, 0.0)), value_noise(q.zy) - value_noise(q.zy + vec2(0.35, 0.0)));
        n = normalize(n + 0.25 * vec3(flow.x, (flow.x + flow.y) * 0.4, flow.y));
        gloss = 0.26;  // ink, not oil
    }
    if (surface == kPerson && d.spare == 1u) {  // tongues and tendrils: their paint says how wet they are
        vec2 q = texcoord * vec2(26.0, 95.0);
        n = normalize(n + 0.14 * (value_noise(q) - 0.5) * normalize(vec3(n.y, -n.x, n.z) + 1e-3) + 0.35 * view);  // round: a thin tube is not all rim
        gloss = color.a;
    }
    // Rain: level ground darkens and fills with puddles.
    float wet = S.sky_color.w;
    if (wet > 0.0 && car) {  // drops run off a car: a deeper colour, a clearer mirror
        if (surface != kCarMatte) { paint *= mix(1.0, 0.90, wet); gloss += 0.12 * wet; }
    } else if (wet > 0.0 && n.y > 0.75 && surface != kWater && surface != kPerson && surface != kSymbiote && S.more.y < 0.5) {
        float pool = smoothstep(0.50, 0.64, fbm(world.xz * 0.22) + 0.10 * (1.0 - luma(paint)));
        float amount = wet * mix(0.35, 1.0, pool);
        paint *= mix(1.0, 0.62, amount);
        gloss = max(gloss, amount * 0.80);
        n = normalize(mix(n, vec3(0.0, 1.0, 0.0), pool * wet));  // still: rain.frag draws the rings, only under open sky
    } else if (wet > 0.0 && surface == kPerson) gloss = max(gloss, 0.18 * wet);
    vec3 linear_paint = to_linear(paint) + to_linear(p.shine) * (surface == kSymbiote ? 0.10 : suit_shine());
    float glow = p.glow;
    if (surface == kGlow) glow = 1.0;
    // On a body: 1 where the game draws neither ink nor shine (the inside of a mouth, an eye). No rim there.
    if (surface == kPerson || surface == kSymbiote) glow = (d.flags & kCharacter) != 0u && (d.flags & (kInk | kHighlight)) == 0u ? 1.0 : 0.0;
    // Keep the authored character shader's ink + additive RGB operation.
    // Body alpha 0 = ordinary, 1 = eyes/mouth without rim, in between = energy.
    if ((d.flags & (kCharacter | kElectroPower)) == (kCharacter | kElectroPower)) {
        linear_paint = to_linear(min(paint + p.shine, vec3(1.0)));
        glow = min(0.90, p.shine.b);
    }
    if (surface == kWater) glow = foam;  // light.frag reads it as how much hides the bottom
#ifdef DECAL
    paint_out = vec4(linear_paint, clamp(p.alpha, 0.0, 1.0));  // blended over the paint below
#else
    paint_out = vec4(linear_paint, clamp(glow, 0.0, 1.0));
#endif
    normal_out = vec4(n, float(surface) + min(gloss, 0.98));
}

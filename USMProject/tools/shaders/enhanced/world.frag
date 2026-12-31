#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "material.glsl"
layout(location = 0) out vec4 paint_out;    // linear paint, glow
layout(location = 1) out vec4 normal_out;   // normal, surface + gloss
layout(location = 2) out vec2 motion_out;   // where this point was, in uv

vec2 pass_motion() {
    // A facade behind the previous camera has no history. Send its
    // reprojection outside the frame so TAA rejects it during quick turns.
    if (before.w <= 1e-5) return vec2(2.0);
    vec2 a = now.xy / now.w, b = before.xy / before.w;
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
// Building alpha is the wall mask. Recess the panes without treating the
// light inside each room or its reflection as part of the surface.
float facade_height(uint slot, vec2 at, vec2 dx, vec2 dy, bool windows) {
    vec4 wall = textureGrad(tex[nonuniformEXT(slot)], at, dx, dy);
    float stone = 0.075 * smoothstep(0.04, 0.72, luma(wall.rgb));
    return windows ? (0.11 + stone) * wall.a : stone;
}
vec3 facade_normal(vec3 n, DrawInfo d, vec2 uv, vec2 dx, vec2 dy, vec3 px, vec3 py, float fade) {
    // Centre the gradient on the feature and grow the kernel with the
    // texture footprint. Use the same mip at all four points.
    vec2 texel = 1.0 / vec2(textureSize(tex[nonuniformEXT(d.diffuse)], 0));
    vec2 radius = max(texel, sqrt(dx * dx + dy * dy) * 0.65);
    vec2 border = min(radius + 0.5 * texel, vec2(0.5));
    if ((d.flags & kClampU) != 0u) uv.x = clamp(uv.x, border.x, 1.0 - border.x);
    if ((d.flags & kClampV) != 0u) uv.y = clamp(uv.y, border.y, 1.0 - border.y);
    bool windows = (d.flags & kWindowMap) != 0u;
    vec2 x = vec2(radius.x, 0.0), y = vec2(0.0, radius.y);
    vec2 dh = 0.5 / radius * vec2(
        facade_height(d.diffuse, uv + x, dx, dy, windows) - facade_height(d.diffuse, uv - x, dx, dy, windows),
        facade_height(d.diffuse, uv + y, dx, dy, windows) - facade_height(d.diffuse, uv - y, dx, dy, windows));
    vec3 r1 = cross(py, n), r2 = cross(n, px);
    float det = dot(px, r1);
    vec3 slope = (dot(dh, dx) * r1 + dot(dh, dy) * r2) * sign(det) / max(abs(det), 1e-9);
    // Bound the slopes at ink outlines and narrow UV islands.
    return normalize(n - slope * (fade * inversesqrt(1.0 + 1.8 * dot(slope, slope))));
}
vec2 ripple(vec2 p) {
    float h = value_noise(p);
    return vec2(h - value_noise(p + vec2(0.3, 0.0)), h - value_noise(p + vec2(0.0, 0.3)));
}
void main() {
    DrawInfo d = draws[draw];
    vec2 dx = dFdx(texcoord), dy = dFdy(texcoord);
    vec3 px = dFdx(world), py = dFdy(world);
    Paint p = retail_paint(d);
    uint surface = (d.flags & kOcean) != 0u ? kWater : d.surface;
    if ((d.flags & kSilhouette) != 0u) surface = kPlain;
    motion_out = pass_motion();
    vec3 to_eye = S.eye.xyz - world;
    float distance = length(to_eye);
    vec3 view = to_eye / max(distance, 1e-3);
    vec3 flat_normal = normalize(cross(px, py));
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
    bool facade = (d.flags & (kTextured | kBuildingLight | kSilhouette)) == (kTextured | kBuildingLight)
                  && abs(flat_normal.y) < 0.65;
    if (facade && distance < 110.0) {
        float fade = (1.0 - smoothstep(28.0, 110.0, distance)) * (1.0 - smoothstep(0.18, 0.85, p.window));
        n = facade_normal(flat_normal, d, texcoord, dx, dy, px, py, fade);
    } else if (detailed && !car && surface != kPerson && surface != kSymbiote && surface != kWater) {
        float fade = 1.0 - smoothstep(35.0, 90.0, distance);
        n = normalize(mix(flat_normal, relief(flat_normal, d.diffuse, texcoord, surface == kGround ? 0.020 : 0.035), fade * (1.0 - p.window)));
    }
    if (p.window > 0.05 && !car) {
        gloss = p.window * 0.92;
        surface = kGlass;
        if (!facade) n = flat_normal;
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
        // World metres: the USOcean2 mesh moves with the camera. Each
        // component travels at sqrt(g * |k|) radians/s. Fade subpixel waves.
        const vec4 kx = vec4(-0.41, 0.52, 1.52, -3.20);
        const vec4 kz = vec4(0.45, 0.925, 1.25, 2.16);
        vec4 width = max(abs(px.x * kx + px.z * kz), abs(py.x * kx + py.z * kz));
        vec4 resolved = 1.0 - smoothstep(vec4(0.72), vec4(2.70), width);
        vec4 phase = world.x * kx + world.z * kz - S.eye.w * vec4(2.445, 3.228, 4.394, 6.157);

        // Bend each wave front differently. Smaller gusts drift along the
        // wind and break up the tips. Filter them out before the horizon.
        vec2 wind = vec2(dot(world.xz, vec2(-0.67, 0.74)), dot(world.xz, vec2(0.74, 0.67)));
        float gust = value_noise(wind * 0.16 - vec2(0.23, -0.05) * S.eye.w) - 0.5;
        float detail = 1.0 - smoothstep(0.18, 0.90, max(length(px.xz), length(py.xz)));
        float chop = (value_noise(wind * vec2(0.91, 0.46) - vec2(1.72, 0.11) * S.eye.w + gust) - 0.5) * detail;
        phase += gust * vec4(2.68, -3.73, 4.52, -5.71) + chop * vec4(0.27, 0.54, -1.15, 1.86);
        vec4 weights = vec4(0.54, 0.21, 0.16, 0.09) * resolved;
        vec4 wave = sin(phase), slope = cos(phase);
        float swell = dot(wave, weights);
        vec4 gradient = slope * weights * mix(0.28, 0.40, S.sky_color.w);
        n = normalize(vec3(-dot(gradient, kx), 1.0, -dot(gradient, kz)));

        // Keep the retail mask, animation and time of day. Let the larger
        // waves carry the color instead of repeating the tile at full contrast.
        float shore = 1.0 - smoothstep(0.10, 0.88, p.alpha);
        float bank = smoothstep(-0.28, 0.63, swell + 0.27 * chop);
        vec3 sea = mix(vec3(0.045, 0.22, 0.34), vec3(0.12, 0.51, 0.55),
                       0.58 * shore + 0.42 * bank);
        paint = mix(sea, paint, 0.16 + 0.10 * detail);

        // Trace broken strokes along the leading slope rather than dots at
        // every intersection of two waves. Alpha is reserved for ponds.
        float edge = 0.024 + 0.30 * dot(width, weights);
        float breaking = smoothstep(0.08, 0.40, chop + 0.31 * wave.y - 0.24 * gust +
                                    0.17 * shore + 0.09 * S.sky_color.w);
        float tip = smoothstep(0.57, 0.89, wave.x) * breaking * detail;
        float stroke = abs(slope.x + 0.18 + 0.19 * slope.z + 0.11 * wave.w + 0.43 * chop);
        float lip = (1.0 - smoothstep(0.10, 0.23 + edge, stroke)) * tip;
        float white = (1.0 - smoothstep(0.036, 0.12 + edge, stroke)) * tip;
        paint = mix(paint * (1.0 - 0.29 * lip), vec3(0.65, 0.85, 0.89), white);
        gloss = mix(0.88 + 0.16 * chop, 0.15, white);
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

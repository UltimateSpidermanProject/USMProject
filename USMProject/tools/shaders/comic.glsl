// NATIVE: how the characters are drawn, shared by the original picture
// (viewport.vert / viewport.frag) and the remastered one (enhanced/).
// An ink line of one pen, two tones, and a rim in the light of the place.

// The camera a matrix looks through, and how it spreads the picture.
struct Lens { vec3 right, up, forward; float across, down; vec2 shift; };
Lens lens_of(mat4 camera) {
    Lens l;
    vec3 x = vec3(camera[0][0], camera[1][0], camera[2][0]);
    vec3 y = vec3(camera[0][1], camera[1][1], camera[2][1]);
    vec3 w = vec3(camera[0][3], camera[1][3], camera[2][3]);
    float size = max(length(w), 1e-9);
    l.forward = w / size;
    l.shift = vec2(dot(x, l.forward), dot(y, l.forward)) / size;
    x -= dot(x, l.forward) * l.forward;
    y -= dot(y, l.forward) * l.forward;
    l.across = max(length(x), 1e-9);
    l.down = max(length(y), 1e-9);
    l.right = x / l.across;
    l.up = y / l.down;
    return l;
}
// From the point to the eye, in world units. `clip` before Y is turned over.
vec3 to_lens(Lens l, vec4 clip) {
    vec2 at = (clip.xy - l.shift * clip.w) / vec2(l.across, l.down);
    return -(l.right * at.x + l.up * at.y + l.forward * clip.w);
}
// How far the hull of the ink line grows. Retail (0x41DE40) is 0.003 a metre
// from 1 to 10 m under its 90 degree camera: 0.004 of half the window's height.
// Here every camera draws with that same pen, so a close view or a panel can
// never thicken it. It thins from 10 m on and is gone at `range`.
const float kPen = 0.004;
float ink_pen(Lens l, float depth, float metres_per_unit, float range) {
    if (depth <= 0.0) return 0.0;
    float metres = depth * metres_per_unit;
    return kPen * depth / l.down * min(1.0, 10.0 / max(metres, 1e-3)) * (1.0 - smoothstep(range * 0.75, range, metres));
}

// The game's own line, GetDistanceScale 0x41DE40: 0.003 * clamp(depth, 1, 10) *
// g_tan_half_fov_ratio, none past the range. INFERENCE: the vertex depth stands for the node's.
float retail_ink(float depth, float metres_per_unit, float range, float ratio) {
    float metres = depth * metres_per_unit;
    return metres > range ? 0.0 : 0.003 * clamp(metres, 1.0, 10.0) * ratio / metres_per_unit;
}

float drawn_step(float edge, float value, float width) { return smoothstep(edge - width, edge + width, value); }

// The rim: a hard band where the body turns away, fuller from above.
float comic_rim(vec3 n, vec3 view) {
    float turned = 1.0 - max(dot(n, view), 0.0);
    return smoothstep(0.62, 0.98, turned) * (0.70 + 0.30 * n.y);
}
// The light of the place on this paint (both as painted, not linear): `keep` is
// how much of the character's own hue stays in it. A strong dye keeps all of it:
// a red tongue has a red edge, not a pink one.
vec3 comic_rim_color(vec3 paint, vec3 place, float keep) {
    float top = max(paint.r, max(paint.g, paint.b));
    vec3 hue = mix(vec3(1.0), paint / max(top, 1e-3), smoothstep(0.02, 0.10, top));
    float dye = 1.0 - min(paint.r, min(paint.g, paint.b)) / max(top, 1e-3);
    return place * mix(vec3(1.0), hue, max(keep, smoothstep(0.55, 0.85, dye) * smoothstep(0.02, 0.10, top)));
}

// The remaster's light on a body, linear: a drawn sun with an inked edge and the
// light around, which keeps little of its own colour so the suit keeps its own.
vec3 comic_body_light(vec3 n, vec3 to_sun, vec3 sun, vec3 sky, vec3 ground, float night, float shade, float open) {
    float facing = dot(n, to_sun);
    // Keep the cel-shaded terminator without creating a second hard edge
    // across the eyes, hair and folds in close shots.
    float tone = mix(max(facing, 0.0), drawn_step(0.20, facing, 0.19), 0.32);
    vec3 direct = sun * tone * shade;
    vec3 around = mix(ground, sky, n.y * 0.5 + 0.5) * open * 1.15;
    // Night leaves deep blacks on people: a hard edge between the lit and the dark side.
    around *= mix(1.0, mix(0.50, 0.95, drawn_step(0.18, facing * 0.65 + n.y * 0.35, 0.05)), night);
    around += sun * ground * 0.22 * (1.0 - abs(n.y)) * open;
    vec3 light = direct + around;
    return mix(vec3(dot(light, vec3(0.2126, 0.7152, 0.0722))), light, 0.40);
}
// The remaster's print: a little more ink in the darks, a little more dye.
vec3 comic_print(vec3 c) {
    float l = dot(c, vec3(0.2126, 0.7152, 0.0722));
    return mix(vec3(l), c, 1.20) * mix(0.84, 1.07, smoothstep(0.01, 0.42, l));
}
// Keeps hues while the brightest parts roll off, so reds stay comic reds.
vec3 comic_film(vec3 c, float top) {
    float l = max(c.r, max(c.g, c.b));
    if (l <= 0.62) return c;
    float over = l - 0.62, room = top - 0.62, m = 0.62 + room * over / (over + room);
    return mix(c * (m / l), vec3(m), clamp((l - 1.2) * 0.09, 0.0, 0.55));
}

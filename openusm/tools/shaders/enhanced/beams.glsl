// Lamps with a direction: what they throw on a surface and on the air.
// NATIVE. Included after common.glsl by light.frag and fog.frag.
const float kAllAround = -1.5;  // axis.w below this: a bulb, not a beam

// Lights that may touch this part of the screen, 32 to a word.
uvec4 lights_here(vec2 at) {
    ivec2 cell = clamp(ivec2(at * vec2(16.0, 9.0)), ivec2(0), ivec2(15, 8));
    return S.light_tiles[cell.y * 16 + cell.x];
}
// How much of lamp i leaves towards `from_lamp` (unit), l metres away.
float beam_share(int i, vec3 from_lamp, float l) {
    float edge = S.lights[i].axis.w;
    if (edge < kAllAround) return 1.0;
    float along = dot(from_lamp, S.lights[i].axis.xyz);
    return l * along < S.lights[i].shape.x ? 0.0 : smoothstep(edge, mix(edge, 1.0, 0.55), along);
}
#ifdef RAYS
// The lamp's own housing does not count: the way ends short of the lens.
float lamp_clear(vec3 origin, int i, vec3 jitter) {
    vec3 to = S.lights[i].place.xyz + jitter - origin;
    float l = length(to), end = l - S.lights[i].shape.x * 1.06 - (S.lights[i].axis.w < kAllAround ? 0.75 : 0.12);
    return end < 0.1 ? 1.0 : clear_way(origin, to / l, end);
}
#endif
// Air lit by a bulb along the ray: the closed form of 1 / distance squared.
float air_bulb(vec3 to_lamp, vec3 direction, float reach, float radius) {
    float along = dot(to_lamp, direction), d = sqrt(max(dot(to_lamp, to_lamp) - along * along, 0.0));
    float window = max(1.0 - d / radius, 0.0);
    d = max(d, 0.35);
    return (atan((reach - along) / d) + atan(along / d)) / d * window * window;
}
// The stretch of the ray inside cone i, between the lens and its end.
bool cone_span(int i, vec3 origin, vec3 direction, float reach, out vec2 span) {
    vec3 axis = S.lights[i].axis.xyz, from = origin - S.lights[i].place.xyz;
    float edge2 = S.lights[i].axis.w * S.lights[i].axis.w;
    float dv = dot(direction, axis), cv = dot(from, axis);
    float a = dv * dv - edge2, b = dv * cv - dot(direction, from) * edge2, c = cv * cv - dot(from, from) * edge2;
    float disc = b * b - a * c;
    span = vec2(0.0, reach);
    if (disc < 0.0) { if (a < 0.0) return false; }
    else if (abs(a) > 1e-5) {
        float root = sqrt(disc), t0 = (-b - root) / a, t1 = (-b + root) / a;
        if (a < 0.0) {
            if (t0 > t1) { float t = t0; t0 = t1; t1 = t; }
            span = vec2(max(span.x, t0), min(span.y, t1));
        } else if (dv > 0.0) span.x = max(span.x, max(t0, t1));
        else span.y = min(span.y, min(t0, t1));
    }
    float near = S.lights[i].shape.x, end = S.lights[i].place.w;
    if (abs(dv) > 1e-5) {
        float t0 = (near - cv) / dv, t1 = (end - cv) / dv;
        span = vec2(max(span.x, min(t0, t1)), min(span.y, max(t0, t1)));
    } else if (cv < near || cv > end) return false;
    return span.y > span.x;
}
// Air lit by a beam: softer to the sides and thinner as it opens.
float air_beam(int i, vec3 origin, vec3 direction, float reach, float shift, out vec3 inside) {
    vec2 span;
    inside = origin;
    if (!cone_span(i, origin, direction, reach, span)) return 0.0;
    vec3 axis = S.lights[i].axis.xyz;
    float edge = S.lights[i].axis.w, wide = sqrt(max(1.0 - edge * edge, 1e-4)) / max(edge, 1e-2);
    float near = max(S.lights[i].shape.x, 0.15), end = S.lights[i].place.w, sum = 0.0;
    const int steps = 4;
    float stride = (span.y - span.x) / float(steps);
    for (int k = 0; k < steps; ++k) {
        float t = span.x + (float(k) + shift) * stride;
        vec3 from = origin + direction * t - S.lights[i].place.xyz;
        float h = dot(from, axis), side = length(from - axis * h) / max(h * wide, 1e-3);
        float soft = max(1.0 - side * side, 0.0), left = max(1.0 - h / end, 0.0);
        sum += soft * sqrt(soft) * left * left * near / h;
    }
    inside = origin + direction * (span.x + (0.5 + 0.8 * (shift - 0.5)) * (span.y - span.x));
    float toward = max(dot(direction, -axis), 0.0);
    return sum * stride * (0.8 + 1.2 * toward * toward * toward * toward);
}

#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "beams.glsl"
// NATIVE: rain that falls in the world, not around the camera. Every drop has a
// place in a grid fixed to the city: the grid falls with the drops, the ray of
// the pixel walks its cells. Near drops are thin streaks, far ones join into
// sheets and a veil. Laid over the finished picture (final.frag), after the
// temporal average, so it neither smears nor fades.
layout(location = 0) in vec2 uv;
layout(set = 1, binding = 0) uniform sampler2D depths;
layout(set = 1, binding = 1) uniform sampler2D normals;
layout(set = 1, binding = 2) uniform sampler2D cover;  // the city seen from straight above
layout(push_constant) uniform Pass {
    vec4 a;  // seconds, strength, full detail, size of a pixel at one metre
    vec4 b;  // cover map: centre, half its side, 1 when it holds something
    vec4 c;  // metres sideways per metre of fall; 1/height range and offset of the map
    vec4 d;
} pass;
layout(location = 0) out vec4 result;  // light added, share of the picture hidden

vec3 random3(ivec3 cell) {  // pcg3d
    uvec3 v = uvec3(cell) * 1664525u + 1013904223u;
    v.x += v.y * v.z; v.y += v.z * v.x; v.z += v.x * v.y;
    v ^= v >> 16u;
    v.x += v.y * v.z; v.y += v.z * v.x; v.z += v.x * v.y;
    return vec3(v >> 8u) * (1.0 / 16777216.0);
}
// Height of the highest roof over a place; far below when unknown.
float roof(vec2 ground) {
    vec2 at = (ground - pass.b.xy) / pass.b.z;
    if (pass.b.w < 0.5 || max(abs(at.x), abs(at.y)) > 0.995) return -1e4;
    return (textureLod(cover, vec2(at.x, -at.y) * 0.5 + 0.5, 0.0).r - pass.c.w) / pass.c.z;
}
vec3 water_light(vec3 at, vec3 direction, float ahead) {
    vec3 light = S.sky_color.rgb * 0.34 + S.haze.rgb * 0.55;
    uvec4 near_lights = lights_here(uv);
    int counted = 0;
    for (uint word = 0u; word < 4u; ++word) for (uint bits = near_lights[word]; bits != 0u && counted < 16; bits &= bits - 1u) {
        int i = int(word * 32u) + findLSB(bits);
        vec3 to = S.lights[i].place.xyz - at;
        float l = length(to), fall = 1.0 - l / S.lights[i].place.w;
        if (fall <= 0.0) continue;
        fall *= beam_share(i, -to / max(l, 1e-3), l);
        ++counted;
        // Water throws most of a lamp's light onward: against the lamp it shines.
        light += S.lights[i].color.rgb * fall * fall * (0.55 + ahead * pow(max(dot(to, direction) / max(l, 0.2), 0.0), 5.0));
    }
    return light;
}

struct Sheet { vec2 cell; float near, far, radius, tall, alpha, speed; };  // cell: across, along the fall
void fall_through(inout vec4 sum, Sheet k, int seed, vec3 direction, float reach, bool soft) {
    float end = min(k.far, reach);
    if (end <= k.near) return;
    vec2 lean = pass.c.xy;
    vec3 eye = S.eye.xyz, size = k.cell.xyx;
    float fallen = k.speed * pass.a.x;
    // Along the fall every drop stands still in these coordinates.
    vec3 from = vec3(eye.x + lean.x * eye.y, eye.y + fallen, eye.z + lean.y * eye.y);
    vec3 ray = vec3(direction.x + lean.x * direction.y, direction.y, direction.z + lean.y * direction.y);
    ray += vec3(lessThan(abs(ray), vec3(1e-5))) * 2e-5;
    float across = dot(ray.xz, ray.xz), whole = dot(ray, ray);
    vec3 start = from + ray * k.near, way = sign(ray);
    ivec3 cell = ivec3(floor(start / size));
    vec3 next = ((vec3(cell) + max(way, vec3(0.0))) * size - from) / ray, stride = abs(size / ray);
    // Down the line of fall a far sheet is only a dot: let the veil have it.
    float strength = k.alpha * (k.near > 15.0 ? smoothstep(soft ? 0.45 : 0.05, soft ? 0.95 : 0.60, sqrt(across / whole)) : 1.0);
    if (strength < 0.004) return;
    float density = pass.a.y * (pass.a.z > 0.5 ? 1.0 : 0.5);
    vec2 aside = vec2(-ray.z, ray.x) / sqrt(across);
    float bound = (max(k.radius, end * pass.a.w * 0.75) * (soft ? 2.0 : 1.0) + end * pass.a.w) * 1.2;
    vec2 seen = vec2(0.0);  // water along the ray; times its distance
    float hidden = sum.a;
    for (int n = 0; n < 24; ++n) {
        vec3 h = random3(ivec3(cell.x, cell.y, cell.z * 8 + seed));
        vec2 line = (vec2(cell.xz) + (soft ? 0.25 + 0.5 * h.xy : 0.08 + 0.84 * h.xy)) * k.cell.x;
        if (abs(dot(line - from.xz, aside)) < bound) {
            float low = (float(cell.y) + h.z * (1.0 - k.tall / k.cell.y)) * k.cell.y;
            float s = dot(line - from.xz, ray.xz) / across;
            float level = clamp(from.y + ray.y * s, low, low + k.tall);
            vec3 drop = vec3(line.x, level, line.y);
            s = dot(drop - from, ray) / whole;
            vec3 off = from + ray * s - drop;
            off.xz -= lean * off.y;
            float away = length(off), pixel = s * pass.a.w, wide = max(k.radius, pixel * 0.75);
            if (away < wide * (soft ? 2.0 : 1.0) + pixel * 0.5 && s > k.near && s < end) {
                float along = (level - low) / k.tall, y = level - fallen;
                float there = fract(h.x * 57.0 + h.z * 31.0);
                // Gusts: thicker and thinner rain drifts over the streets.
                float gust = 0.55 + 0.75 * value_noise((line - lean * y) * 0.035 - vec2(0.9, 0.5) * pass.a.x * 0.35);
                float a = soft ? exp(-away * away / (k.radius * k.radius) * 1.6) * smoothstep(0.0, 0.35, along) * smoothstep(1.0, 0.65, along)
                               : (1.0 - smoothstep(wide - pixel * 0.5, wide + pixel * 0.5, away)) * k.radius / wide *
                                 smoothstep(0.0, 0.10, along) * (1.0 - 0.75 * along) * smoothstep(1.0, 0.8, along);
                a *= strength * smoothstep(0.0, 0.15, density * gust - there);
                a *= smoothstep(k.near, k.near * 1.5 + 0.3, s) * smoothstep(k.far, k.far * 0.72, s) * min((end - s) * 6.0 + 0.2, 1.0);
                if (a > 0.002 && y > roof(line - lean * y) - 0.05) {
                    seen += (1.0 - hidden) * a * vec2(1.0, s);
                    hidden += (1.0 - hidden) * a * (soft ? 0.8 : 0.65);
                }
            }
        }
        float leave = min(next.x, min(next.y, next.z));
        if (leave > end) break;
        vec3 crossed = vec3(lessThanEqual(next, vec3(leave)));
        cell += ivec3(way * crossed);
        next += stride * crossed;
    }
    if (seen.x > 0.0) sum = vec4(sum.rgb + seen.x * water_light(eye + direction * (seen.y / seen.x), direction, soft ? 0.8 : 3.0), hidden);
}
// Where drops land, in cells fixed to the ground: each gets a new one every beat.
bool landed(ivec2 cell, float side, out vec2 at, out float age, out vec3 h) {
    float beat = pass.a.x * 1.9 + random3(ivec3(cell, 77)).x * 9.0;
    age = fract(beat);
    h = random3(ivec3(cell, int(beat) * 3 + 1));
    at = (vec2(cell) + 0.3 + 0.4 * h.xy) * side;
    h = fract(h * vec3(13.7, 5.3, 1.0) + h.yzx * vec3(1.0, 1.0, 0.0));
    return h.z < 0.62 * pass.a.y;
}
float rings(vec2 at, float side, float wide, vec2 back) {
    vec2 foot;
    float age;
    vec3 h;
    if (!landed(ivec2(floor(at / side)), side, foot, age, h)) return 0.0;
    vec2 off = at - foot;
    float r = length(off), open = side * mix(0.12, 0.30, h.x * h.x) * sqrt(age), line = 0.0035 + open * 0.045;
    float drawn = max(line, wide * 0.7), e = (r - open) / drawn;
    // The far slope of the ripple catches the sky.
    return exp(-e * e) * (1.0 - age) * (1.0 - age) * (line / drawn) * (0.45 + 0.55 * h.y) * (0.30 + 0.70 * max(dot(off / max(r, 1e-4), back), 0.0));
}
// The spray each drop throws up; the ray may pass over it before it meets the ground.
float spray(vec3 at, vec3 direction, float side, float pixel) {
    float total = 0.0, flat_way = max(length(direction.xz), 0.05);
    vec2 back = direction.xz / flat_way;
    ivec2 last = ivec2(1 << 30);
    for (int j = 0; j < 4; ++j) {
        ivec2 cell = ivec2(floor((at.xz - back * float(j) * side * 0.8) / side));
        if (cell == last) continue;
        last = cell;
        vec2 foot;
        float age;
        vec3 h;
        if (!landed(cell, side, foot, age, h) || age > 0.42) continue;
        age /= 0.42;
        vec2 to = foot - at.xz;
        // The ray in the upright plane through the foot: across and up.
        vec2 seen = vec2(-dot(to, vec2(-back.y, back.x)), -dot(to, back) / flat_way * -direction.y);
        if (seen.y < -0.02 || seen.y > 0.16) continue;
        float size = max(0.0045 * (1.2 - age), pixel * 0.7), thin = min(0.0045 / size, 1.0);
        for (int k = 0; k < 3; ++k) {
            float turn = fract(h.x * 7.0 + float(k) * 0.37) * 2.0 - 1.0, leap = 0.05 + 0.08 * fract(h.y * 5.0 + float(k) * 0.61);
            vec2 bead = vec2(turn * 0.075 * age, leap * 4.0 * age * (1.0 - age));
            total += smoothstep(size * 1.5, size * 0.4, length((seen - bead) * vec2(1.0, 0.45))) * thin * (0.45 + 0.55 * fract(h.x * 3.0 + float(k) * 0.43));
        }
    }
    return total;
}
void main() {
    vec2 there = uv + vec2(S.jitter.x, -S.jitter.y) * 0.5;  // where this frame put the point
    float depth = textureLod(depths, there, 0.0).r;
    vec3 place = world_at(there, max(depth, 1e-5)), to = place - S.eye.xyz;
    float reach = depth <= 0.0 ? 400.0 : length(to);
    vec3 direction = normalize(to);
    vec4 sum = vec4(0.0);
    fall_through(sum, Sheet(vec2(0.80, 1.9), 0.70, 8.5, 0.0024, 0.62, 0.62, 9.5), 1, direction, reach, false);
    fall_through(sum, Sheet(vec2(2.2, 4.0), 6.5, 28.0, 0.0050, 1.20, 0.62, 9.2), 2, direction, reach, false);
    fall_through(sum, Sheet(vec2(6.4, 10.0), 21.0, 80.0, 0.017, 3.20, 0.52, 8.8), 3, direction, reach, false);
    fall_through(sum, Sheet(vec2(24.0, 36.0), 62.0, 320.0, 2.8, 24.0, 0.10, 8.0), 4, direction, reach, true);
    if (depth > 0.0) {
        vec4 packed = textureLod(normals, there, 0.0);
        uint surface = uint(packed.w + 0.001);
        vec3 n = normalize(packed.xyz);
        if (n.y > 0.72 && reach < 150.0 && surface != kSky && surface != kFar && surface != kSymbiote && surface != kPerson &&
            place.y > roof(place.xz) - 0.35) {
            float wide = reach * pass.a.w / max(-direction.y, 0.12), lod = max(log2(reach / 8.0), 0.0), part = fract(lod);
            float side = 0.30 * exp2(floor(lod));
            vec2 back = normalize(direction.xz + vec2(1e-4));
            float hit = rings(place.xz, side, wide, back) * (1.0 - part) + rings(place.xz, side * 2.0, wide, back) * part +
                        rings(place.xz + 5.31, side * 0.8, wide, back) * (1.0 - part);
            hit *= mix(0.40, 0.85, smoothstep(0.25, 0.70, fract(packed.w + 0.001)));  // clearer in the puddles
            if (reach < 30.0 && pass.a.z > 0.5) hit += spray(place, direction, 0.30, reach * pass.a.w) * 0.60 * smoothstep(30.0, 6.0, reach);
            hit *= smoothstep(150.0, 90.0, reach);
            if (hit > 0.003) {
                hit = min(hit, 0.85);
                sum.rgb += (1.0 - sum.a) * hit * water_light(place + vec3(0.0, 0.05, 0.0), direction, 1.5);
                sum.a += (1.0 - sum.a) * hit * 0.5;
            }
        }
    }
    // What is too far to see drop by drop hangs as a veil.
    float veil = (1.0 - exp(-max(reach - 25.0, 0.0) * 0.0016)) * 0.62 * pass.a.y * mix(1.0, 0.45, smoothstep(0.05, 0.7, direction.y));
    sum.rgb += (1.0 - sum.a) * veil * (S.haze.rgb * 0.9 + S.sky_color.rgb * 0.03);
    sum.a += (1.0 - sum.a) * veil;
    if (any(isnan(sum)) || any(isinf(sum))) sum = vec4(0.0);
    result = vec4(clamp(sum.rgb, vec3(0.0), vec3(8.0)), clamp(sum.a, 0.0, 1.0));
}

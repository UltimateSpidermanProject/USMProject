// Included by light.frag after beams.glsl: what mirrors and water show,
// lit like the picture itself. NATIVE.
const float kMirrorReach = 260.0, kWaterReach = 14.0;
const int kSeenLamps = 6;                 // lamps that may light one point of a reflection
const float kSeenLampsNear = 70.0, kSeenLampsFar = 110.0;  // metres of the whole way over which they fade out
float seen_shade = -1.0;  // 0..1: the sun there is already known, no shadow ray
float mirror_body = 0.0;  // 1 where mirror() met a person: the drawing keeps them readable

// The same drawn light as main() in light.frag: bands, sky, lamps, lit windows,
// the rim on people and one hard shadow. `far` is how far the mirror is.
vec3 seen_light(Hit hit, vec3 at, vec3 direction, float far) {
    vec3 n = hit.normal, view = -direction;
    bool body = hit.surface == kPerson || hit.surface == kSymbiote;
    float facing = dot(n, S.sun.xyz), shade = 1.0;
#ifdef RAYS
    if (seen_shade >= 0.0) shade = seen_shade;
    else if (facing > 0.0 && S.more.y < 0.5 && far + hit.distance < 60.0) shade = clear_way(at + n * 0.03, S.sun.xyz, 300.0);
#endif
    float lambert = 0.45 * max(facing, 0.0) + 0.55 * (0.55 * ink_step(0.05, facing, 0.05) + 0.45 * ink_step(0.55, facing, 0.08));
    float open = body ? 0.90 : 0.80;
    vec3 ambient = mix(S.ground_color.rgb, S.sky_color.rgb, n.y * 0.5 + 0.5) * open;
    vec3 light = S.sun_color.rgb * lambert * shade + ambient +
                 S.sun_color.rgb * S.ground_color.rgb * 0.22 * (1.0 - abs(n.y)) * open;
    if (body) light = comic_body_light(n, S.sun.xyz, S.sun_color.rgb, S.sky_color.rgb, S.ground_color.rgb, S.ground_color.w, shade, open);
    // What the ground gives back to a body seen from below.
    if (body) light += (S.sky_color.rgb * 0.70 + S.sun_color.rgb * S.ground_color.rgb * 0.60) * (0.35 + 0.65 * max(-n.y, 0.0));
    // The lamps, without shadows. No screen tiles here: the point may be off the
    // picture, so each one is dropped by its distance and only a few are added.
    vec3 lamps = vec3(0.0), lamp_rim = vec3(0.0);
    float lit = 1.0 - smoothstep(kSeenLampsNear, kSeenLampsFar, far + hit.distance);
    int count = lit > 0.0 ? int(S.mode.w) : 0;
    for (int i = 0, used = 0; i < count && used < kSeenLamps; ++i) {
        vec4 lamp = S.lights[i].place;
        vec3 to = lamp.xyz - at;
        float l2 = dot(to, to);
        if (l2 >= lamp.w * lamp.w) continue;
        float l = sqrt(l2);
        vec3 d = to / max(l, 1e-3);
        float turned = dot(n, d), fall = (1.0 - l / lamp.w) * beam_share(i, -d, l);
        if (fall <= 0.02 || turned < -0.25) continue;
        ++used;
        float on = max(S.lights[i].axis.w < kAllAround ? turned * 0.8 + 0.2 : turned * 0.93 + 0.07, 0.0);
        lamps += S.lights[i].color.rgb * (body ? ink_step(0.16, turned, 0.05) : on * (1.0 + 3.0 * S.lights[i].color.w * fall * fall)) * fall * fall;
        lamp_rim += S.lights[i].color.rgb * fall * max(turned + 0.25, 0.0);
    }
    light += lamps * lit;
    vec3 color = hit.color * light;
    if (hit.surface == kSky || hit.surface == kFar) color = hit.color;
    float edge = max(dot(n, view), 0.0);
    if (body && !hit.ink) {
        color += body_rim(hit.color, n, view, lamp_rim * lit);
    }
    if (hit.window > 0.05) {
        float glass = hit.window * 0.92;
        color = mix(color, sky_light(reflect(direction, n), 0.5), (0.10 + 0.90 * pow(1.0 - edge, 5.0)) * glass);
        color += hit.color * hit.glow * 2.4;
    }
    return mix(color, haze_color(direction), haze_amount(hit.distance, at.y));
}
#ifndef RAYS
// Without ray tracing: walk the depth buffer along the ray.
Hit screen_look(vec3 origin, vec3 direction, float reach) {
    Hit hit;
    hit.found = hit.ink = false;
    hit.distance = reach;
    hit.window = hit.glow = 0.0;
    float before = 0.0;
    const float shift = dither(gl_FragCoord.xy, 11.0);
    for (int i = 0; i < 24; ++i) {
        float part = (float(i) + 0.4 + shift) / 24.0, t = reach * part * part;
        vec4 p = S.camera * vec4(origin + direction * t, 1.0);
        if (p.w <= 0.0) break;
        vec2 at = vec2(p.x / p.w * 0.5 + 0.5, 0.5 - p.y / p.w * 0.5);
        if (any(lessThan(at, vec2(0.002))) || any(greaterThan(at, vec2(0.998)))) break;
        float depth = textureLod(depths, at, 0.0).r;
        if (depth > 0.0) {
            float behind = length(origin + direction * t - S.eye.xyz) - length(world_at(at, depth) - S.eye.xyz);
            if (behind > 0.02 && behind < (t - before) * 1.3 + 0.25) {
                vec4 there = textureLod(normals, at, 0.0), paint = textureLod(paints, at, 0.0);
                hit.surface = uint(there.w + 0.001);
                hit.normal = normalize(there.xyz);
                if (hit.surface == kWater || dot(hit.normal, direction) > 0.25) { before = t; continue; }
                hit.found = true;
                hit.distance = t;
                hit.color = paint.rgb;
                hit.glow = paint.a;
                hit.window = hit.surface == kGlass ? fract(there.w + 0.001) / 0.92 : 0.0;
                return hit;
            }
        }
        before = t;
    }
    return hit;
}
#endif
vec3 mirror(vec3 place, vec3 n, vec3 view, float rough, float far) {
    vec3 direction = reflect(-view, n);
    vec3 sky = sky_light(direction, rough * 5.0), origin = place + n * (0.03 + far * 0.0008);
#ifdef RAYS
    if (S.mode.x > 2.5 || far < 60.0) {
        mirror_up = reflect(S.view_up.xyz, n);
        Hit hit = look(origin, direction, kMirrorReach);
        if (hit.found) {
            mirror_body = hit.surface == kPerson || hit.surface == kSymbiote ? 1.0 : 0.0;
            return seen_light(hit, place + direction * hit.distance, direction, far);
        }
    }
#else
    // Below the horizon the cube map only knows the haze.
    sky = mix(sky, S.haze.rgb * 0.6, smoothstep(0.05, -0.25, direction.y));
    if (rough < 0.25 && far < 80.0) {
        Hit hit = screen_look(origin, direction, 60.0);
        if (hit.found) sky = mix(seen_light(hit, place + direction * hit.distance, direction, far), sky, smoothstep(30.0, 60.0, hit.distance));
    }
#endif
    return sky;
}
// Under the water of a fountain or a pond: the basin, tinted by how much water
// the ray crosses. `drawn` is the retail blue, lit.
vec3 under_water(vec3 place, vec3 n, vec3 view, float far, vec3 drawn, float shade) {
    vec3 deep = drawn * 0.60;
#ifdef RAYS
    vec3 down = refract(-view, n, 1.0 / 1.33);
    if (dot(down, down) > 0.5 && dot(n, view) > 0.12 && far < 45.0) {
        mirror_up = S.view_up.xyz;
        Hit hit = look(place + down * 0.02, down, kWaterReach);
        if (hit.found) {
            seen_shade = shade;
            vec3 floor_seen = seen_light(hit, place + down * hit.distance, down, far) * 0.85;
            seen_shade = -1.0;
            floor_seen = mix(floor_seen, deep, smoothstep(30.0, 45.0, far));
            return mix(deep, floor_seen, exp(-(hit.distance + 0.30) * vec3(0.95, 0.42, 0.30)));
        }
    }
    return deep;
#else
    return mix(deep, drawn, 0.45);
#endif
}

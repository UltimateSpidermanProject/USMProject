#version 460
layout(location = 0) in vec2 uv;
layout(set = 1, binding = 0) uniform sampler2D source;
layout(push_constant) uniform Pass { vec4 a, b, c, d; } pass;  // a.xy: source texel, a.z: 0 first, 1 down, 2 up; a.w: threshold
layout(location = 0) out vec4 result;
vec3 at(vec2 o) { return min(textureLod(source, uv + o * pass.a.xy, 0.0).rgb, vec3(24.0)); }
void main() {
    vec3 c;
    if (pass.a.z < 1.5) {
        c = at(vec2(0)) * 0.25 + (at(vec2(-1, -1)) + at(vec2(1, -1)) + at(vec2(-1, 1)) + at(vec2(1, 1))) * 0.125 +
            (at(vec2(-2, 0)) + at(vec2(2, 0)) + at(vec2(0, -2)) + at(vec2(0, 2))) * 0.0625;
        if (pass.a.z < 0.5) {
            float l = max(c.r, max(c.g, c.b));
            c *= max(l - pass.a.w, 0.0) / max(l, 1e-3);
        }
    } else {
        c = at(vec2(0)) * 0.25 + (at(vec2(-1, 0)) + at(vec2(1, 0)) + at(vec2(0, -1)) + at(vec2(0, 1))) * 0.125 +
            (at(vec2(-1, -1)) + at(vec2(1, -1)) + at(vec2(-1, 1)) + at(vec2(1, 1))) * 0.0625;
        c *= 0.85;
    }
    result = vec4(c, 1.0);
}

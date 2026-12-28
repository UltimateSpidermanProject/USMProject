#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
layout(location = 0) in vec2 uv;
layout(set = 1, binding = 0) uniform sampler2D picture;
layout(set = 1, binding = 1) uniform sampler2D bloom;
layout(set = 1, binding = 2) uniform sampler2D rain;
layout(push_constant) uniform Pass { vec4 a, b, c, d; } pass;  // a.x: 1 HDR10 screen, a.y: brightest over paper white, a.z: it rains
layout(location = 0) out vec4 pixel;
void main() {
    // no interpolation across a cutout and no fill on the page.
    if (pass.a.w > 0.5 && texelFetch(picture, ivec2(gl_FragCoord.xy), 0).a < 0.5) discard;
    vec2 px = S.full.zw;
    vec3 c = textureLod(picture, uv, 0.0).rgb;
    vec3 around = (textureLod(picture, uv + vec2(px.x, 0), 0.0).rgb + textureLod(picture, uv - vec2(px.x, 0), 0.0).rgb +
                   textureLod(picture, uv + vec2(0, px.y), 0.0).rgb + textureLod(picture, uv - vec2(0, px.y), 0.0).rgb) * 0.25;
    c = max(c + clamp((c - around) * 0.80, -0.30 * c - 0.02, 0.22 * c + 0.02), vec3(0.0));  // ink stays crisp
    c += textureLod(bloom, uv, 0.0).rgb * 0.55;
    if (pass.a.z > 0.5) {
        vec4 drops = textureLod(rain, uv, 0.0);
        c = c * (1.0 - drops.a) + drops.rgb;
    }
    c *= S.sun_color.w;
    // Printed colours: a little more ink in the darks, a little more dye.
    c = comic_print(c);
    vec2 m = uv - 0.5;
    c *= 1.0 - dot(m, m) * 0.28;
    if (pass.a.x > 0.5) {  // highlights keep going up; hdr.frag shows them
        pixel = vec4(to_gamma(comic_film(max(c, vec3(0.0)), pass.a.y)), 1.0);
        return;
    }
    c = to_gamma(comic_film(max(c, vec3(0.0)), 1.0));
    pixel = vec4(c + (hash12(gl_FragCoord.xy + S.mode.y) - 0.5) / 255.0, 1.0);
}

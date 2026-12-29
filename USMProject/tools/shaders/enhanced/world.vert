#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
layout(location = 0) in vec3 position;
layout(location = 1) in vec4 vertex_color;
layout(location = 2) in vec2 uv;
layout(location = 3) in vec3 normal;
layout(location = 4) in vec3 previous;
layout(push_constant) uniform Pass {
    mat4 camera;
    vec4 jitter;   // xy clip offset, z: 1 when this pass has motion
} pass;
layout(location = 0) out vec4 color;
layout(location = 1) out vec2 texcoord;
layout(location = 2) out vec2 sphere_uv;
layout(location = 3) out vec3 level_color;
layout(location = 4) out vec2 mask_uv;
layout(location = 5) out vec3 world;
layout(location = 6) out vec3 smooth_normal;
layout(location = 7) out vec4 now;
layout(location = 8) out vec4 before;
layout(location = 9) flat out uint draw;

void main() {
    draw = uint(gl_InstanceIndex);
    DrawInfo d = draws[draw];
    vec3 unit_normal = normal * inversesqrt(max(dot(normal, normal), 1e-12));
    bool level_lit = (d.flags & kLevelLight) != 0u;
    Lens lens = lens_of(pass.camera);
    float grow = (d.flags & kSilhouette) != 0u ?
        d.extrusion * ink_pen(lens, (pass.camera * vec4(position, 1.0)).w, S.lamp_far.z, S.lamp_far.w) : 0.0;
    vec3 place = position + grow * unit_normal;
    gl_Position = pass.camera * vec4(place, 1.0);
    now = gl_Position;
    before = S.previous * vec4(previous + grow * unit_normal, 1.0);
    gl_Position.xy += pass.jitter.xy * gl_Position.w;
    gl_Position.y = -gl_Position.y;
    world = place;
    smooth_normal = unit_normal;
    color = vertex_color.bgra;
    // The rules below are the retail ones, as in viewport.vert.
    if ((d.flags & kLodSteps) != 0u) color *= S.lod_steps[int(clamp(position.y * 0.08, 0.0, 3.0))];
    texcoord = uv + vec2(d.spare1, d.spare2);  // Draw::scroll
    bool second = (d.flags & (kOcean | kWindowUv)) != 0u;
    sphere_uv = second ? normal.xy : vec2(0.5) + vec2(0.5, -0.5) *
        vec2(dot(unit_normal, lens.right), dot(unit_normal, lens.up));
    mask_uv = (position.xz - d.texgen.xy) * d.texgen.zw;
    level_color = level_lit ? clamp(dot(unit_normal, d.light_direction.xyz), 0.0, 1.0) * d.light_color.rgb : vec3(0.0);
}

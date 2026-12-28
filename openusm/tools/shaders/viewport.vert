#version 450
#extension GL_GOOGLE_include_directive : require
#include "comic.glsl"
layout(location = 0) in vec3 position;
layout(location = 1) in vec4 vertex_color;
layout(location = 2) in vec2 uv;
layout(location = 3) in vec3 normal;
layout(location = 0) out vec4 color;
layout(location = 1) out vec2 texcoord;
layout(location = 2) out vec2 sphere_uv;
layout(location = 3) out vec3 level_color;
layout(location = 4) out vec2 mask_uv;
layout(location = 5) out vec3 world;
layout(location = 6) out vec3 body_normal;
layout(location = 7) out vec3 to_eye;
layout(set = 3, binding = 0) uniform FrameData {
    vec4 shadow_rows[6];
    vec4 shadow_info;
    vec4 fog_color;
    vec4 fog_range;
    vec4 lod_steps[4];
    vec4 building_light[512];
    vec4 body_sun;      // ComicLight: towards the sun; w: exposure
    vec4 body_sun_color, body_sky, body_ground;  // ground w: night
} frame;
layout(push_constant) uniform Material {
    mat4 camera;
    vec4 tint;
    vec4 view_right;
    vec4 view_up;
    uint flags;
    float extrusion;
    float light_green;
    float light_blue;
} material;

void main() {
    vec3 unit_normal = normal * inversesqrt(max(dot(normal, normal), 1e-12));
    bool level_lit = (material.flags & 512u) != 0u;
    bool body = (material.flags & 8u) != 0u;
    float grow = 0.0;
    Lens lens;
    if (body) lens = lens_of(material.camera);
    if ((material.flags & (64u | 4194304u)) != 0u) {  // view_right: Frame::pen, then Frame::ink
        float depth = (material.camera * vec4(position, 1.0)).w;
        grow = material.extrusion * (material.view_right.z > 0.0
            ? retail_ink(depth, material.view_right.x, material.view_right.y, material.view_right.z)
            : ink_pen(lens, depth, material.view_right.x, material.view_right.y));
    }
    gl_Position = material.camera * vec4(position + grow * unit_normal, 1.0);
    body_normal = unit_normal;
    to_eye = body ? to_lens(lens, gl_Position) : vec3(0.0);
    gl_Position.y = -gl_Position.y;
    world = position;
    color = vertex_color.bgra;
    // USLOD VS 0x8ADA08: mov a0.x floors the clamped height step.
    if ((material.flags & 131072u) != 0u) color *= frame.lod_steps[int(clamp(position.y * 0.08, 0.0, 3.0))];
    // The material's scroll uses the light's spare components.
    texcoord = uv + (level_lit ? vec2(0.0) : vec2(material.light_green, material.light_blue));
    // Ocean (flag 2048): normal.xy is oT1 from VS 0x8ADCB8, computed per
    // vertex on the CPU; oT2 is affine in world xz (c10, 0x40D0C9).
    // USBuildingGlass (flag 65536): normal.xy is the window UV set.
    bool ocean = (material.flags & (2048u | 65536u)) != 0u;
    // The sphere map turns with the camera that draws, a panel's own too.
    sphere_uv = ocean || !body ? normal.xy : vec2(0.5) + vec2(0.5, -0.5) *
        vec2(dot(unit_normal, lens.right), dot(unit_normal, lens.up));
    mask_uv = (position.xz - material.view_right.xy) * material.view_right.zw;
    vec3 light_direction = vec3(material.view_right.w, material.view_up.w, material.tint.w);
    level_color = level_lit ? clamp(dot(unit_normal, light_direction), 0.0, 1.0) *
        vec3(material.extrusion, material.light_green, material.light_blue) : vec3(0.0);
}

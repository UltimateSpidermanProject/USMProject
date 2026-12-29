#version 460
// The finished picture, menus included, on an HDR10 screen: it arrives in the
// screen's usual curve with highlights above 1, and leaves in nits (ST 2084).
layout(location = 0) in vec2 uv;
layout(set = 1, binding = 0) uniform sampler2D picture;
layout(push_constant) uniform Pass { vec4 a, b, c, d; } pass;  // a.x: paper white in nits, a.y: 1 a usual screen (test)
layout(location = 0) out vec4 pixel;
void main() {
    if (pass.a.y > 0.5) { pixel = vec4(textureLod(picture, uv, 0.0).rgb, 1.0); return; }
    vec3 c = pow(max(textureLod(picture, uv, 0.0).rgb, vec3(0.0)), vec3(2.2)) * pass.a.x / 10000.0;
    c = mat3(0.6274, 0.0691, 0.0164, 0.3293, 0.9195, 0.0880, 0.0433, 0.0114, 0.8956) * c;  // BT.709 to BT.2020
    vec3 p = pow(clamp(c, 0.0, 1.0), vec3(0.1593017578));
    pixel = vec4(pow((0.8359375 + 18.8515625 * p) / (1.0 + 18.6875 * p), vec3(78.84375)), 1.0);
}

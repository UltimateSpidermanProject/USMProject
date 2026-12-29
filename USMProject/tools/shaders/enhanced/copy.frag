#version 460
layout(location = 0) in vec2 uv;
layout(set = 1, binding = 0) uniform sampler2D source;
layout(location = 0) out vec4 pixel;
void main() { pixel = vec4(textureLod(source, uv, 0.0).rgb, 1.0); }

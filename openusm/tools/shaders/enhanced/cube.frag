#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "material.glsl"
layout(location = 0) out vec4 pixel;  // one face of the sky, for mirrors and soft light
void main() {
    Paint p = retail_paint(draws[draw]);
    pixel = vec4(to_linear(p.color), p.alpha);
}

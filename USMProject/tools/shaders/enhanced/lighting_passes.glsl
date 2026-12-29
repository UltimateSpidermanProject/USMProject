// NATIVE: use the same angular falloff, lamp energy and palette for skin
// and masonry. The shared light tile and hour are supplied by Enhanced::constants.
bool render_stage_enabled(uint step_bit) { return (uint(S.fog_range.z + 0.5) & step_bit) != 0u; }
vec3 shared_lamp_light(vec3 color, float on, float fall, float turned, float pool) {
    float band = smoothstep(0.09, 0.23, turned) * fall * fall;
    return color * mix(on, band, 0.5) * (1.0 + pool * fall * fall);
}

// NATIVE: resolve the near side of a depth break, before reprojection.
// Reversed-Z ratios avoid cancellation on distant walls. Fade subpixel detail
// instead of quantizing the sample spacing or using a random threshold.
bool is_ink_surface(uint m) {
    return m == kPlain || m == kGround || m == kMetal || m == kFoliage;
}
float surface_edge(ivec2 p, float d, vec3 n) {
    ivec2 clamped = clamp(p, ivec2(0), textureSize(depths, 0)-1);
    float there = texelFetch(depths, clamped, 0).r;
    vec4 other = texelFetch(normals, clamped, 0);
    uint material = uint(other.w + 0.001);
    if (material == kGlass || material == kWater || material == kPerson || material == kSymbiote) return 0.0;
    float gap = (d - there) / max(d, 1e-6);
    float crease = is_ink_surface(material) && gap >= 0.0 ?
        smoothstep(0.45, 0.95, 1.0-dot(n, other.xyz)) * 0.36 : 0.0;
    return max(crease,smoothstep(0.045, 0.18, gap));
}
float surface_ink(uint m, float metres, float d, vec3 n) {
    if (!is_ink_surface(m) || metres >= 115.0) return 0.0;
    ivec2 p = ivec2(gl_FragCoord.xy);
    float x = max(surface_edge(p+ivec2(1,0),d,n),surface_edge(p-ivec2(1,0),d,n));
    float y = max(surface_edge(p+ivec2(0,1),d,n),surface_edge(p-ivec2(0,1),d,n));
    return max(x,y)*(1.0-smoothstep(12.0,115.0,metres))*min(1.0,S.size.y/S.full.y);
}

// NATIVE: smooth the transition by the width of a screen-space pixel.
// Preserve the current hour's palette, including the interior ambient term.
vec3 two_tone_light(vec3 paint_light, float facing, float visibility_sun, float openness) {
    float incidence = max(0.0,facing) * visibility_sun;
    float width = clamp(fwidth(incidence),0.025,0.10);
    float lit = smoothstep(0.18-width,0.18+width,incidence);
    vec3 tint = mix(S.ground_color.rgb,S.sky_color.rgb,0.66);
    return mix(paint_light, tint * (0.62+0.23*openness) +
               S.sun_color.rgb * mix(0.045,0.74,lit),0.80);
}

// NATIVE: spare screen binding 4 is the distant paint of this same view.
// Alpha distinguishes geometry from the clear colour and the sky.
layout(set=1,binding=4) uniform sampler2D far_paint_texture;
vec3 blend_far_color(vec3 color,uint surface_code,float metres) {
    if (S.fog_range.w<0.5 || metres<100.0 ||
        (surface_code!=kPlain && surface_code!=kFoliage && surface_code!=kMetal)) return color;
    vec4 background=textureLod(far_paint_texture,uv,0.0);
    return mix(color,background.rgb,smoothstep(100.0,210.0,metres)*smoothstep(0.25,0.85,background.a));
}

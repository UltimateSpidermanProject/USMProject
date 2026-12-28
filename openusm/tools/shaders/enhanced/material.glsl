// The retail materials (PS 0x8ACB40 .. 0x8B03E0, see viewport.frag), split into
// what the new light needs: paint, how much of it is window, how much glows.
layout(location = 0) in vec4 color;
layout(location = 1) in vec2 texcoord;
layout(location = 2) in vec2 sphere_uv;
layout(location = 3) in vec3 level_color;
layout(location = 4) in vec2 mask_uv;
layout(location = 5) in vec3 world;
layout(location = 6) in vec3 smooth_normal;
layout(location = 7) in vec4 now;
layout(location = 8) in vec4 before;
layout(location = 9) flat in uint draw;

struct Paint { vec3 color; float alpha, window, glow; vec3 shine; };

Paint retail_paint(DrawInfo d) {
    Paint p;
    p.window = p.glow = 0.0;
    p.shine = vec3(0.0);
    if ((d.flags & kFrontOnly) != 0u && !gl_FrontFacing) discard;
    // A distant district on its way in or out (frame.h, bits 24..31).
    if ((d.flags & kCharacter) == 0u && (d.flags >> 24) != 0u &&
        (dither(gl_FragCoord.xy, 21.0) < float((d.flags >> 24) & 127u) / 127.0) != (d.flags >> 31 != 0u)) discard;
    if ((d.flags & kOcean) != 0u) {
        vec4 t0 = pick(d.diffuse, texcoord), t1 = pick(d.secondary, sphere_uv), t2 = pick(d.tertiary, mask_uv);
        float alpha = min(color.a + t0.a, 1.0) * t2.a;
        if (!(alpha > 0.0)) discard;
        p.color = clamp(t0.rgb * color.rgb + t0.a * d.tint.rgb * t1.rgb, 0.0, 1.0);
        p.alpha = alpha;
        return p;
    }
    vec2 at0 = texcoord;
    if ((d.flags & (kClampU | kClampV)) != 0u) {
        vec2 rim = 0.5 / vec2(textureSize(tex[nonuniformEXT(d.diffuse)], 0));
        if ((d.flags & kClampU) != 0u) at0.x = clamp(at0.x, rim.x, 1.0 - rim.x);
        if ((d.flags & kClampV) != 0u) at0.y = clamp(at0.y, rim.y, 1.0 - rim.y);
    }
    vec4 base = (d.flags & kTextured) != 0u ? pick(d.diffuse, at0) : color;
    if ((d.flags & kAlphaTest) != 0u) {
        // Mip levels thin the holes out: keep their coverage.
        if (base.a < 0.35) discard;
    }
    p.alpha = base.a;
    if ((d.flags & kCharacter) != 0u) {
        vec4 sphere = pick(d.secondary, sphere_uv);
        float ink = (d.flags & kInk) != 0u ? sphere.a : 1.0;
        p.color = (d.flags & kSilhouette) != 0u ? vec3(0.0) : base.rgb * ink * body_tint(d, level_color);
        if ((d.flags & kHighlight) != 0u && (d.flags & kSilhouette) == 0u) p.shine = sphere.rgb;
        if ((d.flags & kSilhouette) != 0u) p.alpha = 1.0;
        p.alpha *= 1.0 - float(d.flags >> 24) / 255.0;  // character_fade
        return p;
    }
    if ((d.flags & kBuildingLight) != 0u) {
        p.color = base.rgb * color.r * d.tint.rgb * building_light(world.y * 0.02, 0);
        if ((d.flags & kWindowMap) != 0u) {
            vec2 at = (d.flags & kWindowUv) != 0u ? sphere_uv : texcoord * 0.2;
            p.window = 1.0 - base.a;
            vec3 pane = pick(d.secondary, at).rgb * building_light(world.y * 0.01, 1);
            p.color = mix(pane, p.color, base.a);
            // At night a bright pane is a lit room.
            p.glow = p.window * S.ground_color.w * smoothstep(0.30, 0.75, luma(pane));
        }
        p.alpha = 1.0;
        return p;
    }
    if ((d.flags & kVertexTint) != 0u) base.rgb *= color.rgb;
    if ((d.flags & kWindowMap) != 0u) {
        vec4 pane = pick(d.secondary, texcoord * 0.2);
        p.window = 1.0 - base.a;
        p.glow = p.window * S.ground_color.w * smoothstep(0.30, 0.75, luma(pane.rgb));
        base = vec4(mix(pane.rgb, base.rgb, base.a), pane.a);
    }
    if ((d.flags & kVertexAlpha) != 0u) base.a *= color.a;
    p.color = base.rgb * d.tint.rgb;
    p.alpha = base.a * d.tint.a;
    return p;
}

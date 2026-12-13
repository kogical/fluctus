// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
// Kogical.LiquidGlass — rounded-rect glass material (Qt Quick host).
//
// Renders, in one pass:
//   * an outside-only soft drop shadow
//   * optional dual hairline border (light inner / dark outer)
//   * tinted glass body with a convex "lens" bezel
//   * angle-dependent specular rim lighting (key light + opposite fill light)
//   * refraction darkening band, top sheen and optional film grain
// Interactive layer: a pointer position + strength swings the key light towards the pointer
// and adds a soft light spot under it.
// When a backdrop texture is supplied (hasSource > 0.5) the body samples it with
// lens refraction, chromatic dispersion and saturation/brightness lift, giving true
// in-scene liquid glass. Without one, it renders as an overlay meant to sit on top
// of compositor blur (e.g. KWin blur-behind).
//
// The shading itself is generated from crates/liquidglass/shaders/optics.wgsl (the same source
// the KWin effect renders with) into liquidglass_core.glsl; CMake inlines it at the #include line
// below before qsb compiles this file. Change optics.wgsl, then run `just liquidglass qt-core`.

#version 440

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    vec2 itemSize;       // ShaderEffect size in logical px (glass + shadow extent)
    vec4 glassRect;      // glass rect inside the item (x, y, w, h) in logical px
    float radius;        // corner radius, logical px
    vec4 tint;           // straight-alpha RGBA
    float bezel;         // lens bezel width, px
    float refraction;    // max refraction displacement, px (backdrop mode)
    float dispersion;    // chromatic dispersion factor 0..1 (backdrop mode)
    float saturation;    // backdrop saturation multiplier (backdrop mode)
    float brightness;    // backdrop brightness multiplier (backdrop mode)
    float hasSource;     // > 0.5 when `source` holds the backdrop
    float sourceMargin;  // extra px captured around the glass in `source`
    float rimLight;      // specular rim intensity
    float rimWidth;      // specular rim falloff, px
    vec2 lightDir;       // direction towards the key light (screen space, y down)
    float edgeShade;     // refraction darkening inside the bezel
    float sheen;         // soft highlight on the lit half
    vec4 innerBorder;    // straight-alpha RGBA, drawn just inside the edge
    vec4 outerBorder;    // straight-alpha RGBA, drawn just outside the edge
    float borderWidth;   // hairline width, px
    float grain;         // film grain amount 0..1
    vec4 shadowColor;    // straight-alpha RGBA
    float shadowBlur;    // shadow softness, px
    vec2 shadowOffset;   // shadow offset, px
    float dpr;           // device pixel ratio for crisp anti-aliasing
    vec2 pointerPos;     // pointer in glass-local px
    float pointerStrength; // 0..1, animated in/out by the host
    float pointerLight;  // amount of pointer-driven lighting (spot + light swing)
    float magnify;       // whole-body magnification (backdrop mode)
    float edgeBend;      // steep extra bend at the rim (backdrop mode)
    float shimmerStrength; // 0..1 orbiting bezel specular sheen
    float shimmerPhase;    // 0..2pi angle in radians
    vec4 shimmerTint;      // straight-alpha RGBA
    float rippleProgress;  // 0..1 eased expansion progress (0 or >=1 = inactive)
    float rippleStrength;  // peak radial refraction displacement in px
    vec2 rippleOrigin;     // normalized 0..1 origin inside glassRect
    vec4 rippleTint;       // straight-alpha RGBA (subtle specular tint)
};

layout(binding = 1) uniform sampler2D source;

#include "liquidglass_core.glsl"

void main() {
    LgParams P;
    P.glass_rect = glassRect;
    P.radius = radius;
    P.bezel = bezel;
    P.refraction = refraction;
    P.dispersion = dispersion;
    P.magnify = magnify;
    P.edge_bend = edgeBend;
    P.saturation = saturation;
    P.brightness = brightness;
    P.tint = tint;
    P.rim_light = rimLight;
    P.rim_width = rimWidth;
    P.light_dir = lightDir;
    P.edge_shade = edgeShade;
    P.sheen = sheen;
    P.inner_border = innerBorder;
    P.outer_border = outerBorder;
    P.border_width = borderWidth;
    P.grain = grain;
    P.shadow_color = shadowColor;
    P.shadow_blur = shadowBlur;
    P.shadow_offset = shadowOffset;
    P.px = 1.0 / max(dpr, 1.0);
    P.pointer_pos = pointerPos;
    P.pointer_strength = pointerStrength;
    P.pointer_light = pointerLight;
    P.pointer_bulge = 0.0; // in-app backdrops are static previews; the compositor adds the bulge
    P.pointer_radius = 1.0;
    P.white = vec3(1.0);
    P.shimmer_strength = shimmerStrength;
    P.shimmer_phase = shimmerPhase;
    P.shimmer_tint = shimmerTint;
    P.ripple_progress = rippleProgress;
    P.ripple_strength = rippleStrength;
    P.ripple_origin = rippleOrigin;
    P.ripple_tint = rippleTint;

    vec2 p = qt_TexCoord0 * itemSize;
    LgGeom g = compute_geometry(p, P);

    vec4 body;
    if (hasSource > 0.5) {
        vec2 texSize = glassRect.zw + vec2(2.0 * sourceMargin);
        vec2 gp = p - glassRect.xy + vec2(sourceMargin);
        vec2 base = gp / texSize;
        vec2 o = refraction_offset(g, p, P) / texSize;
        vec2 d = dispersion_offset(g, p, P) / texSize;
        // 5-tap spectral Cauchy dispersion (n_B > n_G > n_R): blue refracts further than red.
        vec3 rgb;
        if (dot(d * texSize, d * texSize) > 0.01) {
            rgb = cauchy_blend(
                texture(source, base + o - d).rgb,
                texture(source, base + o - d * 0.5).rgb,
                texture(source, base + o).rgb,
                texture(source, base + o + d * 0.5).rgb,
                texture(source, base + o + d).rgb);
        } else {
            rgb = texture(source, base + o).rgb;
        }
        vec3 bg = clamp(grade_bg(rgb, P), 0.0, 1.0);
        body = vec4(mix(bg, tint.rgb, tint.a), 1.0);
    } else {
        body = vec4(tint.rgb * tint.a, tint.a);
    }

    fragColor = shade_glass(body, g, p, gl_FragCoord.xy, P) * qt_Opacity;
}

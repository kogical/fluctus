// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Apple-accurate Liquid Glass shader for crates/liquidglass (KWin effect, wgpu, glow).
// The glass math lives in optics.wgsl, which build.rs splices in at the directive below; naga
// then emits WGSL, GLSL 330 core and GLSL ES 3.00 at build time.

// #include "optics.wgsl"

struct GlassUniforms {
    projection: mat4x4<f32>,
    glass_rect: vec4<f32>,     // (x, y, w, h) in capture-local device px (y down)
    uv_rect: vec4<f32>,        // sub-rect (u0, v0, u1, v1) in backdrop texture
    uv_clamp: vec4<f32>,       // (u_min, v_min, u_max, v_max)
    tint: vec4<f32>,           // straight-alpha RGBA (already color-space mapped)
    inner_border: vec4<f32>,   // straight-alpha RGBA
    outer_border: vec4<f32>,   // straight-alpha RGBA
    shadow_color: vec4<f32>,   // straight-alpha RGBA
    tex_and_blur: vec4<f32>,   // (tex_w, tex_h, blur_half_x, blur_half_y); blur half-pixels unused since the full-res upsample
    optics_a: vec4<f32>,       // (radius, bezel, refraction, dispersion)
    optics_b: vec4<f32>,       // (magnify, edge_bend, saturation, brightness)
    rim_params: vec4<f32>,     // (rim_light, rim_width, light_dir_x, light_dir_y)
    surface_a: vec4<f32>,      // (edge_shade, sheen, border_width, grain)
    shadow_a: vec4<f32>,       // (shadow_blur, shadow_off_x, shadow_off_y, px)
    pointer_a: vec4<f32>,      // (pointer_x, pointer_y, pointer_strength, pointer_light)
    pointer_b: vec4<f32>,      // (pointer_bulge, pointer_radius, opacity, use_blur)
    misc: vec4<f32>,           // (blur_offset, y_bottom_up, premult_out, _pad)
    white_ref: vec4<f32>,      // (white.r, white.g, white.b, _pad)
    shimmer_params: vec4<f32>, // (shimmer_strength, shimmer_phase, _pad, _pad)
    shimmer_tint: vec4<f32>,   // straight-alpha RGBA
    ripple_params: vec4<f32>,  // (ripple_progress, ripple_strength, origin_x, origin_y)
    ripple_tint: vec4<f32>,    // straight-alpha RGBA
};

@group(0) @binding(0) var<uniform> u: GlassUniforms;
@group(0) @binding(1) var sharp_tex: texture_2d<f32>;
@group(0) @binding(2) var sharp_samp: sampler;
@group(0) @binding(3) var blur_tex: texture_2d<f32>;
@group(0) @binding(4) var blur_samp: sampler;

struct VsIn {
    @location(0) pos: vec2<f32>,
};

struct VsOut {
    @builtin(position) clip_pos: vec4<f32>,
    @location(0) local_pos: vec2<f32>,
};

@vertex
fn vs_main(in: VsIn) -> VsOut {
    var out: VsOut;
    out.clip_pos = u.projection * vec4<f32>(in.pos, 0.0, 1.0);
    out.local_pos = in.pos;
    return out;
}

fn to_uv(p: vec2<f32>) -> vec2<f32> {
    let nx = p.x / max(u.tex_and_blur.x, 1.0);
    var ny = p.y / max(u.tex_and_blur.y, 1.0);
    if (u.misc.y > 0.5) {
        ny = 1.0 - ny;
    }
    let uv = vec2<f32>(
        mix(u.uv_rect.x, u.uv_rect.z, nx),
        mix(u.uv_rect.y, u.uv_rect.w, ny),
    );
    return clamp(uv, u.uv_clamp.xy, u.uv_clamp.zw);
}

// The host's blur chain ends with a full-resolution Kawase upsample, so the blurred backdrop is a
// single tap here. Every lookup uses level 0 explicitly: they sit in non-uniform control flow,
// where implicit derivatives are undefined.
fn sample_backdrop_blur(p: vec2<f32>) -> vec4<f32> {
    let uv = to_uv(p);
    if (u.pointer_b.w < 0.5) {
        return textureSampleLevel(sharp_tex, sharp_samp, uv, 0.0);
    }
    return textureSampleLevel(blur_tex, blur_samp, uv, 0.0);
}

fn sample_backdrop(p: vec2<f32>, clarity: f32) -> vec4<f32> {
    let blurred = sample_backdrop_blur(p);
    if (u.pointer_b.w < 0.5 || clarity <= 0.001) {
        return blurred;
    }
    let sharp = textureSampleLevel(sharp_tex, sharp_samp, to_uv(p), 0.0);
    return mix(blurred, sharp, clarity);
}

fn unpack_params() -> LgParams {
    var lg: LgParams;
    lg.glass_rect = u.glass_rect;
    lg.radius = u.optics_a.x;
    lg.bezel = u.optics_a.y;
    lg.refraction = u.optics_a.z;
    lg.dispersion = u.optics_a.w;
    lg.magnify = u.optics_b.x;
    lg.edge_bend = u.optics_b.y;
    lg.saturation = u.optics_b.z;
    lg.brightness = u.optics_b.w;
    lg.tint = u.tint;
    lg.rim_light = u.rim_params.x;
    lg.rim_width = u.rim_params.y;
    lg.light_dir = u.rim_params.zw;
    lg.edge_shade = u.surface_a.x;
    lg.sheen = u.surface_a.y;
    lg.inner_border = u.inner_border;
    lg.outer_border = u.outer_border;
    lg.border_width = u.surface_a.z;
    lg.grain = u.surface_a.w;
    lg.shadow_color = u.shadow_color;
    lg.shadow_blur = u.shadow_a.x;
    lg.shadow_offset = u.shadow_a.yz;
    lg.px = u.shadow_a.w;
    lg.pointer_pos = u.pointer_a.xy;
    lg.pointer_strength = u.pointer_a.z;
    lg.pointer_light = u.pointer_a.w;
    lg.pointer_bulge = u.pointer_b.x;
    lg.pointer_radius = u.pointer_b.y;
    lg.white = u.white_ref.xyz;
    lg.shimmer_strength = u.shimmer_params.x;
    lg.shimmer_phase = u.shimmer_params.y;
    lg.shimmer_tint = u.shimmer_tint;
    lg.ripple_progress = u.ripple_params.x;
    lg.ripple_strength = u.ripple_params.y;
    lg.ripple_origin = u.ripple_params.zw;
    lg.ripple_tint = u.ripple_tint;
    return lg;
}

@fragment
fn fs_main(in: VsOut) -> @location(0) vec4<f32> {
    let lg = unpack_params();
    let p = in.local_pos;
    let g = compute_geometry(p, lg);

    var glass = vec4<f32>(0.0);
    if (g.inside > 0.0) {
        let lens_o = lens_offset(g, p, lg);
        let o = dome_offset(g, lg) + lens_o;
        let d = lens_o * lg.dispersion;
        let clarity = rim_clarity(g);

        var rgb: vec3<f32>;
        if (dot(d, d) > 0.01) {
            rgb = cauchy_blend(
                sample_backdrop(p + o - d, clarity).rgb,
                sample_backdrop(p + o - d * 0.5, clarity).rgb,
                sample_backdrop(p + o, clarity).rgb,
                sample_backdrop(p + o + d * 0.5, clarity).rgb,
                sample_backdrop(p + o + d, clarity).rgb,
            );
        } else {
            rgb = sample_backdrop(p + o, clarity).rgb;
        }
        let bg = grade_bg(rgb, lg);
        glass = vec4<f32>(mix(bg, lg.tint.rgb, lg.tint.a), 1.0);
    }

    var final_c = shade_glass(glass, g, p, in.clip_pos.xy, lg) * u.pointer_b.z;
    if (u.misc.z < 0.5 && final_c.a > 1e-4) {
        final_c = vec4<f32>(final_c.rgb / final_c.a, final_c.a);
    }
    return final_c;
}

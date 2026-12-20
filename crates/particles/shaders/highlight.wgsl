// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Pick-mode hover highlight shader for "click on the element you want to ignore"
// (WGSL -> SPIR-V / GLSL 330 / GLES 300).

struct FrameUniforms {
    projection: mat4x4<f32>,
    // xyz = HDR reference white, w = elapsed time in seconds
    reference_white_time: vec4<f32>,
    // xy = cursor logical pos, z = display scale, w = global opacity
    cursor_scale_opacity: vec4<f32>,
    mask_meta: vec4<f32>,
    mask_rects: array<vec4<f32>, 24>,
    mask_radii: array<vec4<f32>, 6>,
};

@group(0) @binding(0)
var<uniform> u: FrameUniforms;

struct VsIn {
    // xy = logical screen pos, zw = local position relative to box center (logical px)
    @location(0) pos_local: vec4<f32>,
    // xy = box half-extents (logical px), z = corner radius (logical px), w = 1 if already ignored
    @location(1) box_params: vec4<f32>,
};

struct VsOut {
    @builtin(position) clip_pos: vec4<f32>,
    @location(0) local: vec2<f32>,
    @location(1) box_params: vec4<f32>,
};

@vertex
fn vs_main(in: VsIn) -> VsOut {
    var out: VsOut;
    out.clip_pos = u.projection * vec4<f32>(in.pos_local.xy, 0.0, 1.0);
    out.local = in.pos_local.zw;
    out.box_params = in.box_params;
    return out;
}

fn sd_rounded_box(p: vec2<f32>, half_size: vec2<f32>, radius: f32) -> f32 {
    let r = min(radius, min(half_size.x, half_size.y));
    let q = abs(p) - (half_size - vec2<f32>(r));
    return length(max(q, vec2<f32>(0.0))) + min(max(q.x, q.y), 0.0) - r;
}

@fragment
fn fs_main(in: VsOut) -> @location(0) vec4<f32> {
    let d = sd_rounded_box(in.local, in.box_params.xy, in.box_params.z);
    let already_ignored = in.box_params.w;

    // Subtle pulsing border: coral-red when clicking will ignore, mint-teal when clicking will restore.
    let pulse = 0.78 + 0.22 * sin(u.reference_white_time.w * 5.0);
    let stroke_half = 1.6;
    let border = 1.0 - smoothstep(stroke_half - 0.75, stroke_half + 0.75, abs(d));
    let fill = (1.0 - smoothstep(-0.75, 0.75, d)) * 0.14;

    let ignore_col = vec3<f32>(1.0, 0.36, 0.34);
    let restore_col = vec3<f32>(0.28, 0.88, 0.62);
    let rgb = mix(ignore_col, restore_col, already_ignored);

    let alpha = clamp((border * 0.92 * pulse + fill) * u.cursor_scale_opacity.w, 0.0, 1.0);
    if alpha < 0.002 {
        discard;
    }

    let lit = rgb * u.reference_white_time.xyz;
    return vec4<f32>(lit * alpha, alpha);
}

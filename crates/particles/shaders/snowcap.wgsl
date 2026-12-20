// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Procedural 3D-shaded snow accumulation cap shader (WGSL -> SPIR-V / GLSL 330 / GLES 300).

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
    // xy = logical screen pos, z = normalized u along ledge, w = v (0 = bottom lip, 1 = snow crest)
    @location(0) pos_uv: vec4<f32>,
    // x = local snow thickness (logical px), y = world x (logical px), z = end taper (0..1), w = water fraction (0..1, reserved for melt)
    @location(1) metrics: vec4<f32>,
};

struct VsOut {
    @builtin(position) clip_pos: vec4<f32>,
    @location(0) world_pos: vec2<f32>,
    @location(1) uv: vec2<f32>,
    @location(2) metrics: vec4<f32>,
};

@vertex
fn vs_main(in: VsIn) -> VsOut {
    var out: VsOut;
    out.clip_pos = u.projection * vec4<f32>(in.pos_uv.xy, 0.0, 1.0);
    out.world_pos = in.pos_uv.xy;
    out.uv = in.pos_uv.zw;
    out.metrics = in.metrics;
    return out;
}

fn hash21(p: vec2<f32>) -> f32 {
    let q = fract(p * vec2<f32>(123.34, 456.21));
    let d = dot(q, q + 45.32);
    return fract(d * (q.x + q.y));
}

@fragment
fn fs_main(in: VsOut) -> @location(0) vec4<f32> {
    let v = in.uv.y;
    let thickness = in.metrics.x;
    let end_taper = in.metrics.z;
    let melt = clamp(in.metrics.w, 0.0, 1.0);

    if thickness < 0.12 || end_taper < 0.01 {
        discard;
    }

    // Crisp anti-aliased top crest and gentle overhanging lip hugging the window/widget border.
    let aa = clamp(1.15 / max(thickness + 2.0, 2.0), 0.025, 0.35);
    let top_mask = 1.0 - smoothstep(1.0 - aa * 1.4, 1.0, v);
    let bottom_mask = smoothstep(0.0, aa * 1.1, v);
    let presence = smoothstep(0.12, 1.4, thickness) * end_taper;
    let silhouette = top_mask * bottom_mask * presence;

    // Natural soft powdered-snow shading:
    // Subtle cool-grey ambient occlusion right at the base lip so it reads crisply on both
    // light and dark titlebars without looking artificially blue.
    let contact_col = vec3<f32>(0.78, 0.83, 0.90);
    let shadow_col = vec3<f32>(0.90, 0.93, 0.97);
    let body_col = vec3<f32>(0.97, 0.985, 1.0);
    let crest_col = vec3<f32>(1.0, 1.0, 1.0);

    let contact_band = smoothstep(0.0, 0.16, v);
    let shadow_band = smoothstep(0.14, 0.45, v);
    let crest_band = smoothstep(0.60, 0.92, v);
    var rgb = mix(contact_col, shadow_col, contact_band);
    rgb = mix(rgb, body_col, shadow_band);
    rgb = mix(rgb, crest_col, crest_band * 0.9);

    // Subtle crystalline sparkle glints across the upper snow crust, boosted near the cursor.
    let cell = floor(in.world_pos * 0.45);
    let n = hash21(cell);
    let cursor_dist = length(in.world_pos - u.cursor_scale_opacity.xy);
    let cursor_boost = exp(-cursor_dist * cursor_dist / (110.0 * 110.0));
    let shimmer = 0.5 + 0.5 * sin(u.reference_white_time.w * 2.2 + n * 62.83 + cursor_dist * 0.04);
    let sparkle = smoothstep(0.955, 0.995, n) * shimmer * smoothstep(0.35, 0.85, v) * (0.25 + 0.75 * cursor_boost);
    rgb = rgb + vec3<f32>(0.18, 0.20, 0.24) * sparkle;

    // Future melt hint: slightly cooler and more translucent when wet.
    let wet_alpha = mix(0.96, 0.55, melt);
    let alpha = clamp(silhouette * wet_alpha * u.cursor_scale_opacity.w, 0.0, 1.0);
    if alpha < 0.002 {
        discard;
    }

    let lit = rgb * u.reference_white_time.xyz;
    return vec4<f32>(lit * alpha, alpha);
}

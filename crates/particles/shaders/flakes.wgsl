// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Procedural instanced snowflake & powder-puff shader (WGSL -> SPIR-V / GLSL 330 / GLES 300).

struct FrameUniforms {
    projection: mat4x4<f32>,
    // xyz = HDR reference white, w = elapsed time in seconds
    reference_white_time: vec4<f32>,
    // xy = cursor logical pos, z = display scale, w = global opacity
    cursor_scale_opacity: vec4<f32>,
    // x = active desktop-widget cutout mask count (0 for unmasked passes)
    mask_meta: vec4<f32>,
    // Desktop-widget rounded-rect cutouts: xy = logical center, zw = half-size
    mask_rects: array<vec4<f32>, 24>,
    // Corner radii packed 4 per vec4
    mask_radii: array<vec4<f32>, 6>,
};

@group(0) @binding(0)
var<uniform> u: FrameUniforms;

struct VsIn {
    @location(0) corner: vec2<f32>,
    // xy = logical position, z = radius (logical px), w = rotation (rad)
    @location(1) pos_radius_rot: vec4<f32>,
    // x = depth (0..1), y = alpha (0..1), z = seed (0..1), w = kind (0 = flake, 1 = puff)
    @location(2) style: vec4<f32>,
};

struct VsOut {
    @builtin(position) clip_pos: vec4<f32>,
    @location(0) local: vec2<f32>,
    @location(1) style: vec4<f32>,
    @location(2) world_pos: vec2<f32>,
};

@vertex
fn vs_main(in: VsIn) -> VsOut {
    let angle = in.pos_radius_rot.w;
    let c = cos(angle);
    let s = sin(angle);
    let rotated = vec2<f32>(
        in.corner.x * c - in.corner.y * s,
        in.corner.x * s + in.corner.y * c,
    );
    let world = in.pos_radius_rot.xy + rotated * in.pos_radius_rot.z;

    var out: VsOut;
    out.clip_pos = u.projection * vec4<f32>(world, 0.0, 1.0);
    out.local = in.corner;
    out.style = in.style;
    out.world_pos = world;
    return out;
}

fn sd_rounded_box(p: vec2<f32>, half_size: vec2<f32>, radius: f32) -> f32 {
    let r = min(radius, min(half_size.x, half_size.y));
    let q = abs(p) - (half_size - vec2<f32>(r));
    return length(max(q, vec2<f32>(0.0))) + min(max(q.x, q.y), 0.0) - r;
}

@fragment
fn fs_main(in: VsOut) -> @location(0) vec4<f32> {
    let p = in.local;
    let r = length(p);
    if r > 1.0 {
        discard;
    }

    // Soft anti-aliased cutout behind desktop widget cards so flakes pass seamlessly behind them.
    let mask_count = u32(u.mask_meta.x + 0.5);
    var visibility = 1.0;
    for (var i: u32 = 0u; i < 24u; i = i + 1u) {
        if i >= mask_count {
            break;
        }
        let rect = u.mask_rects[i];
        let rad_vec = u.mask_radii[i / 4u];
        let lane = i % 4u;
        var rad = rad_vec.x;
        if lane == 1u {
            rad = rad_vec.y;
        } else if lane == 2u {
            rad = rad_vec.z;
        } else if lane == 3u {
            rad = rad_vec.w;
        }
        let d = sd_rounded_box(in.world_pos - rect.xy, rect.zw, rad);
        visibility = min(visibility, smoothstep(-0.5, 0.8, d));
        if visibility < 0.002 {
            discard;
        }
    }

    let depth = clamp(in.style.x, 0.0, 1.0);
    let base_alpha = in.style.y;
    let seed = in.style.z;
    let is_puff = in.style.w;
    let time = u.reference_white_time.w;

    // Soft radial bokeh base: distant flakes are dreamier, closer flakes crisper.
    let inner_soft = mix(0.18, 0.42, depth);
    let bokeh = 1.0 - smoothstep(inner_soft, 1.0, r);

    // Subtle organic 6-fold snow crystal modulation on larger foreground flakes.
    let theta = atan2(p.y, p.x);
    let arms = pow(max(0.0, cos(theta * 3.0)), 4.0);
    let branches = 0.5 + 0.5 * cos(r * 13.0 - 1.2);
    let crystal_radius = mix(0.68, 0.96, arms * (0.55 + 0.45 * branches));
    let crystal_mask = 1.0 - smoothstep(crystal_radius - 0.24, crystal_radius + 0.04, r);
    let core_glow = exp(-r * r * 5.2);

    let crystal_mix = smoothstep(0.45, 0.95, depth) * (1.0 - is_puff) * 0.58;
    let shape = mix(bokeh, max(crystal_mask * 0.85, core_glow * 0.95), crystal_mix);

    // Subtle sparkle glint on a fraction of tumbling foreground flakes.
    let glint_phase = sin(time * (2.6 + seed * 3.2) + seed * 47.0);
    let glint = smoothstep(0.92, 1.0, glint_phase) * smoothstep(0.55, 1.0, depth) * (1.0 - is_puff);

    // Cool-white snow palette: distant flakes slightly cooler blue-white, close flakes crisp warm-white.
    let cool_tint = vec3<f32>(0.88, 0.94, 1.0);
    let crisp_white = vec3<f32>(0.99, 0.995, 1.0);
    let rgb = mix(cool_tint, crisp_white, depth * 0.75 + core_glow * 0.25) + vec3<f32>(0.16) * glint;

    let alpha = clamp(shape * base_alpha * visibility * u.cursor_scale_opacity.w, 0.0, 1.0);
    if alpha < 0.002 {
        discard;
    }

    let lit = rgb * u.reference_white_time.xyz;
    return vec4<f32>(lit * alpha, alpha);
}

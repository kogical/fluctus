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
    // x = active desktop-widget cutout mask count (0 for unmasked passes),
    // y = seconds since the instances were simulated
    mask_meta: vec4<f32>,
    // Desktop-widget rounded-rect cutouts: xy = logical center, zw = half-size
    mask_rects: array<vec4<f32>, 24>,
    // Corner radii packed 4 per vec4; glass cards store -1 - radius
    mask_radii: array<vec4<f32>, 6>,
};

@group(0) @binding(0)
var<uniform> u: FrameUniforms;

struct VsIn {
    @location(0) corner: vec2<f32>,
    // xy = logical position, z = radius (logical px), w = rotation (rad)
    @location(1) pos_radius_rot: vec4<f32>,
    // xy = velocity (logical px/s), z = spin (rad/s), w = alpha (0..1)
    @location(2) motion: vec4<f32>,
    // x = depth (0..1), y = seed (0..1), z = kind (0 = flake, 1 = powder, 2 = clump)
    @location(3) style: vec4<f32>,
};

struct VsOut {
    @builtin(position) clip_pos: vec4<f32>,
    @location(0) local: vec2<f32>,
    // x = depth, y = seed, z = kind, w = alpha
    @location(1) @interpolate(flat) style: vec4<f32>,
    @location(2) world_pos: vec2<f32>,
    // x = one device pixel in local units, y = light direction angle in local space,
    // z = how much of the crystal shape is resolvable at this size,
    // w = quad size in flake radii (above 1 near glass, to leave room for the blur)
    @location(3) @interpolate(flat) shade: vec4<f32>,
};

// How far glass cards spread the light of a flake behind them (logical px).
const FROST: f32 = 5.0;

fn mask_radius(i: u32) -> f32 {
    let packed = u.mask_radii[i / 4u];
    let lane = i % 4u;
    if lane == 0u {
        return packed.x;
    } else if lane == 1u {
        return packed.y;
    } else if lane == 2u {
        return packed.z;
    }
    return packed.w;
}

fn sd_rounded_box(p: vec2<f32>, half_size: vec2<f32>, radius: f32) -> f32 {
    let r = min(radius, min(half_size.x, half_size.y));
    let q = abs(p) - (half_size - vec2<f32>(r));
    return length(max(q, vec2<f32>(0.0))) + min(max(q.x, q.y), 0.0) - r;
}

@vertex
fn vs_main(in: VsIn) -> VsOut {
    let lag = u.mask_meta.y;
    let center = in.pos_radius_rot.xy + in.motion.xy * lag;
    let angle = in.pos_radius_rot.w + in.motion.z * lag;
    let radius = in.pos_radius_rot.z;
    let c = cos(angle);
    let s = sin(angle);
    let rotated = vec2<f32>(
        in.corner.x * c - in.corner.y * s,
        in.corner.x * s + in.corner.y * c,
    );
    var spread = 1.0;
    let mask_count = u32(u.mask_meta.x + 0.5);
    for (var i: u32 = 0u; i < 24u; i = i + 1u) {
        if i >= mask_count {
            break;
        }
        let rad = mask_radius(i);
        let rect = u.mask_rects[i];
        if rad < 0.0 && sd_rounded_box(center - rect.xy, rect.zw, -1.0 - rad) < radius + FROST {
            spread = (radius + FROST) / max(radius, 0.1);
        }
    }
    let world = center + rotated * radius * spread;
    let radius_px = radius * u.cursor_scale_opacity.z;

    var out: VsOut;
    out.clip_pos = u.projection * vec4<f32>(world, 0.0, 1.0);
    out.local = in.corner * spread;
    out.style = vec4<f32>(in.style.xyz, in.motion.w);
    out.world_pos = world;
    out.shade = vec4<f32>(1.0 / max(radius_px, 0.5), angle, smoothstep(4.0, 6.2, radius_px), spread);
    return out;
}

@fragment
fn fs_main(in: VsOut) -> @location(0) vec4<f32> {
    let p = in.local;
    let r = length(p);
    if r > in.shade.w {
        discard;
    }

    // Soft anti-aliased cutout behind desktop widget cards so flakes pass seamlessly behind them.
    let mask_count = u32(u.mask_meta.x + 0.5);
    var visibility = 1.0;
    var frosted = 0.0;
    for (var i: u32 = 0u; i < 24u; i = i + 1u) {
        if i >= mask_count {
            break;
        }
        let rect = u.mask_rects[i];
        let rad = mask_radius(i);
        let d = sd_rounded_box(in.world_pos - rect.xy, rect.zw, select(rad, -1.0 - rad, rad < 0.0));
        visibility = min(visibility, smoothstep(-0.5, 0.8, d));
        if rad < 0.0 {
            frosted = max(frosted, 1.0 - smoothstep(-3.0, -0.5, d));
        }
    }
    // Glass widgets blur the wallpaper themselves and never see the snow, so blur it here.
    if frosted > 0.0 {
        let t = r / in.shade.w;
        let falloff = 1.0 - t * t;
        // The same light over a larger area.
        let glow = 1.7 * falloff * falloff / (in.shade.w * in.shade.w);
        let alpha = clamp(glow * in.style.w * frosted * u.cursor_scale_opacity.w, 0.0, 0.5);
        return vec4<f32>(vec3<f32>(0.93, 0.96, 1.0) * u.reference_white_time.xyz * alpha, alpha);
    }
    if r > 1.0 || visibility < 0.002 {
        discard;
    }

    let depth = in.style.x;
    let seed = in.style.y;
    let kind = in.style.z;
    let base_alpha = in.style.w;
    let px = in.shade.x;

    var shape = 0.0;
    var rgb = mix(vec3<f32>(0.88, 0.935, 1.0), vec3<f32>(0.985, 0.993, 1.0), depth);
    if kind > 1.5 {
        // Clump: an uneven lump of packed snow, lit from above.
        let theta = atan2(p.y, p.x);
        let outline = 0.78
            + 0.07 * sin(theta * 2.0 + seed * 40.0)
            + 0.035 * sin(theta * 5.0 - seed * 71.0);
        shape = 1.0 - smoothstep(outline - px * 1.4 - 0.1, outline + px * 0.6, r);
        let up = p.x * sin(in.shade.y) + p.y * cos(in.shade.y);
        rgb = mix(vec3<f32>(1.0), vec3<f32>(0.80, 0.86, 0.94), smoothstep(-0.35, 0.8, up));
    } else if kind > 0.5 {
        // Powder: a shapeless wisp.
        let falloff = 1.0 - r * r;
        shape = falloff * falloff;
    } else {
        // Flake: a soft speck, with six slender arms once it's big enough to see them.
        let falloff = 1.0 - r * r;
        let speck = falloff * falloff * mix(0.9, 1.15, depth);
        shape = speck;
        if in.shade.z > 0.0 {
            // Fold the plane into one sixth, then measure the distance to an arm and its barbs.
            let sector = 1.0471976;
            let theta = atan2(p.y, p.x);
            let folded = abs(theta - sector * round(theta / sector));
            let q = vec2<f32>(cos(folded), sin(folded)) * r;
            let arm = q.y + max(q.x - 0.94, 0.0) * 4.0;
            let barb_at = mix(0.42, 0.62, seed);
            let along = q.x - barb_at - q.y * 0.58;
            let barb = abs(along) * 0.86 + max(q.y - mix(0.18, 0.30, seed), 0.0) * 4.0;
            let line = min(arm, barb);
            let width = 0.03 + px * 0.2;
            let star = 1.0 - smoothstep(width, width + px * 1.5, line);
            let halo = falloff * falloff * 0.5;
            shape = mix(speck, max(star * (0.95 - 0.45 * r), halo), in.shade.z);
        }
    }

    let alpha = clamp(shape * base_alpha * visibility * u.cursor_scale_opacity.w, 0.0, 1.0);
    if alpha < 0.002 {
        discard;
    }

    let lit = rgb * u.reference_white_time.xyz;
    return vec4<f32>(lit * alpha, alpha);
}

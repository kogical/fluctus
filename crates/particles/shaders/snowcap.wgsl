// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Settled snow: powdery crest, drooping lip and soft daylight shading (WGSL -> SPIR-V / GLSL 330 / GLES 300).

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
    // x = logical x, y = logical y of the ledge, z = snow height (px), w = x along the ledge
    @location(0) column: vec4<f32>,
    // x = crest slope (px/px), y = per-surface noise offset
    @location(1) shape: vec2<f32>,
    @builtin(vertex_index) index: u32,
};

struct VsOut {
    @builtin(position) clip_pos: vec4<f32>,
    // x = px along the ledge, y = px above the ledge
    @location(0) pos: vec2<f32>,
    // x = snow height, y = crest slope, z = per-surface noise offset
    @location(1) snow: vec3<f32>,
};

// Room above the crest for its powdery edge, and below the ledge for the drooping lip.
const CREST_PAD: f32 = 2.5;
const LIP_PAD: f32 = 4.0;

@vertex
fn vs_main(in: VsIn) -> VsOut {
    let height = in.column.z;
    // Bare ledge collapses to a zero-area strip.
    let present = step(0.05, height);
    var above = -LIP_PAD * present;
    if (in.index & 1u) == 1u {
        above = (height + CREST_PAD) * present;
    }
    var out: VsOut;
    out.clip_pos = u.projection * vec4<f32>(in.column.x, in.column.y - above, 0.0, 1.0);
    out.pos = vec2<f32>(in.column.w, above);
    out.snow = vec3<f32>(height, in.shape.x, in.shape.y);
    return out;
}

fn hash21(p: vec2<f32>) -> f32 {
    var q = fract(vec3<f32>(p.xyx) * 0.1031);
    q = q + dot(q, q.yzx + 33.33);
    return fract((q.x + q.y) * q.z);
}

fn noise(p: vec2<f32>) -> f32 {
    let i = floor(p);
    let f = fract(p);
    let s = f * f * (3.0 - 2.0 * f);
    let top = mix(hash21(i), hash21(i + vec2<f32>(1.0, 0.0)), s.x);
    let bottom = mix(hash21(i + vec2<f32>(0.0, 1.0)), hash21(i + vec2<f32>(1.0, 1.0)), s.x);
    return mix(top, bottom, s.y);
}

@fragment
fn fs_main(in: VsOut) -> @location(0) vec4<f32> {
    let height = in.snow.x;
    let slope = in.snow.y;
    // Texture is anchored to the ledge, so it travels with the window.
    let at = vec2<f32>(in.pos.x + in.snow.z, in.pos.y);
    let edge = 0.6 / u.cursor_scale_opacity.z;

    // Loose grains break up the crest; the lip droops unevenly over the edge below.
    let grain = noise(vec2<f32>(at.x * 0.42, in.snow.z)) * 0.65
        + noise(vec2<f32>(at.x * 1.1, in.snow.z + 9.0)) * 0.35;
    let crest = height + (grain - 0.5) * min(height * 0.5, 2.6);
    let droop = noise(vec2<f32>(at.x * 0.085, in.snow.z + 21.0));
    let lip = min(height * 0.3, 0.6 + 2.8 * droop * droop);
    let below_crest = crest - in.pos.y;
    let body = smoothstep(-edge, edge, below_crest)
        * smoothstep(-edge, edge, in.pos.y + lip)
        * smoothstep(0.08, 0.9, height);
    if body < 0.003 {
        discard;
    }

    // Daylight from the upper left: the crest catches it, lee slopes and the base turn blue-grey.
    let facing = clamp(0.62 + slope * 0.55, 0.0, 1.0);
    // Shade by the drift itself, not its grainy outline, which would show as vertical streaks.
    let inside = max(height - in.pos.y, 0.0);
    let depth = clamp(inside / max(height + 2.0, 3.0), 0.0, 1.0);
    let rim = 1.0 - smoothstep(0.0, 3.6, inside);
    let mottle = noise(at * vec2<f32>(0.16, 0.24)) * 0.6 + noise(at * 0.7) * 0.4;
    let light = 0.80 * (1.0 - depth * 0.62) + 0.20 * facing + rim * 0.34 * (0.35 + 0.65 * facing)
        + (mottle - 0.5) * 0.16;
    let shade = vec3<f32>(0.70, 0.775, 0.875);
    let sunlit = vec3<f32>(0.995, 0.998, 1.0);
    var rgb = mix(shade, sunlit, clamp(light, 0.0, 1.0));

    // A few ice crystals that glint slowly.
    let cell = floor(at * 0.5);
    let pick = hash21(cell);
    let glint = smoothstep(0.985, 1.0, pick)
        * pow(0.5 + 0.5 * sin(u.reference_white_time.w * 0.9 + pick * 4000.0), 6.0);
    rgb = min(rgb + vec3<f32>(0.22) * glint, vec3<f32>(1.0));

    let alpha = clamp(body * 0.985 * u.cursor_scale_opacity.w, 0.0, 1.0);
    let lit = rgb * u.reference_white_time.xyz;
    return vec4<f32>(lit * alpha, alpha);
}

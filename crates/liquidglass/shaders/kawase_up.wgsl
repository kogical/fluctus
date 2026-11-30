// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Dual Kawase blur upsample pass (naga emits WGSL, GLSL 330 core and GLSL ES 3.00).

// #include "kawase_common.wgsl"

@fragment
fn fs_main(in: VsOut) -> @location(0) vec4<f32> {
    let h = u.halfpixel * u.offset;
    let uv = in.uv;
    var sum = textureSample(src_tex, src_samp, uv + vec2<f32>(-h.x * 2.0, 0.0));
    sum += textureSample(src_tex, src_samp, uv + vec2<f32>(-h.x, h.y)) * 2.0;
    sum += textureSample(src_tex, src_samp, uv + vec2<f32>(0.0, h.y * 2.0));
    sum += textureSample(src_tex, src_samp, uv + vec2<f32>(h.x, h.y)) * 2.0;
    sum += textureSample(src_tex, src_samp, uv + vec2<f32>(h.x * 2.0, 0.0));
    sum += textureSample(src_tex, src_samp, uv + vec2<f32>(h.x, -h.y)) * 2.0;
    sum += textureSample(src_tex, src_samp, uv + vec2<f32>(0.0, -h.y * 2.0));
    sum += textureSample(src_tex, src_samp, uv + vec2<f32>(-h.x, -h.y)) * 2.0;
    return sum / 12.0;
}

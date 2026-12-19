// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Liquid Glass optical core: the one copy of the glass math, shared by both hosts.
//   - crates/liquidglass: `build.rs` splices this file into `liquidglass.wgsl` (KWin, wgpu, glow).
//   - libs/liquidglass-qml:   `build.rs` lowers it with naga to GLSL and the result is committed as
//     `libs/liquidglass-qml/shaders/liquidglass_core.glsl` (Qt Quick). Regenerate it with
//     `just liquidglass qt-core`; `cargo test` fails while the committed copy is stale.
//
// Pure functions only: no bindings, no entry points. Hosts fill `LgParams` from their uniforms.
// Avoid identifiers that end in a digit or are GLSL keywords: naga renames those in its GLSL
// output, and the Qt Quick host calls these functions by name.
//
// Coordinate convention: `p` and every length are in one consistent pixel space (logical px in
// Qt Quick, device px in KWin) with y pointing down; `px` is the size of one device pixel in
// that space (1 / devicePixelRatio in Qt Quick, 1.0 in KWin).
//
// Optical pipeline (verified against macOS 26 Tahoe QuartzCore & inverse-optics measurements):
//   1. Continuous superellipse SDF (n = 2.2 on rounded rects, relaxing to n = 2.0 on circles/capsules)
//   2. Smooth convex pillow-dome magnification + C1-smooth two-zone opposite-sign bezel refraction
//      (negative inward Snell inner zone + positive outward outer-lip fold)
//   3. 5-tap spectral Cauchy dispersion (n_B > n_G > n_R) coupled strictly to the curved bezel
//   4. Progressive bezel clarity (diffused interior -> crystal-sharp outer rim)
//   5. Dual opposing-corner specular rim (-135 deg / +45 deg) modulated by Apple's verified
//      QuartzCore vibrantColorMatrix + luminance-adaptive gain
//   6. Outside-only soft elevation shadow + optional inner/outer borders + film grain + pointer lighting

struct LgParams {
    glass_rect: vec4<f32>,      // (x, y, w, h)
    radius: f32,                // corner radius
    bezel: f32,                 // lens bezel width
    refraction: f32,            // max refraction displacement
    dispersion: f32,            // chromatic dispersion factor 0..1
    magnify: f32,               // whole-body dome magnification 0..0.35
    edge_bend: f32,             // extra steep outer-lip refraction bend 0..1
    saturation: f32,            // backdrop saturation multiplier
    brightness: f32,            // backdrop brightness multiplier
    tint: vec4<f32>,            // straight-alpha RGBA
    rim_light: f32,             // specular rim intensity
    rim_width: f32,             // specular rim falloff
    light_dir: vec2<f32>,       // direction towards the key light (y down)
    edge_shade: f32,            // refraction darkening inside the bezel
    sheen: f32,                 // soft highlight on the lit half
    inner_border: vec4<f32>,    // straight-alpha RGBA, just inside the edge
    outer_border: vec4<f32>,    // straight-alpha RGBA, just outside the edge
    border_width: f32,          // hairline width
    grain: f32,                 // film grain 0..1
    shadow_color: vec4<f32>,    // straight-alpha RGBA
    shadow_blur: f32,           // shadow softness
    shadow_offset: vec2<f32>,   // shadow offset
    px: f32,                    // one device pixel
    pointer_pos: vec2<f32>,     // pointer, glass-local
    pointer_strength: f32,      // 0..1 presence
    pointer_light: f32,         // pointer-driven lighting amount
    pointer_bulge: f32,         // lens bulge displacement under the pointer
    pointer_radius: f32,        // lens bulge radius
    white: vec3<f32>,           // reference white of the output (1.0 for SDR)
    shimmer_strength: f32,      // 0..1 orbiting bezel specular sheen
    shimmer_phase: f32,         // 0..2pi angle in radians
    shimmer_tint: vec4<f32>,    // straight-alpha RGBA
    ripple_progress: f32,       // 0..1 eased expansion progress (0 or >=1 = inactive)
    ripple_strength: f32,       // peak radial refraction displacement
    ripple_origin: vec2<f32>,   // normalized 0..1 wave center inside glass_rect
    ripple_tint: vec4<f32>,     // straight-alpha RGBA (subtle specular tint)
};

struct LgGeom {
    lp: vec2<f32>,          // position relative to the glass centre
    half_size: vec2<f32>,
    min_half: f32,          // min(half_size) for scale-invariant pill/card optics
    r: f32,                 // effective corner radius
    d: f32,                 // signed distance to the edge (negative inside)
    inside: f32,            // anti-aliased coverage
    depth: f32,             // distance inside the edge (0 outside)
    n: vec2<f32>,           // outward surface normal
    eff_bezel: f32,         // bezel width clamped to shape thickness
    t: f32,                 // 0 at the rim, 1 past the bezel
    lens: f32,              // inner convex Snell lens profile (1 at rim, C1-smooth to 0 at t = 1)
    outer_lens: f32,        // outer lip fold profile (Apple's positive outer refraction zone)
};

/// Continuous-curvature rounded box SDF (superellipse / Lamé corner with n = 2.2 on rounded
/// rects, smoothly relaxing to n = 2.0 on full capsules and circles, like Core Animation's
/// `.continuous` corner curve).
fn sd_round_rect(p: vec2<f32>, half_size: vec2<f32>, r: f32) -> f32 {
    let q = abs(p) - half_size + vec2<f32>(r, r);
    if (r > 0.5 && q.x > 0.0 && q.y > 0.0) {
        let min_h = max(min(half_size.x, half_size.y), 1.0);
        let circle_mix = smoothstep(0.76, 0.98, r / min_h);
        let n = mix(2.2, 2.0, circle_mix);
        let uq = q / r;
        let s = pow(pow(uq.x, n) + pow(uq.y, n), 1.0 / n);
        return (s - 1.0) * r;
    }
    return length(max(q, vec2<f32>(0.0, 0.0))) + min(max(q.x, q.y), 0.0) - r;
}

fn sd_normal(p: vec2<f32>, half_size: vec2<f32>, r: f32) -> vec2<f32> {
    let e = 0.5;
    let g = vec2<f32>(
        sd_round_rect(p + vec2<f32>(e, 0.0), half_size, r) - sd_round_rect(p - vec2<f32>(e, 0.0), half_size, r),
        sd_round_rect(p + vec2<f32>(0.0, e), half_size, r) - sd_round_rect(p - vec2<f32>(0.0, e), half_size, r),
    );
    let l = length(g);
    if (l > 1e-5) {
        return g / l;
    }
    return vec2<f32>(0.0, -1.0);
}

/// C1-smooth 3D Snell refraction profile (IOR 1.5) for a convex circular bezel
/// h(x) = sqrt(1 - (1 - x)^2), damped to zero derivative at x = 1 so interior lines curve into
/// the bezel without a kink seam.
fn snell_bezel(x: f32) -> f32 {
    let xc = clamp(x, 0.0, 1.0);
    let a = 1.0 - xc;
    let b = max(1.0 - a * a, 1e-4);
    let height = sqrt(b);
    let smooth_tail = 1.0 - xc * xc * (3.0 - 2.0 * xc);
    let slope = min(a / height, 4.5) * smooth_tail;
    let n3 = normalize(vec3<f32>(-slope, 0.0, 1.0));
    let t3 = refract(vec3<f32>(0.0, 0.0, -1.0), n3, 1.0 / 1.5);
    let lateral = abs(t3.x) / max(-t3.z, 1e-4);
    let slab_h = 0.70;
    return min(lateral * (slab_h + height) / 0.72, 1.0);
}

fn grain_hash(p: vec2<f32>) -> f32 {
    var p3 = fract(vec3<f32>(p.x, p.y, p.x) * 0.1031);
    p3 += vec3<f32>(dot(p3, vec3<f32>(p3.y, p3.z, p3.x) + vec3<f32>(33.33)));
    return fract((p3.x + p3.y) * p3.z);
}

fn over(top: vec4<f32>, bottom: vec4<f32>) -> vec4<f32> {
    return top + bottom * (1.0 - top.a);
}

fn compute_geometry(p: vec2<f32>, lg: LgParams) -> LgGeom {
    var g: LgGeom;
    let px = max(lg.px, 1e-4);
    g.half_size = lg.glass_rect.zw * 0.5;
    g.min_half = max(min(g.half_size.x, g.half_size.y), 1.0);
    let centre = lg.glass_rect.xy + g.half_size;
    g.r = clamp(lg.radius, 0.0, g.min_half);
    g.lp = p - centre;
    g.d = sd_round_rect(g.lp, g.half_size, g.r);
    g.inside = clamp(0.5 - g.d / px, 0.0, 1.0);
    g.depth = max(-g.d, 0.0);
    g.n = sd_normal(g.lp, g.half_size, g.r);
    g.eff_bezel = min(lg.bezel, g.min_half * 0.48);
    g.t = clamp(g.depth / max(g.eff_bezel, 0.001), 0.0, 1.0);
    g.lens = snell_bezel(g.t);
    // Outer lip zone (~36% of the bezel): bends surrounding light tightly around the outer wall
    // and drives the vivid rim dispersion.
    let outer_w = max(g.eff_bezel * 0.36, 3.0 * px);
    let u_out = clamp(g.depth / outer_w, 0.0, 1.0);
    g.outer_lens = pow(1.0 - u_out, 2.2);
    return g;
}

/// Smooth convex pillow-dome magnification vector across the glass body. The lever arm is
/// clamped on wide pills/docks so narrow bars never stretch excessively.
fn dome_offset(g: LgGeom, lg: LgParams) -> vec2<f32> {
    if (lg.magnify <= 0.0001) {
        return vec2<f32>(0.0, 0.0);
    }
    let dome_wall = pow(clamp(1.0 - g.depth / max(g.min_half * 0.95, 1.0), 0.0, 1.0), 1.6);
    let dome_m = lg.magnify * (0.78 + 0.52 * dome_wall);
    let lp_len = length(g.lp);
    let arm_scale = min(1.0, (g.min_half * 1.65) / max(lp_len, 1.0));
    return -g.lp * (dome_m * arm_scale);
}

/// Smooth single-crest optical ripple wave field inside `glass_rect`.
/// Returns `(grad_x, grad_y, height_env, env)` where `grad` is the outward radial slope
/// weighted by the lifecycle envelope; returns zeros when inactive (0 cost at rest).
fn ripple_wave(g: LgGeom, p: vec2<f32>, lg: LgParams) -> vec4<f32> {
    let prog = lg.ripple_progress;
    if (prog <= 0.001 || prog >= 0.999 || lg.ripple_strength <= 0.001) {
        return vec4<f32>(0.0, 0.0, 0.0, 0.0);
    }
    let env_in = smoothstep(0.0, 0.14, prog);
    let env_out = pow(1.0 - smoothstep(0.28, 1.0, prog), 1.35);
    let env = env_in * env_out;
    if (env <= 0.001) {
        return vec4<f32>(0.0, 0.0, 0.0, 0.0);
    }

    let sz = max(lg.glass_rect.zw, vec2<f32>(1.0, 1.0));
    let origin_px = lg.glass_rect.xy + lg.ripple_origin * sz;
    let c_tl = length(origin_px - lg.glass_rect.xy);
    let c_tr = length(origin_px - (lg.glass_rect.xy + vec2<f32>(sz.x, 0.0)));
    let c_bl = length(origin_px - (lg.glass_rect.xy + vec2<f32>(0.0, sz.y)));
    let c_br = length(origin_px - (lg.glass_rect.xy + sz));
    let max_dist = max(max(c_tl, c_tr), max(c_bl, c_br)) + g.min_half * 0.45;

    let delta = p - origin_px;
    let dist = length(delta);
    var rdir = vec2<f32>(0.0, 0.0);
    if (dist > 0.001) {
        rdir = delta / dist;
    }

    let wave_r = prog * max_dist;
    let sigma = max(mix(g.min_half * 0.18, g.min_half * 0.36, prog), 18.0 * max(lg.px, 1e-4));
    let u = (dist - wave_r) / sigma;
    let height = exp(-0.5 * u * u);
    if (height <= 0.004) {
        return vec4<f32>(0.0, 0.0, 0.0, 0.0);
    }
    let slope = -u * exp(0.5 - 0.5 * u * u);
    return vec4<f32>(rdir * (slope * env), height * env, env);
}

/// Two-zone opposite-sign curved-bezel refraction (inner zone bends inward along -n, the outer
/// lip releases the dome pull and folds outward along +n), plus pointer bulge and optical ripple.
/// Dispersion couples strictly to this vector.
fn lens_offset(g: LgGeom, p: vec2<f32>, lg: LgParams) -> vec2<f32> {
    var bezel_scale = 0.0;
    if (lg.bezel > 0.001) {
        bezel_scale = clamp(g.eff_bezel / lg.bezel, 0.0, 1.0);
    }
    let eff_ref = lg.refraction * bezel_scale;
    let dome = dome_offset(g, lg);
    var o = -g.n * (eff_ref * g.lens)
        + (-dome + g.n * (eff_ref * (1.65 + 0.70 * lg.edge_bend))) * g.outer_lens;
    let ptr = clamp(lg.pointer_strength, 0.0, 1.0);
    if (ptr > 0.0 && lg.pointer_bulge > 0.0) {
        let dp = (p - lg.glass_rect.xy) - lg.pointer_pos;
        let sigma = max(lg.pointer_radius, 1.0);
        let f = exp(-dot(dp, dp) / (2.0 * sigma * sigma));
        // Sample towards the pointer: magnifies what is under it, like a drop of water.
        o -= dp * (lg.pointer_bulge / sigma) * f * ptr;
    }
    let rw = ripple_wave(g, p, lg);
    if (rw.z > 0.001) {
        o += rw.xy * lg.ripple_strength;
    }
    return o;
}

/// Total displacement for the centre (green) backdrop lookup: dome + curved bezel.
fn refraction_offset(g: LgGeom, p: vec2<f32>, lg: LgParams) -> vec2<f32> {
    return dome_offset(g, lg) + lens_offset(g, p, lg);
}

/// Per-channel Cauchy dispersion offset (R = -d, B = +d), coupled to the bezel refraction only so
/// the interior stays colour-pure.
fn dispersion_offset(g: LgGeom, p: vec2<f32>, lg: LgParams) -> vec2<f32> {
    return lens_offset(g, p, lg) * lg.dispersion;
}

/// Progressive bezel clarity (0 = diffused interior, ~0.95 = crystal-sharp curved rim).
fn rim_clarity(g: LgGeom) -> f32 {
    return clamp(pow(max(g.lens, g.outer_lens), 1.15) * 0.95, 0.0, 0.95);
}

/// Blends the 5 dispersion taps (red, red-green, green, green-blue, blue).
fn cauchy_blend(c_r: vec3<f32>, c_rg: vec3<f32>, c_g: vec3<f32>, c_gb: vec3<f32>, c_b: vec3<f32>) -> vec3<f32> {
    return vec3<f32>(
        c_r.r * 0.65 + c_rg.r * 0.35,
        c_rg.g * 0.20 + c_g.g * 0.60 + c_gb.g * 0.20,
        c_gb.b * 0.35 + c_b.b * 0.65,
    );
}

fn grade_bg(bg: vec3<f32>, lg: LgParams) -> vec3<f32> {
    let w = lg.white;
    let lum = dot(bg, vec3<f32>(0.2126, 0.7152, 0.0722));
    let graded = max(mix(vec3<f32>(lum), bg, lg.saturation) * lg.brightness, vec3<f32>(0.0));
    // Never push SDR content past reference white; HDR highlights keep their own peak.
    let peak = max(max(bg.r, max(bg.g, bg.b)), max(w.r, max(w.g, w.b)));
    return min(graded, vec3<f32>(peak));
}

/// Apple's verified QuartzCore `vibrantColorMatrix` for `CASDFGlassHighlightEffect` passes:
/// luminous tints over saturated dark backdrops, soft and pearlescent over bright ones.
fn vibrant_highlight_color(rgb: vec3<f32>, white: vec3<f32>) -> vec3<f32> {
    let safe_w = max(white, vec3<f32>(1e-4));
    let c = clamp(rgb / safe_w, vec3<f32>(0.0), vec3<f32>(1.0));
    let vib = clamp(
        vec3<f32>(
             2.6705 * c.r - 1.1088 * c.g - 0.1117 * c.b + 0.05,
            -0.3295 * c.r + 1.8914 * c.g - 0.1119 * c.b + 0.05,
            -0.3297 * c.r - 1.1084 * c.g + 2.8881 * c.b + 0.05,
        ),
        vec3<f32>(0.0),
        vec3<f32>(1.0),
    );
    return (0.50 * vib + vec3<f32>(0.50)) * white;
}

/// Lighting, borders, coverage and the outside-only drop shadow on top of a premultiplied glass
/// body colour. Returns the final premultiplied colour.
fn shade_glass(glass_in: vec4<f32>, g: LgGeom, p: vec2<f32>, frag_coord: vec2<f32>, lg: LgParams) -> vec4<f32> {
    var glass = glass_in;
    let w = lg.white;
    let px = max(lg.px, 1e-4);

    // Optional mid-bezel refractive darkening band (0 in clear Liquid Glass).
    if (lg.edge_shade > 0.0001) {
        let band = sin(3.14159265 * g.t) * (1.0 - g.t * 0.35);
        let shade = clamp(lg.edge_shade * band, 0.0, 1.0);
        glass = over(vec4<f32>(0.0, 0.0, 0.0, shade), glass);
    }

    // Key light (-135 deg top-left) swung along the long axis towards the pointer.
    let gpx = p - lg.glass_rect.xy;
    let dp = gpx - lg.pointer_pos;
    let ptr = clamp(lg.pointer_strength, 0.0, 1.0);
    let l0 = normalize(lg.light_dir);
    let interact = ptr * lg.pointer_light;
    var along01 = (lg.pointer_pos.y - g.half_size.y) / max(g.half_size.y, 1.0);
    if (lg.glass_rect.z >= lg.glass_rect.w) {
        along01 = (lg.pointer_pos.x - g.half_size.x) / max(g.half_size.x, 1.0);
    }
    let swing = clamp(along01, -1.0, 1.0) * 0.7 * interact;
    let cs = cos(swing);
    let sn = sin(swing);
    let l_dir = vec2<f32>(l0.x * cs - l0.y * sn, l0.x * sn + l0.y * cs);

    // Soft light spot following the pointer.
    let sigma = max(g.min_half * 1.6, 1.0);
    let spot = interact * exp(-dot(dp, dp) / (2.0 * sigma * sigma));

    if (lg.sheen > 0.0001) {
        let q = g.lp / max(g.half_size, vec2<f32>(1.0));
        let along = dot(vec2<f32>(q.x * 0.35, q.y), l_dir);
        let sh = clamp(lg.sheen * smoothstep(0.0, 1.0, along), 0.0, 1.0);
        glass = over(vec4<f32>(w * sh, sh), glass);
    }
    if (spot > 0.0001) {
        let sp = clamp(0.12 * spot, 0.0, 1.0);
        glass = over(vec4<f32>(w * sp, sp), glass);
    }

    // Dual opposing-corner specular rim (-135 deg + +45 deg) modulated by vibrantColorMatrix.
    let ndl = dot(g.n, l_dir);
    let key = pow(max(ndl, 0.0), 1.85);
    let fill = pow(max(-ndl, 0.0), 2.05) * 1.05;
    let dir_light = max(key, fill);

    let rim_w = max(lg.rim_width * 0.85, px);
    let d_rim = (g.depth - 1.05 * px) / rim_w;
    let rim_core = exp(-0.5 * d_rim * d_rim);
    let rim_halo = pow(max(1.0 - g.depth / (rim_w * 5.0), 0.0), 2.4) * 0.12;

    var spec_amt = lg.rim_light * (dir_light * 0.89 + 0.11) * (rim_core + rim_halo);
    spec_amt = clamp(spec_amt * (1.0 + 1.8 * spot), 0.0, 1.0);

    // Luminance-adaptive gain: bright over rich dark colour, no chalky clipping over light ones.
    var unpremul = glass.rgb;
    if (glass.a > 1e-4) {
        unpremul = glass.rgb / glass.a;
    }
    let bg_luma = clamp(dot(unpremul / max(w, vec3<f32>(1e-4)), vec3<f32>(0.2126, 0.7152, 0.0722)), 0.0, 1.0);
    let luma_gain = 1.0 - 0.35 * bg_luma;
    let w_rim = spec_amt * luma_gain;
    let spec_rgb = vibrant_highlight_color(unpremul, w);

    let peak_limit = max(glass.rgb, w);
    glass = vec4<f32>(min(glass.rgb + spec_rgb * (w_rim * 0.50), peak_limit), glass.a);
    let over_spec = w_rim * 0.42;
    glass = over(vec4<f32>(spec_rgb * over_spec, over_spec), glass);

    // Optional film grain.
    if (lg.grain > 0.0) {
        let gr = grain_hash(floor(frag_coord)) - 0.5;
        glass = vec4<f32>(max(glass.rgb + w * (gr * lg.grain) * glass.a, vec3<f32>(0.0)), glass.a);
    }

    // Optional optical ripple specular lighting & bezel kiss (matches the single-pass refraction).
    let rw = ripple_wave(g, p, lg);
    if (rw.z > 0.001) {
        let r_normal = normalize(vec3<f32>(rw.xy * 0.72, 1.0));
        let r_light = normalize(vec3<f32>(l_dir.x, l_dir.y, 0.85));
        let r_ndotl = dot(r_normal.xy, r_light.xy);
        let r_spec = pow(max(dot(r_normal, r_light), 0.0), 14.0) * length(rw.xy);
        let r_rim = (1.0 - smoothstep(0.0, 1.6 + px, abs(g.depth - 0.8))) * rw.z * 0.60;
        let r_tint = mix(w, lg.ripple_tint.rgb * w, clamp(lg.ripple_tint.a, 0.0, 1.0));

        // Subtle trough/crest shading across the refracted glass body.
        let r_shade = 1.0 + clamp(r_ndotl * 0.14, -0.09, 0.12) + rw.z * 0.05;
        glass = vec4<f32>(min(max(glass.rgb * r_shade, vec3<f32>(0.0)), peak_limit), glass.a);
        let r_hi = clamp(r_spec * 0.36 + r_rim * 0.65, 0.0, 1.0);
        glass = over(vec4<f32>(r_tint * r_hi, r_hi), glass);
    }

    // Optional orbiting specular outline shimmer (strictly on the exact squircle bezel).
    if (lg.shimmer_strength > 0.001) {
        let crisp_rim = 1.0 - smoothstep(0.0, 1.45 + px, abs(g.depth - 0.8));
        let bevel_glow = exp(-g.depth * 0.55) * 0.28;
        let rim_mask = clamp(crisp_rim * 0.92 + bevel_glow, 0.0, 1.0);
        if (rim_mask > 0.001) {
            let nq = g.lp / max(g.half_size, vec2<f32>(1.0, 1.0));
            let theta = atan2(nq.y, nq.x);

            let diff_a = atan2(sin(theta - lg.shimmer_phase), cos(theta - lg.shimmer_phase));
            var sig_a = 0.62;
            if (diff_a > 0.0) {
                sig_a = 0.24;
            }
            let lobe_a = exp(-(diff_a * diff_a) / (2.0 * sig_a * sig_a));

            let phase_opp = lg.shimmer_phase + 3.14159265;
            let diff_b = atan2(sin(theta - phase_opp), cos(theta - phase_opp));
            var sig_b = 0.55;
            if (diff_b > 0.0) {
                sig_b = 0.30;
            }
            let lobe_b = 0.38 * exp(-(diff_b * diff_b) / (2.0 * sig_b * sig_b));

            let sweep = clamp(lobe_a + lobe_b, 0.0, 1.0);
            let sh_alpha = clamp(rim_mask * sweep * lg.shimmer_strength * lg.shimmer_tint.a, 0.0, 1.0);
            glass = over(vec4<f32>(lg.shimmer_tint.rgb * w * sh_alpha, sh_alpha), glass);
        }
    }

    // Optional inner hairline.
    let bw = lg.border_width;
    let ib = lg.inner_border.a * (1.0 - smoothstep(bw - 0.5 * px, bw + 0.5 * px, g.depth));
    glass = over(vec4<f32>(lg.inner_border.rgb * ib, ib), glass);

    glass = glass * g.inside;

    // Outside: hairline + soft drop shadow.
    let outside = 1.0 - g.inside;
    let ob_cov = clamp(0.5 - (g.d - bw) / px, 0.0, 1.0) * outside;
    let ob = lg.outer_border.a * ob_cov;

    let ds = sd_round_rect(g.lp - lg.shadow_offset, g.half_size, g.r);
    let sb = max(lg.shadow_blur, 0.001);
    let f = 1.0 - smoothstep(-0.35 * sb, sb, ds);
    let sa = lg.shadow_color.a * f * f * outside;

    var under = vec4<f32>(lg.shadow_color.rgb * sa, sa);
    under = over(vec4<f32>(lg.outer_border.rgb * ob, ob), under);

    return over(glass, under);
}

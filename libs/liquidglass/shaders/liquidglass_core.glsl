// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// GENERATED from crates/liquidglass/shaders/optics.wgsl by naga. Do not edit by hand:
// change optics.wgsl, then run `just liquidglass qt-core`.
// liquidglass.frag inlines this file before qsb compiles it.
struct LgParams {
    vec4 glass_rect;
    float radius;
    float bezel;
    float refraction;
    float dispersion;
    float magnify;
    float edge_bend;
    float saturation;
    float brightness;
    vec4 tint;
    float rim_light;
    float rim_width;
    vec2 light_dir;
    float edge_shade;
    float sheen;
    vec4 inner_border;
    vec4 outer_border;
    float border_width;
    float grain;
    vec4 shadow_color;
    float shadow_blur;
    vec2 shadow_offset;
    float px;
    vec2 pointer_pos;
    float pointer_strength;
    float pointer_light;
    float pointer_bulge;
    float pointer_radius;
    vec3 white;
    float shimmer_strength;
    float shimmer_phase;
    vec4 shimmer_tint;
    float ripple_progress;
    float ripple_strength;
    vec2 ripple_origin;
    vec4 ripple_tint;
};
struct LgGeom {
    vec2 lp;
    vec2 half_size;
    float min_half;
    float r;
    float d;
    float inside;
    float depth;
    vec2 n;
    float eff_bezel;
    float t;
    float lens;
    float outer_lens;
};

float sd_round_rect(vec2 p, vec2 half_size, float r) {
    bool local = false;
    bool local_1 = false;
    vec2 q = ((abs(p) - half_size) + vec2(r, r));
    if ((r > 0.5)) {
        local = (q.x > 0.0);
    } else {
        local = false;
    }
    bool _e15 = local;
    if (_e15) {
        local_1 = (q.y > 0.0);
    } else {
        local_1 = false;
    }
    bool _e22 = local_1;
    if (_e22) {
        float min_h = max(min(half_size.x, half_size.y), 1.0);
        float circle_mix = smoothstep(0.76, 0.98, (r / min_h));
        float n = mix(2.2, 2.0, circle_mix);
        vec2 uq = (q / vec2(r));
        float s = pow((pow(uq.x, n) + pow(uq.y, n)), (1.0 / n));
        return ((s - 1.0) * r);
    }
    return ((length(max(q, vec2(0.0, 0.0))) + min(max(q.x, q.y), 0.0)) - r);
}

vec2 sd_normal(vec2 p_1, vec2 half_size_1, float r_1) {
    float _e7 = sd_round_rect((p_1 + vec2(0.5, 0.0)), half_size_1, r_1);
    float _e11 = sd_round_rect((p_1 - vec2(0.5, 0.0)), half_size_1, r_1);
    float _e16 = sd_round_rect((p_1 + vec2(0.0, 0.5)), half_size_1, r_1);
    float _e20 = sd_round_rect((p_1 - vec2(0.0, 0.5)), half_size_1, r_1);
    vec2 g_8 = vec2((_e7 - _e11), (_e16 - _e20));
    float l = length(g_8);
    if ((l > 1e-5)) {
        return (g_8 / vec2(l));
    }
    return vec2(0.0, -1.0);
}

float snell_bezel(float x) {
    float xc = clamp(x, 0.0, 1.0);
    float a = (1.0 - xc);
    float b = max((1.0 - (a * a)), 0.0001);
    float height = sqrt(b);
    float smooth_tail = (1.0 - ((xc * xc) * (3.0 - (2.0 * xc))));
    float slope = (min((a / height), 4.5) * smooth_tail);
    vec3 n3_ = normalize(vec3(-(slope), 0.0, 1.0));
    vec3 t3_ = refract(vec3(0.0, 0.0, -1.0), n3_, 0.6666667);
    float lateral = (abs(t3_.x) / max(-(t3_.z), 0.0001));
    return min(((lateral * (0.7 + height)) / 0.72), 1.0);
}

float grain_hash(vec2 p_2) {
    vec3 p3_ = vec3(0.0);
    p3_ = fract((vec3(p_2.x, p_2.y, p_2.x) * 0.1031));
    vec3 _e9 = p3_;
    vec3 _e10 = p3_;
    float _e12 = p3_.y;
    float _e14 = p3_.z;
    float _e16 = p3_.x;
    p3_ = (_e9 + vec3(dot(_e10, (vec3(_e12, _e14, _e16) + vec3(33.33)))));
    float _e25 = p3_.x;
    float _e27 = p3_.y;
    float _e30 = p3_.z;
    return fract(((_e25 + _e27) * _e30));
}

vec4 over(vec4 top, vec4 bottom) {
    return (top + (bottom * (1.0 - top.w)));
}

LgGeom compute_geometry(vec2 p_3, LgParams lg) {
    LgGeom g = LgGeom(vec2(0.0), vec2(0.0), 0.0, 0.0, 0.0, 0.0, 0.0, vec2(0.0), 0.0, 0.0, 0.0, 0.0);
    float px = max(lg.px, 0.0001);
    g.half_size = (lg.glass_rect.zw * 0.5);
    float _e14 = g.half_size.x;
    float _e17 = g.half_size.y;
    g.min_half = max(min(_e14, _e17), 1.0);
    vec2 _e24 = g.half_size;
    vec2 centre = (lg.glass_rect.xy + _e24);
    float _e29 = g.min_half;
    g.r = clamp(lg.radius, 0.0, _e29);
    g.lp = (p_3 - centre);
    vec2 _e36 = g.lp;
    vec2 _e38 = g.half_size;
    float _e40 = g.r;
    float _e41 = sd_round_rect(_e36, _e38, _e40);
    g.d = _e41;
    float _e44 = g.d;
    g.inside = clamp((0.5 - (_e44 / px)), 0.0, 1.0);
    float _e53 = g.d;
    g.depth = max(-(_e53), 0.0);
    vec2 _e59 = g.lp;
    vec2 _e61 = g.half_size;
    float _e63 = g.r;
    vec2 _e64 = sd_normal(_e59, _e61, _e63);
    g.n = _e64;
    float _e68 = g.min_half;
    g.eff_bezel = min(lg.bezel, (_e68 * 0.48));
    float _e74 = g.depth;
    float _e76 = g.eff_bezel;
    g.t = clamp((_e74 / max(_e76, 0.001)), 0.0, 1.0);
    float _e85 = g.t;
    float _e86 = snell_bezel(_e85);
    g.lens = _e86;
    float _e88 = g.eff_bezel;
    float outer_w = max((_e88 * 0.36), (3.0 * px));
    float _e95 = g.depth;
    float u_out = clamp((_e95 / outer_w), 0.0, 1.0);
    g.outer_lens = pow((1.0 - u_out), 2.2);
    LgGeom _e105 = g;
    return _e105;
}

vec2 dome_offset(LgGeom g_1, LgParams lg_1) {
    if ((lg_1.magnify <= 0.0001)) {
        return vec2(0.0, 0.0);
    }
    float dome_wall = pow(clamp((1.0 - (g_1.depth / max((g_1.min_half * 0.95), 1.0))), 0.0, 1.0), 1.6);
    float dome_m = (lg_1.magnify * (0.78 + (0.52 * dome_wall)));
    float lp_len = length(g_1.lp);
    float arm_scale = min(1.0, ((g_1.min_half * 1.65) / max(lp_len, 1.0)));
    return (-(g_1.lp) * (dome_m * arm_scale));
}

vec4 ripple_wave(LgGeom g_2, vec2 p_4, LgParams lg_2) {
    bool local_2 = false;
    bool local_3 = false;
    vec2 rdir = vec2(0.0, 0.0);
    float prog = lg_2.ripple_progress;
    if (!((prog <= 0.001))) {
        local_2 = (prog >= 0.999);
    } else {
        local_2 = true;
    }
    bool _e12 = local_2;
    if (!(_e12)) {
        local_3 = (lg_2.ripple_strength <= 0.001);
    } else {
        local_3 = true;
    }
    bool _e20 = local_3;
    if (_e20) {
        return vec4(0.0, 0.0, 0.0, 0.0);
    }
    float env_in = smoothstep(0.0, 0.14, prog);
    float env_out = pow((1.0 - smoothstep(0.28, 1.0, prog)), 1.35);
    float env = (env_in * env_out);
    if ((env <= 0.001)) {
        return vec4(0.0, 0.0, 0.0, 0.0);
    }
    vec2 sz = max(lg_2.glass_rect.zw, vec2(1.0, 1.0));
    vec2 origin_px = (lg_2.glass_rect.xy + (lg_2.ripple_origin * sz));
    float c_tl = length((origin_px - lg_2.glass_rect.xy));
    float c_tr = length((origin_px - (lg_2.glass_rect.xy + vec2(sz.x, 0.0))));
    float c_bl = length((origin_px - (lg_2.glass_rect.xy + vec2(0.0, sz.y))));
    float c_br = length((origin_px - (lg_2.glass_rect.xy + sz)));
    float max_dist = (max(max(c_tl, c_tr), max(c_bl, c_br)) + (g_2.min_half * 0.45));
    vec2 delta = (p_4 - origin_px);
    float dist = length(delta);
    if ((dist > 0.001)) {
        rdir = (delta / vec2(dist));
    }
    float wave_r = (prog * max_dist);
    float sigma = max(mix((g_2.min_half * 0.18), (g_2.min_half * 0.36), prog), (18.0 * max(lg_2.px, 0.0001)));
    float u = ((dist - wave_r) / sigma);
    float height_1 = exp(((-0.5 * u) * u));
    if ((height_1 <= 0.004)) {
        return vec4(0.0, 0.0, 0.0, 0.0);
    }
    float slope_1 = (-(u) * exp((0.5 - ((0.5 * u) * u))));
    vec2 _e132 = rdir;
    return vec4((_e132 * (slope_1 * env)), (height_1 * env), env);
}

vec2 lens_offset(LgGeom g_3, vec2 p_5, LgParams lg_3) {
    float bezel_scale = 0.0;
    vec2 o = vec2(0.0);
    bool local_4 = false;
    if ((lg_3.bezel > 0.001)) {
        bezel_scale = clamp((g_3.eff_bezel / lg_3.bezel), 0.0, 1.0);
    }
    float _e15 = bezel_scale;
    float eff_ref = (lg_3.refraction * _e15);
    vec2 _e17 = dome_offset(g_3, lg_3);
    o = ((-(g_3.n) * (eff_ref * g_3.lens)) + ((-(_e17) + (g_3.n * (eff_ref * (1.65 + (0.7 * lg_3.edge_bend))))) * g_3.outer_lens));
    float ptr = clamp(lg_3.pointer_strength, 0.0, 1.0);
    if ((ptr > 0.0)) {
        local_4 = (lg_3.pointer_bulge > 0.0);
    } else {
        local_4 = false;
    }
    bool _e49 = local_4;
    if (_e49) {
        vec2 dp = ((p_5 - lg_3.glass_rect.xy) - lg_3.pointer_pos);
        float sigma_1 = max(lg_3.pointer_radius, 1.0);
        float f = exp((-(dot(dp, dp)) / ((2.0 * sigma_1) * sigma_1)));
        vec2 _e65 = o;
        o = (_e65 - (((dp * (lg_3.pointer_bulge / sigma_1)) * f) * ptr));
    }
    vec4 _e72 = ripple_wave(g_3, p_5, lg_3);
    if ((_e72.z > 0.001)) {
        vec2 _e76 = o;
        o = (_e76 + (_e72.xy * lg_3.ripple_strength));
    }
    vec2 _e81 = o;
    return _e81;
}

vec2 refraction_offset(LgGeom g_4, vec2 p_6, LgParams lg_4) {
    vec2 _e3 = dome_offset(g_4, lg_4);
    vec2 _e4 = lens_offset(g_4, p_6, lg_4);
    return (_e3 + _e4);
}

vec2 dispersion_offset(LgGeom g_5, vec2 p_7, LgParams lg_5) {
    vec2 _e3 = lens_offset(g_5, p_7, lg_5);
    return (_e3 * lg_5.dispersion);
}

float rim_clarity(LgGeom g_6) {
    return clamp((pow(max(g_6.lens, g_6.outer_lens), 1.15) * 0.95), 0.0, 0.95);
}

vec3 cauchy_blend(vec3 c_r, vec3 c_rg, vec3 c_g, vec3 c_gb, vec3 c_b) {
    return vec3(((c_r.x * 0.65) + (c_rg.x * 0.35)), (((c_rg.y * 0.2) + (c_g.y * 0.6)) + (c_gb.y * 0.2)), ((c_gb.z * 0.35) + (c_b.z * 0.65)));
}

vec3 grade_bg(vec3 bg, LgParams lg_6) {
    vec3 w = lg_6.white;
    float lum = dot(bg, vec3(0.2126, 0.7152, 0.0722));
    vec3 graded = max((mix(vec3(lum), bg, lg_6.saturation) * lg_6.brightness), vec3(0.0));
    float peak = max(max(bg.x, max(bg.y, bg.z)), max(w.x, max(w.y, w.z)));
    return min(graded, vec3(peak));
}

vec3 vibrant_highlight_color(vec3 rgb, vec3 white) {
    vec3 safe_w = max(white, vec3(0.0001));
    vec3 c = clamp((rgb / safe_w), vec3(0.0), vec3(1.0));
    vec3 vib = clamp(vec3(((((2.6705 * c.x) - (1.1088 * c.y)) - (0.1117 * c.z)) + 0.05), ((((-0.3295 * c.x) + (1.8914 * c.y)) - (0.1119 * c.z)) + 0.05), ((((-0.3297 * c.x) - (1.1084 * c.y)) + (2.8881 * c.z)) + 0.05)), vec3(0.0), vec3(1.0));
    return (((0.5 * vib) + vec3(0.5)) * white);
}

vec4 shade_glass(vec4 glass_in, LgGeom g_7, vec2 p_8, vec2 frag_coord, LgParams lg_7) {
    vec4 glass = vec4(0.0);
    float along01_ = 0.0;
    float spec_amt = 0.0;
    vec3 unpremul = vec3(0.0);
    float sig_a = 0.62;
    float sig_b = 0.55;
    vec4 under = vec4(0.0);
    glass = glass_in;
    vec3 w_1 = lg_7.white;
    float px_1 = max(lg_7.px, 0.0001);
    if ((lg_7.edge_shade > 0.0001)) {
        float band = (sin((3.1415927 * g_7.t)) * (1.0 - (g_7.t * 0.35)));
        float shade = clamp((lg_7.edge_shade * band), 0.0, 1.0);
        vec4 _e32 = glass;
        vec4 _e33 = over(vec4(0.0, 0.0, 0.0, shade), _e32);
        glass = _e33;
    }
    vec2 gpx = (p_8 - lg_7.glass_rect.xy);
    vec2 dp_1 = (gpx - lg_7.pointer_pos);
    float ptr_1 = clamp(lg_7.pointer_strength, 0.0, 1.0);
    vec2 l0_ = normalize(lg_7.light_dir);
    float interact = (ptr_1 * lg_7.pointer_light);
    along01_ = ((lg_7.pointer_pos.y - g_7.half_size.y) / max(g_7.half_size.y, 1.0));
    if ((lg_7.glass_rect.z >= lg_7.glass_rect.w)) {
        along01_ = ((lg_7.pointer_pos.x - g_7.half_size.x) / max(g_7.half_size.x, 1.0));
    }
    float _e73 = along01_;
    float swing = ((clamp(_e73, -1.0, 1.0) * 0.7) * interact);
    float cs = cos(swing);
    float sn = sin(swing);
    vec2 l_dir = vec2(((l0_.x * cs) - (l0_.y * sn)), ((l0_.x * sn) + (l0_.y * cs)));
    float sigma_2 = max((g_7.min_half * 1.6), 1.0);
    float spot = (interact * exp((-(dot(dp_1, dp_1)) / ((2.0 * sigma_2) * sigma_2))));
    if ((lg_7.sheen > 0.0001)) {
        vec2 q_1 = (g_7.lp / max(g_7.half_size, vec2(1.0)));
        float along = dot(vec2((q_1.x * 0.35), q_1.y), l_dir);
        float sh = clamp((lg_7.sheen * smoothstep(0.0, 1.0, along)), 0.0, 1.0);
        vec4 _e131 = glass;
        vec4 _e132 = over(vec4((w_1 * sh), sh), _e131);
        glass = _e132;
    }
    if ((spot > 0.0001)) {
        float sp = clamp((0.12 * spot), 0.0, 1.0);
        vec4 _e142 = glass;
        vec4 _e143 = over(vec4((w_1 * sp), sp), _e142);
        glass = _e143;
    }
    float ndl = dot(g_7.n, l_dir);
    float key = pow(max(ndl, 0.0), 1.85);
    float fill = (pow(max(-(ndl), 0.0), 2.05) * 1.05);
    float dir_light = max(key, fill);
    float rim_w = max((lg_7.rim_width * 0.85), px_1);
    float d_rim = ((g_7.depth - (1.05 * px_1)) / rim_w);
    float rim_core = exp(((-0.5 * d_rim) * d_rim));
    float rim_halo = (pow(max((1.0 - (g_7.depth / (rim_w * 5.0))), 0.0), 2.4) * 0.12);
    spec_amt = ((lg_7.rim_light * ((dir_light * 0.89) + 0.11)) * (rim_core + rim_halo));
    float _e192 = spec_amt;
    spec_amt = clamp((_e192 * (1.0 + (1.8 * spot))), 0.0, 1.0);
    vec4 _e201 = glass;
    unpremul = _e201.xyz;
    float _e205 = glass.w;
    if ((_e205 > 0.0001)) {
        vec4 _e208 = glass;
        float _e211 = glass.w;
        unpremul = (_e208.xyz / vec3(_e211));
    }
    vec3 _e214 = unpremul;
    float bg_luma = clamp(dot((_e214 / max(w_1, vec3(0.0001))), vec3(0.2126, 0.7152, 0.0722)), 0.0, 1.0);
    float luma_gain = (1.0 - (0.35 * bg_luma));
    float _e231 = spec_amt;
    float w_rim = (_e231 * luma_gain);
    vec3 _e233 = unpremul;
    vec3 _e234 = vibrant_highlight_color(_e233, w_1);
    vec4 _e235 = glass;
    vec3 peak_limit = max(_e235.xyz, w_1);
    vec4 _e238 = glass;
    float _e246 = glass.w;
    glass = vec4(min((_e238.xyz + (_e234 * (w_rim * 0.5))), peak_limit), _e246);
    float over_spec = (w_rim * 0.42);
    vec4 _e252 = glass;
    vec4 _e253 = over(vec4((_e234 * over_spec), over_spec), _e252);
    glass = _e253;
    if ((lg_7.grain > 0.0)) {
        float _e258 = grain_hash(floor(frag_coord));
        float gr = (_e258 - 0.5);
        vec4 _e261 = glass;
        float _e267 = glass.w;
        float _e274 = glass.w;
        glass = vec4(max((_e261.xyz + ((w_1 * (gr * lg_7.grain)) * _e267)), vec3(0.0)), _e274);
    }
    vec4 _e276 = ripple_wave(g_7, p_8, lg_7);
    if ((_e276.z > 0.001)) {
        vec3 r_normal = normalize(vec3((_e276.xy * 0.72), 1.0));
        vec3 r_light = normalize(vec3(l_dir.x, l_dir.y, 0.85));
        float r_ndotl = dot(r_normal.xy, r_light.xy);
        float r_spec = (pow(max(dot(r_normal, r_light), 0.0), 14.0) * length(_e276.xy));
        float r_rim = (((1.0 - smoothstep(0.0, (1.6 + px_1), abs((g_7.depth - 0.8)))) * _e276.z) * 0.6);
        vec3 r_tint = mix(w_1, (lg_7.ripple_tint.xyz * w_1), clamp(lg_7.ripple_tint.w, 0.0, 1.0));
        float r_shade = ((1.0 + clamp((r_ndotl * 0.14), -0.09, 0.12)) + (_e276.z * 0.05));
        vec4 _e336 = glass;
        float _e344 = glass.w;
        glass = vec4(min(max((_e336.xyz * r_shade), vec3(0.0)), peak_limit), _e344);
        float r_hi = clamp(((r_spec * 0.36) + (r_rim * 0.65)), 0.0, 1.0);
        vec4 _e356 = glass;
        vec4 _e357 = over(vec4((r_tint * r_hi), r_hi), _e356);
        glass = _e357;
    }
    if ((lg_7.shimmer_strength > 0.001)) {
        float crisp_rim = (1.0 - smoothstep(0.0, (1.45 + px_1), abs((g_7.depth - 0.8))));
        float bevel_glow = (exp((-(g_7.depth) * 0.55)) * 0.28);
        float rim_mask = clamp(((crisp_rim * 0.92) + bevel_glow), 0.0, 1.0);
        if ((rim_mask > 0.001)) {
            vec2 nq = (g_7.lp / max(g_7.half_size, vec2(1.0, 1.0)));
            float theta = atan(nq.y, nq.x);
            float diff_a = atan(sin((theta - lg_7.shimmer_phase)), cos((theta - lg_7.shimmer_phase)));
            if ((diff_a > 0.0)) {
                sig_a = 0.24;
            }
            float _e410 = sig_a;
            float _e413 = sig_a;
            float lobe_a = exp((-((diff_a * diff_a)) / ((2.0 * _e410) * _e413)));
            float phase_opp = (lg_7.shimmer_phase + 3.1415927);
            float diff_b = atan(sin((theta - phase_opp)), cos((theta - phase_opp)));
            if ((diff_b > 0.0)) {
                sig_b = 0.3;
            }
            float _e432 = sig_b;
            float _e435 = sig_b;
            float lobe_b = (0.38 * exp((-((diff_b * diff_b)) / ((2.0 * _e432) * _e435))));
            float sweep = clamp((lobe_a + lobe_b), 0.0, 1.0);
            float sh_alpha = clamp((((rim_mask * sweep) * lg_7.shimmer_strength) * lg_7.shimmer_tint.w), 0.0, 1.0);
            vec4 _e459 = glass;
            vec4 _e460 = over(vec4(((lg_7.shimmer_tint.xyz * w_1) * sh_alpha), sh_alpha), _e459);
            glass = _e460;
        }
    }
    float bw = lg_7.border_width;
    float ib = (lg_7.inner_border.w * (1.0 - smoothstep((bw - (0.5 * px_1)), (bw + (0.5 * px_1)), g_7.depth)));
    vec4 _e479 = glass;
    vec4 _e480 = over(vec4((lg_7.inner_border.xyz * ib), ib), _e479);
    glass = _e480;
    vec4 _e481 = glass;
    glass = (_e481 * g_7.inside);
    float outside = (1.0 - g_7.inside);
    float ob_cov = (clamp((0.5 - ((g_7.d - bw) / px_1)), 0.0, 1.0) * outside);
    float ob = (lg_7.outer_border.w * ob_cov);
    float _e504 = sd_round_rect((g_7.lp - lg_7.shadow_offset), g_7.half_size, g_7.r);
    float sb = max(lg_7.shadow_blur, 0.001);
    float f_1 = (1.0 - smoothstep((-0.35 * sb), sb, _e504));
    float sa = (((lg_7.shadow_color.w * f_1) * f_1) * outside);
    under = vec4((lg_7.shadow_color.xyz * sa), sa);
    vec4 _e527 = under;
    vec4 _e528 = over(vec4((lg_7.outer_border.xyz * ob), ob), _e527);
    under = _e528;
    vec4 _e529 = glass;
    vec4 _e530 = under;
    vec4 _e531 = over(_e529, _e530);
    return _e531;
}


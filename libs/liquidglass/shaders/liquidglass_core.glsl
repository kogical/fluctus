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
    vec2 g_7 = vec2((_e7 - _e11), (_e16 - _e20));
    float l = length(g_7);
    if ((l > 1e-5)) {
        return (g_7 / vec2(l));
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

vec2 lens_offset(LgGeom g_2, vec2 p_4, LgParams lg_2) {
    float bezel_scale = 0.0;
    vec2 o = vec2(0.0);
    bool local_2 = false;
    if ((lg_2.bezel > 0.001)) {
        bezel_scale = clamp((g_2.eff_bezel / lg_2.bezel), 0.0, 1.0);
    }
    float _e15 = bezel_scale;
    float eff_ref = (lg_2.refraction * _e15);
    vec2 _e17 = dome_offset(g_2, lg_2);
    o = ((-(g_2.n) * (eff_ref * g_2.lens)) + ((-(_e17) + (g_2.n * (eff_ref * (1.65 + (0.7 * lg_2.edge_bend))))) * g_2.outer_lens));
    float ptr = clamp(lg_2.pointer_strength, 0.0, 1.0);
    if ((ptr > 0.0)) {
        local_2 = (lg_2.pointer_bulge > 0.0);
    } else {
        local_2 = false;
    }
    bool _e49 = local_2;
    if (_e49) {
        vec2 dp = ((p_4 - lg_2.glass_rect.xy) - lg_2.pointer_pos);
        float sigma = max(lg_2.pointer_radius, 1.0);
        float f = exp((-(dot(dp, dp)) / ((2.0 * sigma) * sigma)));
        vec2 _e65 = o;
        o = (_e65 - (((dp * (lg_2.pointer_bulge / sigma)) * f) * ptr));
    }
    vec2 _e72 = o;
    return _e72;
}

vec2 refraction_offset(LgGeom g_3, vec2 p_5, LgParams lg_3) {
    vec2 _e3 = dome_offset(g_3, lg_3);
    vec2 _e4 = lens_offset(g_3, p_5, lg_3);
    return (_e3 + _e4);
}

vec2 dispersion_offset(LgGeom g_4, vec2 p_6, LgParams lg_4) {
    vec2 _e3 = lens_offset(g_4, p_6, lg_4);
    return (_e3 * lg_4.dispersion);
}

float rim_clarity(LgGeom g_5) {
    return clamp((pow(max(g_5.lens, g_5.outer_lens), 1.15) * 0.95), 0.0, 0.95);
}

vec3 cauchy_blend(vec3 c_r, vec3 c_rg, vec3 c_g, vec3 c_gb, vec3 c_b) {
    return vec3(((c_r.x * 0.65) + (c_rg.x * 0.35)), (((c_rg.y * 0.2) + (c_g.y * 0.6)) + (c_gb.y * 0.2)), ((c_gb.z * 0.35) + (c_b.z * 0.65)));
}

vec3 grade_bg(vec3 bg, LgParams lg_5) {
    vec3 w = lg_5.white;
    float lum = dot(bg, vec3(0.2126, 0.7152, 0.0722));
    vec3 graded = max((mix(vec3(lum), bg, lg_5.saturation) * lg_5.brightness), vec3(0.0));
    float peak = max(max(bg.x, max(bg.y, bg.z)), max(w.x, max(w.y, w.z)));
    return min(graded, vec3(peak));
}

vec3 vibrant_highlight_color(vec3 rgb, vec3 white) {
    vec3 safe_w = max(white, vec3(0.0001));
    vec3 c = clamp((rgb / safe_w), vec3(0.0), vec3(1.0));
    vec3 vib = clamp(vec3(((((2.6705 * c.x) - (1.1088 * c.y)) - (0.1117 * c.z)) + 0.05), ((((-0.3295 * c.x) + (1.8914 * c.y)) - (0.1119 * c.z)) + 0.05), ((((-0.3297 * c.x) - (1.1084 * c.y)) + (2.8881 * c.z)) + 0.05)), vec3(0.0), vec3(1.0));
    return (((0.5 * vib) + vec3(0.5)) * white);
}

vec4 shade_glass(vec4 glass_in, LgGeom g_6, vec2 p_7, vec2 frag_coord, LgParams lg_6) {
    vec4 glass = vec4(0.0);
    float along01_ = 0.0;
    float spec_amt = 0.0;
    vec3 unpremul = vec3(0.0);
    vec4 under = vec4(0.0);
    glass = glass_in;
    vec3 w_1 = lg_6.white;
    float px_1 = max(lg_6.px, 0.0001);
    if ((lg_6.edge_shade > 0.0001)) {
        float band = (sin((3.1415927 * g_6.t)) * (1.0 - (g_6.t * 0.35)));
        float shade = clamp((lg_6.edge_shade * band), 0.0, 1.0);
        vec4 _e32 = glass;
        vec4 _e33 = over(vec4(0.0, 0.0, 0.0, shade), _e32);
        glass = _e33;
    }
    vec2 gpx = (p_7 - lg_6.glass_rect.xy);
    vec2 dp_1 = (gpx - lg_6.pointer_pos);
    float ptr_1 = clamp(lg_6.pointer_strength, 0.0, 1.0);
    vec2 l0_ = normalize(lg_6.light_dir);
    float interact = (ptr_1 * lg_6.pointer_light);
    along01_ = ((lg_6.pointer_pos.y - g_6.half_size.y) / max(g_6.half_size.y, 1.0));
    if ((lg_6.glass_rect.z >= lg_6.glass_rect.w)) {
        along01_ = ((lg_6.pointer_pos.x - g_6.half_size.x) / max(g_6.half_size.x, 1.0));
    }
    float _e73 = along01_;
    float swing = ((clamp(_e73, -1.0, 1.0) * 0.7) * interact);
    float cs = cos(swing);
    float sn = sin(swing);
    vec2 l_dir = vec2(((l0_.x * cs) - (l0_.y * sn)), ((l0_.x * sn) + (l0_.y * cs)));
    float sigma_1 = max((g_6.min_half * 1.6), 1.0);
    float spot = (interact * exp((-(dot(dp_1, dp_1)) / ((2.0 * sigma_1) * sigma_1))));
    if ((lg_6.sheen > 0.0001)) {
        vec2 q_1 = (g_6.lp / max(g_6.half_size, vec2(1.0)));
        float along = dot(vec2((q_1.x * 0.35), q_1.y), l_dir);
        float sh = clamp((lg_6.sheen * smoothstep(0.0, 1.0, along)), 0.0, 1.0);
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
    float ndl = dot(g_6.n, l_dir);
    float key = pow(max(ndl, 0.0), 1.85);
    float fill = (pow(max(-(ndl), 0.0), 2.05) * 1.05);
    float dir_light = max(key, fill);
    float rim_w = max((lg_6.rim_width * 0.85), px_1);
    float d_rim = ((g_6.depth - (1.05 * px_1)) / rim_w);
    float rim_core = exp(((-0.5 * d_rim) * d_rim));
    float rim_halo = (pow(max((1.0 - (g_6.depth / (rim_w * 5.0))), 0.0), 2.4) * 0.12);
    spec_amt = ((lg_6.rim_light * ((dir_light * 0.89) + 0.11)) * (rim_core + rim_halo));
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
    if ((lg_6.grain > 0.0)) {
        float _e258 = grain_hash(floor(frag_coord));
        float gr = (_e258 - 0.5);
        vec4 _e261 = glass;
        float _e267 = glass.w;
        float _e274 = glass.w;
        glass = vec4(max((_e261.xyz + ((w_1 * (gr * lg_6.grain)) * _e267)), vec3(0.0)), _e274);
    }
    float bw = lg_6.border_width;
    float ib = (lg_6.inner_border.w * (1.0 - smoothstep((bw - (0.5 * px_1)), (bw + (0.5 * px_1)), g_6.depth)));
    vec4 _e294 = glass;
    vec4 _e295 = over(vec4((lg_6.inner_border.xyz * ib), ib), _e294);
    glass = _e295;
    vec4 _e296 = glass;
    glass = (_e296 * g_6.inside);
    float outside = (1.0 - g_6.inside);
    float ob_cov = (clamp((0.5 - ((g_6.d - bw) / px_1)), 0.0, 1.0) * outside);
    float ob = (lg_6.outer_border.w * ob_cov);
    float _e319 = sd_round_rect((g_6.lp - lg_6.shadow_offset), g_6.half_size, g_6.r);
    float sb = max(lg_6.shadow_blur, 0.001);
    float f_1 = (1.0 - smoothstep((-0.35 * sb), sb, _e319));
    float sa = (((lg_6.shadow_color.w * f_1) * f_1) * outside);
    under = vec4((lg_6.shadow_color.xyz * sa), sa);
    vec4 _e342 = under;
    vec4 _e343 = over(vec4((lg_6.outer_border.xyz * ob), ob), _e342);
    under = _e343;
    vec4 _e344 = glass;
    vec4 _e345 = under;
    vec4 _e346 = over(_e344, _e345);
    return _e346;
}


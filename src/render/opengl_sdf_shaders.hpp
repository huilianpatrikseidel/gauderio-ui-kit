#pragma once

namespace gauderio::ui::gl_detail {

// Unified GLSL Vertex/Fragment Shader Bodies (shared by GLSL 330 Core and GLSL 120 fallback).
inline constexpr const char* kGuikGlslVertBody = R"GLSL(
VS_IN vec2 a_pos;
VS_IN vec2 a_uv;
VS_IN vec4 a_rect;
VS_IN vec4 a_radii;
VS_IN vec4 a_fill_col;
VS_IN vec4 a_bdr_col;
VS_IN vec4 a_sec_col;
VS_IN vec4 a_params;

uniform vec2 u_viewport;

VS_OUT vec2 v_pos;
VS_OUT vec2 v_uv;
VS_OUT vec4 v_rect;
VS_OUT vec4 v_radii;
VS_OUT vec4 v_fill_col;
VS_OUT vec4 v_bdr_col;
VS_OUT vec4 v_sec_col;
VS_OUT vec4 v_params;

void main() {
    vec2 ndc = (a_pos / max(u_viewport, vec2(1.0, 1.0))) * 2.0 - 1.0;
    gl_Position = vec4(ndc.x, -ndc.y, 0.0, 1.0);
    v_pos      = a_pos;
    v_uv       = a_uv;
    v_rect     = a_rect;
    v_radii    = a_radii;
    v_fill_col = a_fill_col;
    v_bdr_col  = a_bdr_col;
    v_sec_col  = a_sec_col;
    v_params   = a_params;
}
)GLSL";

inline constexpr const char* kGuikGlslFragBody = R"GLSL(
FS_IN vec2 v_pos;
FS_IN vec2 v_uv;
FS_IN vec4 v_rect;
FS_IN vec4 v_radii;
FS_IN vec4 v_fill_col;
FS_IN vec4 v_bdr_col;
FS_IN vec4 v_sec_col;
FS_IN vec4 v_params;

uniform sampler2D u_tex;

float sdRoundedBox(vec2 p, vec2 b, vec4 r) {
    float rx = (p.x > 0.0) ? ((p.y > 0.0) ? r.z : r.y) : ((p.y > 0.0) ? r.w : r.x);
    rx = clamp(rx, 0.0, min(b.x, b.y));
    vec2 q = abs(p) - b + rx;
    return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - rx;
}

float erfApprox(float x) {
    float s = sign(x);
    float a = abs(x);
    float t = 1.0 + (0.278393 + (0.230389 + 0.078108 * (a * a)) * a) * a;
    t *= t;
    return s - s / (t * t);
}

vec3 hsvToSrgb(vec3 c) {
    vec4 K = vec4(1.0, 2.0 / 3.0, 1.0 / 3.0, 3.0);
    vec3 p = abs(fract(c.xxx + K.xyz) * 6.0 - K.www);
    return c.z * mix(K.xxx, clamp(p - K.xxx, 0.0, 1.0), c.y);
}

void main() {
    float kind = v_params.x;

    // Kind 5: Grayscale AA GlyphAtlas Text
    if (kind > 4.5 && kind < 5.5) {
        float cov = SAMPLE_TEX(u_tex, v_uv).r;
        FRAG_COLOR = vec4(v_fill_col.rgb, v_fill_col.a * cov);
        return;
    }
    // Kind 6: RGBA Textured Quad (Image / SVG Icon) with optional analytical SDF rounded-corner clip
    if (kind > 5.5 && kind < 6.5) {
        vec4 tcol = SAMPLE_TEX(u_tex, v_uv) * v_fill_col;
        if (max(max(v_radii.x, v_radii.y), max(v_radii.z, v_radii.w)) > 0.01) {
            vec2 hsz = v_rect.zw * 0.5;
            vec2 ctr = v_rect.xy + hsz;
            float dist = sdRoundedBox(v_pos - ctr, hsz, v_radii);
            tcol.a *= (1.0 - smoothstep(-0.65, 0.65, dist));
        }
        FRAG_COLOR = tcol;
        return;
    }

    // Kind 8: Analytical Anti-Aliased SDF Line Segment (Capsule)
    if (kind > 7.5 && kind < 8.5) {
        vec2 a = v_rect.xy;
        vec2 b = v_rect.zw;
        vec2 pa = v_pos - a;
        vec2 ba = b - a;
        float h = clamp(dot(pa, ba) / max(dot(ba, ba), 1e-6), 0.0, 1.0);
        float dist = length(pa - ba * h) - v_params.y;
        float cov = 1.0 - smoothstep(-0.75, 0.75, dist);
        FRAG_COLOR = vec4(v_fill_col.rgb, v_fill_col.a * cov);
        return;
    }

    vec2 half_sz = v_rect.zw * 0.5;
    vec2 center  = v_rect.xy + half_sz;
    vec2 p       = v_pos - center;
    float bw     = v_params.y;
    float d      = sdRoundedBox(p, half_sz, v_radii);

    // Kind 0 / 3: Analytical RoundedBox (+ optional SDF-clipped bottom/top accent bar or diagonal hatch)
    if (kind < 0.5 || (kind > 2.5 && kind < 3.5)) {
        float fill_a = 1.0 - smoothstep(-0.65, 0.65, d);
        vec4 base_col = v_fill_col;
        if (kind > 2.5) {
            float stripe = mod(floor(v_pos.x + v_pos.y), 6.0);
            if (stripe < 2.0) base_col = mix(base_col, v_sec_col, 0.78);
        } else if (v_sec_col.a > 0.0) {
            if (v_params.z > 0.0) {
                float bar_top = (v_rect.y + v_rect.w) - v_params.z;
                float bar_mix = smoothstep(bar_top - 0.5, bar_top + 0.5, v_pos.y);
                base_col = mix(base_col, v_sec_col, bar_mix);
            }
            if (v_params.w > 0.0) {
                float bar_bot = v_rect.y + v_params.w;
                float bar_mix = 1.0 - smoothstep(bar_bot - 0.5, bar_bot + 0.5, v_pos.y);
                base_col = mix(base_col, v_sec_col, bar_mix);
            }
        }
        if (bw > 0.0 && v_bdr_col.a > 0.0) {
            float inner_a = 1.0 - smoothstep(-bw - 0.65, -bw + 0.65, d);
            float border_mix = 1.0 - inner_a;
            vec3 rgb = (base_col.a > 0.001) ? mix(base_col.rgb, v_bdr_col.rgb, border_mix) : v_bdr_col.rgb;
            float alpha = mix(base_col.a, v_bdr_col.a, border_mix) * fill_a;
            FRAG_COLOR = vec4(rgb, alpha);
            return;
        }
        FRAG_COLOR = vec4(base_col.rgb, base_col.a * fill_a);
        return;
    }
    // Kind 1: Analytical Gaussian Shadow (erf)
    if (kind < 1.5) {
        float sigma = max(1.0, v_params.z);
        float a = 0.5 * (1.0 - erfApprox(d / (sigma * 1.41421356)));
        FRAG_COLOR = vec4(v_fill_col.rgb, v_fill_col.a * a);
        return;
    }
    // Kind 2: Analytical SDF Arc (Knob / ProgressIndicator) with smooth AA ends
    if (kind < 2.5) {
        float rad = min(half_sz.x, half_sz.y);
        float dist = abs(length(p) - rad) - bw * 0.5;
        float cov = 1.0 - smoothstep(-0.70, 0.70, dist);
        float ang = (abs(p.x) + abs(p.y) > 1e-6) ? degrees(atan(p.y, p.x)) : 0.0;
        if (ang < 0.0) ang += 360.0;
        float start_a = mod(mod(v_params.z, 360.0) + 360.0, 360.0);
        float sweep = max(0.0, v_params.w);
        float rel = mod(ang - start_a + 360.0, 360.0);
        float px_per_deg = max(0.01, rad * 0.01745329);
        float aa_deg = 0.85 / px_per_deg;
        float in_arc = (sweep >= 359.9) ? 1.0 :
                       (smoothstep(-aa_deg, aa_deg, rel) * (1.0 - smoothstep(sweep - aa_deg, sweep + aa_deg, rel)));
        FRAG_COLOR = vec4(v_fill_col.rgb, v_fill_col.a * cov * in_arc);
        return;
    }
    // Kind 4: ColorPicker SV / Hue / Alpha Plane
    if (kind < 4.5) {
        float mask_a = 1.0 - smoothstep(-0.65, 0.65, d);
        int mode = int(v_params.w + 0.5);
        if (mode == 0) {
            FRAG_COLOR = vec4(hsvToSrgb(vec3(v_params.z / 360.0, v_uv.x, 1.0 - v_uv.y)), mask_a);
            return;
        }
        if (mode == 1) {
            FRAG_COLOR = vec4(hsvToSrgb(vec3(v_uv.x, 1.0, 1.0)), mask_a);
            return;
        }
        vec2 cell = floor(v_pos / 6.0);
        vec3 bg = mix(vec3(0.18, 0.18, 0.20), vec3(0.28, 0.28, 0.31), mod(cell.x + cell.y, 2.0));
        FRAG_COLOR = vec4(mix(bg, v_fill_col.rgb, v_uv.x), mask_a);
        return;
    }
    // Kind 7: Procedural SplashWindow Animated Backdrop
    {
        float card_mask = 1.0 - smoothstep(-0.6, 0.6, d);
        float right_mask = smoothstep(0.42, 0.86, v_uv.x) * (1.0 - smoothstep(0.50, 0.68, v_uv.y)) * 0.62;
        vec2 sp = vec2((v_uv.x - 0.76) * 2.4, (v_uv.y - 0.36) * 2.0);
        float t = v_params.z * 0.45;
        int pat = int(v_params.w + 0.5);
        vec3 c1 = v_fill_col.rgb;
        vec3 c2 = v_bdr_col.rgb;
        vec3 c3 = v_sec_col.rgb;
        vec3 col = vec3(0.0, 0.0, 0.0);
        float alpha = 0.0;

        if (pat <= 0) {
            float w1 = sin(sp.y * 2.4 + t) * 0.28 + cos(sp.y * 1.3 - t * 0.7) * 0.14;
            float w2 = cos(sp.y * 2.0 - t * 0.85) * 0.30 + sin(sp.y * 2.9 + t * 0.5) * 0.11;
            float d1 = abs(sp.x - w1);
            float d2 = abs(sp.x - w2 - 0.24);
            float f1 = exp(-d1 * 3.4);
            float f2 = exp(-d2 * 3.8);
            float cr = exp(-d1 * 22.0) * 0.72 + exp(-d2 * 20.0) * 0.50;
            col = c1 * f1 * 0.58 + c2 * f2 * 0.52 + mix(c3, vec3(1.0, 1.0, 1.0), 0.35) * cr;
            alpha = clamp(f1 * 0.44 + f2 * 0.40 + cr * 0.48, 0.0, 1.0) * right_mask;
        } else if (pat == 1) {
            float a1 = sin(sp.x * 2.8 + sp.y * 1.4 + t) * 0.25;
            float a2 = cos(sp.x * 2.1 - sp.y * 1.9 - t * 0.8) * 0.25;
            float d1 = abs(sp.x + a1);
            float d2 = abs(sp.x - 0.26 + a2);
            float b1 = exp(-d1 * 3.0);
            float b2 = exp(-d2 * 3.5);
            float rd = exp(-d1 * 18.0) * 0.65;
            col = c1 * b1 * 0.54 + c2 * b2 * 0.50 + c3 * rd;
            alpha = clamp(b1 * 0.40 + b2 * 0.38 + rd * 0.45, 0.0, 1.0) * right_mask;
        } else if (pat == 2) { // HarmonicWaves
            float acc = 0.0;
            for (int k = 0; k < 4; ++k) {
                float fi = float(k);
                float y = sin(sp.x * (2.2 + fi * 0.6) + t * (0.8 + fi * 0.2) + fi) * 0.26;
                acc += exp(-abs(sp.y - y + (fi - 1.5) * 0.16) * 14.0) * (0.45 - fi * 0.06);
            }
            col = mix(c1, c2, clamp(v_uv.y, 0.0, 1.0)) * acc * 1.3;
            alpha = clamp(acc, 0.0, 1.0) * right_mask;
        } else if (pat == 3) { // NebulaContours
            vec2 np = vec2(sp.x * 0.85, sp.y * 1.15);
            float d0 = length(np) + 0.18 * sin(sp.x * 3.0 + t) * cos(sp.y * 2.6 - t * 0.7);
            float rings = pow(0.5 + 0.5 * cos(d0 * 18.0 - t * 2.0), 6.0);
            float glow = exp(-d0 * 1.4);
            col = mix(c1, c2, rings) * (glow * 0.5 + rings * 0.75);
            alpha = clamp(glow * 0.35 + rings * 0.45, 0.0, 1.0) * right_mask;
        } else if (pat == 4) { // AcousticRings
            float dist = length(vec2(sp.x - 0.35, sp.y));
            float wave = pow(0.5 + 0.5 * sin(dist * 22.0 - t * 3.0), 8.0) * exp(-dist * 1.1);
            float bloom = exp(-dist * 1.6) * 0.42;
            col = c1 * (bloom + wave * 0.9) + c3 * wave * 0.4;
            alpha = clamp(bloom + wave * 0.6, 0.0, 1.0) * right_mask;
        } else { // 5: SolarCaustics
            float va = sin(sp.x * 4.0 + t) + cos(sp.y * 3.5 - t * 0.8);
            float vb = sin((sp.x + sp.y) * 3.2 - t * 0.6);
            float caust = pow(clamp(1.0 - abs(va + vb) * 0.38, 0.0, 1.0), 4.0);
            col = mix(c1, c2, caust) * (0.35 + caust * 0.95);
            alpha = clamp(caust * 0.72, 0.0, 1.0) * right_mask;
        }
        FRAG_COLOR = vec4(clamp(col, 0.0, 1.0), alpha * card_mask * v_fill_col.a);
    }
}
)GLSL";

} // namespace gauderio::ui::gl_detail

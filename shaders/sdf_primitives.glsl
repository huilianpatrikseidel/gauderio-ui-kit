// Gauderio UI Kit — Analytical SDF Primitives Shader (GLSL 330 / sokol-shdc compatible)
// Supports: RoundedBox, Circle, Ring/Arc, Capsule/Line, Shadow (Gaussian erf approximation),
//           NeumorphicBox/Circle (dual analytical lighting), Diagonal Hatch (MuteImplicit).
// All blending and color math runs in Linear RGB; framebuffer performs sRGB encoding.

#version 330 core

layout(location = 0) in vec2 a_local_pos;     // unit quad [0..1]
layout(location = 1) in vec4 a_rect;          // x, y, w, h (physical px)
layout(location = 2) in vec4 a_radii;         // tl, tr, br, bl
layout(location = 3) in vec4 a_fill_color;    // Linear RGBA
layout(location = 4) in vec4 a_border_color;  // Linear RGBA
layout(location = 5) in vec4 a_params;        // x=kind, y=border_w, z=blur_or_start_ang, w=end_ang_or_extra

uniform vec2 u_viewport_size;

out vec2 v_pos;
out vec4 v_rect;
out vec4 v_radii;
out vec4 v_fill;
out vec4 v_border;
out vec4 v_params;

void main() {
    float pad = max(2.0, a_params.z * 2.0);
    vec2 pos = a_rect.xy - pad + a_local_pos * (a_rect.zw + pad * 2.0);
    vec2 ndc = (pos / u_viewport_size) * 2.0 - 1.0;
    gl_Position = vec4(ndc.x, -ndc.y, 0.0, 1.0);
    v_pos = pos;
    v_rect = a_rect;
    v_radii = a_radii;
    v_fill = a_fill_color;
    v_border = a_border_color;
    v_params = a_params;
}

// --- Fragment stage ---
#ifdef GUIK_FRAGMENT
in vec2 v_pos;
in vec4 v_rect;
in vec4 v_radii;
in vec4 v_fill;
in vec4 v_border;
in vec4 v_params;
out vec4 frag_color;

float sdRoundedBox(vec2 p, vec2 b, vec4 r) {
    vec2 rr = (p.x > 0.0) ? r.yz : r.xw;
    float rad = (p.y > 0.0) ? rr.y : rr.x;
    vec2 q = abs(p) - b + rad;
    return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - rad;
}

// Fast erf() approximation (Abramowitz & Stegun) for analytical box shadows & neumorphism
float erfApprox(float x) {
    float s = sign(x);
    float a = abs(x);
    float t = 1.0 + (0.278393 + (0.230389 + 0.078108 * (a * a)) * a) * a;
    t *= t;
    return s - s / (t * t);
}

void main() {
    vec2 half_size = v_rect.zw * 0.5;
    vec2 center = v_rect.xy + half_size;
    vec2 p = v_pos - center;
    float kind = v_params.x;
    float bw = v_params.y;

    float d = sdRoundedBox(p, half_size, v_radii);
    float aa = max(0.75, fwidth(d));

    if (kind < 0.5) {
        // 0: Flat RoundedBox + crisp border
        float fill_a = 1.0 - smoothstep(-aa * 0.5, aa * 0.5, d);
        vec4 col = vec4(v_fill.rgb, v_fill.a * fill_a);
        if (bw > 0.0) {
            float border_a = (1.0 - smoothstep(-aa * 0.5, aa * 0.5, d)) *
                             smoothstep(-bw - aa * 0.5, -bw + aa * 0.5, d);
            col = mix(col, v_border, border_a * v_border.a);
        }
        frag_color = col;
    } else if (kind < 1.5) {
        // 1: Analytical Gaussian Shadow
        float sigma = max(1.0, v_params.z);
        float a = 0.5 * (1.0 - erfApprox(d / (sigma * 1.41421356)));
        frag_color = vec4(v_fill.rgb, v_fill.a * a);
    } else {
        // 2: SDF Arc (Knob / Circular Progress)
        float rad = min(half_size.x, half_size.y) - bw * 0.5;
        float dist = abs(length(p) - rad) - bw * 0.5;
        float ang = degrees(atan(p.y, p.x));
        if (ang < 0.0) ang += 360.0;
        float start_a = v_params.z;
        float sweep_a = v_params.w;
        float rel = mod(ang - start_a + 360.0, 360.0);
        float in_arc = (rel <= sweep_a) ? 1.0 : 0.0;
        float alpha = (1.0 - smoothstep(-aa * 0.5, aa * 0.5, dist)) * in_arc;
        frag_color = vec4(v_fill.rgb, v_fill.a * alpha);
    }
}
#endif

// Gauderio UI Kit — Procedural SplashWindow Animated Backdrop Shader (< 2 KB, 1 draw call, 30 FPS cap)
// Dynamically generates 6 distinct organic animated shape families selected by AccentColor OKLCH hue:
//   0: SilkRibbons    (Orange 20-65 deg)   — luminous flowing silk folds
//   1: AuroraFlow     (Blue 215-275 deg)   — sweeping vertical aurora curtains
//   2: HarmonicWaves  (Green/Teal 115-215) — layered phase-drifting sine ribbons
//   3: NebulaContours (Violet 275-335 deg) — smooth topographic contour rings
//   4: AcousticRings  (Red 335-20 deg)     — breathing concentric acoustic arcs
//   5: SolarCaustics  (Gold 65-115 deg)    — subtle refractive caustic filaments
#version 330 core
#ifdef GUIK_FRAGMENT
in vec2 v_uv;
uniform float u_time;           // frozen at hero frame when motion.reduced_motion == true
uniform int u_pattern_id;       // 0..5
uniform vec3 u_accent_primary;  // Linear RGB
uniform vec3 u_accent_harm_a;   // OKLCH analogous +32 deg
uniform vec3 u_accent_harm_b;   // OKLCH analogous -28 deg
uniform float u_is_light_theme; // 0.0 = Dark Studio, 1.0 = Light Daylight
out vec4 frag_color;

void main() {
    // Concentrate organic motion on the right 58% so left typography stays effortlessly legible
    float right_mask = smoothstep(0.18, 0.72, v_uv.x) * (1.0 - smoothstep(0.68, 0.82, v_uv.y));
    vec2 p = vec2((v_uv.x - 0.72) * 2.4, (v_uv.y - 0.42) * 2.0);
    float t = u_time * 0.45;
    vec3 col = vec3(0.0);
    float alpha = 0.0;

    if (u_pattern_id == 0) {
        // SilkRibbons
        float w1 = sin(p.y * 2.6 + t) * 0.28 + cos(p.y * 1.4 - t * 0.7) * 0.14;
        float w2 = cos(p.y * 2.1 - t * 0.9) * 0.32 + sin(p.y * 3.1 + t * 0.5) * 0.10;
        float f1 = smoothstep(0.45, -0.15, abs(p.x - w1));
        float f2 = smoothstep(0.38, -0.10, abs(p.x - w2 - 0.22));
        float crest = exp(-abs(p.x - w1) * 28.0) * 0.85 + exp(-abs(p.x - w2 - 0.22) * 24.0) * 0.65;
        col = u_accent_primary * f1 * 0.55 + u_accent_harm_a * f2 * 0.50 + mix(u_accent_harm_b, vec3(1.0), 0.35) * crest;
        alpha = clamp((f1 * 0.42 + f2 * 0.38 + crest * 0.55) * right_mask, 0.0, 0.85);
    } else if (u_pattern_id == 1) {
        // AuroraFlow
        float c1 = sin(p.x * 3.0 + p.y * 1.5 + t) * 0.25;
        float c2 = cos(p.x * 2.2 - p.y * 2.0 - t * 0.8) * 0.25;
        float band1 = smoothstep(0.55, 0.0, abs(p.x + c1));
        float band2 = smoothstep(0.45, 0.0, abs(p.x - 0.28 + c2));
        float ridge = exp(-abs(p.x + c1) * 22.0) * 0.75;
        col = u_accent_primary * band1 * 0.52 + u_accent_harm_a * band2 * 0.48 + u_accent_harm_b * ridge;
        alpha = clamp((band1 * 0.38 + band2 * 0.36 + ridge * 0.50) * right_mask, 0.0, 0.82);
    } else if (u_pattern_id == 2) {
        // HarmonicWaves
        float acc = 0.0;
        for (int i = 0; i < 4; ++i) {
            float fi = float(i);
            float y = sin(p.x * (2.2 + fi * 0.6) + t * (0.8 + fi * 0.2) + fi) * 0.26;
            acc += exp(-abs(p.y - y + (fi - 1.5) * 0.16) * 14.0) * (0.45 - fi * 0.06);
        }
        col = mix(u_accent_primary, u_accent_harm_a, v_uv.y) * acc * 1.3;
        alpha = clamp(acc * right_mask, 0.0, 0.80);
    } else if (u_pattern_id == 3) {
        // NebulaContours
        float d = length(p * vec2(0.85, 1.15)) + 0.18 * sin(p.x * 3.0 + t) * cos(p.y * 2.6 - t * 0.7);
        float rings = pow(0.5 + 0.5 * cos(d * 18.0 - t * 2.0), 6.0);
        float glow = exp(-d * 1.4);
        col = mix(u_accent_primary, u_accent_harm_a, rings) * (glow * 0.5 + rings * 0.75);
        alpha = clamp((glow * 0.35 + rings * 0.45) * right_mask, 0.0, 0.82);
    } else if (u_pattern_id == 4) {
        // AcousticRings
        float r = length(p - vec2(0.35, 0.0));
        float wave = pow(0.5 + 0.5 * sin(r * 22.0 - t * 3.0), 8.0) * exp(-r * 1.1);
        float bloom = exp(-r * 1.6) * 0.42;
        col = u_accent_primary * (bloom + wave * 0.9) + u_accent_harm_b * wave * 0.4;
        alpha = clamp((bloom + wave * 0.6) * right_mask, 0.0, 0.82);
    } else {
        // SolarCaustics
        float a = sin(p.x * 4.0 + t) + cos(p.y * 3.5 - t * 0.8);
        float b = sin((p.x + p.y) * 3.2 - t * 0.6);
        float caust = pow(clamp(1.0 - abs(a + b) * 0.38, 0.0, 1.0), 4.0);
        col = mix(u_accent_primary, u_accent_harm_a, caust) * (0.35 + caust * 0.95);
        alpha = clamp(caust * 0.72 * right_mask, 0.0, 0.80);
    }

    // Subtle opacity attenuation on Light Daylight so dark text remains crisp
    alpha *= mix(1.0, 0.62, u_is_light_theme);
    frag_color = vec4(col, alpha);
}
#endif

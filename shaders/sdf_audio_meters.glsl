// Gauderio UI Kit — Music Visual Metering Shader (100% UI Display — Zero DSP!)
// Renders segmented LED LevelMeters, Waveform peak columns, and Spectrogram color LUTs.
#version 330 core
#ifdef GUIK_FRAGMENT
in vec2 v_uv;
uniform float u_level_norm;      // [0..1] pre-computed peak
uniform float u_peak_hold_norm;  // [0..1] display-only peak hold
uniform int u_segments;          // e.g. 24
uniform vec3 u_col_low;
uniform vec3 u_col_mid;
uniform vec3 u_col_high;
uniform vec3 u_col_off;
out vec4 frag_color;

void main() {
    float seg_f = (1.0 - v_uv.y) * float(u_segments);
    float seg_idx = floor(seg_f);
    float seg_frac = fract(seg_f);
    if (seg_frac < 0.22) discard;

    float norm = (seg_idx + 0.5) / float(u_segments);
    vec3 active_col = (norm > 0.88) ? u_col_high : ((norm > 0.68) ? u_col_mid : u_col_low);
    bool lit = norm <= u_level_norm;
    bool hold = abs(norm - u_peak_hold_norm) < (0.6 / float(u_segments));
    frag_color = vec4((lit || hold) ? active_col : u_col_off, 1.0);
}
#endif

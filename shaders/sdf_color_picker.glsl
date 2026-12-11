// Gauderio UI Kit — Procedural ColorPicker Shader (SV Plane, Hue Bar, Alpha Checkerboard)
#version 330 core
#ifdef GUIK_FRAGMENT
in vec2 v_uv;
uniform int u_mode;       // 0 = SV Plane, 1 = Hue Bar, 2 = Alpha Bar + Checkerboard
uniform float u_hue;      // [0..360]
uniform vec4 u_base_rgba; // Selected color
out vec4 frag_color;

vec3 hsvToSrgb(vec3 c) {
    vec4 K = vec4(1.0, 2.0 / 3.0, 1.0 / 3.0, 3.0);
    vec3 p = abs(fract(c.xxx + K.xyz) * 6.0 - K.www);
    return c.z * mix(K.xxx, clamp(p - K.xxx, 0.0, 1.0), c.y);
}

void main() {
    if (u_mode == 0) {
        frag_color = vec4(hsvToSrgb(vec3(u_hue / 360.0, v_uv.x, 1.0 - v_uv.y)), 1.0);
    } else if (u_mode == 1) {
        frag_color = vec4(hsvToSrgb(vec3(v_uv.x, 1.0, 1.0)), 1.0);
    } else {
        vec2 cell = floor(gl_FragCoord.xy / 6.0);
        float chk = mod(cell.x + cell.y, 2.0);
        vec3 bg = mix(vec3(0.18), vec3(0.28), chk);
        frag_color = vec4(mix(bg, u_base_rgba.rgb, v_uv.x), 1.0);
    }
}
#endif

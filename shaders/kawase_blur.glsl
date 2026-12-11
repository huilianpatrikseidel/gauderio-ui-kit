// Gauderio UI Kit — Dual Kawase Backdrop Blur (Downsample & Upsample 1/4 res)
#version 330 core
#ifdef GUIK_FRAGMENT
in vec2 v_uv;
uniform sampler2D u_tex;
uniform vec2 u_halfpixel;
uniform float u_offset;
uniform int u_is_upsample;
out vec4 frag_color;

void main() {
    vec2 off = u_halfpixel * u_offset;
    if (u_is_upsample == 0) {
        vec4 sum = texture(u_tex, v_uv) * 4.0;
        sum += texture(u_tex, v_uv - off);
        sum += texture(u_tex, v_uv + off);
        sum += texture(u_tex, v_uv + vec2(off.x, -off.y));
        sum += texture(u_tex, v_uv - vec2(off.x, -off.y));
        frag_color = sum / 8.0;
    } else {
        vec4 sum = texture(u_tex, v_uv + vec2(-off.x * 2.0, 0.0));
        sum += texture(u_tex, v_uv + vec2(-off.x, off.y)) * 2.0;
        sum += texture(u_tex, v_uv + vec2(0.0, off.y * 2.0));
        sum += texture(u_tex, v_uv + vec2(off.x, off.y)) * 2.0;
        sum += texture(u_tex, v_uv + vec2(off.x * 2.0, 0.0));
        sum += texture(u_tex, v_uv + vec2(off.x, -off.y)) * 2.0;
        sum += texture(u_tex, v_uv + vec2(0.0, -off.y * 2.0));
        sum += texture(u_tex, v_uv + vec2(-off.x, -off.y)) * 2.0;
        frag_color = sum / 12.0;
    }
}
#endif

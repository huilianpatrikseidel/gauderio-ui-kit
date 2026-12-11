#if !defined(_WIN32) && !defined(__APPLE__)

#include "guik/render/sdf_renderer.hpp"
#include "guik/render/offscreen_renderer.hpp"
#include "sdf_batch_encoder.hpp"

#include <SDL3/SDL.h>
#define SDL_OPENGL_1_FUNCTION_TYPEDEFS
#include <SDL3/SDL_opengl.h>
#include <SDL3/SDL_opengl_glext.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

#if defined(__linux__) && __has_include(<X11/Xlib.h>) && __has_include(<GL/glx.h>) && __has_include(<GL/glxext.h>)
#define GUIK_HAS_GLX_EMBED 1
#include <dlfcn.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <GL/glx.h>
#include <GL/glxext.h>
#ifdef None
#undef None
#endif
#ifdef Status
#undef Status
#endif
#ifdef Bool
#undef Bool
#endif
#ifdef Always
#undef Always
#endif
#else
#define GUIK_HAS_GLX_EMBED 0
#endif

namespace gauderio::ui {

namespace {

// Unified GLSL Vertex/Fragment Shader Bodies (shared by GLSL 330 Core and GLSL 120 fallback).
static constexpr const char* kGuikGlslVertBody = R"GLSL(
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

static constexpr const char* kGuikGlslFragBody = R"GLSL(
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
        } else {
            float r = length(sp);
            float wv = pow(0.5 + 0.5 * cos(r * 16.0 - t * 2.5), 5.0);
            float gl = exp(-r * 1.3);
            col = mix(c1, c2, wv) * (gl * 0.45 + wv * 0.75);
            alpha = clamp(gl * 0.35 + wv * 0.48, 0.0, 1.0) * right_mask;
        }
        FRAG_COLOR = vec4(clamp(col, 0.0, 1.0), alpha * card_mask * v_fill_col.a);
    }
}
)GLSL";

struct GLProcs {
    PFNGLENABLEPROC Enable{nullptr};
    PFNGLDISABLEPROC Disable{nullptr};
    PFNGLCLEARCOLORPROC ClearColor{nullptr};
    PFNGLCLEARPROC Clear{nullptr};
    PFNGLVIEWPORTPROC Viewport{nullptr};
    PFNGLSCISSORPROC Scissor{nullptr};
    PFNGLBLENDFUNCSEPARATEPROC BlendFuncSeparate{nullptr};
    PFNGLGENTEXTURESPROC GenTextures{nullptr};
    PFNGLDELETETEXTURESPROC DeleteTextures{nullptr};
    PFNGLBINDTEXTUREPROC BindTexture{nullptr};
    PFNGLTEXIMAGE2DPROC TexImage2D{nullptr};
    PFNGLTEXSUBIMAGE2DPROC TexSubImage2D{nullptr};
    PFNGLTEXPARAMETERIPROC TexParameteri{nullptr};
    PFNGLPIXELSTOREIPROC PixelStorei{nullptr};
    PFNGLACTIVETEXTUREPROC ActiveTexture{nullptr};
    PFNGLDRAWARRAYSPROC DrawArrays{nullptr};
    PFNGLREADPIXELSPROC ReadPixels{nullptr};
    PFNGLGETSTRINGPROC GetString{nullptr};
    PFNGLFLUSHPROC Flush{nullptr};
    PFNGLFINISHPROC Finish{nullptr};
    PFNGLGENBUFFERSPROC GenBuffers{nullptr};
    PFNGLDELETEBUFFERSPROC DeleteBuffers{nullptr};
    PFNGLBINDBUFFERPROC BindBuffer{nullptr};
    PFNGLBUFFERDATAPROC BufferData{nullptr};
    PFNGLBUFFERSUBDATAPROC BufferSubData{nullptr};
    PFNGLENABLEVERTEXATTRIBARRAYPROC EnableVertexAttribArray{nullptr};
    PFNGLVERTEXATTRIBPOINTERPROC VertexAttribPointer{nullptr};
    PFNGLBINDATTRIBLOCATIONPROC BindAttribLocation{nullptr};
    PFNGLCREATESHADERPROC CreateShader{nullptr};
    PFNGLDELETESHADERPROC DeleteShader{nullptr};
    PFNGLSHADERSOURCEPROC ShaderSource{nullptr};
    PFNGLCOMPILESHADERPROC CompileShader{nullptr};
    PFNGLGETSHADERIVPROC GetShaderiv{nullptr};
    PFNGLGETSHADERINFOLOGPROC GetShaderInfoLog{nullptr};
    PFNGLCREATEPROGRAMPROC CreateProgram{nullptr};
    PFNGLDELETEPROGRAMPROC DeleteProgram{nullptr};
    PFNGLATTACHSHADERPROC AttachShader{nullptr};
    PFNGLLINKPROGRAMPROC LinkProgram{nullptr};
    PFNGLGETPROGRAMIVPROC GetProgramiv{nullptr};
    PFNGLGETPROGRAMINFOLOGPROC GetProgramInfoLog{nullptr};
    PFNGLUSEPROGRAMPROC UseProgram{nullptr};
    PFNGLGETUNIFORMLOCATIONPROC GetUniformLocation{nullptr};
    PFNGLUNIFORM2FPROC Uniform2f{nullptr};
    PFNGLUNIFORM1IPROC Uniform1i{nullptr};
    // GL 3.3 Core VAOs (optional in GL 2.1)
    PFNGLGENVERTEXARRAYSPROC GenVertexArrays{nullptr};
    PFNGLDELETEVERTEXARRAYSPROC DeleteVertexArrays{nullptr};
    PFNGLBINDVERTEXARRAYPROC BindVertexArray{nullptr};
    // FBOs (core in GL 3.0+, ARB/EXT_framebuffer_object in GL 2.1)
    PFNGLGENFRAMEBUFFERSPROC GenFramebuffers{nullptr};
    PFNGLDELETEFRAMEBUFFERSPROC DeleteFramebuffers{nullptr};
    PFNGLBINDFRAMEBUFFERPROC BindFramebuffer{nullptr};
    PFNGLFRAMEBUFFERTEXTURE2DPROC FramebufferTexture2D{nullptr};
    PFNGLCHECKFRAMEBUFFERSTATUSPROC CheckFramebufferStatus{nullptr};

    using GetProcFn = void* (*)(const char* name, void* user);

    template <typename Fn>
    static bool loadOne(GetProcFn get_proc, void* user, Fn& out, const char* name,
                        const char* fallback_name = nullptr) {
        out = reinterpret_cast<Fn>(get_proc(name, user));
        if (!out && fallback_name) {
            out = reinterpret_cast<Fn>(get_proc(fallback_name, user));
        }
        return out != nullptr;
    }

    bool loadAll(GetProcFn get_proc, void* user, bool require_vao, bool& out_has_fbo) {
        const bool base_ok =
            loadOne(get_proc, user, Enable, "glEnable") &&
            loadOne(get_proc, user, Disable, "glDisable") &&
            loadOne(get_proc, user, ClearColor, "glClearColor") &&
            loadOne(get_proc, user, Clear, "glClear") &&
            loadOne(get_proc, user, Viewport, "glViewport") &&
            loadOne(get_proc, user, Scissor, "glScissor") &&
            loadOne(get_proc, user, BlendFuncSeparate, "glBlendFuncSeparate") &&
            loadOne(get_proc, user, GenTextures, "glGenTextures") &&
            loadOne(get_proc, user, DeleteTextures, "glDeleteTextures") &&
            loadOne(get_proc, user, BindTexture, "glBindTexture") &&
            loadOne(get_proc, user, TexImage2D, "glTexImage2D") &&
            loadOne(get_proc, user, TexSubImage2D, "glTexSubImage2D") &&
            loadOne(get_proc, user, TexParameteri, "glTexParameteri") &&
            loadOne(get_proc, user, PixelStorei, "glPixelStorei") &&
            loadOne(get_proc, user, ActiveTexture, "glActiveTexture") &&
            loadOne(get_proc, user, DrawArrays, "glDrawArrays") &&
            loadOne(get_proc, user, ReadPixels, "glReadPixels") &&
            loadOne(get_proc, user, GetString, "glGetString") &&
            loadOne(get_proc, user, Flush, "glFlush") &&
            loadOne(get_proc, user, Finish, "glFinish") &&
            loadOne(get_proc, user, GenBuffers, "glGenBuffers") &&
            loadOne(get_proc, user, DeleteBuffers, "glDeleteBuffers") &&
            loadOne(get_proc, user, BindBuffer, "glBindBuffer") &&
            loadOne(get_proc, user, BufferData, "glBufferData") &&
            loadOne(get_proc, user, BufferSubData, "glBufferSubData") &&
            loadOne(get_proc, user, EnableVertexAttribArray, "glEnableVertexAttribArray") &&
            loadOne(get_proc, user, VertexAttribPointer, "glVertexAttribPointer") &&
            loadOne(get_proc, user, BindAttribLocation, "glBindAttribLocation") &&
            loadOne(get_proc, user, CreateShader, "glCreateShader") &&
            loadOne(get_proc, user, DeleteShader, "glDeleteShader") &&
            loadOne(get_proc, user, ShaderSource, "glShaderSource") &&
            loadOne(get_proc, user, CompileShader, "glCompileShader") &&
            loadOne(get_proc, user, GetShaderiv, "glGetShaderiv") &&
            loadOne(get_proc, user, GetShaderInfoLog, "glGetShaderInfoLog") &&
            loadOne(get_proc, user, CreateProgram, "glCreateProgram") &&
            loadOne(get_proc, user, DeleteProgram, "glDeleteProgram") &&
            loadOne(get_proc, user, AttachShader, "glAttachShader") &&
            loadOne(get_proc, user, LinkProgram, "glLinkProgram") &&
            loadOne(get_proc, user, GetProgramiv, "glGetProgramiv") &&
            loadOne(get_proc, user, GetProgramInfoLog, "glGetProgramInfoLog") &&
            loadOne(get_proc, user, UseProgram, "glUseProgram") &&
            loadOne(get_proc, user, GetUniformLocation, "glGetUniformLocation") &&
            loadOne(get_proc, user, Uniform2f, "glUniform2f") &&
            loadOne(get_proc, user, Uniform1i, "glUniform1i");
        if (!base_ok) return false;

        const bool vao_ok =
            loadOne(get_proc, user, GenVertexArrays, "glGenVertexArrays") &&
            loadOne(get_proc, user, DeleteVertexArrays, "glDeleteVertexArrays") &&
            loadOne(get_proc, user, BindVertexArray, "glBindVertexArray");
        if (require_vao && !vao_ok) return false;

        out_has_fbo =
            loadOne(get_proc, user, GenFramebuffers, "glGenFramebuffers", "glGenFramebuffersEXT") &&
            loadOne(get_proc, user, DeleteFramebuffers, "glDeleteFramebuffers", "glDeleteFramebuffersEXT") &&
            loadOne(get_proc, user, BindFramebuffer, "glBindFramebuffer", "glBindFramebufferEXT") &&
            loadOne(get_proc, user, FramebufferTexture2D, "glFramebufferTexture2D", "glFramebufferTexture2DEXT") &&
            loadOne(get_proc, user, CheckFramebufferStatus, "glCheckFramebufferStatus", "glCheckFramebufferStatusEXT");
        return true;
    }
};

void* sdlGlProcLookup(const char* name, void*) {
    return reinterpret_cast<void*>(SDL_GL_GetProcAddress(name));
}

#if GUIK_HAS_GLX_EMBED
struct GlxLoader {
    void* lib_x11{nullptr};
    void* lib_glx{nullptr};

    int (*XInitThreadsFn)(){nullptr};
    ::Display* (*XOpenDisplayFn)(const char*){nullptr};
    int (*XCloseDisplayFn)(::Display*){nullptr};
    int (*XDefaultScreenFn)(::Display*){nullptr};
    ::Window (*XDefaultRootWindowFn)(::Display*){nullptr};
    int (*XGetWindowAttributesFn)(::Display*, ::Window, XWindowAttributes*){nullptr};
    ::Colormap (*XCreateColormapFn)(::Display*, ::Window, Visual*, int){nullptr};
    int (*XFreeColormapFn)(::Display*, ::Colormap){nullptr};
    ::Window (*XCreateWindowFn)(::Display*, ::Window, int, int, unsigned int, unsigned int,
                                unsigned int, int, unsigned int, Visual*, unsigned long,
                                XSetWindowAttributes*){nullptr};
    int (*XDestroyWindowFn)(::Display*, ::Window){nullptr};
    int (*XMapWindowFn)(::Display*, ::Window){nullptr};
    int (*XResizeWindowFn)(::Display*, ::Window, unsigned int, unsigned int){nullptr};
    int (*XFlushFn)(::Display*){nullptr};
    int (*XSyncFn)(::Display*, int){nullptr};
    int (*XFreeFn)(void*){nullptr};
    VisualID (*XVisualIDFromVisualFn)(Visual*){nullptr};

    GLXFBConfig* (*ChooseFBConfig)(::Display*, int, const int*, int*){nullptr};
    XVisualInfo* (*GetVisualFromFBConfig)(::Display*, GLXFBConfig){nullptr};
    GLXContext (*CreateNewContext)(::Display*, GLXFBConfig, int, GLXContext, int){nullptr};
    void (*DestroyContext)(::Display*, GLXContext){nullptr};
    int (*MakeCurrent)(::Display*, GLXDrawable, GLXContext){nullptr};
    void (*SwapBuffers)(::Display*, GLXDrawable){nullptr};
    __GLXextFuncPtr (*GetProcAddressARB)(const GLubyte*){nullptr};
    PFNGLXCREATECONTEXTATTRIBSARBPROC CreateContextAttribsARB{nullptr};
    PFNGLXSWAPINTERVALEXTPROC SwapIntervalEXT{nullptr};
    PFNGLXSWAPINTERVALMESAPROC SwapIntervalMESA{nullptr};

    template <typename Fn>
    static bool sym(void* lib, Fn& out, const char* name) {
        out = reinterpret_cast<Fn>(dlsym(lib, name));
        return out != nullptr;
    }

    bool load() {
        if (lib_x11 && lib_glx && GetProcAddressARB) return true;
        lib_x11 = dlopen("libX11.so.6", RTLD_LAZY | RTLD_LOCAL);
        if (!lib_x11) lib_x11 = dlopen("libX11.so", RTLD_LAZY | RTLD_LOCAL);
        lib_glx = dlopen("libGLX.so.0", RTLD_LAZY | RTLD_LOCAL);
        if (!lib_glx) lib_glx = dlopen("libGL.so.1", RTLD_LAZY | RTLD_LOCAL);
        if (!lib_x11 || !lib_glx) {
            unload();
            return false;
        }
        const bool ok_x11 =
            sym(lib_x11, XInitThreadsFn, "XInitThreads") &&
            sym(lib_x11, XOpenDisplayFn, "XOpenDisplay") &&
            sym(lib_x11, XCloseDisplayFn, "XCloseDisplay") &&
            sym(lib_x11, XDefaultScreenFn, "XDefaultScreen") &&
            sym(lib_x11, XDefaultRootWindowFn, "XDefaultRootWindow") &&
            sym(lib_x11, XGetWindowAttributesFn, "XGetWindowAttributes") &&
            sym(lib_x11, XCreateColormapFn, "XCreateColormap") &&
            sym(lib_x11, XFreeColormapFn, "XFreeColormap") &&
            sym(lib_x11, XCreateWindowFn, "XCreateWindow") &&
            sym(lib_x11, XDestroyWindowFn, "XDestroyWindow") &&
            sym(lib_x11, XMapWindowFn, "XMapWindow") &&
            sym(lib_x11, XResizeWindowFn, "XResizeWindow") &&
            sym(lib_x11, XFlushFn, "XFlush") &&
            sym(lib_x11, XSyncFn, "XSync") &&
            sym(lib_x11, XFreeFn, "XFree") &&
            sym(lib_x11, XVisualIDFromVisualFn, "XVisualIDFromVisual");

        const bool ok_glx =
            sym(lib_glx, ChooseFBConfig, "glXChooseFBConfig") &&
            sym(lib_glx, GetVisualFromFBConfig, "glXGetVisualFromFBConfig") &&
            sym(lib_glx, CreateNewContext, "glXCreateNewContext") &&
            sym(lib_glx, DestroyContext, "glXDestroyContext") &&
            sym(lib_glx, MakeCurrent, "glXMakeCurrent") &&
            sym(lib_glx, SwapBuffers, "glXSwapBuffers") &&
            sym(lib_glx, GetProcAddressARB, "glXGetProcAddressARB");

        if (!ok_x11 || !ok_glx) {
            unload();
            return false;
        }

        CreateContextAttribsARB = reinterpret_cast<PFNGLXCREATECONTEXTATTRIBSARBPROC>(
            GetProcAddressARB(reinterpret_cast<const GLubyte*>("glXCreateContextAttribsARB")));
        SwapIntervalEXT = reinterpret_cast<PFNGLXSWAPINTERVALEXTPROC>(
            GetProcAddressARB(reinterpret_cast<const GLubyte*>("glXSwapIntervalEXT")));
        SwapIntervalMESA = reinterpret_cast<PFNGLXSWAPINTERVALMESAPROC>(
            GetProcAddressARB(reinterpret_cast<const GLubyte*>("glXSwapIntervalMESA")));
        return true;
    }

    void unload() {
        if (lib_glx) {
            dlclose(lib_glx);
            lib_glx = nullptr;
        }
        if (lib_x11) {
            dlclose(lib_x11);
            lib_x11 = nullptr;
        }
    }
};

void* glxProcLookup(const char* name, void* user) {
    auto* glx = static_cast<GlxLoader*>(user);
    return glx && glx->GetProcAddressARB
               ? reinterpret_cast<void*>(glx->GetProcAddressARB(reinterpret_cast<const GLubyte*>(name)))
               : nullptr;
}
#endif // GUIK_HAS_GLX_EMBED

using detail::SdfBatch;
using detail::SdfVertex;

int parseGlVersionPacked(const GLubyte* ver_str) {
    if (!ver_str) return 0;
    const char* s = reinterpret_cast<const char*>(ver_str);
    int major = 0, minor = 0;
    while (*s >= '0' && *s <= '9') {
        major = major * 10 + (*s - '0');
        ++s;
    }
    if (*s == '.') {
        ++s;
        while (*s >= '0' && *s <= '9') {
            minor = minor * 10 + (*s - '0');
            ++s;
        }
    }
    return major * 100 + minor;
}

bool isSoftwareGlString(const std::string& renderer_name) {
    return renderer_name.find("llvmpipe") != std::string::npos ||
           renderer_name.find("softpipe") != std::string::npos ||
           renderer_name.find("swrast") != std::string::npos ||
           renderer_name.find("SwiftShader") != std::string::npos;
}

} // namespace

struct GpuSdfRenderer::Impl {
    GLProcs gl{};
    SDL_Window* master_window{nullptr};
    SDL_GLContext master_ctx{nullptr};
    SDL_Window* current_window{nullptr};
    bool owns_sdl_video{false};
    bool glx_mode{false};
    bool use_gl33{false};
    bool has_fbo{false};

#if GUIK_HAS_GLX_EMBED
    GlxLoader glx{};
    ::Display* glx_dpy{nullptr};
    GLXContext glx_ctx{nullptr};
    GLXFBConfig glx_fbconfig{nullptr};
    XVisualInfo* glx_visual{nullptr};
    ::Colormap glx_colormap{0};
    ::Window glx_master_win{0};
    ::Window current_x11_win{0};
#endif

    GLuint program{0};
    GLint loc_viewport{-1};
    GLint loc_tex{-1};
    GLuint vao{0};
    GLuint vbo{0};
    GLuint glyph_tex{0};
    GLuint dummy_tex{0};
    uint64_t uploaded_atlas_ver{0};
    size_t vb_capacity{16384};

    bool initialized{false};
    bool is_hardware{false};
    std::string adapter_name{"Unknown"};

    FontManager fonts;
    SvgAssetCache svgs;

    struct WinSurface {
        SDL_Window* sdl_window{nullptr};
#if GUIK_HAS_GLX_EMBED
        ::Window x11_win{0};
        bool owns_x11_win{false};
#endif
        int32_t width{1};
        int32_t height{1};
        bool offscreen_rt{false};
        GLuint fbo{0};
        GLuint offscreen_tex{0};
    };

    struct GpuTexture {
        int32_t width{0};
        int32_t height{0};
        GLuint tex{0};
    };

    std::unordered_map<SurfaceHandle, WinSurface> surfaces;
    std::unordered_map<TextureHandle, GpuTexture> textures;
    std::unordered_map<std::string, GpuTexture> icon_textures;
    SurfaceHandle next_surface{1};
    TextureHandle next_texture{1};

    bool makeCurrent(SDL_Window* win) {
        if (glx_mode) {
#if GUIK_HAS_GLX_EMBED
            return makeCurrentX11(glx_master_win);
#else
            return false;
#endif
        }
        if (!master_ctx) return false;
        SDL_Window* target = win ? win : master_window;
        if (!target) return false;
        if (current_window == target) return true;
        if (!SDL_GL_MakeCurrent(target, master_ctx)) {
            return false;
        }
        current_window = target;
        if (win) {
            SDL_GL_SetSwapInterval(1);
        }
        return true;
    }

#if GUIK_HAS_GLX_EMBED
    bool makeCurrentX11(::Window win) {
        if (!glx_dpy || !glx_ctx) return false;
        const ::Window target = (win != 0) ? win : glx_master_win;
        if (target == 0) return false;
        if (current_x11_win == target) return true;
        if (!glx.MakeCurrent(glx_dpy, static_cast<GLXDrawable>(target), glx_ctx)) {
            return false;
        }
        current_x11_win = target;
        return true;
    }
#endif

    bool makeCurrentSurface(const WinSurface& surf) {
        if (surf.offscreen_rt) {
            return makeCurrent(nullptr);
        }
#if GUIK_HAS_GLX_EMBED
        if (glx_mode && surf.x11_win != 0) {
            return makeCurrentX11(surf.x11_win);
        }
#endif
        return surf.sdl_window ? makeCurrent(surf.sdl_window) : false;
    }

    void setupVertexAttribs() const {
        gl.BindBuffer(GL_ARRAY_BUFFER, vbo);
        const GLsizei stride = static_cast<GLsizei>(sizeof(SdfVertex));
        auto setAttrib = [&](GLuint idx, GLint comps, size_t off) {
            gl.EnableVertexAttribArray(idx);
            gl.VertexAttribPointer(idx, comps, GL_FLOAT, GL_FALSE, stride,
                                   reinterpret_cast<const void*>(off));
        };
        setAttrib(0, 2, offsetof(SdfVertex, x));
        setAttrib(1, 2, offsetof(SdfVertex, u));
        setAttrib(2, 4, offsetof(SdfVertex, rx));
        setAttrib(3, 4, offsetof(SdfVertex, rtl));
        setAttrib(4, 4, offsetof(SdfVertex, fr));
        setAttrib(5, 4, offsetof(SdfVertex, br));
        setAttrib(6, 4, offsetof(SdfVertex, sr));
        setAttrib(7, 4, offsetof(SdfVertex, p0));
    }

    GLuint createRgbaTexture(int32_t w, int32_t h, const uint8_t* pixels) {
        GLuint tex = 0;
        gl.GenTextures(1, &tex);
        if (tex == 0) return 0;
        gl.BindTexture(GL_TEXTURE_2D, tex);
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        gl.PixelStorei(GL_UNPACK_ALIGNMENT, 4);
        gl.TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, std::max(1, w), std::max(1, h), 0,
                      GL_RGBA, GL_UNSIGNED_BYTE, pixels);
        return tex;
    }

    void ensureGlyphAtlasUploaded() {
        if (glyph_tex == 0 || uploaded_atlas_ver == fonts.atlasVersion()) return;
        const GLenum upload_fmt = use_gl33 ? GL_RED : GL_LUMINANCE;
        gl.BindTexture(GL_TEXTURE_2D, glyph_tex);
        gl.PixelStorei(GL_UNPACK_ALIGNMENT, 1);
        gl.TexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, FontManager::kAtlasSize, FontManager::kAtlasSize,
                         upload_fmt, GL_UNSIGNED_BYTE, fonts.atlasPixels().data());
        gl.PixelStorei(GL_UNPACK_ALIGNMENT, 4);
        uploaded_atlas_ver = fonts.atlasVersion();
    }

    void ensureVbCapacity(size_t count) {
        if (count <= vb_capacity && vbo != 0) return;
        vb_capacity = std::max(count * 2, size_t{16384});
        gl.BindBuffer(GL_ARRAY_BUFFER, vbo);
        gl.BufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(vb_capacity * sizeof(SdfVertex)),
                      nullptr, GL_STREAM_DRAW);
    }

    GLuint compileShader(GLenum type, const std::string& src) {
        GLuint sh = gl.CreateShader(type);
        if (sh == 0) return 0;
        const char* c_str = src.c_str();
        gl.ShaderSource(sh, 1, &c_str, nullptr);
        gl.CompileShader(sh);
        GLint ok = GL_FALSE;
        gl.GetShaderiv(sh, GL_COMPILE_STATUS, &ok);
        if (ok != GL_TRUE) {
            gl.DeleteShader(sh);
            return 0;
        }
        return sh;
    }

    bool createProgram(bool gl33) {
        const std::string vs_src = gl33
            ? std::string(
                  "#version 330 core\n"
                  "#define VS_IN in\n"
                  "#define VS_OUT out\n") + kGuikGlslVertBody
            : std::string(
                  "#version 120\n"
                  "#define VS_IN attribute\n"
                  "#define VS_OUT varying\n") + kGuikGlslVertBody;

        const std::string fs_src = gl33
            ? std::string(
                  "#version 330 core\n"
                  "#define FS_IN in\n"
                  "#define FRAG_COLOR frag_color\n"
                  "#define SAMPLE_TEX(t, uv) textureLod(t, uv, 0.0)\n"
                  "out vec4 frag_color;\n") + kGuikGlslFragBody
            : std::string(
                  "#version 120\n"
                  "#define FS_IN varying\n"
                  "#define FRAG_COLOR gl_FragColor\n"
                  "#define SAMPLE_TEX(t, uv) texture2D(t, uv)\n") + kGuikGlslFragBody;

        GLuint vs = compileShader(GL_VERTEX_SHADER, vs_src);
        GLuint fs = compileShader(GL_FRAGMENT_SHADER, fs_src);
        if (vs == 0 || fs == 0) {
            if (vs != 0) gl.DeleteShader(vs);
            if (fs != 0) gl.DeleteShader(fs);
            return false;
        }
        program = gl.CreateProgram();
        gl.AttachShader(program, vs);
        gl.AttachShader(program, fs);

        gl.BindAttribLocation(program, 0, "a_pos");
        gl.BindAttribLocation(program, 1, "a_uv");
        gl.BindAttribLocation(program, 2, "a_rect");
        gl.BindAttribLocation(program, 3, "a_radii");
        gl.BindAttribLocation(program, 4, "a_fill_col");
        gl.BindAttribLocation(program, 5, "a_bdr_col");
        gl.BindAttribLocation(program, 6, "a_sec_col");
        gl.BindAttribLocation(program, 7, "a_params");

        gl.LinkProgram(program);
        gl.DeleteShader(vs);
        gl.DeleteShader(fs);

        GLint linked = GL_FALSE;
        gl.GetProgramiv(program, GL_LINK_STATUS, &linked);
        if (linked != GL_TRUE) {
            gl.DeleteProgram(program);
            program = 0;
            return false;
        }
        loc_viewport = gl.GetUniformLocation(program, "u_viewport");
        loc_tex = gl.GetUniformLocation(program, "u_tex");
        return true;
    }

    void destroyProbeContext() {
        if (program != 0 && gl.DeleteProgram) {
            gl.DeleteProgram(program);
            program = 0;
        }
        if (master_ctx) {
            if (master_window) SDL_GL_MakeCurrent(master_window, nullptr);
            SDL_GL_DestroyContext(master_ctx);
            master_ctx = nullptr;
        }
        if (master_window) {
            SDL_DestroyWindow(master_window);
            master_window = nullptr;
        }
        current_window = nullptr;
#if GUIK_HAS_GLX_EMBED
        if (glx_ctx && glx_dpy && glx.DestroyContext) {
            glx.MakeCurrent(glx_dpy, 0, nullptr);
            glx.DestroyContext(glx_dpy, glx_ctx);
            glx_ctx = nullptr;
        }
        if (glx_master_win && glx_dpy && glx.XDestroyWindowFn) {
            glx.XDestroyWindowFn(glx_dpy, glx_master_win);
            glx_master_win = 0;
        }
        if (glx_colormap && glx_dpy && glx.XFreeColormapFn) {
            glx.XFreeColormapFn(glx_dpy, glx_colormap);
            glx_colormap = 0;
        }
        if (glx_visual && glx.XFreeFn) {
            glx.XFreeFn(glx_visual);
            glx_visual = nullptr;
        }
        if (glx_dpy && glx.XCloseDisplayFn) {
            glx.XCloseDisplayFn(glx_dpy);
            glx_dpy = nullptr;
        }
        current_x11_win = 0;
        glx_fbconfig = nullptr;
        glx_mode = false;
        glx.unload();
#endif
        gl = GLProcs{};
    }

    bool tryInitGlProfile(bool gl33) {
        SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
        SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
        SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
        SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
        SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 8);
        SDL_GL_SetAttribute(SDL_GL_SHARE_WITH_CURRENT_CONTEXT, 1);
        if (gl33) {
            SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
            SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
            SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
        } else {
            SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
            SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
            SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, 0);
        }

        master_window = SDL_CreateWindow("guik_gl_master", 1, 1, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
        if (!master_window) {
            destroyProbeContext();
            return false;
        }
        master_ctx = SDL_GL_CreateContext(master_window);
        if (!master_ctx) {
            destroyProbeContext();
            return false;
        }
        if (!makeCurrent(master_window) || !gl.loadAll(&sdlGlProcLookup, nullptr, gl33, has_fbo)) {
            destroyProbeContext();
            return false;
        }

        const int ver = parseGlVersionPacked(gl.GetString(GL_VERSION));
        if (gl33 && ver < 303) {
            destroyProbeContext();
            return false;
        }
        if (!gl33 && ver < 200) {
            destroyProbeContext();
            return false;
        }
        if (!createProgram(gl33)) {
            destroyProbeContext();
            return false;
        }
        use_gl33 = gl33;
        return true;
    }

#if GUIK_HAS_GLX_EMBED
    bool tryInitGlxProfile(::Window target_xwin, bool gl33) {
        if (!glx.load()) return false;
        glx.XInitThreadsFn();
        glx_dpy = glx.XOpenDisplayFn(nullptr);
        if (!glx_dpy) {
            destroyProbeContext();
            return false;
        }

        const int screen = glx.XDefaultScreenFn(glx_dpy);
        VisualID target_vid = 0;
        if (target_xwin != 0) {
            XWindowAttributes wa{};
            if (glx.XGetWindowAttributesFn(glx_dpy, target_xwin, &wa) != 0 && wa.visual) {
                target_vid = glx.XVisualIDFromVisualFn(wa.visual);
            }
        }

        const int fb_attribs_rgba[] = {
            GLX_X_RENDERABLE, 1,
            GLX_DRAWABLE_TYPE, GLX_WINDOW_BIT,
            GLX_RENDER_TYPE, GLX_RGBA_BIT,
            GLX_X_VISUAL_TYPE, GLX_TRUE_COLOR,
            GLX_RED_SIZE, 8,
            GLX_GREEN_SIZE, 8,
            GLX_BLUE_SIZE, 8,
            GLX_ALPHA_SIZE, 8,
            GLX_DOUBLEBUFFER, 1,
            0
        };
        const int fb_attribs_rgb[] = {
            GLX_X_RENDERABLE, 1,
            GLX_DRAWABLE_TYPE, GLX_WINDOW_BIT,
            GLX_RENDER_TYPE, GLX_RGBA_BIT,
            GLX_X_VISUAL_TYPE, GLX_TRUE_COLOR,
            GLX_RED_SIZE, 8,
            GLX_GREEN_SIZE, 8,
            GLX_BLUE_SIZE, 8,
            GLX_DOUBLEBUFFER, 1,
            0
        };

        int fb_count = 0;
        GLXFBConfig* configs = glx.ChooseFBConfig(glx_dpy, screen, fb_attribs_rgba, &fb_count);
        if (!configs || fb_count <= 0) {
            if (configs) glx.XFreeFn(configs);
            configs = glx.ChooseFBConfig(glx_dpy, screen, fb_attribs_rgb, &fb_count);
        }
        if (!configs || fb_count <= 0) {
            if (configs) glx.XFreeFn(configs);
            destroyProbeContext();
            return false;
        }

        GLXFBConfig chosen = configs[0];
        if (target_vid != 0) {
            for (int i = 0; i < fb_count; ++i) {
                if (XVisualInfo* vi = glx.GetVisualFromFBConfig(glx_dpy, configs[i])) {
                    const bool match = (vi->visualid == target_vid);
                    glx.XFreeFn(vi);
                    if (match) {
                        chosen = configs[i];
                        break;
                    }
                }
            }
        }
        glx_fbconfig = chosen;
        glx.XFreeFn(configs);

        glx_visual = glx.GetVisualFromFBConfig(glx_dpy, glx_fbconfig);
        if (!glx_visual || !glx_visual->visual) {
            destroyProbeContext();
            return false;
        }

        const ::Window root = glx.XDefaultRootWindowFn(glx_dpy);
        glx_colormap = glx.XCreateColormapFn(glx_dpy, root, glx_visual->visual, 0 /*AllocNone*/);
        XSetWindowAttributes swa{};
        swa.colormap = glx_colormap;
        swa.border_pixel = 0;
        glx_master_win = glx.XCreateWindowFn(glx_dpy, root, 0, 0, 1, 1, 0, glx_visual->depth,
                                             1 /*InputOutput*/, glx_visual->visual,
                                             (1UL << 3) /*CWBorderPixel*/ | (1UL << 13) /*CWColormap*/, &swa);
        if (!glx_master_win) {
            destroyProbeContext();
            return false;
        }
        glx.XSyncFn(glx_dpy, 0);

        if (gl33) {
            if (!glx.CreateContextAttribsARB) {
                destroyProbeContext();
                return false;
            }
            const int ctx_attribs[] = {
                GLX_CONTEXT_MAJOR_VERSION_ARB, 3,
                GLX_CONTEXT_MINOR_VERSION_ARB, 3,
                GLX_CONTEXT_PROFILE_MASK_ARB, GLX_CONTEXT_CORE_PROFILE_BIT_ARB,
                0
            };
            glx_ctx = glx.CreateContextAttribsARB(glx_dpy, glx_fbconfig, nullptr, 1, ctx_attribs);
        } else {
            glx_ctx = glx.CreateNewContext(glx_dpy, glx_fbconfig, GLX_RGBA_TYPE, nullptr, 1);
        }
        if (!glx_ctx) {
            destroyProbeContext();
            return false;
        }

        glx_mode = true;
        if (!makeCurrentX11(glx_master_win) ||
            !gl.loadAll(&glxProcLookup, &glx, gl33, has_fbo)) {
            destroyProbeContext();
            return false;
        }

        const int ver = parseGlVersionPacked(gl.GetString(GL_VERSION));
        if ((gl33 && ver < 303) || (!gl33 && ver < 200) || !createProgram(gl33)) {
            destroyProbeContext();
            return false;
        }
        use_gl33 = gl33;
        return true;
    }
#endif // GUIK_HAS_GLX_EMBED

    bool finishCommonResources() {
        const GLubyte* r_str = gl.GetString(GL_RENDERER);
        adapter_name = r_str ? reinterpret_cast<const char*>(r_str) : "OpenGL";
        is_hardware = !isSoftwareGlString(adapter_name);

        if (use_gl33) {
            gl.GenVertexArrays(1, &vao);
            gl.BindVertexArray(vao);
        }
        gl.GenBuffers(1, &vbo);
        ensureVbCapacity(16384);
        setupVertexAttribs();

        // GlyphAtlas texture (GL_R8/GL_RED on GL 3.3 Core; GL_LUMINANCE on GL 2.1 legacy GPUs)
        gl.GenTextures(1, &glyph_tex);
        gl.BindTexture(GL_TEXTURE_2D, glyph_tex);
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        gl.PixelStorei(GL_UNPACK_ALIGNMENT, 1);
        const GLint glyph_int_fmt = use_gl33 ? GL_R8 : GL_LUMINANCE;
        const GLenum glyph_px_fmt = use_gl33 ? GL_RED : GL_LUMINANCE;
        gl.TexImage2D(GL_TEXTURE_2D, 0, glyph_int_fmt, FontManager::kAtlasSize, FontManager::kAtlasSize,
                      0, glyph_px_fmt, GL_UNSIGNED_BYTE, nullptr);
        gl.PixelStorei(GL_UNPACK_ALIGNMENT, 4);

        // 1x1 white dummy texture so unit 0 always has a valid complete texture bound
        const uint8_t white[4] = {255, 255, 255, 255};
        dummy_tex = createRgbaTexture(1, 1, white);
        initialized = true;
        return true;
    }
};

GpuSdfRenderer::GpuSdfRenderer() : impl_(std::make_unique<Impl>()) {}
GpuSdfRenderer::~GpuSdfRenderer() { shutdown(); }

std::string GpuSdfRenderer::backendName() const {
    const char* profile = impl_->use_gl33 ? "OpenGL 3.3 Core Native SDF RHI ("
                                          : "OpenGL 2.1 Legacy SDF RHI (";
    return std::string(profile) + impl_->adapter_name + ")";
}

bool GpuSdfRenderer::isUsingHardwareAdapter() const noexcept { return impl_->is_hardware; }
std::string GpuSdfRenderer::adapterDescription() const { return impl_->adapter_name; }

bool GpuSdfRenderer::initialize() {
    if (impl_->initialized) return true;
    impl_->fonts.initialize(GUIK_ASSETS_DIR);

    if (!SDL_WasInit(SDL_INIT_VIDEO)) {
        if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
            return false;
        }
        impl_->owns_sdl_video = true;
    }

    const char* force_legacy = std::getenv("GUIK_GL_FORCE_LEGACY");
    const bool skip_gl33 = (force_legacy && force_legacy[0] == '1');

    bool gl_ready = false;
    if (!skip_gl33) {
        gl_ready = impl_->tryInitGlProfile(true);
    }
    if (!gl_ready) {
        gl_ready = impl_->tryInitGlProfile(false);
    }
    if (!gl_ready) {
        shutdown();
        return false;
    }
    return impl_->finishCommonResources();
}

void GpuSdfRenderer::shutdown() {
    if (!impl_) return;
    if (impl_->makeCurrent(nullptr)) {
        for (const auto& [id, surf] : impl_->surfaces) {
#if GUIK_HAS_GLX_EMBED
            if (impl_->glx_mode && surf.owns_x11_win && surf.x11_win != 0 && impl_->glx_dpy &&
                impl_->glx.XDestroyWindowFn) {
                impl_->glx.XDestroyWindowFn(impl_->glx_dpy, surf.x11_win);
            }
#endif
            if (surf.fbo != 0 && impl_->has_fbo) impl_->gl.DeleteFramebuffers(1, &surf.fbo);
            if (surf.offscreen_tex != 0) impl_->gl.DeleteTextures(1, &surf.offscreen_tex);
        }
        for (const auto& [id, tex] : impl_->textures) {
            if (tex.tex != 0) impl_->gl.DeleteTextures(1, &tex.tex);
        }
        for (const auto& [key, tex] : impl_->icon_textures) {
            if (tex.tex != 0) impl_->gl.DeleteTextures(1, &tex.tex);
        }
        if (impl_->dummy_tex != 0) impl_->gl.DeleteTextures(1, &impl_->dummy_tex);
        if (impl_->glyph_tex != 0) impl_->gl.DeleteTextures(1, &impl_->glyph_tex);
        if (impl_->vbo != 0) impl_->gl.DeleteBuffers(1, &impl_->vbo);
        if (impl_->vao != 0 && impl_->gl.DeleteVertexArrays) impl_->gl.DeleteVertexArrays(1, &impl_->vao);
        impl_->destroyProbeContext();
    } else {
        impl_->destroyProbeContext();
    }
    impl_->surfaces.clear();
    impl_->textures.clear();
    impl_->icon_textures.clear();
    impl_->dummy_tex = 0;
    impl_->glyph_tex = 0;
    impl_->vbo = 0;
    impl_->vao = 0;
    impl_->use_gl33 = false;
    impl_->has_fbo = false;

    if (impl_->owns_sdl_video) {
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
        impl_->owns_sdl_video = false;
    }
    impl_->initialized = false;
    impl_->fonts.shutdown();
}

SurfaceHandle GpuSdfRenderer::createSurface(void* native_window_handle, int32_t w, int32_t h, bool transparent) {
    return createWindowSurface(nullptr, native_window_handle, w, h, transparent);
}

SurfaceHandle GpuSdfRenderer::createWindowSurface(SDL_Window* sdl_window, void* native_window_handle,
                                                  int32_t w, int32_t h, bool /*transparent*/) {
    if (!impl_->initialized) {
#if GUIK_HAS_GLX_EMBED
        if (sdl_window == nullptr && native_window_handle != nullptr) {
            impl_->fonts.initialize(GUIK_ASSETS_DIR);
            const char* force_legacy = std::getenv("GUIK_GL_FORCE_LEGACY");
            const bool skip_gl33 = (force_legacy && force_legacy[0] == '1');
            const ::Window target_xwin = static_cast<::Window>(reinterpret_cast<uintptr_t>(native_window_handle));
            bool glx_ready = false;
            if (!skip_gl33) {
                glx_ready = impl_->tryInitGlxProfile(target_xwin, true);
            }
            if (!glx_ready) {
                glx_ready = impl_->tryInitGlxProfile(target_xwin, false);
            }
            if (glx_ready) {
                impl_->finishCommonResources();
            } else {
                shutdown();
                return 0;
            }
        } else
#endif
        {
            if (!initialize()) return 0;
        }
    }

    Impl::WinSurface surf{};
    surf.sdl_window = sdl_window;
    surf.width = std::max(1, w);
    surf.height = std::max(1, h);

    if (sdl_window && !impl_->glx_mode && impl_->makeCurrent(sdl_window)) {
        surf.offscreen_rt = false;
#if GUIK_HAS_GLX_EMBED
    } else if (impl_->glx_mode && native_window_handle != nullptr) {
        const ::Window target_xwin = static_cast<::Window>(reinterpret_cast<uintptr_t>(native_window_handle));
        XWindowAttributes wa{};
        const VisualID target_vid = (impl_->glx.XGetWindowAttributesFn(impl_->glx_dpy, target_xwin, &wa) != 0 && wa.visual)
                                        ? impl_->glx.XVisualIDFromVisualFn(wa.visual)
                                        : 0;
        if (impl_->glx_visual && target_vid == impl_->glx_visual->visualid) {
            surf.x11_win = target_xwin;
            surf.owns_x11_win = false;
        } else if (impl_->glx_visual && impl_->glx_visual->visual) {
            XSetWindowAttributes swa{};
            swa.colormap = impl_->glx_colormap;
            swa.border_pixel = 0;
            swa.event_mask = 0; // Let pointer/key events bubble cleanly to the plugin host child window
            surf.x11_win = impl_->glx.XCreateWindowFn(
                impl_->glx_dpy, target_xwin, 0, 0,
                static_cast<unsigned int>(surf.width), static_cast<unsigned int>(surf.height),
                0, impl_->glx_visual->depth, 1 /*InputOutput*/, impl_->glx_visual->visual,
                (1UL << 3) /*CWBorderPixel*/ | (1UL << 11) /*CWEventMask*/ | (1UL << 13) /*CWColormap*/,
                &swa);
            if (surf.x11_win != 0) {
                impl_->glx.XMapWindowFn(impl_->glx_dpy, surf.x11_win);
                impl_->glx.XSyncFn(impl_->glx_dpy, 0);
                surf.owns_x11_win = true;
            }
        }
        if (surf.x11_win != 0 && impl_->makeCurrentX11(surf.x11_win)) {
            if (impl_->glx.SwapIntervalEXT) {
                impl_->glx.SwapIntervalEXT(impl_->glx_dpy, static_cast<GLXDrawable>(surf.x11_win), 0);
            } else if (impl_->glx.SwapIntervalMESA) {
                impl_->glx.SwapIntervalMESA(0);
            }
            surf.offscreen_rt = false;
        } else {
            return 0;
        }
#endif
    } else {
        if (!impl_->has_fbo) return 0;
        surf.offscreen_rt = true;
        impl_->makeCurrent(nullptr);
        surf.offscreen_tex = impl_->createRgbaTexture(surf.width, surf.height, nullptr);
        impl_->gl.GenFramebuffers(1, &surf.fbo);
        impl_->gl.BindFramebuffer(GL_FRAMEBUFFER, surf.fbo);
        impl_->gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                                       surf.offscreen_tex, 0);
        impl_->gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
    }

    const SurfaceHandle id = impl_->next_surface++;
    impl_->surfaces[id] = surf;
    return id;
}

void GpuSdfRenderer::resizeSurface(SurfaceHandle surface, int32_t w, int32_t h) {
    auto it = impl_->surfaces.find(surface);
    if (it == impl_->surfaces.end()) return;
    auto& surf = it->second;
    surf.width = std::max(1, w);
    surf.height = std::max(1, h);
#if GUIK_HAS_GLX_EMBED
    if (impl_->glx_mode && surf.owns_x11_win && surf.x11_win != 0 && impl_->glx_dpy) {
        impl_->glx.XResizeWindowFn(impl_->glx_dpy, surf.x11_win,
                                    static_cast<unsigned int>(surf.width),
                                    static_cast<unsigned int>(surf.height));
        impl_->glx.XFlushFn(impl_->glx_dpy);
    }
#endif
    if (surf.offscreen_rt && surf.offscreen_tex != 0 && impl_->makeCurrent(nullptr)) {
        impl_->gl.BindTexture(GL_TEXTURE_2D, surf.offscreen_tex);
        impl_->gl.TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, surf.width, surf.height, 0,
                             GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    }
}

void GpuSdfRenderer::destroySurface(SurfaceHandle surface) {
    auto it = impl_->surfaces.find(surface);
    if (it == impl_->surfaces.end()) return;
    if (!impl_->glx_mode && it->second.sdl_window && impl_->current_window == it->second.sdl_window) {
        impl_->makeCurrent(nullptr);
    }
#if GUIK_HAS_GLX_EMBED
    if (impl_->glx_mode && it->second.x11_win != 0) {
        if (impl_->current_x11_win == it->second.x11_win) {
            impl_->makeCurrentX11(impl_->glx_master_win);
        }
        if (it->second.owns_x11_win && impl_->glx_dpy) {
            impl_->glx.XDestroyWindowFn(impl_->glx_dpy, it->second.x11_win);
            impl_->glx.XFlushFn(impl_->glx_dpy);
        }
    }
#endif
    if (it->second.offscreen_rt && (impl_->master_ctx || impl_->glx_mode)) {
        impl_->makeCurrent(nullptr);
        if (it->second.fbo != 0 && impl_->has_fbo) impl_->gl.DeleteFramebuffers(1, &it->second.fbo);
        if (it->second.offscreen_tex != 0) impl_->gl.DeleteTextures(1, &it->second.offscreen_tex);
    }
    impl_->surfaces.erase(it);
}

TextureHandle GpuSdfRenderer::createTextureRgba8(int32_t w, int32_t h, std::span<const uint8_t> rgba) {
    if (!impl_->initialized && !initialize()) return 0;
    if (!impl_->makeCurrent(impl_->master_window)) return 0;
    const GLuint tex = impl_->createRgbaTexture(w, h, rgba.empty() ? nullptr : rgba.data());
    const TextureHandle id = impl_->next_texture++;
    impl_->textures[id] = Impl::GpuTexture{w, h, tex};
    return id;
}

void GpuSdfRenderer::updateTextureRgba8(TextureHandle handle, int32_t x, int32_t y, int32_t w, int32_t h,
                                        std::span<const uint8_t> rgba) {
    auto it = impl_->textures.find(handle);
    if (it == impl_->textures.end() || it->second.tex == 0 || rgba.empty()) return;
    if (!impl_->makeCurrent(impl_->master_window)) return;
    impl_->gl.BindTexture(GL_TEXTURE_2D, it->second.tex);
    impl_->gl.PixelStorei(GL_UNPACK_ALIGNMENT, 4);
    impl_->gl.TexSubImage2D(GL_TEXTURE_2D, 0, x, y, w, h, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
}

void GpuSdfRenderer::destroyTexture(TextureHandle handle) {
    auto it = impl_->textures.find(handle);
    if (it == impl_->textures.end()) return;
    if (it->second.tex != 0 && impl_->makeCurrent(impl_->master_window)) {
        impl_->gl.DeleteTextures(1, &it->second.tex);
    }
    impl_->textures.erase(it);
}

Vec2F GpuSdfRenderer::measureText(std::string_view text, FontFamilyKind family,
                                  float font_size_dp, int weight) {
    return impl_->fonts.measureText(text, family, font_size_dp, weight);
}

FrameStats GpuSdfRenderer::renderFrame(SurfaceHandle surface, const DrawList& draw_list,
                                       Color clear_color, float dpi_scale) {
    FrameStats stats{};
    auto it = impl_->surfaces.find(surface);
    if (it == impl_->surfaces.end() || !impl_->initialized) return stats;

    auto& surf = it->second;
    if (!impl_->makeCurrentSurface(surf)) {
        return stats;
    }

    struct GlTextureBinder final : detail::ISdfTextureBinder {
        Impl& impl;
        explicit GlTextureBinder(Impl& i) : impl(i) {}
        uint64_t glyphAtlasKey() const override {
            return static_cast<uint64_t>(impl.glyph_tex);
        }
        uint64_t resolveSvgIconKey(std::string_view asset, int32_t sz) override {
            const std::string key = std::string(asset) + "@" + std::to_string(sz);
            auto iit = impl.icon_textures.find(key);
            if (iit == impl.icon_textures.end()) {
                const auto& icon = impl.svgs.getOrRasterize(asset, sz);
                const GLuint tex = impl.createRgbaTexture(icon.width, icon.height, icon.rgba.data());
                iit = impl.icon_textures.emplace(key, Impl::GpuTexture{icon.width, icon.height, tex}).first;
            }
            return static_cast<uint64_t>(iit->second.tex);
        }
        uint64_t resolveUserTextureKey(TextureHandle handle) const override {
            auto tit = impl.textures.find(handle);
            if (tit == impl.textures.end()) return 0;
            return static_cast<uint64_t>(tit->second.tex);
        }
    } binder(*impl_);

    std::vector<SdfVertex> verts;
    std::vector<SdfBatch> batches;
    detail::encodeSdfDrawList(draw_list, surf.width, surf.height, dpi_scale,
                              impl_->fonts, binder, verts, batches, stats);

    const auto t_enc = std::chrono::steady_clock::now();

    impl_->ensureGlyphAtlasUploaded();
    impl_->ensureVbCapacity(verts.size());

    if (!verts.empty()) {
        impl_->gl.BindBuffer(GL_ARRAY_BUFFER, impl_->vbo);
        // Orphan previous buffer storage so streaming never stalls on an in-flight GPU frame.
        impl_->gl.BufferData(GL_ARRAY_BUFFER,
                             static_cast<GLsizeiptr>(impl_->vb_capacity * sizeof(SdfVertex)),
                             nullptr, GL_STREAM_DRAW);
        impl_->gl.BufferSubData(GL_ARRAY_BUFFER, 0,
                                static_cast<GLsizeiptr>(verts.size() * sizeof(SdfVertex)), verts.data());
    }

    if (impl_->has_fbo) {
        impl_->gl.BindFramebuffer(GL_FRAMEBUFFER, surf.offscreen_rt ? surf.fbo : 0);
    }
    impl_->gl.Disable(GL_DEPTH_TEST);
    impl_->gl.Disable(GL_CULL_FACE);
    impl_->gl.Disable(GL_SCISSOR_TEST);
    impl_->gl.Viewport(0, 0, surf.width, surf.height);
    impl_->gl.ClearColor(clear_color.r, clear_color.g, clear_color.b, clear_color.a);
    impl_->gl.Clear(GL_COLOR_BUFFER_BIT);

    impl_->gl.Enable(GL_BLEND);
    impl_->gl.BlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    impl_->gl.Enable(GL_SCISSOR_TEST);

    impl_->gl.UseProgram(impl_->program);
    impl_->gl.Uniform2f(impl_->loc_viewport, static_cast<float>(surf.width), static_cast<float>(surf.height));
    impl_->gl.Uniform1i(impl_->loc_tex, 0);
    impl_->gl.ActiveTexture(GL_TEXTURE0);
    if (impl_->use_gl33) {
        impl_->gl.BindVertexArray(impl_->vao);
    } else {
        impl_->setupVertexAttribs();
    }

    for (const auto& b : batches) {
        const int32_t sc_w = std::max(0, b.scissor.right - b.scissor.left);
        const int32_t sc_h = std::max(0, b.scissor.bottom - b.scissor.top);
        const int32_t gl_y = surf.height - b.scissor.bottom;
        impl_->gl.Scissor(b.scissor.left, gl_y, sc_w, sc_h);

        const GLuint tex = (b.tex_key != 0) ? static_cast<GLuint>(b.tex_key) : impl_->dummy_tex;
        impl_->gl.BindTexture(GL_TEXTURE_2D, tex);
        impl_->gl.DrawArrays(GL_TRIANGLES, static_cast<GLint>(b.start_vertex),
                             static_cast<GLsizei>(b.vertex_count));
        ++stats.draw_calls;
    }

    impl_->gl.Disable(GL_SCISSOR_TEST);

    if (surf.offscreen_rt) {
        if (impl_->has_fbo) impl_->gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
        impl_->gl.Flush();
#if GUIK_HAS_GLX_EMBED
    } else if (impl_->glx_mode && surf.x11_win != 0 && impl_->glx_dpy) {
        impl_->glx.SwapBuffers(impl_->glx_dpy, static_cast<GLXDrawable>(surf.x11_win));
#endif
    } else if (surf.sdl_window) {
        SDL_GL_SwapWindow(surf.sdl_window);
    }

    const auto t1 = std::chrono::steady_clock::now();
    stats.gpu_time_ms = std::chrono::duration<double, std::milli>(t1 - t_enc).count();
    return stats;
}

bool GpuSdfRenderer::readbackOffscreenRgba(SurfaceHandle surface, std::vector<uint8_t>& out_rgba,
                                           int32_t& out_w, int32_t& out_h) const {
    auto it = impl_->surfaces.find(surface);
    if (it == impl_->surfaces.end() || !it->second.offscreen_rt || it->second.fbo == 0 ||
        !impl_->has_fbo || !impl_->initialized) {
        return false;
    }
    const auto& surf = it->second;
    if (!impl_->makeCurrent(impl_->master_window)) return false;

    out_w = surf.width;
    out_h = surf.height;
    const size_t row_bytes = static_cast<size_t>(out_w) * 4u;
    std::vector<uint8_t> raw(row_bytes * static_cast<size_t>(out_h));

    impl_->gl.BindFramebuffer(GL_FRAMEBUFFER, surf.fbo);
    impl_->gl.Finish();
    impl_->gl.PixelStorei(GL_PACK_ALIGNMENT, 4);
    impl_->gl.ReadPixels(0, 0, out_w, out_h, GL_RGBA, GL_UNSIGNED_BYTE, raw.data());
    impl_->gl.BindFramebuffer(GL_FRAMEBUFFER, 0);

    // OpenGL glReadPixels reads bottom-up; flip rows so output matches top-down RGBA8 layout.
    out_rgba.resize(raw.size());
    for (int32_t y = 0; y < out_h; ++y) {
        const size_t src_row = static_cast<size_t>(out_h - 1 - y) * row_bytes;
        const size_t dst_row = static_cast<size_t>(y) * row_bytes;
        std::memcpy(out_rgba.data() + dst_row, raw.data() + src_row, row_bytes);
    }
    return true;
}

bool GpuSdfRenderer::saveOffscreenPng(SurfaceHandle surface, std::string_view output_path) const {
    std::vector<uint8_t> rgba;
    int32_t w = 0, h = 0;
    if (!readbackOffscreenRgba(surface, rgba, w, h)) return false;
    return OffscreenSdfRenderer::writePngFile(output_path, w, h, rgba);
}

} // namespace gauderio::ui

#endif // !defined(_WIN32) && !defined(__APPLE__)

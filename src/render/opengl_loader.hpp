#pragma once

// Internal Linux OpenGL / GLX function loader included strictly by opengl_sdf_renderer.cpp.
namespace gauderio::ui::gl_detail {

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

inline void* sdlGlProcLookup(const char* name, void*) {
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

inline void* glxProcLookup(const char* name, void* user) {
    auto* glx = static_cast<GlxLoader*>(user);
    return glx && glx->GetProcAddressARB
               ? reinterpret_cast<void*>(glx->GetProcAddressARB(reinterpret_cast<const GLubyte*>(name)))
               : nullptr;
}
#endif // GUIK_HAS_GLX_EMBED

inline int parseGlVersionPacked(const GLubyte* ver_str) {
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

inline bool isSoftwareGlString(const std::string& renderer_name) {
    return renderer_name.find("llvmpipe") != std::string::npos ||
           renderer_name.find("softpipe") != std::string::npos ||
           renderer_name.find("swrast") != std::string::npos ||
           renderer_name.find("SwiftShader") != std::string::npos;
}

} // namespace gauderio::ui::gl_detail

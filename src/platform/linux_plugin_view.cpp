#if !defined(_WIN32) && !defined(__APPLE__)

#include "embedded_host_platform.hpp"
#include "guik/core/application.hpp"
#include "guik/core/events.hpp"
#include "guik/platform/plugin_view.hpp"

#include <SDL3/SDL_scancode.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>

#if defined(GUIK_HAS_X11) && GUIK_HAS_X11
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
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
#endif

namespace gauderio::ui::detail {

namespace {

#if defined(GUIK_HAS_X11) && GUIK_HAS_X11

void ensureX11ThreadsInit() {
    static std::once_flag once;
    std::call_once(once, []() { ::XInitThreads(); });
}

float queryX11DpiScale(::Display* dpy) noexcept {
    if (!dpy) return 1.0f;
    if (const char* rdb = ::XResourceManagerString(dpy)) {
        const char* pos = std::strstr(rdb, "Xft.dpi:");
        if (pos) {
            pos += 8;
            char* end = nullptr;
            const float dpi = std::strtof(pos, &end);
            if (end != pos && dpi >= 48.0f && dpi <= 480.0f) {
                return dpi / 96.0f;
            }
        }
    }
    if (const char* envScale = std::getenv("GDK_SCALE")) {
        const float s = std::strtof(envScale, nullptr);
        if (s >= 0.5f && s <= 4.0f) return s;
    }
    return 1.0f;
}

KeyMod queryX11KeyMods(unsigned int state) noexcept {
    KeyMod mods = KeyMod::None;
    if ((state & ShiftMask) != 0) mods = mods | KeyMod::Shift;
    if ((state & ControlMask) != 0) mods = mods | KeyMod::Ctrl;
    if ((state & Mod1Mask) != 0) mods = mods | KeyMod::Alt;
    if ((state & Mod4Mask) != 0) mods = mods | KeyMod::Super;
    return mods;
}

uint32_t xKeySymToSdlScancode(KeySym ks) noexcept {
    if (ks >= XK_a && ks <= XK_z) {
        return static_cast<uint32_t>(SDL_SCANCODE_A + (ks - XK_a));
    }
    if (ks >= XK_A && ks <= XK_Z) {
        return static_cast<uint32_t>(SDL_SCANCODE_A + (ks - XK_A));
    }
    if (ks >= XK_1 && ks <= XK_9) {
        return static_cast<uint32_t>(SDL_SCANCODE_1 + (ks - XK_1));
    }
    if (ks == XK_0) return SDL_SCANCODE_0;
    if (ks >= XK_F1 && ks <= XK_F12) {
        return static_cast<uint32_t>(SDL_SCANCODE_F1 + (ks - XK_F1));
    }
    switch (ks) {
        case XK_BackSpace: return SDL_SCANCODE_BACKSPACE;
        case XK_Tab:
        case XK_ISO_Left_Tab: return SDL_SCANCODE_TAB;
        case XK_Return:
        case XK_KP_Enter: return SDL_SCANCODE_RETURN;
        case XK_Escape: return SDL_SCANCODE_ESCAPE;
        case XK_space: return SDL_SCANCODE_SPACE;
        case XK_Page_Up: return SDL_SCANCODE_PAGEUP;
        case XK_Page_Down: return SDL_SCANCODE_PAGEDOWN;
        case XK_End: return SDL_SCANCODE_END;
        case XK_Home: return SDL_SCANCODE_HOME;
        case XK_Left: return SDL_SCANCODE_LEFT;
        case XK_Up: return SDL_SCANCODE_UP;
        case XK_Right: return SDL_SCANCODE_RIGHT;
        case XK_Down: return SDL_SCANCODE_DOWN;
        case XK_Delete: return SDL_SCANCODE_DELETE;
        case XK_Insert: return SDL_SCANCODE_INSERT;
        default: return 0;
    }
}

struct LinuxX11State {
    EmbeddedPluginHostBridge* owner{nullptr};
    ApplicationContext* ctx{nullptr};
    ::Display* display{nullptr};
    ::Window child_win{0};
    float dpi_scale{1.0f};
    bool has_last_pos{false};
    Vec2F last_pos{};
    unsigned long last_click_time{0};
    unsigned int last_click_button{0};
    int last_click_x{0};
    int last_click_y{0};

    [[nodiscard]] Vec2F toLogical(int physX, int physY) const noexcept {
        float scale = dpi_scale;
        if (owner && owner->embeddedWindow()) {
            scale = owner->embeddedWindow()->effectiveDpiScale();
        }
        scale = std::max(0.5f, scale);
        return {static_cast<float>(physX) / scale, static_cast<float>(physY) / scale};
    }

    void renderNowIfDirty() const {
        if (owner && owner->embeddedWindow() && owner->embeddedWindow()->needsRepaint() && ctx) {
            ctx->pumpOnce(0.0f);
        }
    }

    void processEvent(XEvent& ev) {
        Window* win = owner ? owner->embeddedWindow() : nullptr;
        switch (ev.type) {
            case Expose: {
                if (ev.xexpose.count == 0 && win && ctx) {
                    win->requestRepaint();
                    ctx->pumpOnce(0.0f);
                }
                break;
            }
            case ConfigureNotify: {
                if (win && ctx) {
                    const int physW = std::max(1, ev.xconfigure.width);
                    const int physH = std::max(1, ev.xconfigure.height);
                    const float eff = std::max(0.5f, win->effectiveDpiScale());
                    const int32_t logW = std::max<int32_t>(1, static_cast<int32_t>(std::lround(physW / eff)));
                    const int32_t logH = std::max<int32_t>(1, static_cast<int32_t>(std::lround(physH / eff)));
                    win->handleResize(logW, logH, dpi_scale);
                    ctx->pumpOnce(0.0f);
                }
                break;
            }
            case MotionNotify: {
                if (win) {
                    const Vec2F pos = toLogical(ev.xmotion.x, ev.xmotion.y);
                    PointerEvent pe{};
                    pe.kind = PointerEventKind::Move;
                    pe.pos = pos;
                    if (has_last_pos) {
                        pe.delta = {pos.x - last_pos.x, pos.y - last_pos.y};
                    }
                    last_pos = pos;
                    has_last_pos = true;
                    pe.mods = queryX11KeyMods(ev.xmotion.state);
                    win->eventRouter().dispatchPointer(win->rootWidget(), pe);
                    win->requestRepaint();
                    renderNowIfDirty();
                }
                break;
            }
            case LeaveNotify: {
                has_last_pos = false;
                if (win) {
                    PointerEvent pe{};
                    pe.kind = PointerEventKind::Leave;
                    pe.pos = {-10000.0f, -10000.0f};
                    win->eventRouter().dispatchPointer(win->rootWidget(), pe);
                    win->requestRepaint();
                    renderNowIfDirty();
                }
                break;
            }
            case ButtonPress: {
                const unsigned int btn = ev.xbutton.button;
                if (btn >= 4 && btn <= 7) {
                    if (win) {
                        WheelEvent we{};
                        we.pos = toLogical(ev.xbutton.x, ev.xbutton.y);
                        if (btn == 4) we.scroll_delta = {0.0f, 1.0f};
                        else if (btn == 5) we.scroll_delta = {0.0f, -1.0f};
                        else if (btn == 6) we.scroll_delta = {-1.0f, 0.0f};
                        else we.scroll_delta = {1.0f, 0.0f};
                        we.mods = queryX11KeyMods(ev.xbutton.state);
                        win->eventRouter().dispatchWheel(win->rootWidget(), we);
                        win->requestRepaint();
                        renderNowIfDirty();
                    }
                    break;
                }

                ::XSetInputFocus(display, child_win, RevertToParent, CurrentTime);
                if (win) {
                    uint8_t clicks = 1;
                    if (btn == last_click_button &&
                        (ev.xbutton.time - last_click_time) <= 400 &&
                        std::abs(ev.xbutton.x - last_click_x) <= 4 &&
                        std::abs(ev.xbutton.y - last_click_y) <= 4) {
                        clicks = 2;
                    }
                    last_click_time = ev.xbutton.time;
                    last_click_button = btn;
                    last_click_x = ev.xbutton.x;
                    last_click_y = ev.xbutton.y;

                    const Vec2F pos = toLogical(ev.xbutton.x, ev.xbutton.y);
                    last_pos = pos;
                    has_last_pos = true;
                    PointerEvent pe{};
                    pe.kind = PointerEventKind::Down;
                    pe.button = (btn == Button3) ? PointerButton::Right
                                : (btn == Button2) ? PointerButton::Middle
                                : PointerButton::Left;
                    pe.click_count = clicks;
                    pe.pos = pos;
                    pe.mods = queryX11KeyMods(ev.xbutton.state);
                    win->eventRouter().dispatchPointer(win->rootWidget(), pe);
                    win->requestRepaint();
                    renderNowIfDirty();
                }
                break;
            }
            case ButtonRelease: {
                const unsigned int btn = ev.xbutton.button;
                if (btn >= 4 && btn <= 7) break;
                if (win) {
                    const Vec2F pos = toLogical(ev.xbutton.x, ev.xbutton.y);
                    last_pos = pos;
                    has_last_pos = true;
                    PointerEvent pe{};
                    pe.kind = PointerEventKind::Up;
                    pe.button = (btn == Button3) ? PointerButton::Right
                                : (btn == Button2) ? PointerButton::Middle
                                : PointerButton::Left;
                    pe.pos = pos;
                    pe.mods = queryX11KeyMods(ev.xbutton.state);
                    win->eventRouter().dispatchPointer(win->rootWidget(), pe);
                    win->requestRepaint();
                    renderNowIfDirty();
                }
                break;
            }
            case KeyPress:
            case KeyRelease: {
                if (win) {
                    const bool pressed = (ev.type == KeyPress);
                    char textBuf[32] = {};
                    KeySym ks = NoSymbol;
                    const int len = ::XLookupString(&ev.xkey, textBuf, sizeof(textBuf) - 1, &ks, nullptr);
                    const uint32_t sc = xKeySymToSdlScancode(ks);
                    const KeyMod mods = queryX11KeyMods(ev.xkey.state);
                    if (pressed && sc == SDL_SCANCODE_TAB) {
                        win->focusManager().moveFocus(win->rootWidget(), hasMod(mods, KeyMod::Shift));
                        win->requestRepaint();
                        renderNowIfDirty();
                        break;
                    }
                    KeyEvent ke{};
                    ke.pressed = pressed;
                    ke.repeat = false;
                    ke.scancode = sc;
                    ke.keycode = static_cast<uint32_t>(ks);
                    ke.mods = mods;
                    win->eventRouter().dispatchKey(win->rootWidget(), ke);

                    if (pressed && len > 0) {
                        const unsigned char ch0 = static_cast<unsigned char>(textBuf[0]);
                        if (ch0 >= 0x20 && ch0 != 0x7F) {
                            TextInputEvent te{};
                            te.utf8_text.assign(textBuf, static_cast<size_t>(len));
                            win->eventRouter().dispatchTextInput(te);
                        }
                    }
                    win->requestRepaint();
                    renderNowIfDirty();
                }
                break;
            }
            case FocusIn:
            case FocusOut: {
                if (win) {
                    win->handleFocus(ev.type == FocusIn);
                    renderNowIfDirty();
                }
                break;
            }
            default:
                break;
        }
    }
};
#endif

} // namespace

void* createEmbeddedPlatformChild(void* parentHandle,
                                  int32_t logicalW,
                                  int32_t logicalH,
                                  float& ioDpiScale,
                                  EmbeddedPluginHostBridge* owner,
                                  ApplicationContext* ctx,
                                  void** outPlatformState) {
    *outPlatformState = nullptr;
#if defined(GUIK_HAS_X11) && GUIK_HAS_X11
    const ::Window parentWin = static_cast<::Window>(reinterpret_cast<uintptr_t>(parentHandle));
    if (parentWin == 0) {
        return nullptr;
    }

    ensureX11ThreadsInit();
    ::Display* dpy = ::XOpenDisplay(nullptr);
    if (!dpy) {
        return nullptr;
    }

    if (ioDpiScale <= 0.0f) {
        ioDpiScale = queryX11DpiScale(dpy);
    }

    XWindowAttributes parentAttr{};
    if (::XGetWindowAttributes(dpy, parentWin, &parentAttr) == 0) {
        ::XCloseDisplay(dpy);
        return nullptr;
    }

    const float effScale = std::max(0.5f, ioDpiScale);
    const int w = std::max(1, static_cast<int>(std::lround(logicalW * effScale)));
    const int h = std::max(1, static_cast<int>(std::lround(logicalH * effScale)));
    const ::Window childWin = ::XCreateSimpleWindow(
        dpy, parentWin, 0, 0,
        static_cast<unsigned int>(w), static_cast<unsigned int>(h),
        0, 0, 0);
    if (childWin == 0) {
        ::XCloseDisplay(dpy);
        return nullptr;
    }

    const Atom xembedInfoAtom = ::XInternAtom(dpy, "_XEMBED_INFO", False);
    if (xembedInfoAtom != 0L) {
        const uint32_t xembedInfo[2] = {0 /*protocol version*/, 1 /*XEMBED_MAPPED*/};
        ::XChangeProperty(dpy, childWin, xembedInfoAtom, xembedInfoAtom, 32,
                          PropModeReplace, reinterpret_cast<const unsigned char*>(xembedInfo), 2);
    }

    ::XSelectInput(dpy, childWin,
                   ExposureMask | StructureNotifyMask | FocusChangeMask |
                   EnterWindowMask | LeaveWindowMask | PointerMotionMask |
                   ButtonPressMask | ButtonReleaseMask | KeyPressMask | KeyReleaseMask);
    ::XMapWindow(dpy, childWin);
    // Sync synchronously so any subsequent GLX Display connection sees childWin immediately.
    ::XSync(dpy, False);

    auto* state = new LinuxX11State{};
    state->owner = owner;
    state->ctx = ctx;
    state->display = dpy;
    state->child_win = childWin;
    state->dpi_scale = ioDpiScale;
    *outPlatformState = state;
    return reinterpret_cast<void*>(static_cast<uintptr_t>(childWin));
#else
    (void)parentHandle;
    (void)logicalW;
    (void)logicalH;
    (void)ioDpiScale;
    (void)owner;
    (void)ctx;
    return nullptr;
#endif
}

void resizeEmbeddedPlatformChild(void* platformState, int32_t logicalW, int32_t logicalH, float dpiScale) {
#if defined(GUIK_HAS_X11) && GUIK_HAS_X11
    auto* state = static_cast<LinuxX11State*>(platformState);
    if (!state || !state->display || state->child_win == 0) return;
    if (dpiScale > 0.0f) state->dpi_scale = dpiScale;
    const float eff = std::max(0.5f, (state->owner && state->owner->embeddedWindow())
                                         ? state->owner->embeddedWindow()->effectiveDpiScale()
                                         : state->dpi_scale);
    const int physW = std::max(1, static_cast<int>(std::lround(logicalW * eff)));
    const int physH = std::max(1, static_cast<int>(std::lround(logicalH * eff)));
    ::XResizeWindow(state->display, state->child_win,
                    static_cast<unsigned int>(physW),
                    static_cast<unsigned int>(physH));
    ::XFlush(state->display);
#else
    (void)platformState;
    (void)logicalW;
    (void)logicalH;
    (void)dpiScale;
#endif
}

void pumpEmbeddedPlatformEvents(void* platformState) {
#if defined(GUIK_HAS_X11) && GUIK_HAS_X11
    auto* state = static_cast<LinuxX11State*>(platformState);
    if (!state || !state->display) return;
    while (::XPending(state->display) > 0) {
        XEvent ev{};
        ::XNextEvent(state->display, &ev);
        state->processEvent(ev);
    }
#else
    (void)platformState;
#endif
}

int getEmbeddedPlatformEventFd(const void* platformState) noexcept {
#if defined(GUIK_HAS_X11) && GUIK_HAS_X11
    const auto* state = static_cast<const LinuxX11State*>(platformState);
    if (!state || !state->display) return -1;
    return ConnectionNumber(state->display);
#else
    (void)platformState;
    return -1;
#endif
}

void destroyEmbeddedPlatformChild(void* platformState) {
#if defined(GUIK_HAS_X11) && GUIK_HAS_X11
    auto* state = static_cast<LinuxX11State*>(platformState);
    if (!state) return;
    if (state->display) {
        if (state->child_win != 0) {
            ::XDestroyWindow(state->display, state->child_win);
            state->child_win = 0;
        }
        ::XSync(state->display, False);
        ::XCloseDisplay(state->display);
        state->display = nullptr;
    }
    delete state;
#else
    (void)platformState;
#endif
}

void* getEmbeddedPlatformChildHandle(const void* platformState) noexcept {
#if defined(GUIK_HAS_X11) && GUIK_HAS_X11
    const auto* state = static_cast<const LinuxX11State*>(platformState);
    if (!state || state->child_win == 0) return nullptr;
    return reinterpret_cast<void*>(static_cast<uintptr_t>(state->child_win));
#else
    (void)platformState;
    return nullptr;
#endif
}

} // namespace gauderio::ui::detail

#endif // !defined(_WIN32) && !defined(__APPLE__)

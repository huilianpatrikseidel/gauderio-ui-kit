#include "guik/platform/plugin_view.hpp"
#include "guik/core/application.hpp"
#include "guik/core/events.hpp"
#if !defined(_WIN32)
#include "embedded_host_platform.hpp"
#endif

#include <SDL3/SDL_scancode.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

#if defined(_WIN32)
#include <windows.h>
#include <windowsx.h>
#ifndef WM_DPICHANGED_AFTERPARENT
#define WM_DPICHANGED_AFTERPARENT 0x02E3
#endif
#endif

namespace gauderio::ui {

namespace {

#if defined(_WIN32)
constexpr wchar_t kEmbeddedHostClassName[] = L"GuikEmbeddedPluginHostWnd";
constexpr UINT_PTR kHostTimerId = 1;

float queryWin32DpiScale(HWND hwnd) noexcept {
    if (!hwnd) return 1.0f;
    using GetDpiForWindowFn = UINT(WINAPI*)(HWND);
    if (HMODULE u32 = GetModuleHandleW(L"user32.dll")) {
        auto fn = reinterpret_cast<GetDpiForWindowFn>(GetProcAddress(u32, "GetDpiForWindow"));
        if (fn) {
            const UINT dpi = fn(hwnd);
            if (dpi > 0) return static_cast<float>(dpi) / 96.0f;
        }
    }
    return 1.0f;
}

KeyMod queryWin32KeyMods() noexcept {
    KeyMod mods = KeyMod::None;
    if ((GetKeyState(VK_SHIFT) & 0x8000) != 0) mods = mods | KeyMod::Shift;
    if ((GetKeyState(VK_CONTROL) & 0x8000) != 0) mods = mods | KeyMod::Ctrl;
    if ((GetKeyState(VK_MENU) & 0x8000) != 0) mods = mods | KeyMod::Alt;
    if (((GetKeyState(VK_LWIN) & 0x8000) != 0) || ((GetKeyState(VK_RWIN) & 0x8000) != 0)) {
        mods = mods | KeyMod::Super;
    }
    return mods;
}

uint32_t win32VkToSdlScancode(WPARAM vk) noexcept {
    if (vk >= 'A' && vk <= 'Z') {
        return static_cast<uint32_t>(SDL_SCANCODE_A + (vk - 'A'));
    }
    if (vk >= '1' && vk <= '9') {
        return static_cast<uint32_t>(SDL_SCANCODE_1 + (vk - '1'));
    }
    if (vk == '0') return SDL_SCANCODE_0;
    if (vk >= VK_F1 && vk <= VK_F12) {
        return static_cast<uint32_t>(SDL_SCANCODE_F1 + (vk - VK_F1));
    }
    switch (vk) {
        case VK_BACK: return SDL_SCANCODE_BACKSPACE;
        case VK_TAB: return SDL_SCANCODE_TAB;
        case VK_RETURN: return SDL_SCANCODE_RETURN;
        case VK_ESCAPE: return SDL_SCANCODE_ESCAPE;
        case VK_SPACE: return SDL_SCANCODE_SPACE;
        case VK_PRIOR: return SDL_SCANCODE_PAGEUP;
        case VK_NEXT: return SDL_SCANCODE_PAGEDOWN;
        case VK_END: return SDL_SCANCODE_END;
        case VK_HOME: return SDL_SCANCODE_HOME;
        case VK_LEFT: return SDL_SCANCODE_LEFT;
        case VK_UP: return SDL_SCANCODE_UP;
        case VK_RIGHT: return SDL_SCANCODE_RIGHT;
        case VK_DOWN: return SDL_SCANCODE_DOWN;
        case VK_DELETE: return SDL_SCANCODE_DELETE;
        case VK_INSERT: return SDL_SCANCODE_INSERT;
        default: return 0;
    }
}

std::string codepointToUtf8(uint32_t cp) {
    std::string out;
    if (cp <= 0x7Fu) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FFu) {
        out.push_back(static_cast<char>(0xC0u | ((cp >> 6) & 0x1Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp <= 0xFFFFu) {
        out.push_back(static_cast<char>(0xE0u | ((cp >> 12) & 0x0Fu)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp <= 0x10FFFFu) {
        out.push_back(static_cast<char>(0xF0u | ((cp >> 18) & 0x07u)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    }
    return out;
}
#endif

} // namespace

struct EmbeddedPluginHostBridge::Impl {
    explicit Impl(EmbeddedPluginHostBridge* owner) : owner_(owner) {}

    EmbeddedPluginHostBridge* owner_{nullptr};
    std::function<void(float)> on_timer_tick;
    float dpi_scale{1.0f};
    bool tracking_mouse{false};
    bool has_last_pos{false};
    Vec2F last_pos{};
#if defined(_WIN32)
    HWND child_hwnd{nullptr};
    wchar_t pending_high_surrogate{0};
    std::chrono::steady_clock::time_point last_tick{};
    bool has_tick_time{false};

    Vec2F toLogical(int physX, int physY) const noexcept {
        float scale = dpi_scale;
        if (owner_ && owner_->window_) {
            scale = owner_->window_->effectiveDpiScale();
        }
        scale = std::max(0.5f, scale);
        return {static_cast<float>(physX) / scale, static_cast<float>(physY) / scale};
    }

    void renderNowIfDirty() {
        if (owner_ && owner_->window_ && owner_->window_->needsRepaint()) {
            owner_->ctx_.pumpOnce(0.0f);
        }
    }

    LRESULT handleMessage(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        Window* win = owner_ ? owner_->window_ : nullptr;
        switch (msg) {
            case WM_ERASEBKGND:
                return 1;
            case WM_PAINT: {
                PAINTSTRUCT ps{};
                BeginPaint(hwnd, &ps);
                EndPaint(hwnd, &ps);
                if (win) {
                    win->requestRepaint();
                    owner_->ctx_.pumpOnce(0.0f);
                }
                return 0;
            }
            case WM_SIZE: {
                if (win) {
                    const int physW = std::max(1, static_cast<int>(LOWORD(lp)));
                    const int physH = std::max(1, static_cast<int>(HIWORD(lp)));
                    const float newDpi = queryWin32DpiScale(hwnd);
                    if (newDpi > 0.0f) dpi_scale = newDpi;
                    const float eff = std::max(0.5f, win->effectiveDpiScale());
                    const int32_t logW = std::max<int32_t>(1, static_cast<int32_t>(std::lround(physW / eff)));
                    const int32_t logH = std::max<int32_t>(1, static_cast<int32_t>(std::lround(physH / eff)));
                    win->handleResize(logW, logH, dpi_scale);
                    owner_->ctx_.pumpOnce(0.0f);
                }
                return 0;
            }
            case WM_DPICHANGED_AFTERPARENT: {
                const float newDpi = queryWin32DpiScale(hwnd);
                if (newDpi > 0.0f) dpi_scale = newDpi;
                if (win) {
                    RECT rc{};
                    GetClientRect(hwnd, &rc);
                    const float eff = std::max(0.5f, win->effectiveDpiScale());
                    const int32_t logW = std::max<int32_t>(1, static_cast<int32_t>(std::lround((rc.right - rc.left) / eff)));
                    const int32_t logH = std::max<int32_t>(1, static_cast<int32_t>(std::lround((rc.bottom - rc.top) / eff)));
                    win->handleResize(logW, logH, dpi_scale);
                    owner_->ctx_.pumpOnce(0.0f);
                }
                return 0;
            }
            case WM_MOUSEMOVE: {
                if (!tracking_mouse) {
                    TRACKMOUSEEVENT tme{};
                    tme.cbSize = sizeof(tme);
                    tme.dwFlags = TME_LEAVE;
                    tme.hwndTrack = hwnd;
                    if (TrackMouseEvent(&tme)) tracking_mouse = true;
                }
                if (win) {
                    const Vec2F pos = toLogical(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
                    PointerEvent pe{};
                    pe.kind = PointerEventKind::Move;
                    pe.pos = pos;
                    if (has_last_pos) {
                        pe.delta = {pos.x - last_pos.x, pos.y - last_pos.y};
                    }
                    last_pos = pos;
                    has_last_pos = true;
                    pe.mods = queryWin32KeyMods();
                    win->eventRouter().dispatchPointer(win->rootWidget(), pe);
                    win->requestRepaint();
                    renderNowIfDirty();
                }
                return 0;
            }
            case WM_MOUSELEAVE: {
                tracking_mouse = false;
                has_last_pos = false;
                if (win) {
                    PointerEvent pe{};
                    pe.kind = PointerEventKind::Leave;
                    pe.pos = {-10000.0f, -10000.0f};
                    win->eventRouter().dispatchPointer(win->rootWidget(), pe);
                    win->requestRepaint();
                    renderNowIfDirty();
                }
                return 0;
            }
            case WM_LBUTTONDOWN:
            case WM_LBUTTONDBLCLK:
            case WM_RBUTTONDOWN:
            case WM_MBUTTONDOWN: {
                SetFocus(hwnd);
                SetCapture(hwnd);
                if (win) {
                    const Vec2F pos = toLogical(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
                    last_pos = pos;
                    has_last_pos = true;
                    PointerEvent pe{};
                    pe.kind = PointerEventKind::Down;
                    pe.button = (msg == WM_RBUTTONDOWN) ? PointerButton::Right
                                : (msg == WM_MBUTTONDOWN) ? PointerButton::Middle
                                : PointerButton::Left;
                    pe.click_count = (msg == WM_LBUTTONDBLCLK) ? 2 : 1;
                    pe.pos = pos;
                    pe.mods = queryWin32KeyMods();
                    win->eventRouter().dispatchPointer(win->rootWidget(), pe);
                    win->requestRepaint();
                    renderNowIfDirty();
                }
                return 0;
            }
            case WM_LBUTTONUP:
            case WM_RBUTTONUP:
            case WM_MBUTTONUP: {
                if (GetCapture() == hwnd) ReleaseCapture();
                if (win) {
                    const Vec2F pos = toLogical(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
                    last_pos = pos;
                    has_last_pos = true;
                    PointerEvent pe{};
                    pe.kind = PointerEventKind::Up;
                    pe.button = (msg == WM_RBUTTONUP) ? PointerButton::Right
                                : (msg == WM_MBUTTONUP) ? PointerButton::Middle
                                : PointerButton::Left;
                    pe.pos = pos;
                    pe.mods = queryWin32KeyMods();
                    win->eventRouter().dispatchPointer(win->rootWidget(), pe);
                    win->requestRepaint();
                    renderNowIfDirty();
                }
                return 0;
            }
            case WM_MOUSEWHEEL:
            case WM_MOUSEHWHEEL: {
                if (win) {
                    POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
                    ScreenToClient(hwnd, &pt);
                    const float notch = static_cast<float>(GET_WHEEL_DELTA_WPARAM(wp)) / static_cast<float>(WHEEL_DELTA);
                    WheelEvent we{};
                    we.pos = toLogical(pt.x, pt.y);
                    we.scroll_delta = (msg == WM_MOUSEHWHEEL) ? Vec2F{notch, 0.0f} : Vec2F{0.0f, notch};
                    we.mods = queryWin32KeyMods();
                    win->eventRouter().dispatchWheel(win->rootWidget(), we);
                    win->requestRepaint();
                    renderNowIfDirty();
                }
                return 0;
            }
            case WM_KEYDOWN:
            case WM_KEYUP:
            case WM_SYSKEYDOWN:
            case WM_SYSKEYUP: {
                if (win) {
                    const bool pressed = (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN);
                    const uint32_t sc = win32VkToSdlScancode(wp);
                    const KeyMod mods = queryWin32KeyMods();
                    if (pressed && sc == SDL_SCANCODE_TAB) {
                        win->focusManager().moveFocus(win->rootWidget(), hasMod(mods, KeyMod::Shift));
                        win->requestRepaint();
                        renderNowIfDirty();
                        return 0;
                    }
                    KeyEvent ke{};
                    ke.pressed = pressed;
                    ke.repeat = pressed && ((lp & (1LL << 30)) != 0);
                    ke.scancode = sc;
                    ke.keycode = static_cast<uint32_t>(wp);
                    ke.mods = mods;
                    win->eventRouter().dispatchKey(win->rootWidget(), ke);
                    win->requestRepaint();
                    renderNowIfDirty();
                    if (ke.handled) return 0;
                }
                break;
            }
            case WM_CHAR: {
                if (win) {
                    const wchar_t ch = static_cast<wchar_t>(wp);
                    if (ch >= 0xD800 && ch <= 0xDBFF) {
                        pending_high_surrogate = ch;
                        return 0;
                    }
                    uint32_t cp = 0;
                    if (ch >= 0xDC00 && ch <= 0xDFFF && pending_high_surrogate != 0) {
                        const uint32_t hi = static_cast<uint32_t>(pending_high_surrogate - 0xD800);
                        const uint32_t lo = static_cast<uint32_t>(ch - 0xDC00);
                        cp = 0x10000u + ((hi << 10) | lo);
                        pending_high_surrogate = 0;
                    } else {
                        pending_high_surrogate = 0;
                        if (ch < 0x20 || ch == 0x7F) return 0;
                        cp = static_cast<uint32_t>(ch);
                    }
                    TextInputEvent te{};
                    te.utf8_text = codepointToUtf8(cp);
                    win->eventRouter().dispatchTextInput(te);
                    win->requestRepaint();
                    renderNowIfDirty();
                    return 0;
                }
                break;
            }
            case WM_SETFOCUS:
            case WM_KILLFOCUS: {
                if (win) {
                    win->handleFocus(msg == WM_SETFOCUS);
                    renderNowIfDirty();
                }
                return 0;
            }
            case WM_TIMER: {
                if (wp == kHostTimerId && owner_) {
                    const auto now = std::chrono::steady_clock::now();
                    float dt_ms = 16.0f;
                    if (has_tick_time) {
                        dt_ms = std::clamp(
                            std::chrono::duration<float, std::milli>(now - last_tick).count(),
                            0.0f, 50.0f);
                    }
                    last_tick = now;
                    has_tick_time = true;
                    owner_->tickFromHostTimer(dt_ms);
                }
                return 0;
            }
            default:
                break;
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }

    static LRESULT CALLBACK staticWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_NCCREATE) {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
            if (cs && cs->lpCreateParams) {
                SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
            }
        }
        if (auto* self = reinterpret_cast<Impl*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA))) {
            return self->handleMessage(hwnd, msg, wp, lp);
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
#else
    void* platform_state{nullptr};
#endif
};

EmbeddedPluginHostBridge::EmbeddedPluginHostBridge(ApplicationContext& ctx)
    : ctx_(ctx), impl_(std::make_unique<Impl>(this)) {}

EmbeddedPluginHostBridge::~EmbeddedPluginHostBridge() { detach(); }

void EmbeddedPluginHostBridge::setOnHostTimerTick(std::function<void(float dt_ms)> fn) {
    if (impl_) impl_->on_timer_tick = std::move(fn);
}

void* EmbeddedPluginHostBridge::childNativeHandle() const noexcept {
#if defined(_WIN32)
    return impl_ ? impl_->child_hwnd : nullptr;
#else
    return impl_ ? detail::getEmbeddedPlatformChildHandle(impl_->platform_state) : nullptr;
#endif
}

int EmbeddedPluginHostBridge::nativeEventFd() const noexcept {
#if defined(_WIN32)
    return -1;
#else
    return impl_ ? detail::getEmbeddedPlatformEventFd(impl_->platform_state) : -1;
#endif
}

void EmbeddedPluginHostBridge::pumpHostEvents() {
#if !defined(_WIN32)
    if (impl_ && impl_->platform_state) {
        detail::pumpEmbeddedPlatformEvents(impl_->platform_state);
    }
#endif
}

Window* EmbeddedPluginHostBridge::attachToHostView(const NativeWindowView& view) {
    detach();

    void* targetHandle = view.native_handle;
    float resolvedDpi = (view.dpi_scale > 0.0f) ? view.dpi_scale : 1.0f;

#if defined(_WIN32)
    if (view.native_handle != nullptr) {
        HWND parentHwnd = static_cast<HWND>(view.native_handle);
        if (view.dpi_scale <= 0.0f) {
            resolvedDpi = queryWin32DpiScale(parentHwnd);
        }

        HINSTANCE hInst = nullptr;
        GetModuleHandleExW(
            GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(&Impl::staticWndProc),
            &hInst);

        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        if (!GetClassInfoExW(hInst, kEmbeddedHostClassName, &wc)) {
            wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
            wc.lpfnWndProc = &Impl::staticWndProc;
            wc.hInstance = hInst;
            wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512)); // IDC_ARROW
            wc.hbrBackground = nullptr;
            wc.lpszClassName = kEmbeddedHostClassName;
            RegisterClassExW(&wc);
        }

        const int physW = std::max(1, static_cast<int>(std::lround(view.logical_size.x * resolvedDpi)));
        const int physH = std::max(1, static_cast<int>(std::lround(view.logical_size.y * resolvedDpi)));
        impl_->dpi_scale = resolvedDpi;
        impl_->has_tick_time = false;
        impl_->child_hwnd = CreateWindowExW(
            0, kEmbeddedHostClassName, L"",
            WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN,
            0, 0, physW, physH,
            parentHwnd, nullptr, hInst, impl_.get());
        if (impl_->child_hwnd) {
            targetHandle = impl_->child_hwnd;
            SetTimer(impl_->child_hwnd, kHostTimerId, 16, nullptr);
        }
    }
#else
    if (view.native_handle != nullptr && impl_) {
        resolvedDpi = (view.dpi_scale > 0.0f) ? view.dpi_scale : 0.0f;
        void* childHandle = detail::createEmbeddedPlatformChild(
            view.native_handle,
            view.logical_size.x,
            view.logical_size.y,
            resolvedDpi,
            this,
            &ctx_,
            &impl_->platform_state);
        if (resolvedDpi <= 0.0f) resolvedDpi = 1.0f;
        impl_->dpi_scale = resolvedDpi;
        if (childHandle) {
            targetHandle = childHandle;
        } else {
            // Do not pass foreign or unsupported parent handle straight to headless/SDL fallback
            targetHandle = nullptr;
        }
    }
#endif

    WindowDesc desc{};
    desc.title = "embedded plugin";
    desc.size = view.logical_size;
    desc.chrome_mode = WindowChromeMode::EmbeddedPlugin;
    desc.resizable = true;
    desc.external_parent_handle = targetHandle;
    desc.headless_offscreen = (targetHandle == nullptr);
    window_ = ctx_.windows().createWindow(desc);
    if (window_) {
        window_->handleResize(view.logical_size.x, view.logical_size.y, resolvedDpi);
    }
    return window_;
}

void EmbeddedPluginHostBridge::notifyHostResize(int32_t logical_w, int32_t logical_h, float dpi_scale) {
    const float resolvedDpi = (dpi_scale > 0.0f) ? dpi_scale
        : (impl_ ? impl_->dpi_scale : 1.0f);
    if (impl_) impl_->dpi_scale = resolvedDpi;
#if defined(_WIN32)
    if (impl_ && impl_->child_hwnd) {
        const float eff = window_ ? window_->effectiveDpiScale() : resolvedDpi;
        const int physW = std::max(1, static_cast<int>(std::lround(logical_w * eff)));
        const int physH = std::max(1, static_cast<int>(std::lround(logical_h * eff)));
        SetWindowPos(impl_->child_hwnd, nullptr, 0, 0, physW, physH,
                     SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOMOVE);
    }
#else
    if (impl_ && impl_->platform_state) {
        detail::resizeEmbeddedPlatformChild(impl_->platform_state, logical_w, logical_h, resolvedDpi);
    }
#endif
    if (window_) window_->handleResize(logical_w, logical_h, resolvedDpi);
}

void EmbeddedPluginHostBridge::tickFromHostTimer(float dt_ms) {
#if !defined(_WIN32)
    pumpHostEvents();
#endif
    if (impl_ && impl_->on_timer_tick) {
        impl_->on_timer_tick(dt_ms);
    }
    ctx_.pumpOnce(dt_ms);
}

void EmbeddedPluginHostBridge::detach() {
#if defined(_WIN32)
    if (impl_ && impl_->child_hwnd) {
        KillTimer(impl_->child_hwnd, kHostTimerId);
        SetWindowLongPtrW(impl_->child_hwnd, GWLP_USERDATA, 0);
    }
#endif
    if (window_) {
        window_->forceClose();
        ctx_.windows().pruneClosedWindows();
        window_ = nullptr;
    }
#if defined(_WIN32)
    if (impl_ && impl_->child_hwnd) {
        DestroyWindow(impl_->child_hwnd);
        impl_->child_hwnd = nullptr;
    }
    if (impl_) {
        impl_->tracking_mouse = false;
        impl_->has_last_pos = false;
        impl_->pending_high_surrogate = 0;
        impl_->has_tick_time = false;
    }
#else
    if (impl_ && impl_->platform_state) {
        detail::destroyEmbeddedPlatformChild(impl_->platform_state);
        impl_->platform_state = nullptr;
    }
    if (impl_) {
        impl_->tracking_mouse = false;
        impl_->has_last_pos = false;
    }
#endif
}

OsPlatformInfo queryOsPlatformInfo() {
    OsPlatformInfo info{};
#if defined(_WIN32)
    info.os_name = "Windows";
    DWORD value = 0;
    DWORD sz = sizeof(value);
    if (RegGetValueW(HKEY_CURRENT_USER,
                     L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                     L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &value, &sz) == ERROR_SUCCESS) {
        info.prefers_dark_mode = (value == 0);
    }
    HIGHCONTRASTW hc{};
    hc.cbSize = sizeof(hc);
    if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(hc), &hc, 0)) {
        info.prefers_high_contrast = (hc.dwFlags & HCF_HIGHCONTRASTON) != 0;
    }
    BOOL anim = TRUE;
    if (SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &anim, 0)) {
        info.prefers_reduced_motion = (anim == FALSE);
    }
#elif defined(__APPLE__)
    info.os_name = "macOS";
#else
    info.os_name = "Linux";
#endif
    return info;
}

} // namespace gauderio::ui

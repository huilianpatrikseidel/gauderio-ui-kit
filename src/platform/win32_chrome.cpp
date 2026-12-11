#include "guik/platform/win32_chrome.hpp"
#include "guik/core/window/window_components.hpp"

#if defined(_WIN32)
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <shobjidl.h>
#endif

namespace gauderio::ui {

#if defined(_WIN32)

namespace {

constexpr UINT_PTR kGuikSubclassId = 0x4755494Bu; // 'GUIK'

LRESULT CALLBACK guikChromeSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam,
                                        UINT_PTR /*subclass_id*/, DWORD_PTR ref_data) {
    auto* window = reinterpret_cast<Window*>(ref_data);
    if (!window) return DefSubclassProc(hwnd, msg, wParam, lParam);

    switch (msg) {
        case WM_NCCALCSIZE: {
            if (wParam == TRUE && window->chromeMode() != WindowChromeMode::NativeOsChrome) {
                if (IsZoomed(hwnd)) {
                    // When maximized, Windows extends borderless thick-frame windows ~8px past each
                    // monitor edge. Clamp client rect to the monitor work area so TitleBar & StatusBar
                    // are never clipped!
                    auto* params = reinterpret_cast<NCCALCSIZE_PARAMS*>(lParam);
                    HMONITOR mon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
                    MONITORINFO mi{};
                    mi.cbSize = sizeof(mi);
                    if (mon && GetMonitorInfoW(mon, &mi)) {
                        params->rgrc[0] = mi.rcWork;
                    }
                }
                return 0; // Keep native DWM drop shadow & animations while eliminating OS titlebar
            }
            break;
        }
        case WM_NCHITTEST: {
            if (window->chromeMode() == WindowChromeMode::CustomStandard ||
                window->chromeMode() == WindowChromeMode::CustomCompactDialog) {
                POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
                ScreenToClient(hwnd, &pt);

                RECT rc{};
                GetClientRect(hwnd, &rc);
                const float scale = window->effectiveDpiScale();
                const Vec2F logical{static_cast<float>(pt.x) / scale, static_cast<float>(pt.y) / scale};

                // 1. 8-way resize borders when not maximized
                if (!IsZoomed(hwnd) && window->chromeMode() == WindowChromeMode::CustomStandard) {
                    const LONG border = static_cast<LONG>(6.0f * scale);
                    const bool left   = pt.x < border;
                    const bool right  = pt.x >= (rc.right - border);
                    const bool top    = pt.y < border;
                    const bool bottom = pt.y >= (rc.bottom - border);
                    if (top && left)     return HTTOPLEFT;
                    if (top && right)    return HTTOPRIGHT;
                    if (bottom && left)  return HTBOTTOMLEFT;
                    if (bottom && right) return HTBOTTOMRIGHT;
                    if (left)            return HTLEFT;
                    if (right)           return HTRIGHT;
                    if (top)             return HTTOP;
                    if (bottom)          return HTBOTTOM;
                }

                // 2. Native Windows 11 Snap Layouts via HTMAXBUTTON!
                if (auto* tb = window->titleBar()) {
                    if (auto* ctrls = tb->windowControls()) {
                        if (ctrls->maximizeButtonRect().contains(logical)) {
                            return HTMAXBUTTON;
                        }
                    }
                    if (tb->isPointInDragRegion(logical)) {
                        return HTCAPTION;
                    }
                }
                return HTCLIENT;
            }
            break;
        }
        case WM_NCMOUSEMOVE: {
            if (auto* tb = window->titleBar()) {
                if (auto* ctrls = tb->windowControls()) {
                    ctrls->setExternalMaxHover(wParam == HTMAXBUTTON);
                    window->requestRepaint();
                }
            }
            break;
        }
        case WM_NCMOUSELEAVE: {
            if (auto* tb = window->titleBar()) {
                if (auto* ctrls = tb->windowControls()) {
                    ctrls->setExternalMaxHover(false);
                    window->requestRepaint();
                }
            }
            break;
        }
        case WM_NCLBUTTONDOWN: {
            if (wParam == HTMAXBUTTON) {
                // CRITICAL: Prevent DefWindowProc from painting the legacy Win95 grey Maximize button!
                return 0;
            }
            break;
        }
        case WM_NCLBUTTONDBLCLK: {
            if (wParam == HTMAXBUTTON) {
                return 0;
            }
            break;
        }
        case WM_NCLBUTTONUP: {
            if (wParam == HTMAXBUTTON) {
                window->toggleMaximize();
                return 0;
            }
            break;
        }
        default:
            break;
    }

    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

} // namespace

bool Win32WindowChrome::attach(Window* window) {
    if (!window) return false;
    HWND hwnd = static_cast<HWND>(window->nativeHandle());
    if (!hwnd) return false;

    // Enable native DWM rounded corners (Win11) + dark frame + thin shadow border
    constexpr DWORD kDwmwaUseImmersiveDarkMode = 20;
    constexpr DWORD kDwmwaWindowCornerPreference = 33;
    constexpr DWORD kDwmwcpRound = 2;
    const BOOL dark = TRUE;
    DwmSetWindowAttribute(hwnd, kDwmwaUseImmersiveDarkMode, &dark, sizeof(dark));
    DwmSetWindowAttribute(hwnd, kDwmwaWindowCornerPreference, &kDwmwcpRound, sizeof(kDwmwcpRound));

    const MARGINS shadow_margins{0, 0, 1, 0};
    DwmExtendFrameIntoClientArea(hwnd, &shadow_margins);

    return SetWindowSubclass(hwnd, guikChromeSubclassProc, kGuikSubclassId,
                             reinterpret_cast<DWORD_PTR>(window)) == TRUE;
}

void Win32WindowChrome::detach(Window* window) {
    if (!window) return;
    HWND hwnd = static_cast<HWND>(window->nativeHandle());
    if (hwnd) {
        RemoveWindowSubclass(hwnd, guikChromeSubclassProc, kGuikSubclassId);
    }
}

bool Win32WindowChrome::setDarkFrame(Window* window, bool dark_theme) {
    if (!window) return false;
    HWND hwnd = static_cast<HWND>(window->nativeHandle());
    if (!hwnd) return false;
    constexpr DWORD kDwmwaUseImmersiveDarkMode = 20;
    constexpr DWORD kDwmwaWindowCornerPreference = 33;
    constexpr DWORD kDwmwcpRound = 2;
    const BOOL dark = dark_theme ? TRUE : FALSE;
    const HRESULT hr = DwmSetWindowAttribute(hwnd, kDwmwaUseImmersiveDarkMode, &dark, sizeof(dark));
    DwmSetWindowAttribute(hwnd, kDwmwaWindowCornerPreference, &kDwmwcpRound, sizeof(kDwmwcpRound));
    return SUCCEEDED(hr);
}

bool Win32WindowChrome::enableBackdropBlur(Window* window, bool dark_theme) {
    if (!window) return false;
    HWND hwnd = static_cast<HWND>(window->nativeHandle());
    if (!hwnd) return false;
    setDarkFrame(window, dark_theme);
    const MARGINS full_frame{-1, -1, -1, -1};
    DwmExtendFrameIntoClientArea(hwnd, &full_frame);
    constexpr DWORD kDwmwaSystemBackdropType = 38;
    const DWORD acrylic = 3; // DWMSBT_TRANSIENTWINDOW (for translucent SplashWindow)
    return SUCCEEDED(DwmSetWindowAttribute(hwnd, kDwmwaSystemBackdropType, &acrylic, sizeof(acrylic)));
}

bool Win32WindowChrome::setTaskbarProgress(Window* window, TaskbarProgressState state,
                                           uint64_t completed, uint64_t total) {
    if (!window) return false;
    HWND hwnd = static_cast<HWND>(window->nativeHandle());
    if (!hwnd) return false;

    static ITaskbarList3* s_tb = nullptr;
    if (!s_tb) {
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        ITaskbarList3* tb = nullptr;
        if (SUCCEEDED(CoCreateInstance(CLSID_TaskbarList, nullptr, CLSCTX_INPROC_SERVER,
                                       IID_ITaskbarList3, reinterpret_cast<void**>(&tb))) && tb) {
            if (SUCCEEDED(tb->HrInit())) {
                s_tb = tb;
            } else {
                tb->Release();
            }
        }
    }
    if (!s_tb) return false;

    TBPFLAG flag = TBPF_NOPROGRESS;
    switch (state) {
        case TaskbarProgressState::None:          flag = TBPF_NOPROGRESS; break;
        case TaskbarProgressState::Indeterminate: flag = TBPF_INDETERMINATE; break;
        case TaskbarProgressState::Normal:        flag = TBPF_NORMAL; break;
        case TaskbarProgressState::Error:         flag = TBPF_ERROR; break;
        case TaskbarProgressState::Paused:        flag = TBPF_PAUSED; break;
    }
    s_tb->SetProgressState(hwnd, flag);
    if (state == TaskbarProgressState::Normal || state == TaskbarProgressState::Paused ||
        state == TaskbarProgressState::Error) {
        s_tb->SetProgressValue(hwnd, completed, total);
    }
    return true;
}

bool Win32WindowChrome::systemPrefersDark() noexcept {
    DWORD val = 0;
    DWORD sz = sizeof(val);
    if (RegGetValueW(HKEY_CURRENT_USER,
                     L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                     L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &val, &sz) == ERROR_SUCCESS) {
        return val == 0;
    }
    return true;
}

bool Win32WindowChrome::supportsWin11SnapLayouts() noexcept {
    return true;
}

#else

bool Win32WindowChrome::attach(Window*) { return false; }
void Win32WindowChrome::detach(Window*) {}
bool Win32WindowChrome::setDarkFrame(Window*, bool) { return false; }
bool Win32WindowChrome::enableBackdropBlur(Window*, bool) { return false; }
bool Win32WindowChrome::setTaskbarProgress(Window*, TaskbarProgressState, uint64_t, uint64_t) { return false; }
bool Win32WindowChrome::systemPrefersDark() noexcept { return true; }
bool Win32WindowChrome::supportsWin11SnapLayouts() noexcept { return false; }

#endif

} // namespace gauderio::ui

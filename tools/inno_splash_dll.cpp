// Gauderio UI Kit — Self-contained Real-Time Procedural Splash Shader DLL for Inno Setup 7 (x64)
// Zero heavy runtime dependencies: imports ONLY KERNEL32, USER32, GDI32 (and C CRT/math).
// Subclasses Inno Setup's Sidebar TPanel using SetPropW so VCL's GWLP_USERDATA is never modified.
// Renders live OKLCH shaders at 30 FPS into a 32-bit DIB, captures VCL's WM_PAINT (including
// transparent child TLabel text) offscreen, composites text over the live shader, and presents
// with a single flicker-free BitBlt.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "guik/core/splash_shader_cpu.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdlib>

namespace {

constexpr wchar_t kPropName[] = L"GUIK_INNO_SPLASH_STATE_V1";
constexpr UINT_PTR kTimerId = 0x4755494Bu; // 'GUIK'

struct DibSurface {
    HDC dc;
    HBITMAP bmp;
    HBITMAP prev_bmp;
    uint8_t* bits;
};

struct SplashState {
    HWND hwnd;
    WNDPROC orig_proc;
    DibSurface shader;
    DibSurface ui;
    int32_t width;
    int32_t height;
    int32_t stride;
    uint8_t bg_r;
    uint8_t bg_g;
    uint8_t bg_b;
    gauderio::ui::splash_cpu::RgbaF bg_srgb;
    gauderio::ui::splash_cpu::Palette palette;
    LARGE_INTEGER qpc_freq;
    LARGE_INTEGER qpc_start;
    bool in_paint;
    bool has_frame;
};

void releaseDib(DibSurface& s) noexcept {
    if (s.dc) {
        if (s.prev_bmp) {
            SelectObject(s.dc, s.prev_bmp);
            s.prev_bmp = nullptr;
        }
        if (s.bmp) {
            DeleteObject(s.bmp);
            s.bmp = nullptr;
        }
        DeleteDC(s.dc);
        s.dc = nullptr;
    }
    s.bits = nullptr;
}

bool createDib(DibSurface& s, int32_t w, int32_t h) noexcept {
    HDC dc = CreateCompatibleDC(nullptr);
    if (!dc) return false;

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h; // Top-down DIB
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(dc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bmp || !bits) {
        if (bmp) DeleteObject(bmp);
        DeleteDC(dc);
        return false;
    }

    s.prev_bmp = static_cast<HBITMAP>(SelectObject(dc, bmp));
    s.dc = dc;
    s.bmp = bmp;
    s.bits = static_cast<uint8_t*>(bits);
    return true;
}

void releaseSurfaces(SplashState* st) noexcept {
    if (!st) return;
    releaseDib(st->shader);
    releaseDib(st->ui);
    st->width = 0;
    st->height = 0;
    st->stride = 0;
    st->has_frame = false;
}

bool ensureSurfaces(SplashState* st, int32_t w, int32_t h) noexcept {
    if (!st || w <= 0 || h <= 0) return false;
    if (st->shader.dc && st->shader.bits && st->ui.dc && st->ui.bits &&
        st->width == w && st->height == h) {
        return true;
    }

    releaseSurfaces(st);
    if (!createDib(st->shader, w, h) || !createDib(st->ui, w, h)) {
        releaseSurfaces(st);
        return false;
    }

    st->width = w;
    st->height = h;
    st->stride = w * 4;
    st->has_frame = false;
    return true;
}

void renderShaderFrame(SplashState* st) noexcept {
    if (!st || !IsWindow(st->hwnd)) return;
    RECT rc{};
    if (!GetClientRect(st->hwnd, &rc)) return;
    const int32_t w = std::max<int32_t>(1, rc.right - rc.left);
    const int32_t h = std::max<int32_t>(1, rc.bottom - rc.top);
    if (!ensureSurfaces(st, w, h)) return;

    float time_sec = 1.6f;
    if (st->qpc_freq.QuadPart > 0) {
        LARGE_INTEGER now{};
        QueryPerformanceCounter(&now);
        const double elapsed = static_cast<double>(now.QuadPart - st->qpc_start.QuadPart) /
                               static_cast<double>(st->qpc_freq.QuadPart);
        time_sec = 1.6f + static_cast<float>(elapsed);
    }

    gauderio::ui::splash_cpu::renderSplashBgra32(
        st->shader.bits, st->width, st->height, st->stride,
        st->bg_srgb, st->palette, time_sec, false,
        gauderio::ui::splash_cpu::MaskMode::VerticalSidebar);
    st->has_frame = true;
}

void compositeIntoUiBuffer(SplashState* st) noexcept {
    if (!st || !st->ui.bits || !st->shader.bits || st->width <= 0 || st->height <= 0) return;

    const size_t pixel_count = static_cast<size_t>(st->width) * static_cast<size_t>(st->height);
    const uint8_t bg_b = st->bg_b;
    const uint8_t bg_g = st->bg_g;
    const uint8_t bg_r = st->bg_r;

    // Seed ui buffer with panel background color before letting VCL paint child TLabels.
    uint8_t* ui_px = st->ui.bits;
    for (size_t i = 0; i < pixel_count; ++i) {
        ui_px[i * 4 + 0] = bg_b;
        ui_px[i * 4 + 1] = bg_g;
        ui_px[i * 4 + 2] = bg_r;
        ui_px[i * 4 + 3] = 255u;
    }

    // Invoke original VCL/Win32 paint into offscreen ui_dc (no BeginPaint/screen flicker).
    if (st->orig_proc) {
        st->in_paint = true;
        CallWindowProcW(st->orig_proc, st->hwnd, WM_PAINT,
                        reinterpret_cast<WPARAM>(st->ui.dc), 0);
        st->in_paint = false;
    }

    // Composite captured text/UI over the live procedural shader DIB.
    const uint8_t* sh_px = st->shader.bits;
    for (size_t i = 0; i < pixel_count; ++i) {
        const size_t off = i * 4;
        const uint8_t ub = ui_px[off + 0];
        const uint8_t ug = ui_px[off + 1];
        const uint8_t ur = ui_px[off + 2];

        const int db = std::abs(static_cast<int>(ub) - static_cast<int>(bg_b));
        const int dg = std::abs(static_cast<int>(ug) - static_cast<int>(bg_g));
        const int dr = std::abs(static_cast<int>(ur) - static_cast<int>(bg_r));
        const int max_d = std::max(dr, std::max(dg, db));

        const uint8_t sb = sh_px[off + 0];
        const uint8_t sg = sh_px[off + 1];
        const uint8_t sr = sh_px[off + 2];

        if (max_d <= 2) {
            ui_px[off + 0] = sb;
            ui_px[off + 1] = sg;
            ui_px[off + 2] = sr;
            ui_px[off + 3] = 255u;
        } else {
            const float cov = std::min(1.0f, static_cast<float>(max_d) / 160.0f);
            const float inv = 1.0f - cov;
            auto blendChan = [inv](uint8_t u, uint8_t s, uint8_t bg) noexcept -> uint8_t {
                const float v = static_cast<float>(u) + (static_cast<float>(s) - static_cast<float>(bg)) * inv;
                return static_cast<uint8_t>(std::clamp(static_cast<int>(v + 0.5f), 0, 255));
            };
            ui_px[off + 0] = blendChan(ub, sb, bg_b);
            ui_px[off + 1] = blendChan(ug, sg, bg_g);
            ui_px[off + 2] = blendChan(ur, sr, bg_r);
            ui_px[off + 3] = 255u;
        }
    }
}

void cleanupState(HWND hwnd, SplashState* st) noexcept {
    if (!st) return;
    KillTimer(hwnd, kTimerId);
    RemovePropW(hwnd, kPropName);
    if (st->orig_proc && IsWindow(hwnd)) {
        SetWindowLongPtrW(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(st->orig_proc));
    }
    releaseSurfaces(st);
    HeapFree(GetProcessHeap(), 0, st);
}

LRESULT CALLBACK SplashWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = static_cast<SplashState*>(GetPropW(hwnd, kPropName));
    if (!st) {
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }

    switch (msg) {
        case WM_TIMER:
            if (wParam == kTimerId) {
                renderShaderFrame(st);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            break;

        case WM_SIZE:
            renderShaderFrame(st);
            break;

        case WM_ERASEBKGND:
            // All painting is double-buffered in WM_PAINT; suppress GDI erase to prevent flicker.
            return 1;

        case WM_PAINT: {
            if (st->in_paint) {
                return st->orig_proc ? CallWindowProcW(st->orig_proc, hwnd, msg, wParam, lParam)
                                     : DefWindowProcW(hwnd, msg, wParam, lParam);
            }
            if (!st->has_frame) renderShaderFrame(st);
            if (!st->ui.dc || !st->shader.dc) break;

            compositeIntoUiBuffer(st);

            if (wParam != 0) {
                HDC target_dc = reinterpret_cast<HDC>(wParam);
                BitBlt(target_dc, 0, 0, st->width, st->height, st->ui.dc, 0, 0, SRCCOPY);
                return 0;
            }

            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            if (hdc) {
                const int x = ps.rcPaint.left;
                const int y = ps.rcPaint.top;
                const int rw = std::max<int>(0, ps.rcPaint.right - ps.rcPaint.left);
                const int rh = std::max<int>(0, ps.rcPaint.bottom - ps.rcPaint.top);
                if (rw > 0 && rh > 0) {
                    BitBlt(hdc, x, y, rw, rh, st->ui.dc, x, y, SRCCOPY);
                } else {
                    BitBlt(hdc, 0, 0, st->width, st->height, st->ui.dc, 0, 0, SRCCOPY);
                }
            }
            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_PRINTCLIENT: {
            HDC target_dc = reinterpret_cast<HDC>(wParam);
            if (target_dc) {
                if (!st->has_frame) renderShaderFrame(st);
                if (st->ui.dc && st->shader.dc) {
                    compositeIntoUiBuffer(st);
                    BitBlt(target_dc, 0, 0, st->width, st->height, st->ui.dc, 0, 0, SRCCOPY);
                    return 0;
                }
            }
            break;
        }

        case WM_NCDESTROY: {
            WNDPROC orig = st->orig_proc;
            cleanupState(hwnd, st);
            return orig ? CallWindowProcW(orig, hwnd, msg, wParam, lParam)
                        : DefWindowProcW(hwnd, msg, wParam, lParam);
        }

        default:
            break;
    }

    return st->orig_proc ? CallWindowProcW(st->orig_proc, hwnd, msg, wParam, lParam)
                         : DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace

extern "C" {

__declspec(dllexport) int32_t __stdcall GuikSplashAttach(HWND hwnd,
                                                         uint32_t bgRgb,
                                                         uint32_t accentRgb,
                                                         int32_t patternId,
                                                         int32_t fps) {
    if (!hwnd || !IsWindow(hwnd)) return 0;

    if (auto* existing = static_cast<SplashState*>(GetPropW(hwnd, kPropName))) {
        cleanupState(hwnd, existing);
    }

    auto* st = static_cast<SplashState*>(HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(SplashState)));
    if (!st) return 0;

    st->hwnd = hwnd;
    st->bg_r = static_cast<uint8_t>((bgRgb >> 16) & 0xFFu);
    st->bg_g = static_cast<uint8_t>((bgRgb >> 8) & 0xFFu);
    st->bg_b = static_cast<uint8_t>(bgRgb & 0xFFu);
    st->bg_srgb = gauderio::ui::splash_cpu::rgb8ToSrgb(bgRgb);
    const auto accent_srgb = gauderio::ui::splash_cpu::rgb8ToSrgb(accentRgb);
    st->palette = gauderio::ui::splash_cpu::buildPalette(accent_srgb, patternId, false);
    QueryPerformanceFrequency(&st->qpc_freq);
    QueryPerformanceCounter(&st->qpc_start);

    if (!SetPropW(hwnd, kPropName, static_cast<HANDLE>(st))) {
        HeapFree(GetProcessHeap(), 0, st);
        return 0;
    }

    // Keep child HWNDs (e.g. active stage pill) clipped out to avoid flicker on 30 FPS repaints.
    const LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
    if ((style & WS_CLIPCHILDREN) == 0) {
        SetWindowLongPtrW(hwnd, GWL_STYLE, style | WS_CLIPCHILDREN);
    }

    LONG_PTR prev = SetWindowLongPtrW(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(SplashWndProc));
    if (!prev) {
        RemovePropW(hwnd, kPropName);
        HeapFree(GetProcessHeap(), 0, st);
        return 0;
    }
    st->orig_proc = reinterpret_cast<WNDPROC>(prev);

    renderShaderFrame(st);
    const int32_t clamped_fps = std::clamp<int32_t>(fps, 15, 60);
    const UINT interval_ms = static_cast<UINT>(std::max<int32_t>(16, 1000 / clamped_fps));
    SetTimer(hwnd, kTimerId, interval_ms, nullptr);
    InvalidateRect(hwnd, nullptr, FALSE);
    return 1;
}

__declspec(dllexport) void __stdcall GuikSplashDetach(HWND hwnd) {
    if (!hwnd) return;
    if (auto* st = static_cast<SplashState*>(GetPropW(hwnd, kPropName))) {
        cleanupState(hwnd, st);
    }
}

} // extern "C"

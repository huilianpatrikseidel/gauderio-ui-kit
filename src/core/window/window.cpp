#include "guik/core/application.hpp"
#include "guik/core/slot_strip.hpp"
#include "guik/core/splash_card.hpp"
#include "guik/core/text_layout.hpp"
#include "guik/core/window/window_components.hpp"
#include "guik_embedded_assets.hpp"

#include <SDL3/SDL.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <sstream>

namespace gauderio::ui {

#if !defined(_WIN32)
namespace {

SDL_HitTestResult SDLCALL guikSdlHitTestCallback(SDL_Window* win, const SDL_Point* area, void* data) {
    auto* window = static_cast<Window*>(data);
    if (!window || !area) return SDL_HITTEST_NORMAL;

    const WindowChromeMode mode = window->chromeMode();
    if (mode != WindowChromeMode::CustomStandard &&
        mode != WindowChromeMode::CustomCompactDialog) {
        return SDL_HITTEST_NORMAL;
    }

    const Vec2F logical = window->sdlPointToLogical(static_cast<float>(area->x), static_cast<float>(area->y));
    const Vec2I lsz = window->logicalSize();
    const bool is_max = window->isMaximized() || (win && (SDL_GetWindowFlags(win) & SDL_WINDOW_MAXIMIZED) != 0);

    if (window->isResizable() && !is_max && lsz.x > 32 && lsz.y > 32) {
        constexpr float kBorder = 6.0f;
        const bool left   = logical.x < kBorder;
        const bool right  = logical.x >= static_cast<float>(lsz.x) - kBorder;
        const bool top    = logical.y < kBorder;
        const bool bottom = logical.y >= static_cast<float>(lsz.y) - kBorder;
        if (top && left)     return SDL_HITTEST_RESIZE_TOPLEFT;
        if (top && right)    return SDL_HITTEST_RESIZE_TOPRIGHT;
        if (bottom && left)  return SDL_HITTEST_RESIZE_BOTTOMLEFT;
        if (bottom && right) return SDL_HITTEST_RESIZE_BOTTOMRIGHT;
        if (left)            return SDL_HITTEST_RESIZE_LEFT;
        if (right)           return SDL_HITTEST_RESIZE_RIGHT;
        if (top)             return SDL_HITTEST_RESIZE_TOP;
        if (bottom)          return SDL_HITTEST_RESIZE_BOTTOM;
    }

    if (auto* tb = window->titleBar()) {
        if (tb->isPointInDragRegion(logical)) {
            return SDL_HITTEST_DRAGGABLE;
        }
    }
    return SDL_HITTEST_NORMAL;
}

} // namespace
#endif

// ============================================================================
// Window
// ============================================================================
Window::Window(ApplicationContext* ctx, const WindowDesc& desc)
    : ctx_(ctx), desc_(desc), logical_size_(desc.size), router_(focus_) {
    root_ = std::make_unique<Widget>(ctx);
    root_->style().direction = FlexDirection::Column;
    root_->style().width = static_cast<float>(desc.size.x);
    root_->style().height = static_cast<float>(desc.size.y);

    if (desc.chrome_mode == WindowChromeMode::CustomStandard ||
        desc.chrome_mode == WindowChromeMode::CustomCompactDialog) {
        const bool compact = (desc.chrome_mode == WindowChromeMode::CustomCompactDialog);
        title_bar_ = root_->emplaceChild<TitleBar>(ctx, compact);
        title_bar_->setTitle(desc.title);
        if (auto* ctrls = title_bar_->windowControls()) {
            ctrls->onMinimizeClick.connect([this]() { minimize(); });
            ctrls->onMaximizeRestoreClick.connect([this]() { toggleMaximize(); });
            ctrls->onCloseClick.connect([this]() { requestClose(); });
        }
        title_bar_->onDoubleClickDragArea.connect([this]() { toggleMaximize(); });
    }

    content_host_ = root_->emplaceChild<Widget>(ctx);
    content_host_->style().flex_grow = 1.0f;
    content_host_->style().min_width = 0.0f;
    content_host_->style().min_height = 0.0f;
    content_host_->style().direction = FlexDirection::Column;

    if (!desc.headless_offscreen && desc.chrome_mode != WindowChromeMode::EmbeddedPlugin) {
        SDL_WindowFlags flags = SDL_WINDOW_HIGH_PIXEL_DENSITY;
#if defined(__APPLE__)
        flags |= SDL_WINDOW_METAL;
#elif !defined(_WIN32)
        flags |= SDL_WINDOW_OPENGL;
#endif
        if (desc.resizable) flags |= SDL_WINDOW_RESIZABLE;
        if (desc.chrome_mode != WindowChromeMode::NativeOsChrome) flags |= SDL_WINDOW_BORDERLESS;
        if (desc.transparent) flags |= SDL_WINDOW_TRANSPARENT;
        if (desc.always_on_top) flags |= SDL_WINDOW_ALWAYS_ON_TOP;
        if (desc.start_hidden) flags |= SDL_WINDOW_HIDDEN;

        // Compute DPI-aware initial window dimensions (clamped to 94% of usable display area)
        int req_w = desc.size.x;
        int req_h = desc.size.y;
        const SDL_DisplayID primary = SDL_GetPrimaryDisplay();
        if (primary != 0) {
            const float dscale = SDL_GetDisplayContentScale(primary);
            if (dscale > 1.01f) {
#if defined(_WIN32)
                // On Windows, SDL_CreateWindow dimensions are physical client pixels.
                req_w = static_cast<int>(std::round(desc.size.x * dscale));
                req_h = static_cast<int>(std::round(desc.size.y * dscale));
#endif
            }
            SDL_Rect usable{};
            if (SDL_GetDisplayUsableBounds(primary, &usable) && usable.w > 320 && usable.h > 240) {
                const int max_w = static_cast<int>(usable.w * 0.94f);
                const int max_h = static_cast<int>(usable.h * 0.94f);
                req_w = std::min(req_w, max_w);
                req_h = std::min(req_h, max_h);
            }
        }

        sdl_window_ = SDL_CreateWindow(desc.title.c_str(), req_w, req_h, flags);
        if (sdl_window_) {
            sdl_window_id_ = SDL_GetWindowID(sdl_window_);
            os_dpi_scale_ = SDL_GetWindowDisplayScale(sdl_window_);
            if (os_dpi_scale_ <= 0.0f) os_dpi_scale_ = 1.0f;
            SDL_SetWindowMinimumSize(
                sdl_window_,
                static_cast<int>(std::round(desc.min_size.x * os_dpi_scale_)),
                static_cast<int>(std::round(desc.min_size.y * os_dpi_scale_)));
            SDL_SetWindowPosition(sdl_window_, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
#if !defined(_WIN32)
            if (desc_.chrome_mode == WindowChromeMode::CustomStandard ||
                desc_.chrome_mode == WindowChromeMode::CustomCompactDialog) {
                SDL_SetWindowHitTest(sdl_window_, guikSdlHitTestCallback, this);
            }
#endif
        }
    }

    int32_t pw = static_cast<int32_t>(std::round(desc.size.x * effectiveDpiScale()));
    int32_t ph = static_cast<int32_t>(std::round(desc.size.y * effectiveDpiScale()));
    if (sdl_window_) {
        int actual_pw = 0, actual_ph = 0;
        SDL_GetWindowSizeInPixels(sdl_window_, &actual_pw, &actual_ph);
        if (actual_pw > 0 && actual_ph > 0) {
            pw = actual_pw;
            ph = actual_ph;
        }
    }
    pixel_size_ = {std::max(1, pw), std::max(1, ph)};
    syncLogicalSizeFromSurface();

    if (ctx_ && ctx_->renderer()) {
        surface_ = ctx_->renderer()->createWindowSurface(
            sdl_window_, nativeHandle(), pixel_size_.x, pixel_size_.y, desc.transparent);
    }

    if (sdl_window_) {
        focus_.onFocusWidgetChanged.connect([this](Widget* focused) {
            if (!sdl_window_) return;
            if (focused && focused->acceptsTextInput()) {
                SDL_StartTextInput(sdl_window_);
            } else {
                SDL_StopTextInput(sdl_window_);
            }
        });
    }
}

Window::~Window() {
#if !defined(_WIN32)
    if (sdl_window_) {
        SDL_SetWindowHitTest(sdl_window_, nullptr, nullptr);
    }
#endif
    if (ctx_ && ctx_->renderer() && surface_ != 0) {
        ctx_->renderer()->destroySurface(surface_);
        surface_ = 0;
    }
    if (sdl_window_) {
        SDL_DestroyWindow(sdl_window_);
        sdl_window_ = nullptr;
    }
}

void* Window::nativeHandle() const noexcept {
    if (desc_.chrome_mode == WindowChromeMode::EmbeddedPlugin) {
        return desc_.external_parent_handle;
    }
    if (!sdl_window_) return nullptr;
    SDL_PropertiesID props = SDL_GetWindowProperties(sdl_window_);
#if defined(_WIN32)
    return SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr);
#elif defined(__APPLE__)
    return SDL_GetPointerProperty(props, SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, nullptr);
#else
    if (void* wl = SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WAYLAND_SURFACE_POINTER, nullptr)) {
        return wl;
    }
    const Sint64 xwin = SDL_GetNumberProperty(props, SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0);
    return (xwin != 0) ? reinterpret_cast<void*>(static_cast<uintptr_t>(xwin)) : nullptr;
#endif
}

float Window::effectiveDpiScale() const noexcept {
    const float user_scale = ctx_ ? ctx_->tokens().effect.user_ui_scale : 1.0f;
    return std::max(0.5f, os_dpi_scale_ * user_scale);
}

Vec2F Window::sdlPointToLogical(float sx, float sy) const noexcept {
    if (!sdl_window_) return {sx, sy};
    int win_w = 1, win_h = 1, pix_w = 1, pix_h = 1;
    SDL_GetWindowSize(sdl_window_, &win_w, &win_h);
    SDL_GetWindowSizeInPixels(sdl_window_, &pix_w, &pix_h);
    const float dens_x = static_cast<float>(std::max(1, pix_w)) / static_cast<float>(std::max(1, win_w));
    const float dens_y = static_cast<float>(std::max(1, pix_h)) / static_cast<float>(std::max(1, win_h));
    const float sc = effectiveDpiScale();
    return {(sx * dens_x) / sc, (sy * dens_y) / sc};
}

void Window::syncLogicalSizeFromSurface() {
    const float sc = effectiveDpiScale();
    if (sdl_window_) {
        logical_size_ = {
            std::max(1, static_cast<int32_t>(std::round(static_cast<float>(pixel_size_.x) / sc))),
            std::max(1, static_cast<int32_t>(std::round(static_cast<float>(pixel_size_.y) / sc)))
        };
    }
    if (root_) {
        root_->style().width = static_cast<float>(logical_size_.x);
        root_->style().height = static_cast<float>(logical_size_.y);
        root_->markLayoutDirty();
    }
}

void Window::show() {
    if (sdl_window_) SDL_ShowWindow(sdl_window_);
    requestRepaint();
}

void Window::hide() {
    if (sdl_window_) SDL_HideWindow(sdl_window_);
}

void Window::minimize() {
    if (sdl_window_) SDL_MinimizeWindow(sdl_window_);
}

void Window::toggleMaximize() {
    if (!sdl_window_ || !desc_.resizable) return;
    if (maximized_) {
        SDL_RestoreWindow(sdl_window_);
        maximized_ = false;
    } else {
        SDL_MaximizeWindow(sdl_window_);
        maximized_ = true;
    }
    if (title_bar_ && title_bar_->windowControls()) {
        title_bar_->windowControls()->setMaximized(maximized_);
    }
    requestRepaint();
}

void Window::requestClose() {
    bool allow = true;
    onBeforeClose.emit(allow);
    if (allow) forceClose();
}

void Window::forceClose() {
    open_ = false;
    if (sdl_window_) SDL_HideWindow(sdl_window_);
}

void Window::setOpacity(float opacity) {
    const float clamped = std::clamp(opacity, 0.0f, 1.0f);
    if (std::abs(opacity_ - clamped) <= 1e-4f) return;
    opacity_ = clamped;
    if (sdl_window_) {
        SDL_SetWindowOpacity(sdl_window_, opacity_);
    }
    requestRepaint();
}

void Window::handleResize(int32_t logical_w, int32_t logical_h, float os_dpi_scale) {
    if (os_dpi_scale > 0.0f) os_dpi_scale_ = os_dpi_scale;
    if (sdl_window_) {
        int pix_w = 0, pix_h = 0;
        SDL_GetWindowSizeInPixels(sdl_window_, &pix_w, &pix_h);
        if (pix_w > 0 && pix_h > 0) {
            pixel_size_ = {pix_w, pix_h};
        }
        syncLogicalSizeFromSurface();
    } else {
        logical_size_ = {std::max(1, logical_w), std::max(1, logical_h)};
        pixel_size_ = {
            std::max(1, static_cast<int32_t>(std::round(logical_size_.x * effectiveDpiScale()))),
            std::max(1, static_cast<int32_t>(std::round(logical_size_.y * effectiveDpiScale())))
        };
        if (root_) {
            root_->style().width = static_cast<float>(logical_size_.x);
            root_->style().height = static_cast<float>(logical_size_.y);
            root_->markLayoutDirty();
        }
    }
    if (ctx_ && ctx_->renderer() && surface_ != 0) {
        ctx_->renderer()->resizeSurface(surface_, pixel_size_.x, pixel_size_.y);
    }
    requestRepaint();
    onResized.emit(logical_size_);
}

void Window::handleFocus(bool focused) {
    focused_ = focused;
    if (!focused_) hideHoverTooltip();
    if (title_bar_) title_bar_->setWindowActive(focused);
    onFocusChanged.emit(focused);
    requestRepaint();
}

void Window::handleMaximizedChanged(bool maximized) {
    if (maximized_ == maximized) return;
    maximized_ = maximized;
    if (title_bar_ && title_bar_->windowControls()) {
        title_bar_->windowControls()->setMaximized(maximized_);
    }
    requestRepaint();
}

void Window::updateHoverTooltip(Vec2F pos, bool reset_timer) {
    std::string tip;
    if (root_) {
        Widget* hit = router_.hitTest(root_.get(), pos);
        for (Widget* w = hit; w != nullptr; w = w->parent()) {
            tip = w->tooltipForPoint(pos);
            if (!tip.empty()) break;
        }
    }
    hover_tip_pos_ = pos;
    if (tip.empty()) {
        hideHoverTooltip();
        return;
    }
    if (reset_timer || !hover_tip_active_ || hover_tip_text_ != tip) {
        hover_tip_text_ = std::move(tip);
        hover_tip_elapsed_ms_ = 0.0f;
        hover_tip_active_ = true;
        if (hover_tip_visible_) {
            hover_tip_visible_ = false;
            requestRepaint();
        }
    }
}

void Window::hideHoverTooltip() {
    if (hover_tip_active_ || hover_tip_visible_) {
        hover_tip_active_ = false;
        hover_tip_elapsed_ms_ = 0.0f;
        hover_tip_text_.clear();
        if (hover_tip_visible_) {
            hover_tip_visible_ = false;
            requestRepaint();
        }
    }
}

void Window::tickTooltip(float dt_ms) {
    if (!hover_tip_active_ || hover_tip_visible_) return;
    hover_tip_elapsed_ms_ += std::max(0.0f, dt_ms);
    if (hover_tip_elapsed_ms_ >= 250.0f) {
        hover_tip_visible_ = true;
        requestRepaint();
    }
}

FrameStats Window::renderFrame(IRenderer& renderer, const ThemeTokens& theme, bool debug_yoga_overlay) {
    draw_list_.clear();
    if (root_) {
        const TextDirection dir = ctx_ ? ctx_->i18n().direction() : TextDirection::LTR;
        if (root_->isLayoutDirty() ||
            last_layout_size_.x != logical_size_.x ||
            last_layout_size_.y != logical_size_.y ||
            last_layout_dir_ != dir) {
            root_->computeLayout(static_cast<float>(logical_size_.x),
                                 static_cast<float>(logical_size_.y),
                                 dir);
            last_layout_size_ = logical_size_;
            last_layout_dir_ = dir;
        }
        root_->renderTree(draw_list_, theme, debug_yoga_overlay);
    }
    draw_list_.flushOverlays();
    if (hover_tip_visible_ && !hover_tip_text_.empty()) {
        drawTooltipBox(draw_list_, theme, ctx_, hover_tip_text_, hover_tip_pos_,
                       {0.0f, 0.0f, static_cast<float>(std::max(120, logical_size_.x)),
                        static_cast<float>(std::max(80, logical_size_.y))});
    }
    // Crisp 1dp window outer border (headless/offscreen on Windows where DWM frames natively;
    // also drawn for live borderless windows on Linux/macOS when not maximized).
#if defined(_WIN32)
    const bool draw_outer_border = !sdl_window_;
#else
    const bool draw_outer_border = !maximized_;
#endif
    if (draw_outer_border &&
        (desc_.chrome_mode == WindowChromeMode::CustomStandard ||
         desc_.chrome_mode == WindowChromeMode::CustomCompactDialog)) {
        const Color bcol = focused_ ? theme.color.window.border_active : theme.color.window.border_inactive;
        draw_list_.drawRoundedRect({0.5f, 0.5f, logical_size_.x - 1.0f, logical_size_.y - 1.0f},
                                   0.0f, Color::transparent(), bcol, 1.0f);
    }
    last_stats_ = renderer.renderFrame(surface_, draw_list_, theme.color.bg.canvas, effectiveDpiScale());
    needs_repaint_ = false;
    return last_stats_;
}

} // namespace gauderio::ui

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

// ============================================================================
// WindowControls (Min / Max-Restore / Close)
// ============================================================================
WindowControls::WindowControls(ApplicationContext* ctx) : Control(ctx) {
    style().height = 44.0f;
    style().width = 132.0f;
}

RectF WindowControls::minimizeButtonRect() const noexcept {
    if (!show_min_) return {};
    const int count = 1 + (show_min_ ? 1 : 0) + (show_max_ ? 1 : 0);
    return {bounds_.x, bounds_.y, bounds_.w / static_cast<float>(count), bounds_.h};
}

RectF WindowControls::maximizeButtonRect() const noexcept {
    if (!show_max_) return {};
    const float bw = show_min_ ? (bounds_.w / 3.0f) : (bounds_.w / 2.0f);
    const float bx = show_min_ ? (bounds_.x + bw) : bounds_.x;
    return {bx, bounds_.y, bw, bounds_.h};
}

RectF WindowControls::closeButtonRect() const noexcept {
    const int count = 1 + (show_min_ ? 1 : 0) + (show_max_ ? 1 : 0);
    const float bw = bounds_.w / static_cast<float>(count);
    return {bounds_.right() - bw, bounds_.y, bw, bounds_.h};
}

void WindowControls::onPointerEvent(PointerEvent& ev) {
    Control::onPointerEvent(ev);
    auto hitBtn = [&](Vec2F p) -> int {
        if (closeButtonRect().contains(p)) return 2;
        if (show_max_ && maximizeButtonRect().contains(p)) return 1;
        if (show_min_ && minimizeButtonRect().contains(p)) return 0;
        return -1;
    };
    if (ev.kind == PointerEventKind::Move) {
        const int h = hitBtn(ev.pos);
        if (h != hovered_btn_) { hovered_btn_ = h; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Leave) {
        hovered_btn_ = -1;
        markVisualDirty();
    } else if (ev.kind == PointerEventKind::Up && ev.button == PointerButton::Left) {
        const int h = hitBtn(ev.pos);
        if (h == 0) { onMinimizeClick.emit(); ev.consume(); }
        else if (h == 1) { onMaximizeRestoreClick.emit(); ev.consume(); }
        else if (h == 2) { onCloseClick.emit(); ev.consume(); }
    }
}

void WindowControls::onRender(DrawList& dl, const ThemeTokens& theme) {
    const Color icon_base = window_active_ ? theme.color.text.secondary : theme.color.text.muted;
    if (show_min_) {
        const RectF r = minimizeButtonRect();
        if (hovered_btn_ == 0) dl.drawRoundedRect(r, 0.0f, theme.color.window.control_hover);
        const Vec2F c = r.center();
        dl.drawLine({c.x - 5.0f, c.y}, {c.x + 5.0f, c.y}, 1.3f, icon_base);
    }
    if (show_max_) {
        const RectF r = maximizeButtonRect();
        if (hovered_btn_ == 1 || external_max_hover_) {
            dl.drawRoundedRect(r, 0.0f, theme.color.window.control_hover);
        }
        const Vec2F c = r.center();
        dl.drawRoundedRect({c.x - 4.5f, c.y - 4.5f, 9.0f, 9.0f}, 1.0f, Color::transparent(), icon_base, 1.3f);
    }
    {
        const RectF r = closeButtonRect();
        const bool hov = (hovered_btn_ == 2);
        if (hov) dl.drawRoundedRect(r, 0.0f, theme.color.window.close_hover);
        const Color xcol = hov ? Color::white() : icon_base;
        const Vec2F c = r.center();
        dl.drawLine({c.x - 4.5f, c.y - 4.5f}, {c.x + 4.5f, c.y + 4.5f}, 1.4f, xcol);
        dl.drawLine({c.x + 4.5f, c.y - 4.5f}, {c.x - 4.5f, c.y + 4.5f}, 1.4f, xcol);
    }
}

} // namespace gauderio::ui

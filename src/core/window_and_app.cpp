#include "guik/core/application.hpp"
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
// WorkspaceSwitcher (Transparent TitleBar Tabs — Marked ONLY by 2dp Accent Line!)
// ============================================================================
WorkspaceSwitcher::WorkspaceSwitcher(ApplicationContext* ctx) : Control(ctx) {
    style().height = 44.0f;
}

int32_t WorkspaceSwitcher::activeIndex() const noexcept {
    for (size_t i = 0; i < items_.size(); ++i) {
        if (items_[i].id == active_id_) return static_cast<int32_t>(i);
    }
    return 0;
}

void WorkspaceSwitcher::setWorkspaces(std::vector<WorkspaceItem> items) {
    items_ = std::move(items);
    if (active_id_.empty() && !items_.empty()) active_id_ = items_.front().id;
    indicator_slot_ = static_cast<float>(activeIndex());
    markVisualDirty();
}

void WorkspaceSwitcher::setWorkspaceDirty(std::string_view id, bool dirty) {
    for (auto& it : items_) {
        if (it.id == id) {
            if (it.dirty != dirty) {
                it.dirty = dirty;
                markVisualDirty();
            }
            return;
        }
    }
}

void WorkspaceSwitcher::setWorkspaceEnabled(std::string_view id, bool enabled) {
    for (auto& it : items_) {
        if (it.id == id) {
            if (it.enabled != enabled) {
                it.enabled = enabled;
                markVisualDirty();
            }
            return;
        }
    }
}

void WorkspaceSwitcher::setActiveId(std::string id, bool emit_signal) {
    if (active_id_ == id) return;
    std::string old = active_id_;
    active_id_ = std::move(id);
    const float target_slot = static_cast<float>(activeIndex());
    if (emit_signal && ctx_) {
        if (indicator_anim_id_ != 0) ctx_->animations().cancel(indicator_anim_id_);
        auto weak = weakSelf();
        indicator_anim_id_ = ctx_->animations().startSpring(
            indicator_slot_, target_slot, ctx_->tokens().motion.spring_snappy,
            [weak](float v) {
                if (auto* self = static_cast<WorkspaceSwitcher*>(weak.get())) {
                    self->indicator_slot_ = v;
                    self->markVisualDirty();
                }
            });
    } else {
        indicator_slot_ = target_slot;
    }
    markVisualDirty();
    if (emit_signal) onSelectionChanged.emit(active_id_, old);
}

void WorkspaceSwitcher::onPointerEvent(PointerEvent& ev) {
    Control::onPointerEvent(ev);
    if (items_.empty() || bounds_.w <= 0.0f) return;
    const float slot_w = bounds_.w / static_cast<float>(items_.size());
    const int32_t idx = static_cast<int32_t>((ev.pos.x - bounds_.x) / slot_w);
    if (ev.kind == PointerEventKind::Move) {
        if (idx >= 0 && idx < static_cast<int32_t>(items_.size())) {
            if (hovered_idx_ != idx) { hovered_idx_ = idx; markVisualDirty(); }
        }
    } else if (ev.kind == PointerEventKind::Leave) {
        hovered_idx_ = -1;
        markVisualDirty();
    } else if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        if (idx >= 0 && idx < static_cast<int32_t>(items_.size()) && items_[idx].enabled) {
            setActiveId(items_[idx].id, true);
            ev.consume();
        }
    }
}

void WorkspaceSwitcher::onRender(DrawList& dl, const ThemeTokens& theme) {
    if (items_.empty()) return;
    const float slot_w = bounds_.w / static_cast<float>(items_.size());
    for (size_t i = 0; i < items_.size(); ++i) {
        const RectF r{bounds_.x + static_cast<float>(i) * slot_w, bounds_.y, slot_w, bounds_.h};
        const bool en = items_[i].enabled;
        const bool active = (items_[i].id == active_id_);
        const bool hovered = en && (static_cast<int32_t>(i) == hovered_idx_);
        // STRICT DESIGN RULE: 100% transparent background — marked ONLY by 2dp bottom accent line!
        const Color txt_col = !en
            ? theme.color.text.disabled
            : (active ? theme.color.text.primary
                      : (hovered ? theme.color.text.secondary : theme.color.text.muted));
        dl.drawText(r, items_[i].label, txt_col, theme.typography.size_sm,
                    FontFamilyKind::UiSans, active ? theme.typography.weight_semibold : theme.typography.weight_regular,
                    TextAlignH::Center, TextAlignV::Middle);
        if (items_[i].dirty) {
            dl.drawCircle({r.right() - 10.0f, r.y + 12.0f}, 3.0f, theme.color.accent.primary);
        }
        if (!active && hovered) {
            const float pad_x = std::min(16.0f, slot_w * 0.16f);
            dl.drawRoundedRect({r.x + pad_x, r.bottom() - 2.0f, std::max(8.0f, r.w - pad_x * 2.0f), 2.0f},
                               1.0f, theme.color.border.strong.withAlpha(0.55f));
        }
    }
    // Smoothly gliding critically-damped spring 2dp Accent underline!
    const float pad_x = std::min(12.0f, slot_w * 0.12f);
    const float line_x = bounds_.x + indicator_slot_ * slot_w + pad_x;
    dl.drawRoundedRect({line_x, bounds_.bottom() - 2.0f, std::max(8.0f, slot_w - pad_x * 2.0f), 2.0f},
                       1.0f, theme.color.accent.primary);
}

// ============================================================================
// WindowControls (Min / Max-Restore / Close)
// ============================================================================
WindowControls::WindowControls(ApplicationContext* ctx) : Control(ctx) {
    style().height = 44.0f;
    style().width = 132.0f;
}

RectF WindowControls::minimizeButtonRect() const noexcept {
    if (!show_min_) return {};
    return {bounds_.x, bounds_.y, bounds_.w / 3.0f, bounds_.h};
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

// ============================================================================
// TitleBar (44dp Sober Standard — Lowercase Jost, NO App Icon, NO Theme/Scale Pills!)
// ============================================================================
TitleBar::TitleBar(ApplicationContext* ctx, bool compact_dialog)
    : Widget(ctx), compact_(compact_dialog), brand_clickable_(!compact_dialog) {
    style().direction = FlexDirection::Row;
    style().align_items = AlignItems::Center;
    style().height = compact_ ? 36.0f : 44.0f;

    if (!compact_) {
        switcher_ = emplaceChild<WorkspaceSwitcher>(ctx);
        switcher_->style().position_absolute = true;
        switcher_->style().width = 480.0f;
        switcher_->style().height = 44.0f;
    }

    controls_ = emplaceChild<WindowControls>(ctx);
    controls_->style().position_absolute = true;
    if (compact_) {
        controls_->setShowMinimize(false);
        controls_->setShowMaximize(false);
        controls_->style().width = 40.0f;
        controls_->style().height = 36.0f;
    } else {
        controls_->style().width = 132.0f;
        controls_->style().height = 44.0f;
    }
}

float TitleBar::brandEndX() const noexcept {
    const float font_sz = compact_ ? 14.0f : 15.5f;
    float tw = static_cast<float>(title_.size()) * (font_sz * 0.56f);
    if (ctx_ && ctx_->renderer() && !title_.empty()) {
        const auto m = ctx_->renderer()->measureText(title_, FontFamilyKind::UiSans, font_sz, 600);
        if (m.x > 1.0f) tw = m.x;
    }
    return bounds_.x + 18.0f + std::clamp(tw, 48.0f, 240.0f) + (dirty_ ? 16.0f : 0.0f);
}

std::vector<RectF> TitleBar::computeMenuRects() const {
    std::vector<RectF> rects;
    if (compact_ || menu_labels_.empty()) return rects;
    float x = brandEndX() + 18.0f;
    const float font_sz = ctx_ ? ctx_->tokens().typography.size_sm : 12.0f;
    rects.reserve(menu_labels_.size());
    for (const auto& lbl : menu_labels_) {
        float lw = static_cast<float>(lbl.size()) * (font_sz * 0.62f);
        if (ctx_ && ctx_->renderer() && !lbl.empty()) {
            const auto m = ctx_->renderer()->measureText(lbl, FontFamilyKind::UiSans, font_sz, 500);
            if (m.x > 1.0f) lw = m.x;
        }
        const float slot_w = std::max(34.0f, std::ceil(lw) + 16.0f);
        rects.push_back({x, bounds_.y + 7.0f, slot_w, bounds_.h - 14.0f});
        x += slot_w + 4.0f;
    }
    return rects;
}

RectF TitleBar::brandRect() const noexcept {
    const float end_x = brandEndX();
    return {bounds_.x + 10.0f, bounds_.y + 6.0f, std::max(48.0f, end_x - bounds_.x - 4.0f),
            std::max(16.0f, bounds_.h - 12.0f)};
}

RectF TitleBar::menuItemRect(size_t idx) const {
    const auto rects = computeMenuRects();
    return (idx < rects.size()) ? rects[idx] : RectF{};
}

int32_t TitleBar::hitMenuIndex(Vec2F point) const {
    const auto rects = computeMenuRects();
    for (size_t i = 0; i < rects.size(); ++i) {
        if (rects[i].contains(point)) return static_cast<int32_t>(i);
    }
    return -1;
}

std::vector<RectF> TitleBar::computeTrailingActionRects() const {
    std::vector<RectF> rects;
    if (trailing_actions_.empty()) return rects;
    const float cw = compact_ ? 40.0f : 132.0f;
    const float btn_w = compact_ ? 34.0f : 40.0f;
    const float total_w = static_cast<float>(trailing_actions_.size()) * btn_w;
    float x = bounds_.right() - cw - total_w - 4.0f;
    rects.reserve(trailing_actions_.size());
    for (size_t i = 0; i < trailing_actions_.size(); ++i) {
        rects.push_back({x + static_cast<float>(i) * btn_w, bounds_.y, btn_w, bounds_.h});
    }
    return rects;
}

bool TitleBar::isPointInDragRegion(Vec2F point) const noexcept {
    if (!bounds_.contains(point)) return false;
    if (brand_clickable_ && !title_.empty() && brandRect().contains(point)) return false;
    if (controls_ && controls_->bounds().contains(point)) return false;
    for (const auto& ar : computeTrailingActionRects()) {
        if (ar.contains(point)) return false;
    }
    if (switcher_ && switcher_->visible() && !switcher_->workspaces().empty() &&
        switcher_->bounds().contains(point)) {
        return false;
    }
    for (const auto& mr : computeMenuRects()) {
        if (mr.contains(point)) return false;
    }
    return true;
}

std::string TitleBar::tooltipForPoint(Vec2F pos) const {
    const auto action_rects = computeTrailingActionRects();
    for (size_t i = 0; i < action_rects.size() && i < trailing_actions_.size(); ++i) {
        if (action_rects[i].contains(pos)) {
            return trailing_actions_[i].tooltip;
        }
    }
    return {};
}

void TitleBar::onPointerEvent(PointerEvent& ev) {
    const auto menu_rects = computeMenuRects();
    const auto action_rects = computeTrailingActionRects();
    const RectF br = brandRect();
    if (ev.kind == PointerEventKind::Move) {
        const bool next_brand = brand_clickable_ && !title_.empty() && br.contains(ev.pos);
        int32_t next_hov = -1;
        for (size_t i = 0; i < menu_rects.size(); ++i) {
            if (menu_rects[i].contains(ev.pos)) { next_hov = static_cast<int32_t>(i); break; }
        }
        int32_t next_act = -1;
        for (size_t i = 0; i < action_rects.size(); ++i) {
            if (action_rects[i].contains(ev.pos)) { next_act = static_cast<int32_t>(i); break; }
        }
        if (brand_hovered_ != next_brand || hovered_menu_idx_ != next_hov || hovered_action_idx_ != next_act) {
            const bool menu_changed = (hovered_menu_idx_ != next_hov);
            brand_hovered_ = next_brand;
            hovered_menu_idx_ = next_hov;
            hovered_action_idx_ = next_act;
            markVisualDirty();
            if (menu_changed && next_hov >= 0 && static_cast<size_t>(next_hov) < menu_labels_.size()) {
                onMenuHover.emit(static_cast<size_t>(next_hov), menu_labels_[static_cast<size_t>(next_hov)]);
            }
        }
        return;
    }
    if (ev.kind == PointerEventKind::Leave) {
        if (brand_hovered_ || hovered_menu_idx_ != -1 || hovered_action_idx_ != -1) {
            brand_hovered_ = false;
            hovered_menu_idx_ = -1;
            hovered_action_idx_ = -1;
            markVisualDirty();
        }
        return;
    }
    if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        if (brand_clickable_ && !title_.empty() && br.contains(ev.pos)) {
            onBrandClick.emit();
            ev.consume();
            return;
        }
        for (size_t i = 0; i < action_rects.size(); ++i) {
            if (action_rects[i].contains(ev.pos)) {
                onActionClick.emit(trailing_actions_[i].id);
                ev.consume();
                return;
            }
        }
        for (size_t i = 0; i < menu_rects.size(); ++i) {
            if (menu_rects[i].contains(ev.pos)) {
                onMenuClick.emit(i, menu_labels_[i]);
                ev.consume();
                return;
            }
        }
        if (ev.click_count >= 2 && isPointInDragRegion(ev.pos)) {
            onDoubleClickDragArea.emit();
            ev.consume();
        }
    }
}

void TitleBar::onRender(DrawList& dl, const ThemeTokens& theme) {
    const auto menu_rects = computeMenuRects();
    const auto action_rects = computeTrailingActionRects();
    const float menus_end = menu_rects.empty() ? (brandEndX() + 14.0f) : (menu_rects.back().right() + 14.0f);

    // Keep absolute children aligned to current TitleBar width without overlapping menus or controls!
    const float cw = compact_ ? 40.0f : 132.0f;
    if (controls_) {
        controls_->setBoundsDirect({bounds_.right() - cw, bounds_.y, cw, bounds_.h});
    }
    if (switcher_ && !switcher_->workspaces().empty()) {
        const float actions_w = action_rects.empty() ? 0.0f : (bounds_.right() - cw - action_rects.front().x);
        const float right_limit = bounds_.right() - cw - actions_w - 12.0f;
        const float avail = std::max(120.0f, right_limit - menus_end);
        const float sw = std::min({520.0f, avail, std::max(240.0f, bounds_.w * 0.44f)});
        float sx = bounds_.x + (bounds_.w - sw) * 0.5f;
        if (sx < menus_end) sx = menus_end;
        if (sx + sw > right_limit) sx = std::max(menus_end, right_limit - sw);
        switcher_->setBoundsDirect({sx, bounds_.y, sw, bounds_.h});
    }

    dl.drawRoundedRect(bounds_, 0.0f, theme.color.window.titlebar_bg);
    dl.drawLine({bounds_.x, bounds_.bottom() - 1.0f}, {bounds_.right(), bounds_.bottom() - 1.0f},
                1.0f, theme.color.border.subtle);

    // Lowercase Jost clickable brand title — ZERO app icon!
    if (brand_clickable_ && brand_hovered_ && !title_.empty()) {
        dl.drawRoundedRect(brandRect(), theme.radius.sm, theme.color.bg.surface_hover);
    }
    const Color brand_col = window_active_
        ? (brand_hovered_ ? theme.color.accent.primary_hover : theme.color.accent.primary)
        : theme.color.text.muted;
    const float brand_end = brandEndX();
    dl.drawText({bounds_.x + 18.0f, bounds_.y, std::max(60.0f, brand_end - bounds_.x - 18.0f), bounds_.h},
                title_, brand_col, compact_ ? 14.0f : 15.5f, FontFamilyKind::UiSans,
                theme.typography.weight_semibold, TextAlignH::Left, TextAlignV::Middle);

    if (dirty_) {
        dl.drawCircle({brand_end - 6.0f, bounds_.center().y}, 3.0f, theme.color.window.dirty_indicator);
    }

    // Dynamically spaced compact menu labels (e.g. Arquivo, Editar, Visualizar) with hover & active highlight!
    for (size_t i = 0; i < menu_rects.size(); ++i) {
        const bool active = (static_cast<int32_t>(i) == active_menu_idx_);
        const bool hov = (static_cast<int32_t>(i) == hovered_menu_idx_);
        if (active || hov) {
            dl.drawRoundedRect(menu_rects[i], theme.radius.sm,
                               active ? theme.color.bg.surface_selected : theme.color.bg.surface_hover);
        }
        dl.drawText(menu_rects[i], menu_labels_[i],
                    (active || hov) ? theme.color.text.primary : theme.color.text.secondary,
                    theme.typography.size_sm, FontFamilyKind::UiSans,
                    (active || hov) ? theme.typography.weight_medium : theme.typography.weight_regular,
                    TextAlignH::Center, TextAlignV::Middle);
    }

    // Trailing action icon buttons (e.g. Settings gear) to the left of WindowControls
    for (size_t i = 0; i < action_rects.size(); ++i) {
        const bool hov = (static_cast<int32_t>(i) == hovered_action_idx_);
        if (hov) {
            dl.drawRoundedRect(action_rects[i], 0.0f, theme.color.window.control_hover);
        }
        const Vec2F c = action_rects[i].center();
        dl.drawSvgIcon({c.x - 8.0f, c.y - 8.0f, 16.0f, 16.0f}, trailing_actions_[i].icon_name,
                       hov ? theme.color.text.primary
                           : (window_active_ ? theme.color.text.secondary : theme.color.text.muted));
    }
}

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
        root_->computeLayout(static_cast<float>(logical_size_.x),
                             static_cast<float>(logical_size_.y),
                             ctx_ ? ctx_->i18n().direction() : TextDirection::LTR);
        root_->renderTree(draw_list_, theme, debug_yoga_overlay);
    }
    draw_list_.flushOverlays();
    if (hover_tip_visible_ && !hover_tip_text_.empty()) {
        std::vector<std::string> lines;
        size_t pos = 0;
        float max_w = 80.0f;
        auto measureTipW = [&](std::string_view sv) -> float {
            if (sv.empty()) return 0.0f;
            if (ctx_ && ctx_->renderer()) {
                const auto m = ctx_->renderer()->measureText(sv, FontFamilyKind::UiSans, theme.typography.size_xs, 500);
                if (m.x > 0.5f) return m.x;
            }
            return static_cast<float>(sv.size()) * (theme.typography.size_xs * 0.55f);
        };
        while (pos <= hover_tip_text_.size()) {
            const size_t nl = hover_tip_text_.find('\n', pos);
            std::string ln = (nl == std::string::npos) ? hover_tip_text_.substr(pos) : hover_tip_text_.substr(pos, nl - pos);
            max_w = std::max(max_w, measureTipW(ln));
            lines.push_back(std::move(ln));
            if (nl == std::string::npos) break;
            pos = nl + 1;
        }
        const float win_w = static_cast<float>(std::max(120, logical_size_.x));
        const float win_h = static_cast<float>(std::max(80, logical_size_.y));
        const float bw = std::clamp(max_w + 20.0f, 96.0f, std::min(460.0f, win_w - 16.0f));
        const float line_h = 16.0f;
        const float bh = static_cast<float>(lines.size()) * line_h + 12.0f;
        float bx = std::clamp(hover_tip_pos_.x + 12.0f, 8.0f, std::max(8.0f, win_w - bw - 8.0f));
        float by = hover_tip_pos_.y + 18.0f;
        if (by + bh > win_h - 8.0f) {
            by = std::max(8.0f, hover_tip_pos_.y - bh - 10.0f);
        }
        const RectF box{bx, by, bw, bh};
        draw_list_.drawShadow(box, CornerRadii::all(theme.radius.sm), theme.elevation.md_blur, {0.0f, 4.0f},
                              theme.elevation.shadow_color);
        draw_list_.drawRoundedRect(box, theme.radius.sm, theme.color.bg.tooltip, theme.color.border.strong, 1.0f);
        draw_list_.pushClip(box);
        float ly = box.y + 6.0f;
        for (const auto& ln : lines) {
            draw_list_.drawText({box.x + 10.0f, ly, box.w - 20.0f, line_h}, ln, Color::white(),
                                theme.typography.size_xs, FontFamilyKind::UiSans, 500,
                                TextAlignH::Left, TextAlignV::Middle);
            ly += line_h;
        }
        draw_list_.popClip();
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

// ============================================================================
// DialogWindow
// ============================================================================
DialogWindow::DialogWindow(ApplicationContext* ctx, const DialogWindowDesc& desc)
    : Window(ctx, WindowDesc{
          .title = desc.title,
          .size = desc.size,
          .min_size = desc.size,
          .chrome_mode = WindowChromeMode::CustomCompactDialog,
          .resizable = desc.resizable,
          .transparent = false,
          .always_on_top = (desc.modality != WindowModality::NonModal),
          .headless_offscreen = desc.headless_offscreen,
      }),
      dialog_desc_(desc) {}

void DialogWindow::finish(DialogResult result) {
    onResult.emit(result);
    forceClose();
}

// ============================================================================
// SplashWindow (Lowered Labels, Borderless Version, GPU Procedural Accent Shader!)
// ============================================================================
SplashWindow::SplashWindow(ApplicationContext* ctx, const SplashWindowDesc& desc)
    : Window(ctx, WindowDesc{
          .title = desc.app_name,
          .size = desc.size,
          .min_size = desc.size,
          .chrome_mode = WindowChromeMode::FramelessNoChrome,
          .resizable = false,
          .transparent = desc.transparent_bg,
          .always_on_top = true,
          .headless_offscreen = desc.headless_offscreen,
      }),
      splash_desc_(desc),
      owner_thread_id_(std::this_thread::get_id()),
      alive_token_(std::make_shared<std::atomic<bool>>(true)) {
    if (splash_desc_.module_tag.has_value()) {
        module_tag_ = *splash_desc_.module_tag;
    }
    if (!splash_desc_.initial_status.empty()) {
        status_text_ = splash_desc_.initial_status;
    } else if (ctx_) {
        status_text_ = ctx_->i18n().translate("guik.splash.loading", "Initializing...");
    } else {
        status_text_ = "Initializing...";
    }
}

SplashWindow::~SplashWindow() {
    if (alive_token_) {
        alive_token_->store(false, std::memory_order_release);
    }
    if (ctx_ && fade_anim_id_ != 0) {
        ctx_->animations().cancel(fade_anim_id_);
        fade_anim_id_ = 0;
    }
}

void SplashWindow::applyProgress(float fraction_0_to_1, std::string status_text, std::string module_tag) {
    progress_ = std::clamp(fraction_0_to_1, 0.0f, 1.0f);
    status_text_ = std::move(status_text);
    if (!module_tag.empty()) module_tag_ = std::move(module_tag);
    requestRepaint();
}

void SplashWindow::setModuleTag(std::string module_tag) {
    if (!ctx_ || std::this_thread::get_id() == owner_thread_id_) {
        module_tag_ = std::move(module_tag);
        requestRepaint();
        return;
    }
    auto alive = alive_token_;
    ctx_->post([this, alive, mod = std::move(module_tag)]() mutable {
        if (!alive || !alive->load(std::memory_order_acquire)) return;
        module_tag_ = std::move(mod);
        requestRepaint();
    });
}

void SplashWindow::postProgress(float fraction_0_to_1, std::string status_text, std::string module_tag) {
    const float clamped = std::clamp(fraction_0_to_1, 0.0f, 1.0f);
    if (ctx_) {
        auto alive = alive_token_;
        ctx_->post([this, alive, clamped, st = std::move(status_text), mod = std::move(module_tag)]() mutable {
            if (!alive || !alive->load(std::memory_order_acquire)) return;
            applyProgress(clamped, std::move(st), std::move(mod));
        });
    } else {
        applyProgress(clamped, std::move(status_text), std::move(module_tag));
    }
}

void SplashWindow::setError(std::string error_msg) {
    if (!ctx_ || std::this_thread::get_id() == owner_thread_id_) {
        error_state_ = true;
        status_text_ = std::move(error_msg);
        requestRepaint();
        return;
    }
    auto alive = alive_token_;
    ctx_->post([this, alive, msg = std::move(error_msg)]() mutable {
        if (!alive || !alive->load(std::memory_order_acquire)) return;
        error_state_ = true;
        status_text_ = std::move(msg);
        requestRepaint();
    });
}

void SplashWindow::requestClose() {
    onCancelRequested.emit();
    Window::requestClose();
}

void SplashWindow::forceClose() {
    if (ctx_ && fade_anim_id_ != 0) {
        ctx_->animations().cancel(fade_anim_id_);
        fade_anim_id_ = 0;
    }
    fading_out_ = false;
    Window::forceClose();
}

void SplashWindow::finishAndClose(bool fade_out) {
    if (!open_) return;
    if (fading_out_) {
        if (fade_out) return;
        if (ctx_ && fade_anim_id_ != 0) {
            ctx_->animations().cancel(fade_anim_id_);
            fade_anim_id_ = 0;
        }
        fading_out_ = false;
    }

    const bool immediate = !fade_out || !ctx_ || ctx_->tokens().motion.reduced_motion ||
                           splash_desc_.fade_out_duration_ms <= 0.0f || opacity_ <= 0.001f;
    if (immediate) {
        fading_out_ = false;
        setOpacity(0.0f);
        Window::forceClose();
        if (!finished_emitted_) {
            finished_emitted_ = true;
            auto alive = alive_token_;
            onFinished.emit();
            if (!alive || !alive->load(std::memory_order_acquire)) return;
        }
        return;
    }

    fading_out_ = true;
    auto alive = alive_token_;
    fade_anim_id_ = ctx_->animations().startTween(
        opacity_, 0.0f, splash_desc_.fade_out_duration_ms, Easing::EaseOutCubic,
        [this, alive](float v) {
            if (!alive || !alive->load(std::memory_order_acquire)) return;
            setOpacity(v);
        },
        [this, alive]() {
            if (!alive || !alive->load(std::memory_order_acquire)) return;
            fade_anim_id_ = 0;
            fading_out_ = false;
            setOpacity(0.0f);
            Window::forceClose();
            if (!finished_emitted_) {
                finished_emitted_ = true;
                onFinished.emit();
                if (!alive || !alive->load(std::memory_order_acquire)) return;
            }
        });
}

std::string SplashWindow::formattedModuleLabel() const {
    if (module_tag_.empty()) return {};
    std::string prefix;
    if (splash_desc_.module_prefix.has_value()) {
        prefix = *splash_desc_.module_prefix;
    } else if (ctx_) {
        prefix = ctx_->i18n().translate("guik.splash.module_prefix", "module: ");
    } else {
        prefix = "module: ";
    }
    return prefix + module_tag_;
}

void SplashWindow::tickAnimation(float dt_sec, bool reduced_motion) {
    has_ticked_ = true;
    if (reduced_motion) {
        display_progress_ = progress_;
        return;
    }
    const float k = std::clamp(dt_sec * 10.0f, 0.0f, 1.0f);
    display_progress_ += (progress_ - display_progress_) * k;
    if (std::abs(progress_ - display_progress_) < 0.002f) display_progress_ = progress_;
    if (splash_desc_.backdrop_pattern != SplashBackdropPattern::None) {
        shader_time_sec_ += dt_sec * splash_desc_.backdrop_motion_speed;
        requestRepaint();
    } else if (std::abs(progress_ - display_progress_) >= 0.002f) {
        requestRepaint();
    }
}

FrameStats SplashWindow::renderFrame(IRenderer& renderer, const ThemeTokens& theme, bool /*debug*/) {
    draw_list_.clear();
    const Color clear_col = splash_desc_.transparent_bg ? Color::transparent() : theme.color.bg.canvas;
    if (!sdl_window_ && opacity_ <= 0.001f) {
        last_stats_ = renderer.renderFrame(surface_, draw_list_, clear_col, effectiveDpiScale());
        needs_repaint_ = false;
        return last_stats_;
    }

    const float alpha_scale = sdl_window_ ? 1.0f : opacity_;
    auto fade = [alpha_scale](Color c) { return c.withAlpha(c.a * alpha_scale); };

    const float w = static_cast<float>(logical_size_.x);
    const float h = static_cast<float>(logical_size_.y);
    const RectF card{0.0f, 0.0f, w, h};
    // On live Windows 11 DWM rounded acrylic windows, hug native 8dp corner curvature so no OS glass sticks out!
    const float eff_rad = (sdl_window_ && splash_desc_.blur_mode == SplashBlurMode::OsDesktopBackdrop)
                              ? std::min(theme.radius.card, 8.0f)
                              : theme.radius.card;
    const CornerRadii radii = CornerRadii::all(eff_rad);

    // 1. Frosted base card (100% SDF rounded)
    const Color base_bg = theme.is_dark ? Color::fromRgba8(18, 19, 23, 234)
                                        : Color::fromRgba8(250, 252, 255, 240);
    draw_list_.drawRoundedRect(card, radii, fade(base_bg));

    // 2. Procedural GPU Shader Animated Background (6 distinct patterns by AccentColor OKLCH hue!)
    if (splash_desc_.backdrop_pattern != SplashBackdropPattern::None) {
        draw_list_.drawSplashBackdrop(card, radii, fade(theme.color.accent.primary),
                                      splash_desc_.backdrop_pattern, shader_time_sec_, !theme.is_dark);
    }

    // 3. Top 2dp Accent Hairline clipped cleanly inside the SDF rounded corners!
    draw_list_.drawRoundedRectWithAccentBar(card, radii, Color::transparent(),
                                            fade(theme.color.accent.primary.withAlpha(0.90f)), 0.0f, 2.0f);

    // 4. Lowered Typographic Block (Title + Subtitle + CLEAN Borderless Version!)
    const float band_h = 96.0f;
    const float band_y = h - band_h;
    draw_list_.drawText({30.0f, band_y - 110.0f, w - 60.0f, 36.0f}, splash_desc_.app_name,
                        fade(theme.color.accent.primary), 29.0f, FontFamilyKind::UiSans,
                        theme.typography.weight_semibold, TextAlignH::Left, TextAlignV::Middle);
    draw_list_.drawText({30.0f, band_y - 72.0f, w - 60.0f, 22.0f}, splash_desc_.subtitle,
                        fade(theme.color.text.secondary), 13.5f, FontFamilyKind::UiSans,
                        theme.typography.weight_regular, TextAlignH::Left, TextAlignV::Middle);
    // Borderless pure typography version (NO box!)
    draw_list_.drawText({30.0f, band_y - 42.0f, 80.0f, 18.0f}, splash_desc_.version_text,
                        fade(theme.color.text.primary), 11.5f, FontFamilyKind::DisplayMono,
                        theme.typography.weight_bold, TextAlignH::Left, TextAlignV::Middle);
    draw_list_.drawText({92.0f, band_y - 42.0f, 260.0f, 18.0f}, splash_desc_.engine_tag,
                        fade(theme.color.text.muted), 11.0f, FontFamilyKind::DisplayMono,
                        theme.typography.weight_regular, TextAlignH::Left, TextAlignV::Middle);

    // 5. Bottom Frosted Loading Band + ProgressBar + Module Label
    const Color band_bg = theme.is_dark ? Color::fromRgba8(13, 14, 18, 210)
                                        : Color::fromRgba8(244, 246, 250, 225);
    draw_list_.drawRoundedRect({0.0f, band_y, w, band_h}, CornerRadii::bottom(eff_rad), fade(band_bg));
    draw_list_.drawLine({0.0f, band_y}, {w, band_y}, 1.0f, fade(theme.color.border.subtle));

    draw_list_.drawText({30.0f, band_y + 18.0f, w - 120.0f, 20.0f}, status_text_,
                        fade(error_state_ ? theme.color.status.danger : theme.color.text.primary),
                        12.5f, FontFamilyKind::UiSans, theme.typography.weight_medium,
                        TextAlignH::Left, TextAlignV::Middle);

    const float shown_prog = has_ticked_ ? display_progress_ : progress_;
    if (splash_desc_.show_percentage) {
        std::ostringstream pct;
        pct << static_cast<int>(std::round(shown_prog * 100.0f)) << "%";
        draw_list_.drawText({w - 90.0f, band_y + 18.0f, 60.0f, 20.0f}, pct.str(),
                            fade(theme.color.accent.primary), 12.0f, FontFamilyKind::DisplayMono,
                            theme.typography.weight_bold, TextAlignH::Right, TextAlignV::Middle);
    }

    if (splash_desc_.show_progress_bar) {
        const float bar_w = w - 60.0f;
        const RectF track{30.0f, band_y + 46.0f, bar_w, 5.0f};
        draw_list_.drawRoundedRect(track, 2.5f, fade(theme.color.border.subtle));
        draw_list_.drawRoundedRect({track.x, track.y, bar_w * shown_prog, track.h}, 2.5f,
                                   fade(error_state_ ? theme.color.status.danger : theme.color.accent.primary));
    }

    const std::string mod_label = formattedModuleLabel();
    if (!mod_label.empty()) {
        draw_list_.drawText({30.0f, band_y + 66.0f, w - 60.0f, 18.0f}, mod_label,
                            fade(theme.color.text.muted), 10.5f, FontFamilyKind::DisplayMono,
                            theme.typography.weight_regular, TextAlignH::Left, TextAlignV::Middle);
    }

    // 6. Subtle Accent Card Outline
    draw_list_.drawRoundedRect(card.inset(Insets::all(0.5f)), radii, Color::transparent(),
                               fade(theme.color.border.accent_subtle), 1.0f);

    last_stats_ = renderer.renderFrame(surface_, draw_list_, clear_col, effectiveDpiScale());
    needs_repaint_ = false;
    return last_stats_;
}

// ============================================================================
// WindowManager
// ============================================================================
WindowManager::~WindowManager() {
    windows_.clear();
}

Window* WindowManager::createWindow(const WindowDesc& desc) {
    auto w = std::make_unique<Window>(ctx_, desc);
    Window* raw = w.get();
    windows_.push_back(std::move(w));
    return raw;
}

DialogWindow* WindowManager::createDialog(const DialogWindowDesc& desc) {
    auto w = std::make_unique<DialogWindow>(ctx_, desc);
    DialogWindow* raw = w.get();
    windows_.push_back(std::move(w));
    return raw;
}

SplashWindow* WindowManager::createSplash(const SplashWindowDesc& desc) {
    auto w = std::make_unique<SplashWindow>(ctx_, desc);
    SplashWindow* raw = w.get();
    windows_.push_back(std::move(w));
    return raw;
}

Window* WindowManager::findBySdlId(uint32_t sdl_id) const noexcept {
    for (const auto& w : windows_) {
        if (w && w->sdlWindowId() == sdl_id) return w.get();
    }
    return nullptr;
}

void WindowManager::pruneClosedWindows() {
    windows_.erase(std::remove_if(windows_.begin(), windows_.end(),
                                  [](const std::unique_ptr<Window>& w) { return !w || !w->isOpen(); }),
                   windows_.end());
}

void WindowManager::requestRepaintAll() noexcept {
    for (auto& w : windows_) {
        if (w) w->requestRepaint();
    }
}

// ============================================================================
// ApplicationContext (Instantiable, Zero Global Singletons, Hybrid Power Loop!)
// ============================================================================
ApplicationContext::ApplicationContext(const Config& cfg)
    : cfg_(cfg),
      theme_(cfg.initial_theme),
      registry_(std::make_shared<WidgetRegistry>()),
      task_pool_(main_executor_, cfg.task_pool_workers),
      windows_(this) {
    if (!cfg_.headless) {
        if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) {
            sdl_initialized_ = true;
#if !defined(_WIN32) && !defined(__APPLE__)
            SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
            SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
            SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
            SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
            SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 8);
            SDL_GL_SetAttribute(SDL_GL_SHARE_WITH_CURRENT_CONTEXT, 1);
#endif
            main_executor_.setWakeupCallback([]() {
                SDL_Event ev{};
                ev.type = SDL_EVENT_USER;
                SDL_PushEvent(&ev);
            });
        }
    }

    i18n_.setLocale(cfg.locale);
    const std::string locale_path = std::string(GUIK_ASSETS_DIR) + "/locales/" + cfg.locale + ".json";
    if (!i18n_.loadFromJsonFile(locale_path)) {
        const auto bytes = (cfg.locale.rfind("en", 0) == 0) ? embedded::localeEnUs() : embedded::localePtBr();
        i18n_.loadFromJsonString(std::string_view(
            reinterpret_cast<const char*>(bytes.data()), bytes.size()));
    }

    if (cfg_.accent_color.has_value()) {
        theme_.setAccentColor(*cfg_.accent_color);
    }

    theme_.onThemeChanged.connect([this](const ThemeTokens& t) {
        animations_.setReducedMotion(t.motion.reduced_motion);
        animations_.setDecorativeFpsCap(t.motion.decorative_fps_cap);
        for (auto& w : windows_.windows()) {
            if (w) w->syncLogicalSizeFromSurface();
        }
        windows_.requestRepaintAll();
    });

    // Global F12 Yoga Debug Layout Overlay
    shortcuts_.bind({
        .command_id = "guik.debug.yoga_overlay",
        .label = "Toggle Yoga Layout Overlay",
        .chord = {SDL_SCANCODE_F12, KeyMod::None},
        .scope = ShortcutScope::Global,
        .handler = [this]() { toggleYogaDebugOverlay(); return true; },
    });
}

ApplicationContext::~ApplicationContext() {
    task_pool_.shutdown();
    for (auto& w : windows_.windows()) {
        if (w) w->forceClose();
    }
    windows_.pruneClosedWindows();
    if (renderer_) {
        renderer_->shutdown();
        renderer_.reset();
    }
    if (sdl_initialized_) {
        SDL_Quit();
        sdl_initialized_ = false;
    }
}

void ApplicationContext::setRenderer(std::unique_ptr<IRenderer> renderer) {
    renderer_ = std::move(renderer);
    if (renderer_) renderer_->initialize();
}

uint64_t ApplicationContext::registerRealtimeWatch(std::function<bool()> is_active_fn) {
    const uint64_t id = ++next_watch_id_;
    realtime_watches_.push_back({id, std::move(is_active_fn), true});
    return id;
}

void ApplicationContext::setRealtimeWatchArmed(uint64_t watch_id, bool armed) {
    for (auto& w : realtime_watches_) {
        if (w.id == watch_id) { w.armed = armed; break; }
    }
}

void ApplicationContext::unregisterRealtimeWatch(uint64_t watch_id) {
    realtime_watches_.erase(std::remove_if(realtime_watches_.begin(), realtime_watches_.end(),
                                           [&](const RealtimeWatch& w) { return w.id == watch_id; }),
                            realtime_watches_.end());
}

LoopPowerState ApplicationContext::computePowerState() const noexcept {
    if (theme_.isMorphing() || animations_.hasActiveAnimations() || main_executor_.hasPending()) {
        return LoopPowerState::ActiveVSync;
    }
    bool any_armed = false;
    for (const auto& w : realtime_watches_) {
        if (!w.armed) continue;
        any_armed = true;
        if (w.is_active_fn && w.is_active_fn()) {
            return LoopPowerState::ActiveVSync;
        }
    }
    for (const auto& win : windows_.windows()) {
        if (!win || !win->isOpen()) continue;
        if (win->needsRepaint()) {
            return LoopPowerState::ActiveVSync;
        }
        if (win->hasPendingTooltip()) {
            any_armed = true;
        }
        if (const auto* sp = dynamic_cast<const SplashWindow*>(win.get())) {
            if (sp->isAnimatingBackdrop(tokens().motion.reduced_motion)) {
                return LoopPowerState::ActiveVSync;
            }
        }
    }
    return any_armed ? LoopPowerState::ArmedSilent : LoopPowerState::Sleeping;
}

static KeyMod sdlModsToKeyMod(SDL_Keymod m) noexcept {
    KeyMod out = KeyMod::None;
    if (m & SDL_KMOD_SHIFT) out = out | KeyMod::Shift;
    if (m & SDL_KMOD_CTRL)  out = out | KeyMod::Ctrl;
    if (m & SDL_KMOD_ALT)   out = out | KeyMod::Alt;
    if (m & SDL_KMOD_GUI)   out = out | KeyMod::Super;
    return out;
}

void ApplicationContext::processSdlEvents(int32_t wait_timeout_ms) {
    if (!sdl_initialized_) return;
    SDL_Event ev{};
    bool got = false;
    if (wait_timeout_ms < 0) got = SDL_WaitEvent(&ev);
    else if (wait_timeout_ms > 0) got = SDL_WaitEventTimeout(&ev, wait_timeout_ms);
    else got = SDL_PollEvent(&ev);

    while (got) {
        switch (ev.type) {
            case SDL_EVENT_QUIT:
                running_ = false;
                break;
            case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
                if (Window* w = windows_.findBySdlId(ev.window.windowID)) w->requestClose();
                break;
            case SDL_EVENT_WINDOW_RESIZED:
            case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
            case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
                if (Window* w = windows_.findBySdlId(ev.window.windowID)) {
                    int lw = 0, lh = 0;
                    SDL_GetWindowSize(w->sdlWindow(), &lw, &lh);
                    w->handleResize(lw, lh, SDL_GetWindowDisplayScale(w->sdlWindow()));
                }
                break;
            case SDL_EVENT_WINDOW_EXPOSED:
                if (Window* w = windows_.findBySdlId(ev.window.windowID)) w->requestRepaint();
                break;
            case SDL_EVENT_WINDOW_FOCUS_GAINED:
                if (Window* w = windows_.findBySdlId(ev.window.windowID)) w->handleFocus(true);
                break;
            case SDL_EVENT_WINDOW_FOCUS_LOST:
                if (Window* w = windows_.findBySdlId(ev.window.windowID)) w->handleFocus(false);
                break;
            case SDL_EVENT_WINDOW_MAXIMIZED:
                if (Window* w = windows_.findBySdlId(ev.window.windowID)) w->handleMaximizedChanged(true);
                break;
            case SDL_EVENT_WINDOW_RESTORED:
                if (Window* w = windows_.findBySdlId(ev.window.windowID)) w->handleMaximizedChanged(false);
                break;
            case SDL_EVENT_MOUSE_MOTION:
                if (Window* w = windows_.findBySdlId(ev.motion.windowID)) {
                    PointerEvent pe{};
                    pe.kind = PointerEventKind::Move;
                    pe.pos = w->sdlPointToLogical(ev.motion.x, ev.motion.y);
                    const float sc = w->effectiveDpiScale();
                    pe.delta = {ev.motion.xrel / sc, ev.motion.yrel / sc};
                    pe.mods = sdlModsToKeyMod(SDL_GetModState());
                    w->eventRouter().dispatchPointer(w->rootWidget(), pe);
                    w->updateHoverTooltip(pe.pos);
                    w->requestRepaint();
                }
                break;
            case SDL_EVENT_MOUSE_BUTTON_DOWN:
            case SDL_EVENT_MOUSE_BUTTON_UP:
                if (Window* w = windows_.findBySdlId(ev.button.windowID)) {
                    w->hideHoverTooltip();
                    PointerEvent pe{};
                    pe.kind = (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN) ? PointerEventKind::Down
                                                                        : PointerEventKind::Up;
                    pe.button = (ev.button.button == SDL_BUTTON_LEFT) ? PointerButton::Left
                                : (ev.button.button == SDL_BUTTON_RIGHT) ? PointerButton::Right
                                : PointerButton::Middle;
                    pe.pos = w->sdlPointToLogical(ev.button.x, ev.button.y);
                    pe.click_count = ev.button.clicks;
                    pe.mods = sdlModsToKeyMod(SDL_GetModState());
                    w->eventRouter().dispatchPointer(w->rootWidget(), pe);
                    w->requestRepaint();
                }
                break;
            case SDL_EVENT_MOUSE_WHEEL:
                if (Window* w = windows_.findBySdlId(ev.wheel.windowID)) {
                    w->hideHoverTooltip();
                    float mx = 0.0f, my = 0.0f;
                    SDL_GetMouseState(&mx, &my);
                    WheelEvent we{};
                    we.pos = w->sdlPointToLogical(mx, my);
                    we.scroll_delta = {ev.wheel.x, ev.wheel.y};
                    we.mods = sdlModsToKeyMod(SDL_GetModState());
                    w->eventRouter().dispatchWheel(w->rootWidget(), we);
                    w->requestRepaint();
                }
                break;
            case SDL_EVENT_KEY_DOWN:
            case SDL_EVENT_KEY_UP:
                if (Window* w = windows_.findBySdlId(ev.key.windowID)) {
                    if (ev.type == SDL_EVENT_KEY_DOWN) w->hideHoverTooltip();
                    const KeyMod mods = sdlModsToKeyMod(ev.key.mod);
                    const bool pressed = (ev.type == SDL_EVENT_KEY_DOWN);
                    if (pressed && ev.key.scancode == SDL_SCANCODE_TAB) {
                        w->focusManager().moveFocus(w->rootWidget(), hasMod(mods, KeyMod::Shift));
                        w->requestRepaint();
                        break;
                    }
                    if (pressed && shortcuts_.dispatch(ev.key.scancode, mods,
                                                       w->focusManager().isTextInputFocused())) {
                        w->requestRepaint();
                        break;
                    }
                    KeyEvent ke{};
                    ke.pressed = pressed;
                    ke.repeat = ev.key.repeat;
                    ke.scancode = ev.key.scancode;
                    ke.keycode = ev.key.key;
                    ke.mods = mods;
                    w->eventRouter().dispatchKey(w->rootWidget(), ke);
                    w->requestRepaint();
                }
                break;
            case SDL_EVENT_TEXT_INPUT:
                if (Window* w = windows_.findBySdlId(ev.text.windowID)) {
                    TextInputEvent te{};
                    te.utf8_text = ev.text.text ? ev.text.text : "";
                    w->eventRouter().dispatchTextInput(te);
                    w->requestRepaint();
                }
                break;
            case SDL_EVENT_DROP_BEGIN:
                pending_drop_paths_.clear();
                pending_drop_window_id_ = ev.drop.windowID;
                pending_drop_pos_ = {0.0f, 0.0f};
                break;
            case SDL_EVENT_DROP_POSITION:
                pending_drop_window_id_ = ev.drop.windowID;
                if (Window* w = windows_.findBySdlId(ev.drop.windowID)) {
                    pending_drop_pos_ = w->sdlPointToLogical(ev.drop.x, ev.drop.y);
                }
                break;
            case SDL_EVENT_DROP_FILE:
                if (ev.drop.data && ev.drop.data[0] != '\0') {
                    pending_drop_window_id_ = ev.drop.windowID;
                    pending_drop_paths_.emplace_back(ev.drop.data);
                }
                break;
            case SDL_EVENT_DROP_COMPLETE:
                if (!pending_drop_paths_.empty()) {
                    const uint32_t wid = ev.drop.windowID ? ev.drop.windowID : pending_drop_window_id_;
                    Window* w = windows_.findBySdlId(wid);
                    if (!w && !windows_.windows().empty()) w = windows_.windows().front().get();
                    if (w) {
                        FileDropEvent fde{};
                        fde.pos = pending_drop_pos_;
                        fde.paths = std::move(pending_drop_paths_);
                        w->eventRouter().dispatchFileDrop(w->rootWidget(), fde);
                        if (!fde.handled && !fde.paths.empty()) {
                            w->onFilesDropped.emit(fde.paths);
                        }
                        w->requestRepaint();
                    }
                    pending_drop_paths_.clear();
                }
                break;
            default:
                break;
        }
        got = SDL_PollEvent(&ev);
    }
}

void ApplicationContext::pumpOnce(float dt_ms) {
    main_executor_.drain();
    if (theme_.tickMorph(dt_ms)) {
        windows_.requestRepaintAll();
    }
    if (animations_.tick(dt_ms)) {
        windows_.requestRepaintAll();
    }
    for (auto& w : windows_.windows()) {
        if (!w || !w->isOpen()) continue;
        w->tickTooltip(dt_ms);
        if (auto* splash = dynamic_cast<SplashWindow*>(w.get())) {
            splash->tickAnimation(dt_ms * 0.001f, tokens().motion.reduced_motion);
        }
        if (w->needsRepaint() && renderer_) {
            w->renderFrame(*renderer_, tokens(), debug_yoga_overlay_);
        }
    }
    windows_.pruneClosedWindows();
}

int ApplicationContext::run() {
    running_ = true;
    auto prev_time = std::chrono::steady_clock::now();
    auto last_frame_time = prev_time;

    while (running_ && !windows_.windows().empty()) {
        power_state_ = computePowerState();
        const bool was_animating = (power_state_ == LoopPowerState::ActiveVSync);

        int32_t wait_ms = 0;
        if (power_state_ == LoopPowerState::Sleeping) {
            wait_ms = -1; // Zero CPU block until real OS event or worker wakeup!
        } else if (power_state_ == LoopPowerState::ArmedSilent) {
            wait_ms = 50; // 20 Hz lightweight atomic poll — ZERO frames rendered while silent!
        } else {
            // Frame-budget pacing: if D3D11 VSync (Present(1,0)) already consumed ~16.6ms,
            // wait_ms becomes 0 (non-blocking poll -> true 60 FPS, zero double-wait!).
            // If Present returned early (virtualized GPU / occluded / 30 FPS decorative cap),
            // sleep only for the remaining budget so animations stay smooth at exact wall-clock speed.
            const bool decorative_only = !theme_.isMorphing() && animations_.hasOnlyDecorativeAnimations();
            const float target_ms = decorative_only ? 33.333f : 16.666f;
            const float since_frame_ms = std::chrono::duration<float, std::milli>(
                std::chrono::steady_clock::now() - last_frame_time).count();
            const float rem_ms = target_ms - since_frame_ms;
            wait_ms = (rem_ms >= 1.0f) ? static_cast<int32_t>(std::floor(rem_ms)) : 0;
        }

        processSdlEvents(wait_ms);
        const auto now = std::chrono::steady_clock::now();

        // Never charge idle Sleeping / ArmedSilent wait time (or synchronous click I/O) as dt_ms
        // for newly-triggered animations: render the true t=0 frame first and measure dt from here!
        float dt_ms = 0.0f;
        if (was_animating) {
            dt_ms = std::clamp(
                std::chrono::duration<float, std::milli>(now - prev_time).count(), 0.0f, 50.0f);
        }
        prev_time = now;
        last_frame_time = now;

        pumpOnce(dt_ms);
    }
    return 0;
}

} // namespace gauderio::ui

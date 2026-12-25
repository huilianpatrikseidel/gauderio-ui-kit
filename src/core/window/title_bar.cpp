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
// TitleBar (44dp Sober Standard — Lowercase Jost, NO App Icon, NO Theme/Scale Pills!)
// ============================================================================
TitleBar::TitleBar(ApplicationContext* ctx, bool compact_dialog)
    : Widget(ctx), compact_(compact_dialog), brand_clickable_(!compact_dialog) {
    style().direction = FlexDirection::Row;
    style().align_items = AlignItems::Center;
    style().height = compact_ ? 36.0f : 44.0f;
    style().flex_shrink = 0.0f;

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

void TitleBar::setTitle(std::string lowercase_title) {
    title_ = compact_ ? std::move(lowercase_title) : toLowerBrandUtf8(lowercase_title);
    markVisualDirty();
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
    if (compact_ || menu_labels_.empty()) return {};
    return slot_strip::computeMenuItemRects(
        ctx_, menu_labels_, brandEndX() + 18.0f, bounds_.y + 7.0f, bounds_.h - 14.0f);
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

    // Lowercase Jost clickable brand title — accent color at rest, highlighted to text.primary on hover (zero background pill!)
    const Color brand_col = window_active_
        ? ((brand_clickable_ && brand_hovered_)
               ? theme.color.text.primary
               : theme.color.accent.text_on_surface)
        : theme.color.text.muted;
    const float brand_end = brandEndX();
    dl.drawText({bounds_.x + 18.0f, bounds_.y, std::max(60.0f, brand_end - bounds_.x - 18.0f), bounds_.h},
                title_, brand_col, compact_ ? 14.0f : 15.5f, FontFamilyKind::UiSans,
                theme.typography.weight_semibold, TextAlignH::Left, TextAlignV::Middle);

    if (dirty_) {
        dl.drawCircle({brand_end - 6.0f, bounds_.center().y}, 3.0f, theme.color.window.dirty_indicator);
    }

    slot_strip::drawMenuItemRects(dl, theme, menu_labels_, menu_rects, hovered_menu_idx_, active_menu_idx_);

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

} // namespace gauderio::ui

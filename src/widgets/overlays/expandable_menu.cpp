#include "guik/widgets/overlays/overlay_widgets.hpp"
#include "guik/core/application.hpp"
#include "guik/core/slot_strip.hpp"
#include "guik/core/splash_card.hpp"
#include "guik/core/text_layout.hpp"
#include "guik/core/window/window_components.hpp"
#include "overlays_internal.hpp"

#include <SDL3/SDL_scancode.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <sstream>

namespace gauderio::ui {

using namespace detail;

// 37-42: ExpandableMenu, Megamenu, PieMenu
ExpandableMenu::ExpandableMenu(ApplicationContext* ctx) : MenuBase(ctx) {
    style().position_absolute = true;
    setVisible(false);
}

ExpandableMenu::~ExpandableMenu() {
    if (anim_id_ != 0 && ctx_) {
        ctx_->animations().cancel(anim_id_);
        anim_id_ = 0;
    }
}

void ExpandableMenu::openAt(Vec2F anchor_pos, float min_width, bool cross_switch) {
    anchor_pos_ = anchor_pos;
    min_width_ = std::max(140.0f, min_width);
    anchored_ = true;
    hovered_index_ = -1;
    open_submenu_index_ = -1;
    hovered_submenu_item_ = -1;
    if (open_) {
        // Cross-switching directly between adjacent TitleBar menus: crisp subtle pulse without closing!
        if (ctx_) {
            if (anim_id_ != 0) ctx_->animations().cancel(anim_id_);
            anim_progress_ = cross_switch ? 0.55f : 0.0f;
            auto weak = weakSelf();
            anim_id_ = ctx_->animations().startTween(
                anim_progress_, 1.0f, cross_switch ? 110.0f : 160.0f, Easing::EaseOutCubic,
                [weak](float v) {
                    if (auto* self = static_cast<ExpandableMenu*>(weak.get())) {
                        self->anim_progress_ = v;
                        self->markVisualDirty();
                    }
                });
        } else {
            anim_progress_ = 1.0f;
        }
        markVisualDirty();
        return;
    }
    if (cross_switch) anim_progress_ = 0.55f;
    open();
}

void ExpandableMenu::open() {
    if (open_) return;
    open_ = true;
    setVisible(true);
    const float open_ms = (anim_progress_ > 0.4f) ? 110.0f : 160.0f;
    animateOpenCloseTween(this, ctx_, anim_id_, anim_progress_, true, open_ms, 135.0f);
    markVisualDirty();
    onOpenChanged.emit(true);
}

void ExpandableMenu::close() {
    if (!open_) return;
    bool allow = true;
    onBeforeClose.emit(allow);
    if (!allow) return;
    open_ = false;
    hovered_index_ = -1;
    open_submenu_index_ = -1;
    hovered_submenu_item_ = -1;
    animateOpenCloseTween(this, ctx_, anim_id_, anim_progress_, false, 160.0f, 135.0f);
    markVisualDirty();
    onOpenChanged.emit(false);
}

bool ExpandableMenu::hitTestSelf(Vec2F point) const noexcept {
    return visible_ && open_ && bounds_.contains(point);
}

void ExpandableMenu::applyStyleToYoga() {
    MenuBase::applyStyleToYoga();
    if (!yg_node_ || !anchored_) return;
    YGNodeStyleSetPositionType(yg_node_, YGPositionTypeAbsolute);
    YGNodeStyleSetPosition(yg_node_, YGEdgeLeft, 0.0f);
    YGNodeStyleSetPosition(yg_node_, YGEdgeTop, 0.0f);
    YGNodeStyleSetPosition(yg_node_, YGEdgeRight, 0.0f);
    YGNodeStyleSetPosition(yg_node_, YGEdgeBottom, 0.0f);
    YGNodeStyleSetWidthAuto(yg_node_);
    YGNodeStyleSetHeightAuto(yg_node_);
}

void ExpandableMenu::syncBoundsFromYoga(Vec2F parent_origin) {
    if (!visible_ || (!open_ && anim_progress_ <= 0.01f)) {
        bounds_ = {};
        return;
    }
    if (anchored_ && parent_ && !parent_->bounds().empty()) {
        bounds_ = parent_->bounds();
        for (auto& c : children_) {
            c->syncBoundsFromYoga({bounds_.x, bounds_.y});
        }
    } else {
        MenuBase::syncBoundsFromYoga(parent_origin);
    }
}

namespace {

RectF measureMenuItemsBox(const std::vector<MenuItem>& items, Vec2F anchor, float min_w, RectF viewport) noexcept {
    float total_h = 12.0f;
    float est_w = min_w;
    for (const auto& it : items) {
        if (it.is_separator) {
            total_h += 9.0f;
            continue;
        }
        total_h += 28.0f;
        const float extra_r = !it.submenu.empty()
                                  ? 36.0f
                                  : (it.shortcut_text.empty() ? 28.0f : static_cast<float>(it.shortcut_text.size()) * 6.8f + 48.0f);
        const float lw = static_cast<float>(it.label.size()) * 7.2f + extra_r;
        est_w = std::max(est_w, std::min(360.0f, lw));
    }
    float x = anchor.x;
    float y = anchor.y;
    if (!viewport.empty()) {
        if (x + est_w > viewport.right() - 8.0f) x = std::max(viewport.x + 8.0f, viewport.right() - est_w - 8.0f);
        if (y + total_h > viewport.bottom() - 8.0f) y = std::max(viewport.y + 8.0f, viewport.bottom() - total_h - 8.0f);
    }
    return {x, y, est_w, total_h};
}

int32_t hitMenuListRow(const std::vector<MenuItem>& items, RectF box, Vec2F pos) noexcept {
    if (!box.contains(pos)) return -1;
    float y = box.y + 6.0f;
    for (size_t i = 0; i < items.size(); ++i) {
        if (items[i].is_separator) {
            y += 9.0f;
            continue;
        }
        if (pos.y >= y && pos.y < y + 28.0f) {
            return items[i].enabled ? static_cast<int32_t>(i) : -1;
        }
        y += 28.0f;
    }
    return -1;
}

void drawMenuItemsList(DrawList& dl, const ThemeTokens& theme, RectF box,
                       const std::vector<MenuItem>& items, int32_t hovered_idx,
                       float p, float slide_y) {
    dl.drawShadow(box, CornerRadii::all(theme.radius.md), theme.elevation.md_blur, {0.0f, 8.0f * p},
                  theme.elevation.shadow_color.withAlpha(theme.elevation.shadow_color.a * p));
    dl.drawRoundedRect(box, theme.radius.md,
                       theme.color.bg.surface_elevated.withAlpha(0.15f + 0.85f * p),
                       theme.color.border.def.withAlpha(theme.color.border.def.a * p), 1.0f);

    dl.pushClip({box.x + 1.0f, box.y + 1.0f, std::max(0.0f, box.w - 2.0f), std::max(0.0f, box.h - 2.0f)});
    float y = box.y + 6.0f + slide_y;
    for (size_t i = 0; i < items.size(); ++i) {
        if (items[i].is_separator) {
            dl.drawLine({box.x + 8.0f, y + 4.0f}, {box.right() - 8.0f, y + 4.0f},
                        1.0f, theme.color.border.subtle.withAlpha(theme.color.border.subtle.a * p));
            y += 9.0f;
            continue;
        }
        const RectF row{box.x + 6.0f, y, box.w - 12.0f, 26.0f};
        if (items[i].enabled && static_cast<int32_t>(i) == hovered_idx) {
            dl.drawRoundedRect(row, theme.radius.xs,
                               theme.color.bg.surface_hover.withAlpha(theme.color.bg.surface_hover.a * p));
        }
        if (items[i].checked) {
            dl.drawCircle({row.x + 8.0f, row.center().y}, 3.0f, theme.color.accent.primary.withAlpha(p));
        }
        const float text_x = row.x + (items[i].checked ? 18.0f : 10.0f);
        const bool has_sub = !items[i].submenu.empty();
        const float right_w = has_sub ? 22.0f : (items[i].shortcut_text.empty() ? 8.0f : 82.0f);
        const Color label_col = items[i].enabled ? theme.color.text.primary : theme.color.text.disabled;
        dl.drawText({text_x, row.y, std::max(40.0f, row.right() - text_x - right_w), row.h}, items[i].label,
                    label_col.withAlpha(label_col.a * p), theme.typography.size_sm);
        if (has_sub) {
            dl.drawText({row.right() - 20.0f, row.y, 14.0f, row.h}, "▸",
                        theme.color.text.muted.withAlpha(theme.color.text.muted.a * p),
                        theme.typography.size_sm, FontFamilyKind::UiSans, 400, TextAlignH::Center);
        } else if (!items[i].shortcut_text.empty()) {
            dl.drawText({row.right() - 78.0f, row.y, 70.0f, row.h}, items[i].shortcut_text,
                        theme.color.text.muted.withAlpha(theme.color.text.muted.a * p), 10.5f,
                        FontFamilyKind::DisplayMono, 400, TextAlignH::Right);
        }
        y += 28.0f;
    }
    dl.popClip();
}

}  // namespace

RectF ExpandableMenu::menuRect() const noexcept {
    if (!anchored_) return bounds_;
    return measureMenuItemsBox(items_, anchor_pos_, min_width_, bounds_);
}

RectF ExpandableMenu::submenuRect() const noexcept {
    if (open_submenu_index_ < 0 || static_cast<size_t>(open_submenu_index_) >= items_.size()) return {};
    const auto& sub = items_[static_cast<size_t>(open_submenu_index_)].submenu;
    if (sub.empty()) return {};

    const RectF parent_box = menuRect();
    float row_y = parent_box.y + 6.0f;
    for (int32_t i = 0; i < open_submenu_index_; ++i) {
        row_y += items_[static_cast<size_t>(i)].is_separator ? 9.0f : 28.0f;
    }
    RectF r = measureMenuItemsBox(sub, {parent_box.right() - 2.0f, row_y - 6.0f}, 210.0f, bounds_);
    if (!bounds_.empty() && parent_box.right() - 2.0f + r.w > bounds_.right() - 8.0f &&
        parent_box.x - r.w + 2.0f >= bounds_.x + 8.0f) {
        r.x = parent_box.x - r.w + 2.0f;
    }
    return r;
}

int32_t ExpandableMenu::hitItemIndex(Vec2F pos) const noexcept {
    return hitMenuListRow(items_, menuRect(), pos);
}

int32_t ExpandableMenu::hitSubmenuIndex(Vec2F pos) const noexcept {
    if (open_submenu_index_ < 0 || static_cast<size_t>(open_submenu_index_) >= items_.size()) return -1;
    return hitMenuListRow(items_[static_cast<size_t>(open_submenu_index_)].submenu, submenuRect(), pos);
}

void ExpandableMenu::onPointerEvent(PointerEvent& ev) {
    if (!open_) return;
    const RectF box = menuRect();
    const RectF sub_box = submenuRect();
    if (ev.kind == PointerEventKind::Move) {
        if (!sub_box.empty() && sub_box.contains(ev.pos)) {
            const int32_t sidx = hitSubmenuIndex(ev.pos);
            if (hovered_submenu_item_ != sidx) {
                hovered_submenu_item_ = sidx;
                markVisualDirty();
            }
            return;
        }
        if (!box.contains(ev.pos)) {
            if (hovered_index_ != -1 || hovered_submenu_item_ != -1) {
                hovered_index_ = -1;
                hovered_submenu_item_ = -1;
                markVisualDirty();
            }
            onOutsideMove.emit(ev.pos);
            return;
        }
        const int32_t idx = hitItemIndex(ev.pos);
        const int32_t next_sub = (idx >= 0 && !items_[static_cast<size_t>(idx)].submenu.empty()) ? idx : -1;
        if (hovered_index_ != idx || open_submenu_index_ != next_sub || hovered_submenu_item_ != -1) {
            hovered_index_ = idx;
            open_submenu_index_ = next_sub;
            hovered_submenu_item_ = -1;
            markVisualDirty();
        }
        return;
    }
    if (ev.kind == PointerEventKind::Leave) {
        if (hovered_index_ != -1 || hovered_submenu_item_ != -1) {
            hovered_index_ = -1;
            hovered_submenu_item_ = -1;
            markVisualDirty();
        }
        return;
    }
    if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        if (!sub_box.empty() && sub_box.contains(ev.pos)) {
            const int32_t sidx = hitSubmenuIndex(ev.pos);
            if (sidx >= 0 && open_submenu_index_ >= 0) {
                const auto weak = weakSelf();
                const auto sub_item = items_[static_cast<size_t>(open_submenu_index_)].submenu[static_cast<size_t>(sidx)];
                if (sub_item.action) sub_item.action();
                if (weak.get()) {
                    onItemTriggered.emit(sub_item.id);
                    if (weak.get()) close();
                }
            }
            ev.consume();
            return;
        }
        if (!box.contains(ev.pos)) {
            const Vec2F clickPos = ev.pos;
            close();
            onOutsideClick.emit(clickPos);
            ev.consume();
            return;
        }
        const int32_t idx = hitItemIndex(ev.pos);
        if (idx >= 0 && idx < static_cast<int32_t>(items_.size())) {
            if (!items_[static_cast<size_t>(idx)].submenu.empty()) {
                open_submenu_index_ = idx;
                hovered_submenu_item_ = -1;
                markVisualDirty();
            } else {
                triggerItem(static_cast<size_t>(idx));
            }
        }
        ev.consume();
    }
}

void ExpandableMenu::onKeyEvent(KeyEvent& ev) {
    if (!open_ || !ev.pressed) return;
    if (ev.scancode == SDL_SCANCODE_ESCAPE) {
        close();
        ev.consume();
    }
}

void ExpandableMenu::onRender(DrawList& dl, const ThemeTokens& theme) {
    if (!open_ && anim_progress_ <= 0.01f) return;
    const float p = open_ ? std::max(0.08f, std::clamp(anim_progress_, 0.0f, 1.0f))
                          : std::clamp(anim_progress_, 0.0f, 1.0f);
    const RectF full_box = menuRect();
    const float cur_h = std::max(4.0f, full_box.h * p);
    const RectF box{full_box.x, full_box.y, full_box.w, cur_h};
    const float slide_y = -(1.0f - p) * 4.0f;

    drawMenuItemsList(dl, theme, box, items_, hovered_index_, p, slide_y);

    if (p > 0.25f && open_submenu_index_ >= 0 &&
        static_cast<size_t>(open_submenu_index_) < items_.size()) {
        const auto& sub = items_[static_cast<size_t>(open_submenu_index_)].submenu;
        if (!sub.empty()) {
            const RectF sub_box = submenuRect();
            drawMenuItemsList(dl, theme, sub_box, sub, hovered_submenu_item_, p, 0.0f);
        }
    }
}

} // namespace gauderio::ui

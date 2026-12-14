#include "guik/widgets/inputs/input_widgets.hpp"
#include "guik/core/application.hpp"
#include "guik/core/slot_strip.hpp"
#include "guik/core/text_layout.hpp"

#include <SDL3/SDL_clipboard.h>
#include <SDL3/SDL_scancode.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>
#include <iomanip>
#include <sstream>

namespace gauderio::ui {

// 62. DropdownList (FillAndBottomLine — Subtle surface_selected + 2dp bottom accent line, ZERO checkmark!)
DropdownList::DropdownList(ApplicationContext* ctx) : Picker(ctx) { style().height = 32.0f; }

void DropdownList::setOptions(std::vector<std::string> opts) {
    options_ = std::move(opts);
    if (selected_ >= options_.size()) selected_ = 0;
    markVisualDirty();
}

void DropdownList::setSelectedIndex(size_t idx, bool emit_signal) {
    if (idx >= options_.size()) return;
    selected_ = idx;
    markVisualDirty();
    if (emit_signal) onSelectionChanged.emit(selected_, options_[selected_]);
}

std::string DropdownList::selectedText() const {
    return (selected_ < options_.size()) ? options_[selected_] : "";
}

void DropdownList::setOpen(bool open, bool animate) {
    const bool changed = (open_ != open);
    open_ = open;
    const float target = open ? 1.0f : 0.0f;
    if (animate && ctx_) {
        if (open_anim_id_ != 0) ctx_->animations().cancel(open_anim_id_);
        auto weak = weakSelf();
        const float dur_ms = open ? 170.0f : 145.0f;
        const Easing ease = open ? Easing::EaseOutCubic : Easing::EaseInOutCubic;
        open_anim_id_ = ctx_->animations().startTween(
            open_progress_, target, dur_ms, ease,
            [weak](float v) {
                if (auto* self = static_cast<DropdownList*>(weak.get())) {
                    self->open_progress_ = v;
                    self->markVisualDirty();
                }
            });
    } else {
        if (open_anim_id_ != 0 && ctx_) {
            ctx_->animations().cancel(open_anim_id_);
            open_anim_id_ = 0;
        }
        open_progress_ = target;
    }
    markVisualDirty();
    if (changed) onOpenChanged.emit(open_);
}

void DropdownList::onFocusChanged(bool focused, bool focus_visible) {
    Picker::onFocusChanged(focused, focus_visible);
    if (!focused && open_) {
        setOpen(false, true);
    }
}

void DropdownList::onKeyEvent(KeyEvent& ev) {
    if (open_ && ev.pressed && ev.scancode == SDL_SCANCODE_ESCAPE) {
        setOpen(false, true);
        ev.consume();
        return;
    }
    Picker::onKeyEvent(ev);
}

RectF DropdownList::popupMenuRect() const noexcept {
    const float p = std::clamp(open_progress_, 0.0f, 1.0f);
    const float full_mh = static_cast<float>(options_.size()) * 28.0f + 8.0f;
    const float cur_mh = std::max(2.0f, full_mh * p);
    float max_opt_w = bounds_.w;
    const float font_sz = ctx_ ? ctx_->tokens().typography.size_sm : 12.0f;
    for (const auto& opt : options_) {
        const float w = measureLayoutTextWidth(ctx_, opt, FontFamilyKind::UiSans, font_sz, 600) + 30.0f;
        max_opt_w = std::max(max_opt_w, std::min(340.0f, w));
    }
    float mx = bounds_.x;
    if (max_opt_w > bounds_.w + 1.0f) {
        // Find top-most root/window bounds to avoid overflowing right window edge
        const Widget* root = this;
        while (root->parent()) root = root->parent();
        if (!root->bounds().empty() && mx + max_opt_w > root->bounds().right() - 8.0f) {
            mx = std::max(root->bounds().x + 8.0f, root->bounds().right() - max_opt_w - 8.0f);
        }
    }
    return {mx, bounds_.bottom() - 1.0f, max_opt_w, cur_mh};
}

bool DropdownList::hitTestSelf(Vec2F point) const noexcept {
    if (!visible_) return false;
    if (bounds_.contains(point)) return true;
    if (open_ && open_progress_ > 0.05f && !options_.empty()) {
        return popupMenuRect().contains(point);
    }
    return false;
}

void DropdownList::onPointerEvent(PointerEvent& ev) {
    Picker::onPointerEvent(ev);
    if (!enabled_ || read_only_) return;
    const RectF menu = popupMenuRect();
    if (ev.kind == PointerEventKind::Move) {
        const bool on_trig = bounds_.contains(ev.pos);
        int32_t next_item = -1;
        if (open_ && open_progress_ > 0.25f && !options_.empty() && menu.contains(ev.pos)) {
            const int32_t idx = static_cast<int32_t>((ev.pos.y - (bounds_.bottom() + 3.0f)) / 28.0f);
            if (idx >= 0 && idx < static_cast<int32_t>(options_.size())) next_item = idx;
        }
        if (trigger_hovered_ != on_trig || hovered_item_ != next_item) {
            trigger_hovered_ = on_trig;
            hovered_item_ = next_item;
            markVisualDirty();
        }
        return;
    }
    if (ev.kind == PointerEventKind::Leave) {
        if (trigger_hovered_ || hovered_item_ != -1) {
            trigger_hovered_ = false;
            hovered_item_ = -1;
            markVisualDirty();
        }
        return;
    }
    if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        if (open_ && menu.contains(ev.pos) && ev.pos.y >= bounds_.bottom()) {
            const int32_t idx = static_cast<int32_t>((ev.pos.y - (bounds_.bottom() + 3.0f)) / 28.0f);
            if (idx >= 0 && idx < static_cast<int32_t>(options_.size())) {
                setSelectedIndex(static_cast<size_t>(idx), true);
                setOpen(false, true);
                hovered_item_ = -1;
                ev.consume();
                return;
            }
        }
        setOpen(!open_, true);
        ev.consume();
    }
}

void DropdownList::onRender(DrawList& dl, const ThemeTokens& theme) {
    const float rad = theme.radius.sm;
    const float p = std::clamp(open_progress_, 0.0f, 1.0f);
    // Smooth bottom-corner morph (rounded when closed -> flat 0dp joined when open!)
    const float bot_rad = rad * (1.0f - p);
    const CornerRadii trig_radii{rad, rad, bot_rad, bot_rad};
    const Color trig_bg = (p < 0.05f && trigger_hovered_) ? theme.color.bg.surface_hover : theme.color.bg.input;
    const Color trig_bdr = (p > 0.05f) ? Color::lerpOklab(theme.color.border.def, theme.color.border.focus, p)
                                       : (trigger_hovered_ ? theme.color.border.strong : theme.color.border.def);

    if (p > 0.01f && !options_.empty()) {
        // Render floating option list in the deferred top-layer overlay pass so it is NEVER
        // clipped or occluded by sibling controls placed underneath (e.g. inside Dialogs!).
        dl.beginOverlay();
        const RectF menu = popupMenuRect();
        const CornerRadii menu_radii = (menu.w > bounds_.w + 2.0f) ? CornerRadii::all(rad) : CornerRadii::bottom(rad);
        const Color sh_col = theme.elevation.shadow_color.withAlpha(theme.elevation.shadow_color.a * p);
        dl.drawShadow(menu, menu_radii, theme.elevation.md_blur, {0.0f, 6.0f * p}, sh_col);
        dl.drawRoundedRect(menu, menu_radii,
                           theme.color.bg.surface_elevated.withAlpha(0.15f + 0.85f * p),
                           theme.color.border.focus.withAlpha(p), 1.0f);

        // Clip options cleanly inside unfolding menu rect + subtle vertical slide-in (-4dp -> 0dp)!
        dl.pushClip({menu.x + 1.0f, menu.y + 1.0f, std::max(0.0f, menu.w - 2.0f), std::max(0.0f, menu.h - 2.0f)});
        const float slide_y = -(1.0f - p) * 4.0f;
        for (size_t i = 0; i < options_.size(); ++i) {
            const RectF row{menu.x + 5.0f, menu.y + 4.0f + slide_y + static_cast<float>(i) * 28.0f,
                            menu.w - 10.0f, 26.0f};
            const bool sel = (i == selected_);
            const bool hov = (!sel && static_cast<int32_t>(i) == hovered_item_);
            const float row_rad = std::max(0.0f, std::min(theme.radius.xs, rad - 1.0f));
            if (sel) {
                const Color rfill = (indicator_ == SelectionIndicatorStyle::FillAndBottomLine)
                                        ? theme.color.bg.surface_selected.withAlpha(theme.color.bg.surface_selected.a * p)
                                        : Color::transparent();
                dl.drawRoundedRectWithAccentBar(row, CornerRadii::all(row_rad), rfill,
                                                theme.color.accent.primary.withAlpha(p), 2.0f);
            } else if (hov) {
                dl.drawRoundedRect(row, CornerRadii::all(row_rad),
                                   theme.color.bg.surface_hover.withAlpha(theme.color.bg.surface_hover.a * p));
            }
            const Color tcol = ((sel || hov) ? theme.color.text.primary : theme.color.text.secondary).withAlpha(p);
            const int weight = sel ? theme.typography.weight_semibold : theme.typography.weight_regular;
            const std::string opt_txt = elideLayoutTextTail(ctx_, options_[i], std::max(10.0f, row.w - 16.0f),
                                                           FontFamilyKind::UiSans, theme.typography.size_sm, weight);
            dl.drawText({row.x + 8.0f, row.y, row.w - 16.0f, row.h}, opt_txt,
                        tcol, theme.typography.size_sm, FontFamilyKind::UiSans, weight);
        }
        dl.popClip();
        dl.endOverlay();
    }

    dl.drawRoundedRect(bounds_, trig_radii, trig_bg, trig_bdr, (p > 0.05f) ? 1.2f : 1.0f);
    const std::string trig_txt = elideLayoutTextTail(ctx_, selectedText(), std::max(10.0f, bounds_.w - 34.0f),
                                                    FontFamilyKind::UiSans, theme.typography.size_sm, 400);
    dl.drawText({bounds_.x + 10.0f, bounds_.y, bounds_.w - 34.0f, bounds_.h},
                trig_txt, theme.color.text.primary, theme.typography.size_sm);
    dl.drawSvgIcon({bounds_.right() - 22.0f, bounds_.center().y - 6.0f, 12.0f, 12.0f},
                   open_ ? "chevron_up" : "chevron_down",
                   (p > 0.05f || trigger_hovered_) ? theme.color.text.primary : theme.color.text.secondary);
}

} // namespace gauderio::ui

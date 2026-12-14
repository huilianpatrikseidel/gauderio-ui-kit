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

// 54. SegmentedButton (FillAndBottomLine — Subtle fill + cleanly inset 2dp bottom accent line, ZERO checkmark!)
SegmentedButton::SegmentedButton(ApplicationContext* ctx) : InputControl(ctx) {
    style().height = 32.0f;
}

void SegmentedButton::setSegments(std::vector<std::string> labels) {
    segments_ = std::move(labels);
    if (selected_ >= segments_.size()) selected_ = 0;
    indicator_idx_ = static_cast<float>(selected_);
    markVisualDirty();
}

void SegmentedButton::setSelectedIndex(size_t idx, bool emit_signal) {
    if (idx >= segments_.size() || idx == selected_) return;
    const bool had_sel = (selected_ < segments_.size());
    selected_ = idx;
    slot_strip::animateIndicator(this, ctx_, indicator_anim_id_, indicator_idx_,
                                 static_cast<float>(selected_), emit_signal && had_sel);
    markVisualDirty();
    if (emit_signal) onSelectionChanged.emit(selected_);
}

void SegmentedButton::clearSelection(bool emit_signal) {
    if (selected_ == kNoSelection) return;
    selected_ = kNoSelection;
    if (indicator_anim_id_ != 0 && ctx_) {
        ctx_->animations().cancel(indicator_anim_id_);
        indicator_anim_id_ = 0;
    }
    markVisualDirty();
    if (emit_signal) onSelectionChanged.emit(selected_);
}

void SegmentedButton::onPointerEvent(PointerEvent& ev) {
    InputControl::onPointerEvent(ev);
    if (segments_.empty() || bounds_.w <= 0.0f) return;
    const int32_t idx = slot_strip::hitSlotIndex(bounds_, segments_.size(), ev.pos.x);
    if (ev.kind == PointerEventKind::Move) {
        if (hovered_idx_ != idx) { hovered_idx_ = idx; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Leave) {
        if (hovered_idx_ != -1) { hovered_idx_ = -1; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left && idx >= 0) {
        setSelectedIndex(static_cast<size_t>(idx), true);
        ev.consume();
    }
}

void SegmentedButton::onRender(DrawList& dl, const ThemeTokens& theme) {
    if (segments_.empty()) return;
    const float outer_rad = theme.radius.sm;
    const Color bdr_col = hovered_ ? theme.color.border.strong : theme.color.border.def;
    dl.drawRoundedRect(bounds_, outer_rad, theme.color.bg.surface_subtle, bdr_col, 1.0f);
    const float sw = bounds_.w / static_cast<float>(segments_.size());
    const float inner_rad = std::max(0.0f, outer_rad - 1.0f);
    const size_t n = segments_.size();

    // 1. Hover backgrounds + subtle inactive dividers
    for (size_t i = 0; i < n; ++i) {
        const RectF seg{bounds_.x + static_cast<float>(i) * sw, bounds_.y, sw, bounds_.h};
        const float pad_l = (i == 0) ? 1.0f : 0.0f;
        const float pad_r = (i + 1 == n) ? 1.0f : 0.0f;
        const RectF inner{seg.x + pad_l, seg.y + 1.0f,
                          std::max(2.0f, seg.w - pad_l - pad_r), std::max(2.0f, seg.h - 2.0f)};
        CornerRadii seg_radii{};
        if (n == 1) seg_radii = CornerRadii::all(inner_rad);
        else if (i == 0) seg_radii = CornerRadii::left(inner_rad);
        else if (i + 1 == n) seg_radii = CornerRadii::right(inner_rad);

        if (i != selected_ && static_cast<int32_t>(i) == hovered_idx_) {
            dl.drawRoundedRect(inner, seg_radii, theme.color.bg.surface_hover);
        }
        if (i > 0 && i != selected_ && i - 1 != selected_ &&
            static_cast<int32_t>(i) != hovered_idx_ && static_cast<int32_t>(i - 1) != hovered_idx_) {
            dl.drawLine({seg.x, seg.y + 6.0f}, {seg.x, seg.bottom() - 6.0f}, 1.0f, theme.color.border.subtle);
        }
    }

    // 2. Smoothly sliding critically-damped spring active indicator + SDF-clipped 2dp bottom accent bar!
    if (selected_ < n) {
        const float pos_idx = std::clamp(indicator_idx_, 0.0f, static_cast<float>(n - 1));
        const float left_edge_w = (n == 1) ? 1.0f : std::clamp(1.0f - pos_idx, 0.0f, 1.0f);
        const float right_edge_w = (n == 1) ? 1.0f : std::clamp(pos_idx - static_cast<float>(static_cast<int>(n) - 2), 0.0f, 1.0f);
        const float slide_x = bounds_.x + 1.0f + pos_idx * ((bounds_.w - 2.0f) / static_cast<float>(n));
        const float slide_w = std::max(2.0f, (bounds_.w - 2.0f) / static_cast<float>(n));
        const RectF slide_r{slide_x, bounds_.y + 1.0f, slide_w, std::max(2.0f, bounds_.h - 2.0f)};
        const CornerRadii slide_radii{
            inner_rad * left_edge_w,
            inner_rad * right_edge_w,
            inner_rad * right_edge_w,
            inner_rad * left_edge_w
        };
        const Color fill = (indicator_ == SelectionIndicatorStyle::FillAndBottomLine)
                               ? theme.color.bg.surface_selected
                               : Color::transparent();
        dl.drawRoundedRectWithAccentBar(slide_r, slide_radii, fill, theme.color.accent.primary, 2.0f);
    }

    // 3. Crisp segment labels drawn cleanly on top (clipped and elided per segment)
    for (size_t i = 0; i < n; ++i) {
        const RectF seg{bounds_.x + static_cast<float>(i) * sw, bounds_.y, sw, bounds_.h};
        const bool sel = (i == selected_);
        const bool hov = (!sel && static_cast<int32_t>(i) == hovered_idx_);
        const int weight = sel ? theme.typography.weight_semibold : theme.typography.weight_regular;
        const float avail_w = std::max(4.0f, seg.w - 6.0f);
        float font_sz = theme.typography.size_sm;
        if (measureLayoutTextWidth(ctx_, segments_[i], FontFamilyKind::UiSans, font_sz, weight) > avail_w) {
            font_sz = std::max(10.5f, font_sz - 1.0f);
        }
        const std::string elided = elideLayoutTextTail(ctx_, segments_[i], avail_w,
                                                      FontFamilyKind::UiSans, font_sz, weight);
        dl.pushClip(seg.inset(Insets::symmetric(0.0f, 2.0f)));
        dl.drawText(seg, elided,
                    (sel || hov) ? theme.color.text.primary : theme.color.text.secondary,
                    font_sz, FontFamilyKind::UiSans, weight,
                    TextAlignH::Center, TextAlignV::Middle);
        dl.popClip();
    }
}

} // namespace gauderio::ui

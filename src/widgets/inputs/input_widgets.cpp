#include "guik/widgets/inputs/input_widgets.hpp"
#include "guik/core/application.hpp"

#include <SDL3/SDL_clipboard.h>
#include <SDL3/SDL_scancode.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>
#include <iomanip>
#include <sstream>

namespace gauderio::ui {

namespace {

float measureInputTextWidth(ApplicationContext* ctx, std::string_view text, FontFamilyKind fam,
                            float size_px, int weight) {
    if (text.empty()) return 0.0f;
    if (ctx && ctx->renderer()) {
        const auto m = ctx->renderer()->measureText(text, fam, size_px, weight);
        if (m.x > 0.5f) return m.x;
    }
    return static_cast<float>(text.size()) * (size_px * 0.54f);
}

size_t utf8PrevBoundary(std::string_view s, size_t pos) noexcept {
    if (pos == 0) return 0;
    size_t p = std::min(pos, s.size());
    --p;
    while (p > 0 && (static_cast<uint8_t>(s[p]) & 0xC0u) == 0x80u) {
        --p;
    }
    return p;
}

std::string elideInputTextTail(ApplicationContext* ctx, std::string_view text, float max_w,
                               FontFamilyKind fam, float size_px, int weight = 400) {
    if (text.empty() || max_w <= 4.0f) return {};
    if (measureInputTextWidth(ctx, text, fam, size_px, weight) <= max_w) {
        return std::string(text);
    }
    const float dots_w = measureInputTextWidth(ctx, "...", fam, size_px, weight);
    const float target_w = std::max(0.0f, max_w - dots_w);
    size_t cut = text.size();
    while (cut > 0) {
        cut = utf8PrevBoundary(text, cut);
        if (measureInputTextWidth(ctx, text.substr(0, cut), fam, size_px, weight) <= target_w) {
            break;
        }
    }
    return std::string(text.substr(0, cut)) + "...";
}

} // namespace

// 52. Button
Button::Button(std::string label, ButtonVariant variant, ApplicationContext* ctx)
    : Control(ctx), label_(std::move(label)), variant_(variant) {
    style().height = 32.0f;
    style().min_width = 76.0f;
    accessible_label_ = label_;
}

void Button::setIconOnly(std::string icon, std::string tooltip) {
    label_.clear();
    leading_icon_ = std::move(icon);
    if (!tooltip.empty()) {
        setTooltipText(tooltip);
        accessible_label_ = std::move(tooltip);
    } else {
        accessible_label_ = leading_icon_;
    }
    style().min_width = 30.0f;
    style().width = 30.0f;
    markLayoutDirty();
    markVisualDirty();
}

void Button::applyStyleToYoga() {
    Control::applyStyleToYoga();
    if (!yg_node_ || label_.empty() || style_.width >= 0.0f) return;
    if (style_.min_width < 70.0f) return;
    const auto& typ = ctx_ ? ctx_->tokens().typography : TypographyTokens{};
    const int weight = (variant_ == ButtonVariant::Primary || variant_ == ButtonVariant::Danger)
                           ? typ.weight_semibold
                           : typ.weight_medium;
    const float text_w = measureInputTextWidth(ctx_, label_, FontFamilyKind::UiSans, typ.size_sm, weight);
    const float icon_w = leading_icon_.empty() ? 0.0f : 20.0f;
    const float desired_w = std::ceil(text_w + icon_w + 22.0f);
    const bool inRow = parent_ && (parent_->style().direction == FlexDirection::Row ||
                                  parent_->style().direction == FlexDirection::RowReverse);
    if (inRow) {
        YGNodeStyleSetFlexBasis(yg_node_, std::max(style_.min_width, desired_w));
    }
    YGNodeStyleSetMinWidth(yg_node_, std::min(std::max(style_.min_width, desired_w), 96.0f));
}

void Button::onPointerEvent(PointerEvent& ev) {
    const bool was_hovered = hovered_;
    Control::onPointerEvent(ev);
    if (hovered_ != was_hovered) {
        const float target = hovered_ ? 1.0f : 0.0f;
        if (ctx_ && !ctx_->tokens().motion.reduced_motion) {
            if (hover_anim_id_ != 0) ctx_->animations().cancel(hover_anim_id_);
            auto weak = weakSelf();
            hover_anim_id_ = ctx_->animations().startTween(
                hover_progress_, target, 110.0f, Easing::EaseOutCubic,
                [weak](float v) {
                    if (auto* self = static_cast<Button*>(weak.get())) {
                        self->hover_progress_ = v;
                        self->markVisualDirty();
                    }
                });
        } else {
            hover_progress_ = target;
        }
    }
    if (enabled_ && ev.phase == EventPhase::Target && ev.kind == PointerEventKind::Up &&
        ev.button == PointerButton::Left && bounds_.contains(ev.pos)) {
        onClick.emit();
        ev.consume();
    }
}

void Button::onKeyEvent(KeyEvent& ev) {
    if (enabled_ && ev.pressed && (ev.scancode == SDL_SCANCODE_RETURN || ev.scancode == SDL_SCANCODE_SPACE)) {
        onClick.emit();
        ev.consume();
    }
}

void Button::onRender(DrawList& dl, const ThemeTokens& theme) {
    Color bg = theme.color.bg.surface_elevated;
    Color fg = theme.color.text.primary;
    Color bdr = theme.color.border.def;
    float bw = 1.0f;
    const float hp = std::clamp(hover_progress_, 0.0f, 1.0f);

    switch (variant_) {
        case ButtonVariant::Primary:
            bg = pressed_ ? theme.color.accent.primary_active
                          : Color::lerpOklab(theme.color.accent.primary, theme.color.accent.primary_hover, hp);
            fg = theme.color.accent.on_primary;
            bdr = Color::transparent();
            bw = 0.0f;
            break;
        case ButtonVariant::Danger: {
            const Color hov_col = Color::lerpOklab(theme.color.status.danger, Color::white(), 0.14f);
            bg = pressed_ ? Color::lerpOklab(theme.color.status.danger, Color::black(), 0.18f)
                          : Color::lerpOklab(theme.color.status.danger, hov_col, hp);
            fg = theme.color.status.on_danger;
            bdr = Color::transparent();
            bw = 0.0f;
            break;
        }
        case ButtonVariant::Outline:
            bg = pressed_ ? theme.color.bg.surface_selected
                          : Color::lerpOklab(theme.color.bg.surface, theme.color.bg.surface_hover, hp);
            bdr = Color::lerpOklab(theme.color.border.def, theme.color.border.strong, hp);
            break;
        case ButtonVariant::Ghost:
            bg = pressed_ ? theme.color.bg.surface_selected
                          : theme.color.bg.surface_hover.withAlpha(theme.color.bg.surface_hover.a * hp);
            bdr = Color::transparent();
            bw = 0.0f;
            break;
        case ButtonVariant::Secondary:
            bg = pressed_ ? theme.color.bg.surface_selected
                          : Color::lerpOklab(theme.color.bg.surface_elevated, theme.color.bg.surface_hover, hp);
            bdr = Color::lerpOklab(theme.color.border.def, theme.color.border.strong, hp);
            break;
    }

    if (!enabled_) {
        bg = bg.withAlpha(bg.a * theme.effect.opacity_disabled);
        fg = fg.withAlpha(fg.a * 0.65f);
    }

    if (focus_visible_) {
        dl.drawRoundedRect(bounds_.expanded(3.0f), theme.radius.sm + 2.0f, Color::transparent(),
                           theme.color.border.focus, 2.0f);
    }
    dl.drawRoundedRect(bounds_, theme.radius.sm, bg, bdr, bw);
    const int weight = (variant_ == ButtonVariant::Primary || variant_ == ButtonVariant::Danger)
                           ? theme.typography.weight_semibold
                           : theme.typography.weight_medium;
    if (!leading_icon_.empty()) {
        const float icon_sz = 14.0f;
        if (label_.empty()) {
            dl.drawSvgIcon({bounds_.center().x - icon_sz * 0.5f, bounds_.center().y - icon_sz * 0.5f,
                            icon_sz, icon_sz},
                           leading_icon_, fg);
        } else {
            const float gap = 6.0f;
            const float max_text_w = std::max(0.0f, bounds_.w - 16.0f - icon_sz - gap);
            const std::string elided = elideInputTextTail(ctx_, label_, max_text_w,
                                                          FontFamilyKind::UiSans, theme.typography.size_sm, weight);
            const float text_w = std::min(max_text_w,
                                          measureInputTextWidth(ctx_, elided, FontFamilyKind::UiSans,
                                                                theme.typography.size_sm, weight));
            const float group_w = icon_sz + gap + text_w;
            const float start_x = bounds_.x + std::max(8.0f, (bounds_.w - group_w) * 0.5f);
            dl.drawSvgIcon({start_x, bounds_.center().y - icon_sz * 0.5f, icon_sz, icon_sz},
                           leading_icon_, fg);
            dl.drawText({start_x + icon_sz + gap, bounds_.y, std::max(0.0f, bounds_.right() - (start_x + icon_sz + gap) - 6.0f), bounds_.h},
                        elided, fg, theme.typography.size_sm, FontFamilyKind::UiSans, weight,
                        TextAlignH::Left, TextAlignV::Middle);
        }
    } else {
        const std::string elided = elideInputTextTail(ctx_, label_, std::max(0.0f, bounds_.w - 12.0f),
                                                      FontFamilyKind::UiSans, theme.typography.size_sm, weight);
        dl.drawText(bounds_, elided, fg, theme.typography.size_sm, FontFamilyKind::UiSans, weight,
                    TextAlignH::Center, TextAlignV::Middle);
    }
}

// 53. SplitButton
void SplitButton::onPointerEvent(PointerEvent& ev) {
    if (ev.kind == PointerEventKind::Move) {
        const int part = (ev.pos.x >= bounds_.right() - 28.0f) ? 1 : 0;
        if (hovered_part_ != part) { hovered_part_ = part; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Leave) {
        hovered_part_ = -1;
        markVisualDirty();
    } else if (enabled_ && ev.kind == PointerEventKind::Up && ev.button == PointerButton::Left) {
        if (ev.pos.x >= bounds_.right() - 28.0f) {
            onOpenChanged.emit(true);
            ev.consume();
            return;
        }
    }
    Button::onPointerEvent(ev);
}

void SplitButton::onRender(DrawList& dl, const ThemeTokens& theme) {
    const float rad = theme.radius.sm;
    const Color bdr = hovered_ ? theme.color.border.strong : theme.color.border.def;
    dl.drawRoundedRect(bounds_, rad, theme.color.bg.surface_elevated, bdr, 1.0f);
    if (hovered_part_ == 0) {
        dl.drawRoundedRect({bounds_.x + 1.0f, bounds_.y + 1.0f, bounds_.w - 29.0f, bounds_.h - 2.0f},
                           CornerRadii::left(std::max(0.0f, rad - 1.0f)), theme.color.bg.surface_hover);
    } else if (hovered_part_ == 1) {
        dl.drawRoundedRect({bounds_.right() - 27.0f, bounds_.y + 1.0f, 26.0f, bounds_.h - 2.0f},
                           CornerRadii::right(std::max(0.0f, rad - 1.0f)), theme.color.bg.surface_hover);
    }
    dl.drawLine({bounds_.right() - 28.0f, bounds_.y + 1.0f}, {bounds_.right() - 28.0f, bounds_.bottom() - 1.0f},
                1.0f, bdr);
    dl.drawText({bounds_.x + 8.0f, bounds_.y, bounds_.w - 36.0f, bounds_.h}, label_,
                theme.color.text.primary, theme.typography.size_sm, FontFamilyKind::UiSans, 500, TextAlignH::Center);
    dl.drawSvgIcon({bounds_.right() - 21.0f, bounds_.center().y - 6.0f, 12.0f, 12.0f},
                   "chevron_down", hovered_part_ == 1 ? theme.color.text.primary : theme.color.text.secondary);
}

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
    selected_ = idx;
    const float target = static_cast<float>(selected_);
    if (emit_signal && ctx_) {
        if (indicator_anim_id_ != 0) ctx_->animations().cancel(indicator_anim_id_);
        auto weak = weakSelf();
        indicator_anim_id_ = ctx_->animations().startSpring(
            indicator_idx_, target, ctx_->tokens().motion.spring_snappy,
            [weak](float v) {
                if (auto* self = static_cast<SegmentedButton*>(weak.get())) {
                    self->indicator_idx_ = v;
                    self->markVisualDirty();
                }
            });
    } else {
        indicator_idx_ = target;
    }
    markVisualDirty();
    if (emit_signal) onSelectionChanged.emit(selected_);
}

void SegmentedButton::onPointerEvent(PointerEvent& ev) {
    InputControl::onPointerEvent(ev);
    if (segments_.empty() || bounds_.w <= 0.0f) return;
    const float sw = bounds_.w / static_cast<float>(segments_.size());
    const int32_t idx = static_cast<int32_t>((ev.pos.x - bounds_.x) / sw);
    if (ev.kind == PointerEventKind::Move) {
        const int32_t clamped = (idx >= 0 && idx < static_cast<int32_t>(segments_.size())) ? idx : -1;
        if (hovered_idx_ != clamped) { hovered_idx_ = clamped; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Leave) {
        if (hovered_idx_ != -1) { hovered_idx_ = -1; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left &&
               idx >= 0 && idx < static_cast<int32_t>(segments_.size())) {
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

    // 3. Crisp segment labels drawn cleanly on top (clipped and elided per segment)
    for (size_t i = 0; i < n; ++i) {
        const RectF seg{bounds_.x + static_cast<float>(i) * sw, bounds_.y, sw, bounds_.h};
        const bool sel = (i == selected_);
        const bool hov = (!sel && static_cast<int32_t>(i) == hovered_idx_);
        const int weight = sel ? theme.typography.weight_semibold : theme.typography.weight_regular;
        const float avail_w = std::max(4.0f, seg.w - 6.0f);
        float font_sz = theme.typography.size_sm;
        if (measureInputTextWidth(ctx_, segments_[i], FontFamilyKind::UiSans, font_sz, weight) > avail_w) {
            font_sz = std::max(10.5f, font_sz - 1.0f);
        }
        const std::string elided = elideInputTextTail(ctx_, segments_[i], avail_w,
                                                      FontFamilyKind::UiSans, font_sz, weight);
        dl.pushClip(seg.inset(Insets::symmetric(0.0f, 2.0f)));
        dl.drawText(seg, elided,
                    (sel || hov) ? theme.color.text.primary : theme.color.text.secondary,
                    font_sz, FontFamilyKind::UiSans, weight,
                    TextAlignH::Center, TextAlignV::Middle);
        dl.popClip();
    }
}

// 55. FloatingButton
FloatingButton::FloatingButton(std::string label, ApplicationContext* ctx)
    : Button(std::move(label), ButtonVariant::Primary, ctx) {
    style().width = 48.0f;
    style().height = 48.0f;
}

void FloatingButton::onRender(DrawList& dl, const ThemeTokens& theme) {
    const float r = std::min(bounds_.w, bounds_.h) * 0.5f;
    dl.drawShadow(bounds_, CornerRadii::all(r), theme.elevation.md_blur, {0.0f, 4.0f}, theme.elevation.shadow_color);
    dl.drawCircle(bounds_.center(), r, theme.color.accent.primary);
    dl.drawText(bounds_, label_, theme.color.accent.on_primary, 18.0f, FontFamilyKind::UiSans, 700,
                TextAlignH::Center, TextAlignV::Middle);
}

// 56. StateSwitchControl (Base)
StateSwitchControl::StateSwitchControl(std::string label, ApplicationContext* ctx)
    : InputControl(ctx), label_(std::move(label)) {
    style().height = 28.0f;
}

void StateSwitchControl::setChecked(bool v, bool emit_signal) {
    if (checked_ == v) return;
    checked_ = v;
    const float target = checked_ ? 1.0f : 0.0f;
    if (emit_signal && ctx_ && !ctx_->tokens().motion.reduced_motion) {
        if (check_anim_id_ != 0) ctx_->animations().cancel(check_anim_id_);
        auto weak = weakSelf();
        check_anim_id_ = ctx_->animations().startSpring(
            check_progress_, target, ctx_->tokens().motion.spring_snappy,
            [weak](float val) {
                if (auto* self = static_cast<StateSwitchControl*>(weak.get())) {
                    self->check_progress_ = val;
                    self->markVisualDirty();
                }
            });
    } else {
        if (check_anim_id_ != 0 && ctx_) {
            ctx_->animations().cancel(check_anim_id_);
            check_anim_id_ = 0;
        }
        check_progress_ = target;
    }
    markVisualDirty();
    if (emit_signal) {
        onValueChanged.emit(checked_);
        onValueCommitted.emit(checked_);
    }
}

void StateSwitchControl::onPointerEvent(PointerEvent& ev) {
    InputControl::onPointerEvent(ev);
    if (enabled_ && !read_only_ && ev.kind == PointerEventKind::Up && ev.button == PointerButton::Left) {
        setChecked(!checked_, true);
        ev.consume();
    }
}

void StateSwitchControl::onKeyEvent(KeyEvent& ev) {
    if (enabled_ && !read_only_ && ev.pressed &&
        (ev.scancode == SDL_SCANCODE_SPACE || ev.scancode == SDL_SCANCODE_RETURN)) {
        setChecked(!checked_, true);
        ev.consume();
    }
}

ControlState StateSwitchControl::controlState() const noexcept {
    ControlState st = InputControl::controlState();
    if (checked_) st = st | ControlState::Checked;
    return st;
}

void StateSwitchControl::onRender(DrawList& dl, const ThemeTokens& theme) {
    const float p = std::clamp(check_progress_, 0.0f, 1.0f);
    const Color off_bg = hovered_ ? theme.color.bg.surface_hover : theme.color.bg.surface_elevated;
    const Color on_bg = hovered_ ? theme.color.accent.primary_hover : theme.color.accent.primary;
    const Color bg = Color::lerpOklab(off_bg, on_bg, p);
    const Color off_bdr = hovered_ ? theme.color.border.strong : theme.color.border.def;
    const Color bdr = off_bdr.withAlpha(off_bdr.a * (1.0f - p));
    const Color fg = Color::lerpOklab(theme.color.text.primary, theme.color.accent.on_primary, p);
    dl.drawRoundedRect(bounds_, theme.radius.sm, bg, bdr, 1.0f);
    dl.drawText(bounds_, label_, fg,
                theme.typography.size_sm, FontFamilyKind::UiSans, 500, TextAlignH::Center, TextAlignV::Middle);
}

// 57. Toggle (Inherits StateSwitchControl — critically-damped spring thumb slide & OKLab morph!)
void Toggle::onRender(DrawList& dl, const ThemeTokens& theme) {
    const float p = std::clamp(check_progress_, 0.0f, 1.0f);
    const RectF track{bounds_.x, bounds_.center().y - 11.0f, 42.0f, 22.0f};
    const Color off_bg = hovered_ ? theme.color.bg.surface_hover : theme.color.bg.surface_subtle;
    const Color on_bg = hovered_ ? theme.color.accent.primary_hover : theme.color.accent.primary;
    const Color track_bg = Color::lerpOklab(off_bg, on_bg, p);
    const Color off_bdr = hovered_ ? theme.color.border.strong : theme.color.border.def;
    const Color track_bdr = off_bdr.withAlpha(off_bdr.a * (1.0f - p));
    dl.drawRoundedRect(track, 11.0f, track_bg, track_bdr, 1.0f);
    const float cx = (track.x + 11.0f) + (track.w - 22.0f) * p;
    const Color thumb_off = hovered_ ? theme.color.text.primary : theme.color.text.muted;
    const Color thumb_col = Color::lerpOklab(thumb_off, theme.color.accent.on_primary, p);
    dl.drawCircle({cx, track.center().y}, hovered_ ? 8.5f : 8.0f, thumb_col);
    if (!label_.empty()) {
        dl.drawText({track.right() + 10.0f, bounds_.y, std::max(0.0f, bounds_.w - 52.0f), bounds_.h},
                    label_, theme.color.text.primary, theme.typography.size_sm);
    }
}

// 58. Checkbox
Checkbox::Checkbox(std::string label, ApplicationContext* ctx) : InputControl(ctx), label_(std::move(label)) {
    style().height = 24.0f;
}

void Checkbox::setCheckState(CheckState s, bool emit_signal) {
    if (state_ == s) return;
    state_ = s;
    const float target = (state_ != CheckState::Unchecked) ? 1.0f : 0.0f;
    if (emit_signal && ctx_ && !ctx_->tokens().motion.reduced_motion) {
        if (check_anim_id_ != 0) ctx_->animations().cancel(check_anim_id_);
        auto weak = weakSelf();
        check_anim_id_ = ctx_->animations().startTween(
            check_progress_, target, 135.0f, Easing::EaseOutCubic,
            [weak](float val) {
                if (auto* self = static_cast<Checkbox*>(weak.get())) {
                    self->check_progress_ = val;
                    self->markVisualDirty();
                }
            });
    } else {
        if (check_anim_id_ != 0 && ctx_) {
            ctx_->animations().cancel(check_anim_id_);
            check_anim_id_ = 0;
        }
        check_progress_ = target;
    }
    markVisualDirty();
    if (emit_signal) onValueChanged.emit(state_);
}

void Checkbox::onPointerEvent(PointerEvent& ev) {
    InputControl::onPointerEvent(ev);
    if (enabled_ && !read_only_ && ev.kind == PointerEventKind::Up && ev.button == PointerButton::Left) {
        setCheckState(state_ == CheckState::Checked ? CheckState::Unchecked : CheckState::Checked, true);
        ev.consume();
    }
}

ControlState Checkbox::controlState() const noexcept {
    ControlState st = InputControl::controlState();
    if (state_ == CheckState::Checked) st = st | ControlState::Checked;
    else if (state_ == CheckState::Indeterminate) st = st | ControlState::Indeterminate;
    return st;
}

void Checkbox::onRender(DrawList& dl, const ThemeTokens& theme) {
    const float p = std::clamp(check_progress_, 0.0f, 1.0f);
    const RectF box{bounds_.x, bounds_.center().y - 9.0f, 18.0f, 18.0f};
    const Color off_fill = hovered_ ? theme.color.bg.surface_hover : theme.color.bg.input;
    const Color on_fill = hovered_ ? theme.color.accent.primary_hover : theme.color.accent.primary;
    const Color fill = Color::lerpOklab(off_fill, on_fill, p);
    const Color off_bdr = hovered_ ? theme.color.accent.primary : theme.color.border.def;
    const Color bdr = off_bdr.withAlpha(off_bdr.a * (1.0f - p));
    dl.drawRoundedRect(box, theme.radius.sm, fill, bdr, 1.2f);
    if (p > 0.05f) {
        const float inset = 2.0f + (1.0f - p) * 4.0f;
        const Color glyph_col = theme.color.accent.on_primary.withAlpha(theme.color.accent.on_primary.a * p);
        if (state_ == CheckState::Indeterminate) {
            dl.drawLine({box.x + 4.0f, box.center().y}, {box.right() - 4.0f, box.center().y},
                        2.0f, glyph_col);
        } else {
            dl.drawSvgIcon(box.inset(Insets::all(inset)), "check", glyph_col);
        }
    }
    const float avail_w = std::max(0.0f, bounds_.w - 26.0f);
    const RectF lbl_r{box.right() + 8.0f, bounds_.y, avail_w, bounds_.h};
    const std::string elided = elideInputTextTail(ctx_, label_, avail_w,
                                                  FontFamilyKind::UiSans, theme.typography.size_sm, 400);
    dl.pushClip(lbl_r);
    dl.drawText(lbl_r, elided,
                enabled_ ? theme.color.text.primary : theme.color.text.disabled,
                theme.typography.size_sm);
    dl.popClip();
}

// 59. RadioButton
RadioButton::RadioButton(std::string label, ApplicationContext* ctx)
    : InputControl(ctx), label_(std::move(label)) {
    style().height = 24.0f;
}

void RadioButton::setSelected(bool s, bool emit_signal) {
    if (selected_ == s) return;
    selected_ = s;
    const float target = selected_ ? 1.0f : 0.0f;
    if (emit_signal && ctx_ && !ctx_->tokens().motion.reduced_motion) {
        if (select_anim_id_ != 0) ctx_->animations().cancel(select_anim_id_);
        auto weak = weakSelf();
        select_anim_id_ = ctx_->animations().startSpring(
            select_progress_, target, ctx_->tokens().motion.spring_snappy,
            [weak](float val) {
                if (auto* self = static_cast<RadioButton*>(weak.get())) {
                    self->select_progress_ = val;
                    self->markVisualDirty();
                }
            });
    } else {
        if (select_anim_id_ != 0 && ctx_) {
            ctx_->animations().cancel(select_anim_id_);
            select_anim_id_ = 0;
        }
        select_progress_ = target;
    }
    markVisualDirty();
    if (emit_signal) onValueChanged.emit(selected_);
}

void RadioButton::onPointerEvent(PointerEvent& ev) {
    InputControl::onPointerEvent(ev);
    if (enabled_ && !read_only_ && ev.kind == PointerEventKind::Up && ev.button == PointerButton::Left) {
        setSelected(true, true);
        ev.consume();
    }
}

void RadioButton::onRender(DrawList& dl, const ThemeTokens& theme) {
    const float p = std::clamp(select_progress_, 0.0f, 1.0f);
    const Vec2F ctr{bounds_.x + 9.0f, bounds_.center().y};
    const Color off_bdr = hovered_ ? theme.color.accent.primary : theme.color.border.def;
    const Color on_bdr = hovered_ ? theme.color.accent.primary_hover : theme.color.accent.primary;
    const Color bdr = Color::lerpOklab(off_bdr, on_bdr, p);
    dl.drawCircle(ctr, 9.0f, hovered_ ? theme.color.bg.surface_hover : theme.color.bg.input,
                  bdr, 1.3f + 0.7f * p);
    if (p > 0.04f) {
        dl.drawCircle(ctr, 4.5f * p, on_bdr.withAlpha(on_bdr.a * p));
    }
    dl.drawText({bounds_.x + 26.0f, bounds_.y, std::max(0.0f, bounds_.w - 26.0f), bounds_.h},
                label_, theme.color.text.primary, theme.typography.size_sm);
}

// 60. Textbox
Textbox::Textbox(std::string placeholder, ApplicationContext* ctx)
    : InputControl(ctx), placeholder_(std::move(placeholder)) {
    style().height = 32.0f;
}

void Textbox::setText(std::string text, bool emit_signal) {
    doc_.setText(std::move(text), false);
    markVisualDirty();
    if (emit_signal) onValueChanged.emit(doc_.text());
}

void Textbox::onPointerEvent(PointerEvent& ev) {
    InputControl::onPointerEvent(ev);
    if (!enabled_) return;
    const bool show_clear = clearable_ && !read_only_ && !doc_.empty();
    const RectF clear_r{bounds_.right() - 26.0f, bounds_.center().y - 10.0f, 20.0f, 20.0f};
    if (ev.kind == PointerEventKind::Move) {
        const bool hov = show_clear && clear_r.contains(ev.pos);
        if (clear_hovered_ != hov) { clear_hovered_ = hov; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Leave) {
        if (clear_hovered_) { clear_hovered_ = false; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        if (show_clear && clear_r.contains(ev.pos)) {
            doc_.setText("", true);
            dirty_ = false;
            clear_hovered_ = false;
            onValueChanged.emit(doc_.text());
            onValueCommitted.emit(doc_.text());
            onClear.emit();
            markVisualDirty();
            ev.consume();
            return;
        }
        doc_.moveCaretEnd(false);
        markVisualDirty();
    }
}

void Textbox::onFocusChanged(bool focused, bool focus_visible) {
    const bool was_focused = focused_;
    InputControl::onFocusChanged(focused, focus_visible);
    if (was_focused && !focused && dirty_) {
        dirty_ = false;
        onValueCommitted.emit(doc_.text());
    }
}

void Textbox::onKeyEvent(KeyEvent& ev) {
    if (!enabled_ || read_only_ || !ev.pressed) return;
    const bool shift = hasMod(ev.mods, KeyMod::Shift);
    const bool ctrl = hasMod(ev.mods, KeyMod::Ctrl);
    if (ev.scancode == SDL_SCANCODE_BACKSPACE) { doc_.deleteBackward(); dirty_ = true; onValueChanged.emit(doc_.text()); ev.consume(); }
    else if (ev.scancode == SDL_SCANCODE_DELETE) { doc_.deleteForward(); dirty_ = true; onValueChanged.emit(doc_.text()); ev.consume(); }
    else if (ev.scancode == SDL_SCANCODE_LEFT) { doc_.moveCaretLeft(shift); ev.consume(); }
    else if (ev.scancode == SDL_SCANCODE_RIGHT) { doc_.moveCaretRight(shift); ev.consume(); }
    else if (ev.scancode == SDL_SCANCODE_HOME) { doc_.moveCaretHome(shift); ev.consume(); }
    else if (ev.scancode == SDL_SCANCODE_END) { doc_.moveCaretEnd(shift); ev.consume(); }
    else if (ctrl && ev.scancode == SDL_SCANCODE_A) { doc_.selectAll(); ev.consume(); }
    else if (ctrl && ev.scancode == SDL_SCANCODE_C) {
        const std::string sel = doc_.hasSelection() ? doc_.selectedText() : doc_.text();
        if (!sel.empty()) SDL_SetClipboardText(sel.c_str());
        ev.consume();
    } else if (ctrl && ev.scancode == SDL_SCANCODE_X) {
        const std::string sel = doc_.hasSelection() ? doc_.selectedText() : doc_.text();
        if (!sel.empty()) SDL_SetClipboardText(sel.c_str());
        if (doc_.hasSelection()) doc_.deleteBackward();
        else doc_.setText("", true);
        dirty_ = true;
        onValueChanged.emit(doc_.text());
        ev.consume();
    } else if (ctrl && ev.scancode == SDL_SCANCODE_V) {
        if (char* clip = SDL_GetClipboardText()) {
            std::string pasted(clip);
            SDL_free(clip);
            // Strip newlines for single-line input
            pasted.erase(std::remove(pasted.begin(), pasted.end(), '\r'), pasted.end());
            pasted.erase(std::remove(pasted.begin(), pasted.end(), '\n'), pasted.end());
            if (!pasted.empty()) {
                doc_.insertUtf8(pasted);
                dirty_ = true;
                onValueChanged.emit(doc_.text());
            }
        }
        ev.consume();
    }
    else if (ctrl && ev.scancode == SDL_SCANCODE_Z) { doc_.undo(); dirty_ = true; onValueChanged.emit(doc_.text()); ev.consume(); }
    else if (ctrl && ev.scancode == SDL_SCANCODE_Y) { doc_.redo(); dirty_ = true; onValueChanged.emit(doc_.text()); ev.consume(); }
    else if (ev.scancode == SDL_SCANCODE_RETURN) {
        dirty_ = false;
        onSubmit.emit(doc_.text());
        onValueCommitted.emit(doc_.text());
        ev.consume();
    }
    markVisualDirty();
}

void Textbox::onTextInput(TextInputEvent& ev) {
    if (!enabled_ || read_only_) return;
    doc_.insertUtf8(ev.utf8_text);
    dirty_ = true;
    onValueChanged.emit(doc_.text());
    markVisualDirty();
    ev.consume();
}

void Textbox::onImeComposition(ImeCompositionEvent& ev) {
    if (ev.committed) {
        doc_.commitIme(ev.preedit_utf8);
        dirty_ = true;
        onValueChanged.emit(doc_.text());
    } else {
        doc_.setImePreedit(ev.preedit_utf8, ev.cursor_start);
    }
    markVisualDirty();
    ev.consume();
}

void Textbox::onRender(DrawList& dl, const ThemeTokens& theme) {
    Color bdr = hovered_ ? theme.color.border.strong : theme.color.border.def;
    float bw = 1.0f;
    if (validation_state_ == ValidationState::Error) { bdr = theme.color.status.danger; bw = 1.5f; }
    else if (focused_) { bdr = theme.color.border.focus; bw = 1.5f; }

    dl.drawRoundedRect(bounds_, theme.radius.sm,
                       enabled_ ? theme.color.bg.input : theme.color.bg.input_disabled, bdr, bw);
    float text_x = bounds_.x + 10.0f;
    if (!leading_icon_.empty()) {
        dl.drawSvgIcon({bounds_.x + 8.0f, bounds_.center().y - 7.0f, 14.0f, 14.0f},
                       leading_icon_, theme.color.text.muted);
        text_x += 20.0f;
    }

    const bool show_clear = clearable_ && !read_only_ && !doc_.empty();
    const float right_pad = show_clear ? 28.0f : 10.0f;
    const RectF text_rect{text_x, bounds_.y, std::max(0.0f, bounds_.right() - text_x - right_pad), bounds_.h};

    dl.pushClip(text_rect);
    const bool empty = doc_.empty() && !doc_.hasImePreedit();
    const std::string shown = empty ? placeholder_ : (doc_.text() + doc_.imePreedit());
    const FontFamilyKind fam = monospace_ ? FontFamilyKind::DisplayMono : FontFamilyKind::UiSans;
    dl.drawText(text_rect, shown, empty ? theme.color.text.muted : theme.color.text.primary,
                theme.typography.size_sm, fam);

    if (focused_ && doc_.isCaretVisible()) {
        float prefix_w = 0.0f;
        const size_t caret_pos = std::min(doc_.caretByteOffset(), doc_.text().size());
        if (caret_pos > 0) {
            const std::string_view prefix(doc_.text().data(), caret_pos);
            if (ctx_ && ctx_->renderer()) {
                prefix_w = ctx_->renderer()->measureText(prefix, fam, theme.typography.size_sm, 400).x;
            } else {
                prefix_w = static_cast<float>(caret_pos) * 7.0f;
            }
        }
        const float cx = std::min(text_rect.right() - 1.0f, text_x + prefix_w);
        dl.drawLine({cx, bounds_.y + 7.0f}, {cx, bounds_.bottom() - 7.0f}, 1.5f, theme.color.border.focus);
    }
    dl.popClip();

    if (show_clear) {
        const RectF clear_r{bounds_.right() - 26.0f, bounds_.center().y - 10.0f, 20.0f, 20.0f};
        if (clear_hovered_) dl.drawRoundedRect(clear_r, theme.radius.xs, theme.color.bg.surface_hover);
        dl.drawSvgIcon(clear_r.inset(Insets::all(5.0f)), "dismiss",
                       clear_hovered_ ? theme.color.text.primary : theme.color.text.muted);
    }
}

// 61. Picker (Concrete Base)
void Picker::setOpen(bool open) {
    if (open_ == open) return;
    open_ = open;
    markVisualDirty();
    onOpenChanged.emit(open_);
}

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
    if (animate && ctx_ && !ctx_->tokens().motion.reduced_motion) {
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
        const float w = measureInputTextWidth(ctx_, opt, FontFamilyKind::UiSans, font_sz, 600) + 30.0f;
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
            const std::string opt_txt = elideInputTextTail(ctx_, options_[i], std::max(10.0f, row.w - 16.0f),
                                                           FontFamilyKind::UiSans, theme.typography.size_sm, weight);
            dl.drawText({row.x + 8.0f, row.y, row.w - 16.0f, row.h}, opt_txt,
                        tcol, theme.typography.size_sm, FontFamilyKind::UiSans, weight);
        }
        dl.popClip();
        dl.endOverlay();
    }

    dl.drawRoundedRect(bounds_, trig_radii, trig_bg, trig_bdr, (p > 0.05f) ? 1.2f : 1.0f);
    const std::string trig_txt = elideInputTextTail(ctx_, selectedText(), std::max(10.0f, bounds_.w - 34.0f),
                                                    FontFamilyKind::UiSans, theme.typography.size_sm, 400);
    dl.drawText({bounds_.x + 10.0f, bounds_.y, bounds_.w - 34.0f, bounds_.h},
                trig_txt, theme.color.text.primary, theme.typography.size_sm);
    dl.drawSvgIcon({bounds_.right() - 22.0f, bounds_.center().y - 6.0f, 12.0f, 12.0f},
                   open_ ? "chevron_up" : "chevron_down",
                   (p > 0.05f || trigger_hovered_) ? theme.color.text.primary : theme.color.text.secondary);
}

// 64. Listbox
Listbox::Listbox(ApplicationContext* ctx) : VirtualScrollView(ctx) { clip_children_ = true; }

void Listbox::setItems(std::vector<std::string> items) {
    items_ = std::move(items);
    if (item_tooltips_.size() != items_.size()) item_tooltips_.clear();
    setUniformItemCount(items_.size(), 28.0f, 1);
    markVisualDirty();
}

std::string Listbox::tooltipForPoint(Vec2F pos) const {
    if (items_.empty() || !bounds_.contains(pos)) return tooltipText();
    const int32_t idx = static_cast<int32_t>((pos.y - bounds_.y + scroll_offset_.y) / 28.0f);
    if (idx < 0 || idx >= static_cast<int32_t>(items_.size())) return tooltipText();
    const size_t uidx = static_cast<size_t>(idx);
    if (uidx < item_tooltips_.size() && !item_tooltips_[uidx].empty()) {
        return item_tooltips_[uidx];
    }
    return items_[uidx];
}

void Listbox::setSelectedIndex(size_t idx, bool emit_signal) {
    if (idx >= items_.size()) return;
    selected_ = idx;
    markVisualDirty();
    if (emit_signal) onSelectionChanged.emit(selected_);
}

void Listbox::onPointerEvent(PointerEvent& ev) {
    if (ev.kind == PointerEventKind::Move) {
        const int32_t idx = static_cast<int32_t>((ev.pos.y - bounds_.y + scroll_offset_.y) / 28.0f);
        const int32_t next = (idx >= 0 && idx < static_cast<int32_t>(items_.size())) ? idx : -1;
        if (hovered_idx_ != next) { hovered_idx_ = next; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Leave) {
        if (hovered_idx_ != -1) { hovered_idx_ = -1; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        const size_t idx = static_cast<size_t>(std::max(0.0f, ev.pos.y - bounds_.y + scroll_offset_.y) / 28.0f);
        if (idx < items_.size()) { setSelectedIndex(idx, true); ev.consume(); }
    }
}

void Listbox::onRender(DrawList& dl, const ThemeTokens& theme) {
    dl.drawRoundedRect(bounds_, theme.radius.sm, theme.color.bg.surface_subtle, theme.color.border.subtle, 1.0f);
    dl.pushClip(bounds_);
    if (items_.empty() && !empty_message_.empty()) {
        dl.drawText(bounds_.inset(Insets::all(12.0f)), empty_message_, theme.color.text.muted,
                    theme.typography.size_xs, FontFamilyKind::UiSans, 400, TextAlignH::Center, TextAlignV::Middle);
        dl.popClip();
        return;
    }
    const auto vis = visibleRange(1);
    for (size_t i = vis.first_index; i < vis.last_index; ++i) {
        const RectF r{bounds_.x + 4.0f, bounds_.y + itemOffsetY(i) - scroll_offset_.y, bounds_.w - 8.0f, 26.0f};
        const bool sel = (i == selected_);
        const bool hov = (!sel && static_cast<int32_t>(i) == hovered_idx_);
        if (sel) {
            dl.drawRoundedRectWithAccentBar(r, CornerRadii::all(theme.radius.xs),
                                            theme.color.bg.surface_selected, theme.color.accent.primary, 2.0f);
        } else if (hov) {
            dl.drawRoundedRect(r, theme.radius.xs, theme.color.bg.surface_hover);
        }
        const std::string elided = elideInputTextTail(ctx_, items_[i], std::max(10.0f, r.w - 16.0f),
                                                      FontFamilyKind::UiSans, theme.typography.size_sm, 400);
        dl.drawText({r.x + 8.0f, r.y, r.w - 16.0f, r.h}, elided,
                    (sel || hov) ? theme.color.text.primary : theme.color.text.secondary, theme.typography.size_sm);
    }
    dl.popClip();
}

// 65. InputStepper
InputStepper::InputStepper(ApplicationContext* ctx) : RangeControl(ctx) {
    setRange(0.0, 100.0, 1.0);
    setValue(48.0, false);
    style().height = 32.0f;
    style().width = 128.0f;
}

void InputStepper::onPointerEvent(PointerEvent& ev) {
    RangeControl::onPointerEvent(ev);
    const float btn_w = (bounds_.w < 108.0f) ? 18.0f : 24.0f;
    if (ev.kind == PointerEventKind::Move) {
        if (dragging_ && enabled_ && !read_only_) {
            const float dy = drag_start_y_ - ev.pos.y;
            const double fine = hasMod(ev.mods, KeyMod::Shift) ? 0.2 : 1.0;
            double next = drag_start_val_;
            if (step_ > 0.0) {
                next += std::round((dy * fine) / 5.0) * step_;
            } else {
                const double span = std::max(1.0, max_value_ - min_value_);
                next += (static_cast<double>(dy) / 140.0) * span * fine;
            }
            setValue(next, true);
            ev.consume();
            return;
        }
        int next = -1;
        if (ev.pos.x < bounds_.x + btn_w + 2.0f) next = 0;
        else if (ev.pos.x > bounds_.right() - btn_w - 2.0f) next = 1;
        if (hovered_btn_ != next) { hovered_btn_ = next; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Leave) {
        if (hovered_btn_ != -1) { hovered_btn_ = -1; markVisualDirty(); }
    } else if (enabled_ && !read_only_ && ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        const double st = (step_ > 0.0) ? step_ : 1.0;
        const double mult = hasMod(ev.mods, KeyMod::Shift) ? 10.0 : 1.0;
        if (ev.pos.x < bounds_.x + btn_w + 2.0f) {
            setValue(value_ - st * mult, true);
            onValueCommitted.emit(value_);
            ev.consume();
        } else if (ev.pos.x > bounds_.right() - btn_w - 2.0f) {
            setValue(value_ + st * mult, true);
            onValueCommitted.emit(value_);
            ev.consume();
        } else {
            dragging_ = true;
            drag_start_y_ = ev.pos.y;
            drag_start_val_ = value_;
            ev.consume();
        }
    } else if (ev.kind == PointerEventKind::Up && dragging_) {
        dragging_ = false;
        onValueCommitted.emit(value_);
        ev.consume();
    }
}

void InputStepper::onWheelEvent(WheelEvent& ev) {
    if (!enabled_ || read_only_ || !bounds_.contains(ev.pos)) return;
    const double st = (step_ > 0.0) ? step_ : 1.0;
    const double mult = hasMod(ev.mods, KeyMod::Shift) ? 10.0 : 1.0;
    if (ev.scroll_delta.y > 0.0f) { setValue(value_ + st * mult, true); onValueCommitted.emit(value_); }
    else if (ev.scroll_delta.y < 0.0f) { setValue(value_ - st * mult, true); onValueCommitted.emit(value_); }
    ev.consume();
}

void InputStepper::onKeyEvent(KeyEvent& ev) {
    if (!enabled_ || read_only_ || !ev.pressed) return;
    const double st = ((step_ > 0.0) ? step_ : 1.0) * (hasMod(ev.mods, KeyMod::Shift) ? 10.0 : 1.0);
    if (ev.scancode == SDL_SCANCODE_UP || ev.scancode == SDL_SCANCODE_RIGHT) {
        setValue(value_ + st, true); onValueCommitted.emit(value_); ev.consume();
    } else if (ev.scancode == SDL_SCANCODE_DOWN || ev.scancode == SDL_SCANCODE_LEFT) {
        setValue(value_ - st, true); onValueCommitted.emit(value_); ev.consume();
    }
}

void InputStepper::onRender(DrawList& dl, const ThemeTokens& theme) {
    dl.drawRoundedRect(bounds_, theme.radius.sm, theme.color.bg.input,
                       (focused_ || dragging_) ? theme.color.border.focus
                                                : (hovered_ ? theme.color.border.strong : theme.color.border.def),
                       (focused_ || dragging_) ? 1.5f : 1.0f);
    const float btn_w = (bounds_.w < 108.0f) ? 18.0f : 24.0f;
    const float icon_pad = (btn_w <= 19.0f) ? 4.5f : 6.5f;
    const RectF minus_r{bounds_.x + 2.0f, bounds_.y + 2.0f, btn_w, std::max(8.0f, bounds_.h - 4.0f)};
    const RectF plus_r{bounds_.right() - btn_w - 2.0f, bounds_.y + 2.0f, btn_w, std::max(8.0f, bounds_.h - 4.0f)};
    dl.drawRoundedRect(minus_r, theme.radius.xs,
                       hovered_btn_ == 0 ? theme.color.bg.surface_hover : theme.color.bg.surface_elevated,
                       theme.color.border.subtle, 1.0f);
    dl.drawSvgIcon(minus_r.inset(Insets::all(icon_pad)), "minus",
                   hovered_btn_ == 0 ? theme.color.accent.primary : theme.color.text.primary);
    dl.drawRoundedRect(plus_r, theme.radius.xs,
                       hovered_btn_ == 1 ? theme.color.bg.surface_hover : theme.color.bg.surface_elevated,
                       theme.color.border.subtle, 1.0f);
    dl.drawSvgIcon(plus_r.inset(Insets::all(icon_pad)), "plus",
                   hovered_btn_ == 1 ? theme.color.accent.primary : theme.color.text.primary);

    const double shown = value_ * display_scale_;
    std::string val_str;
    if (decimals_ > 0) {
        char buf[48]{};
        std::snprintf(buf, sizeof(buf), "%.*f", decimals_, shown);
        val_str = buf;
    } else {
        val_str = std::to_string(static_cast<long long>(std::llround(shown)));
    }
    val_str += suffix_;

    const RectF center_r{minus_r.right() + 3.0f, bounds_.y,
                         std::max(8.0f, plus_r.x - minus_r.right() - 6.0f), bounds_.h};
    dl.pushClip(center_r);
    const float font_sz = (bounds_.w < 108.0f) ? theme.typography.size_xs : theme.typography.size_sm;
    if (!label_.empty() && center_r.w >= 34.0f) {
        const float lbl_w = std::min(center_r.w * 0.48f,
                                     measureInputTextWidth(ctx_, label_, FontFamilyKind::UiSans, 10.5f, 500) + 4.0f);
        dl.drawText({center_r.x + 2.0f, center_r.y, lbl_w, center_r.h}, label_,
                    theme.color.text.muted, 10.0f, FontFamilyKind::UiSans, 600,
                    TextAlignH::Left, TextAlignV::Middle);
        dl.drawText({center_r.x + lbl_w + 2.0f, center_r.y, std::max(8.0f, center_r.w - lbl_w - 4.0f), center_r.h},
                    val_str, theme.color.text.primary, font_sz, FontFamilyKind::DisplayMono, 600,
                    TextAlignH::Right, TextAlignV::Middle);
    } else {
        dl.drawText(center_r, val_str, theme.color.text.primary, font_sz,
                    FontFamilyKind::DisplayMono, 600, TextAlignH::Center, TextAlignV::Middle);
    }
    dl.popClip();
}

// 66. Slider
Slider::Slider(ApplicationContext* ctx) : RangeControl(ctx) {
    setRange(0.0, 100.0);
    setValue(67.0, false);
    style().height = 28.0f;
}

RectF Slider::trackRect() const noexcept {
    float x0 = bounds_.x + 8.0f;
    float x1 = bounds_.right() - 8.0f;
    if (!label_.empty() && bounds_.w >= 170.0f) {
        x0 += 68.0f;
    }
    if (show_value_ && bounds_.w >= 110.0f) {
        x1 -= 58.0f;
    }
    const float w = std::max(16.0f, x1 - x0);
    return {x0, bounds_.y, w, bounds_.h};
}

void Slider::onPointerEvent(PointerEvent& ev) {
    RangeControl::onPointerEvent(ev);
    if (!enabled_ || read_only_) return;
    auto updateFromX = [&](float x) {
        const RectF tr = trackRect();
        const float u = std::clamp((x - tr.x) / std::max(1.0f, tr.w), 0.0f, 1.0f);
        setNormalized(u, true);
    };
    if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        if (ev.click_count >= 2) {
            resetToDefault(true);
            ev.consume();
            return;
        }
        dragging_ = true;
        onDragStart.emit(value_);
        updateFromX(ev.pos.x);
        ev.consume();
    } else if (ev.kind == PointerEventKind::Move && dragging_) {
        fine_adjusting_ = hasMod(ev.mods, KeyMod::Shift);
        updateFromX(ev.pos.x);
        ev.consume();
    } else if (ev.kind == PointerEventKind::Up && dragging_) {
        dragging_ = false;
        fine_adjusting_ = false;
        onDragEnd.emit(value_);
        onValueCommitted.emit(value_);
        ev.consume();
    }
}

void Slider::onRender(DrawList& dl, const ThemeTokens& theme) {
    const RectF tr = trackRect();
    const float ty = bounds_.center().y - 2.5f;
    const float norm = static_cast<float>(normalized());

    if (!label_.empty() && bounds_.w >= 170.0f) {
        const RectF lr{bounds_.x + 2.0f, bounds_.y, 64.0f, bounds_.h};
        const std::string el = elideInputTextTail(ctx_, label_, lr.w, FontFamilyKind::UiSans, theme.typography.size_xs, 500);
        dl.drawText(lr, el, theme.color.text.secondary, theme.typography.size_xs, FontFamilyKind::UiSans, 500,
                    TextAlignH::Left, TextAlignV::Middle);
    }

    dl.drawRoundedRect({tr.x, ty, tr.w, 5.0f}, 2.5f, theme.color.bg.surface_subtle);
    dl.drawRoundedRect({tr.x, ty, tr.w * norm, 5.0f}, 2.5f, theme.color.accent.primary);
    const Vec2F knob{tr.x + tr.w * norm, bounds_.center().y};
    if (hovered_ || dragging_) {
        dl.drawCircle(knob, 11.0f, theme.color.accent.primary.withAlpha(0.22f));
    }
    dl.drawCircle(knob, 6.0f, theme.color.accent.primary, Color::white(), 1.5f);

    if (show_value_ && bounds_.w >= 110.0f) {
        int dec = decimals_;
        if (dec < 0) {
            if (step_ >= 0.99) dec = 0;
            else if (step_ >= 0.05 || (max_value_ - min_value_) >= 20.0) dec = 1;
            else dec = 2;
        }
        char buf[48]{};
        std::snprintf(buf, sizeof(buf), "%.*f", dec, value_);
        std::string readout = std::string(buf) + suffix_;
        const RectF vr{tr.right() + 6.0f, bounds_.y, std::max(10.0f, bounds_.right() - tr.right() - 6.0f), bounds_.h};
        dl.pushClip(vr);
        dl.drawText(vr, readout, theme.color.text.secondary, theme.typography.size_xs,
                    FontFamilyKind::DisplayMono, 500, TextAlignH::Right, TextAlignV::Middle);
        dl.popClip();
    }
}

// 67. Knob (Unified Flat Architectural Default — ZERO 3D Metallic Gradients or Drop Shadows!)
Knob::Knob(std::string label, KnobStyle style_k, ApplicationContext* ctx)
    : RangeControl(ctx), label_(std::move(label)), knob_style_(style_k) {
    setRange(0.0, 100.0);
    setDefaultValue(50.0);
    setValue(65.0, false);
    style().width = 96.0f;
    style().height = 118.0f;
    accessible_label_ = label_;
}

void Knob::bindParam(ParamSyncStore* store, ParamId id) {
    binding_ = ParamSyncBinding{store, id, 0};
    syncFromParamStore();
}

void Knob::syncFromParamStore() {
    if (!binding_ || !binding_->store) return;
    float ext_val = 0.0f;
    if (binding_->store->pollExternalUpdate(binding_->id, binding_->last_seen_external_rev, ext_val)) {
        // CRITICAL: emit_signal = false prevents UI <-> App feedback loop!
        setNormalized(ext_val, false);
    }
}

void Knob::onPointerEvent(PointerEvent& ev) {
    RangeControl::onPointerEvent(ev);
    if (!enabled_ || read_only_) return;
    if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Right) {
        onContextMenuRequested.emit(ev.pos);
        ev.consume();
        return;
    }
    if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        if (ev.click_count >= 2 && double_click_resets_) {
            resetToDefault(true);
            if (binding_ && binding_->store) binding_->store->setFromUI(binding_->id, static_cast<float>(normalized()));
            ev.consume();
            return;
        }
        dragging_ = true;
        drag_start_y_ = ev.pos.y;
        drag_start_norm_ = normalized();
        if (binding_ && binding_->store) binding_->store->beginGesture(binding_->id);
        onDragStart.emit(value_);
        ev.consume();
    } else if (ev.kind == PointerEventKind::Move && dragging_) {
        fine_adjusting_ = hasMod(ev.mods, KeyMod::Shift);
        const float sens = fine_adjusting_ ? (180.0f / fine_drag_multiplier_) : 180.0f;
        const double delta = static_cast<double>(drag_start_y_ - ev.pos.y) / sens;
        setNormalized(drag_start_norm_ + delta, true);
        if (binding_ && binding_->store) binding_->store->setFromUI(binding_->id, static_cast<float>(normalized()));
        ev.consume();
    } else if (ev.kind == PointerEventKind::Up && dragging_) {
        dragging_ = false;
        fine_adjusting_ = false;
        if (binding_ && binding_->store) binding_->store->endGesture(binding_->id);
        onDragEnd.emit(value_);
        onValueCommitted.emit(value_);
        ev.consume();
    }
}

void Knob::onRender(DrawList& dl, const ThemeTokens& theme) {
    dl.pushClip(bounds_);
    const bool has_label = !label_.empty();
    const bool draw_val = show_value_ && (bounds_.h >= 66.0f || !has_label);
    const float footer_h = (has_label ? 14.0f : 0.0f) + (draw_val ? 13.0f : 0.0f);
    const float dial_area_h = std::max(28.0f, bounds_.h - footer_h - 4.0f);
    const float max_r_w = std::max(12.0f, (bounds_.w - 10.0f) * 0.5f);
    const float max_r_h = std::max(12.0f, (dial_area_h - 6.0f) * 0.5f);
    const float outer_r = std::clamp(std::min(max_r_w, max_r_h), 12.0f, 34.0f);
    const float cap_r = std::max(8.0f, outer_r * 0.735f);
    const Vec2F ctr{bounds_.center().x, bounds_.y + 3.0f + dial_area_h * 0.5f};
    const float norm = static_cast<float>(normalized());

    if (knob_style_ == KnobStyle::ArcWithValue) {
        dl.drawCircle(ctr, outer_r, hovered_ || dragging_ ? theme.color.bg.surface_hover : theme.color.bg.surface_subtle);
        dl.drawArc(ctr, outer_r, 3.2f, 135.0f, 270.0f, theme.color.music.knob_arc_track);
        dl.drawArc(ctr, outer_r, 3.2f, 135.0f, 270.0f * norm,
                   hovered_ || dragging_ ? theme.color.accent.primary_hover : theme.color.music.knob_arc_fill);
        dl.drawText({ctr.x - outer_r, ctr.y - 10.0f, outer_r * 2.0f, 20.0f},
                    std::to_string(static_cast<int>(std::round(value_))),
                    theme.color.text.primary, std::clamp(outer_r * 0.48f, 10.0f, 16.0f),
                    FontFamilyKind::DisplayMono, 700, TextAlignH::Center, TextAlignV::Middle);
    } else {
        if (knob_style_ == KnobStyle::FlatTicks) {
            constexpr int kTicks = 13;
            for (int i = 0; i < kTicks; ++i) {
                const float frac = static_cast<float>(i) / (kTicks - 1);
                const float deg = 135.0f + frac * 270.0f;
                const float rad = deg * (3.14159265f / 180.0f);
                const bool lit = bipolar_ ? ((norm >= 0.5f) ? (frac >= 0.5f && frac <= norm)
                                                            : (frac <= 0.5f && frac >= norm))
                                          : (frac <= norm);
                const Color tc = (i == 6 && bipolar_) ? theme.color.text.primary
                                 : (lit ? theme.color.music.knob_arc_fill : theme.color.border.subtle);
                dl.drawLine({ctr.x + std::cos(rad) * (outer_r - 2.0f), ctr.y + std::sin(rad) * (outer_r - 2.0f)},
                            {ctr.x + std::cos(rad) * (outer_r + 3.0f), ctr.y + std::sin(rad) * (outer_r + 3.0f)},
                            1.5f, tc);
            }
        } else {
            dl.drawArc(ctr, outer_r, 2.8f, 135.0f, 270.0f, theme.color.music.knob_arc_track);
            if (bipolar_) {
                const float s = (norm >= 0.5f) ? 270.0f : (135.0f + 270.0f * norm);
                const float sw = std::abs(norm - 0.5f) * 270.0f;
                dl.drawArc(ctr, outer_r, 2.8f, s, sw, theme.color.music.knob_arc_fill);
            } else {
                dl.drawArc(ctr, outer_r, 2.8f, 135.0f, 270.0f * norm, theme.color.music.knob_arc_fill);
            }
            if (std::abs(modulation_offset_) > 0.005f) {
                const float ms = 135.0f + 270.0f * std::min(norm, std::clamp(norm + modulation_offset_, 0.0f, 1.0f));
                dl.drawArc(ctr, outer_r + 4.0f, 1.5f, ms, std::abs(modulation_offset_) * 270.0f,
                           theme.color.accent.secondary);
            }
        }

        // Pure flat architectural cap with responsive hover & drag states!
        const bool active = dragging_ || fine_adjusting_ || focus_visible_;
        const Color cap_bg = active ? theme.color.bg.surface_selected
                                    : (hovered_ ? theme.color.bg.surface_hover : theme.color.bg.surface_elevated);
        const Color cap_bdr = active ? theme.color.accent.primary
                                     : (hovered_ ? theme.color.border.strong : theme.color.border.def);
        dl.drawCircle(ctr, cap_r, cap_bg, cap_bdr, (active || hovered_) ? 1.3f : 1.0f);

        const float ang = (135.0f + 270.0f * norm) * (3.14159265f / 180.0f);
        const float ptr_in = std::max(3.0f, cap_r * 0.34f);
        const float ptr_out = std::max(ptr_in + 2.0f, cap_r - 3.0f);
        dl.drawLine({ctr.x + std::cos(ang) * ptr_in, ctr.y + std::sin(ang) * ptr_in},
                    {ctr.x + std::cos(ang) * ptr_out, ctr.y + std::sin(ang) * ptr_out},
                    1.8f, (bipolar_ || active) ? theme.color.accent.primary : theme.color.music.knob_pointer);
    }

    if (modulation_count_ > 0) {
        const Vec2F dot{ctr.x + outer_r - 3.0f, ctr.y - outer_r + 5.0f};
        dl.drawCircle(dot, 5.5f, theme.color.accent.secondary, theme.color.bg.surface, 1.2f);
        dl.drawText({dot.x - 5.5f, dot.y - 5.5f, 11.0f, 11.0f}, std::to_string(modulation_count_),
                    theme.color.accent.on_primary, 8.0f, FontFamilyKind::DisplayMono, 700,
                    TextAlignH::Center, TextAlignV::Middle);
    }

    float text_y = bounds_.y + dial_area_h + 2.0f;
    if (has_label) {
        const float lbl_sz = (bounds_.h < 84.0f) ? 10.0f : 11.5f;
        const std::string el = elideInputTextTail(ctx_, label_, std::max(8.0f, bounds_.w - 2.0f),
                                                  FontFamilyKind::UiSans, lbl_sz, 500);
        dl.drawText({bounds_.x, text_y, bounds_.w, 14.0f}, el,
                    theme.color.text.primary, lbl_sz, FontFamilyKind::UiSans, 500, TextAlignH::Center);
        text_y += 14.0f;
    }
    if (draw_val) {
        int dec = decimals_;
        if (dec < 0) {
            dec = (step_ >= 0.99 || std::abs(value_) >= 100.0) ? 0 : 1;
        }
        char buf[48]{};
        std::snprintf(buf, sizeof(buf), "%.*f", dec, value_);
        std::string vstr = buf;
        if (!unit_.empty()) {
            vstr.push_back(' ');
            vstr.append(unit_);
        }
        const float val_sz = (bounds_.h < 84.0f) ? 9.5f : 10.0f;
        dl.drawText({bounds_.x, text_y, bounds_.w, 13.0f}, vstr,
                    theme.color.text.muted, val_sz, FontFamilyKind::DisplayMono, 400, TextAlignH::Center);
    }
    dl.popClip();
}

// 68. CurveEditor (Renamed from Matrix2DControl)
CurveEditor::CurveEditor(ApplicationContext* ctx) : InteractivePlotCanvas(ctx) {}

void CurveEditor::onPointerEvent(PointerEvent& ev) {
    InteractivePlotCanvas::onPointerEvent(ev);
    if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        dragging_pt_ = -1;
        for (size_t i = 0; i < points_.size(); ++i) {
            const Vec2F sp = dataToScreen({points_[i].x, points_[i].y});
            const float dx = ev.pos.x - sp.x, dy = ev.pos.y - sp.y;
            if (dx * dx + dy * dy <= 144.0f) { dragging_pt_ = static_cast<int32_t>(i); ev.consume(); return; }
        }
    } else if (ev.kind == PointerEventKind::Move) {
        if (dragging_pt_ >= 0) {
            auto d = screenToData(ev.pos);
            auto& pt = points_[static_cast<size_t>(dragging_pt_)];
            pt.y = std::clamp(d.y, 0.0, 1.0);
            if (dragging_pt_ > 0 && static_cast<size_t>(dragging_pt_ + 1) < points_.size()) {
                pt.x = std::clamp(d.x, points_[dragging_pt_ - 1].x + 0.02, points_[dragging_pt_ + 1].x - 0.02);
            }
            onValueChanged.emit(points_);
            markVisualDirty();
            ev.consume();
        } else {
            int32_t next_hov = -1;
            for (size_t i = 0; i < points_.size(); ++i) {
                const Vec2F sp = dataToScreen({points_[i].x, points_[i].y});
                const float dx = ev.pos.x - sp.x, dy = ev.pos.y - sp.y;
                if (dx * dx + dy * dy <= 144.0f) { next_hov = static_cast<int32_t>(i); break; }
            }
            if (hovered_pt_ != next_hov) { hovered_pt_ = next_hov; markVisualDirty(); }
        }
    } else if (ev.kind == PointerEventKind::Leave) {
        if (hovered_pt_ != -1) { hovered_pt_ = -1; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Up) {
        dragging_pt_ = -1;
        markVisualDirty();
    }
}

void CurveEditor::onRender(DrawList& dl, const ThemeTokens& theme) {
    InteractivePlotCanvas::onRender(dl, theme);
    for (size_t i = 0; i + 1 < points_.size(); ++i) {
        const Vec2F p0 = dataToScreen({points_[i].x, points_[i].y});
        const Vec2F p3 = dataToScreen({points_[i + 1].x, points_[i + 1].y});
        const float mid_x = (p0.x + p3.x) * 0.5f;
        dl.drawBezier(p0, {mid_x, p0.y}, {mid_x, p3.y}, p3, 2.2f, theme.color.music.curve_primary);
    }
    for (size_t i = 0; i < points_.size(); ++i) {
        const Vec2F sp = dataToScreen({points_[i].x, points_[i].y});
        const bool hi = (static_cast<int32_t>(i) == hovered_pt_ || static_cast<int32_t>(i) == dragging_pt_);
        if (hi) dl.drawCircle(sp, 11.0f, theme.color.accent.primary.withAlpha(0.24f));
        dl.drawCircle(sp, hi ? 6.2f : 5.0f, theme.color.accent.primary, Color::white(), 1.5f);
    }
}

// 69. ColorPicker
static Color hsvToColor(float h_deg, float s, float v) noexcept {
    const float h = std::fmod(std::max(0.0f, h_deg), 360.0f) / 60.0f;
    const float c = v * s;
    const float x = c * (1.0f - std::abs(std::fmod(h, 2.0f) - 1.0f));
    const float m = v - c;
    float r = 0, g = 0, b = 0;
    if (h < 1) { r = c; g = x; }
    else if (h < 2) { r = x; g = c; }
    else if (h < 3) { g = c; b = x; }
    else if (h < 4) { g = x; b = c; }
    else if (h < 5) { r = x; b = c; }
    else { r = c; b = x; }
    return {r + m, g + m, b + m, 1.0f};
}

static void colorToHsv(Color col, float& h_deg, float& s, float& v) noexcept {
    const float mx = std::max({col.r, col.g, col.b});
    const float mn = std::min({col.r, col.g, col.b});
    const float d = mx - mn;
    v = mx;
    s = (mx > 1e-5f) ? (d / mx) : 0.0f;
    if (d < 1e-5f) return;
    if (mx == col.r) h_deg = 60.0f * std::fmod(((col.g - col.b) / d) + 6.0f, 6.0f);
    else if (mx == col.g) h_deg = 60.0f * (((col.b - col.r) / d) + 2.0f);
    else h_deg = 60.0f * (((col.r - col.g) / d) + 4.0f);
}

ColorPicker::ColorPicker(ApplicationContext* ctx) : Picker(ctx) {
    style().height = 176.0f;
    if (ctx) {
        const auto& t = ctx->tokens();
        color_ = t.color.accent.primary;
        colorToHsv(color_, hue_deg_, sat_, val_);
        swatches_.assign(t.color.music.curve_band_palette.begin(), t.color.music.curve_band_palette.end());
    } else {
        const auto t = ThemeManager::buildPreset(ThemePreset::DarkStudio);
        color_ = t.color.accent.primary;
        colorToHsv(color_, hue_deg_, sat_, val_);
        swatches_.assign(t.color.music.curve_band_palette.begin(), t.color.music.curve_band_palette.end());
    }
}

void ColorPicker::setColor(Color c, bool emit_signal) {
    color_ = c;
    has_explicit_color_ = true;
    colorToHsv(color_, hue_deg_, sat_, val_);
    markVisualDirty();
    if (emit_signal) onValueChanged.emit(color_);
}

void ColorPicker::onPointerEvent(PointerEvent& ev) {
    Picker::onPointerEvent(ev);
    const RectF sv{bounds_.x, bounds_.y, bounds_.w, std::max(40.0f, bounds_.h - 54.0f)};
    const RectF hue{bounds_.x, sv.bottom() + 8.0f, bounds_.w, 12.0f};
    const float sy = bounds_.bottom() - 26.0f;

    auto applySv = [&](Vec2F p) {
        sat_ = std::clamp((p.x - sv.x) / std::max(1.0f, sv.w), 0.0f, 1.0f);
        val_ = std::clamp(1.0f - (p.y - sv.y) / std::max(1.0f, sv.h), 0.0f, 1.0f);
        color_ = hsvToColor(hue_deg_, sat_, val_);
        markVisualDirty();
        onValueChanged.emit(color_);
    };
    auto applyHue = [&](Vec2F p) {
        hue_deg_ = std::clamp((p.x - hue.x) / std::max(1.0f, hue.w), 0.0f, 0.999f) * 360.0f;
        color_ = hsvToColor(hue_deg_, sat_, val_);
        markVisualDirty();
        onValueChanged.emit(color_);
    };

    if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        if (sv.contains(ev.pos)) { dragging_zone_ = 1; applySv(ev.pos); ev.consume(); return; }
        if (hue.expanded(4.0f).contains(ev.pos)) { dragging_zone_ = 2; applyHue(ev.pos); ev.consume(); return; }
        for (size_t i = 0; i < swatches_.size(); ++i) {
            const Vec2F sc{bounds_.x + 14.0f + static_cast<float>(i) * 28.0f, sy + 10.0f};
            const float dx = ev.pos.x - sc.x, dy = ev.pos.y - sc.y;
            if (dx * dx + dy * dy <= 144.0f) {
                setColor(swatches_[i], true);
                ev.consume();
                return;
            }
        }
    } else if (ev.kind == PointerEventKind::Move) {
        if (dragging_zone_ == 1) { applySv(ev.pos); ev.consume(); return; }
        if (dragging_zone_ == 2) { applyHue(ev.pos); ev.consume(); return; }
        int32_t hov = -1;
        for (size_t i = 0; i < swatches_.size(); ++i) {
            const Vec2F sc{bounds_.x + 14.0f + static_cast<float>(i) * 28.0f, sy + 10.0f};
            const float dx = ev.pos.x - sc.x, dy = ev.pos.y - sc.y;
            if (dx * dx + dy * dy <= 144.0f) { hov = static_cast<int32_t>(i); break; }
        }
        if (hovered_swatch_ != hov) { hovered_swatch_ = hov; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Leave) {
        if (hovered_swatch_ != -1) { hovered_swatch_ = -1; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Up) {
        dragging_zone_ = 0;
    }
}

void ColorPicker::onRender(DrawList& dl, const ThemeTokens& theme) {
    const RectF sv{bounds_.x, bounds_.y, bounds_.w, std::max(40.0f, bounds_.h - 54.0f)};
    const float rad = theme.radius.sm;
    dl.drawColorPickerPlane(sv, 0, hue_deg_, color_, rad);
    dl.drawRoundedRect(sv, rad, Color::transparent(), theme.color.border.subtle, 1.0f);
    // Clean SV indicator ring inside SV square
    const Vec2F sv_pt{sv.x + sat_ * sv.w, sv.y + (1.0f - val_) * sv.h};
    dl.drawCircle(sv_pt, 5.5f, color_, Color::white(), 1.5f);

    const RectF hue{bounds_.x, sv.bottom() + 8.0f, bounds_.w, 12.0f};
    dl.drawColorPickerPlane(hue, 1, hue_deg_, color_, 6.0f);
    const Vec2F hue_pt{hue.x + (hue_deg_ / 360.0f) * hue.w, hue.center().y};
    dl.drawCircle(hue_pt, 6.5f, hsvToColor(hue_deg_, 1.0f, 1.0f), Color::white(), 1.5f);

    const float sy = bounds_.bottom() - 26.0f;
    for (size_t i = 0; i < swatches_.size(); ++i) {
        const Vec2F sc{bounds_.x + 14.0f + static_cast<float>(i) * 28.0f, sy + 10.0f};
        const bool sel = (swatches_[i] == color_);
        const bool hov = (static_cast<int32_t>(i) == hovered_swatch_);
        dl.drawCircle(sc, hov ? 10.0f : 9.0f, swatches_[i]);
        if (sel) dl.drawCircle(sc, 12.5f, Color::transparent(), color_, 1.5f);
        else if (hov) dl.drawCircle(sc, 12.5f, Color::transparent(), theme.color.border.strong, 1.2f);
    }
    dl.drawText({bounds_.right() - 82.0f, sy, 80.0f, 20.0f}, color_.toHex(),
                theme.color.text.primary, 10.5f, FontFamilyKind::DisplayMono, 600, TextAlignH::Right);
}

// 70. DatePicker (with EXIF YYYY:MM:DD HH:MM:SS validator!)
DatePicker::DatePicker(bool exif_mode, ApplicationContext* ctx) : Picker(ctx), exif_mode_(exif_mode) {
    style().height = 32.0f;
}

bool DatePicker::validateExifDate(std::string_view s) noexcept {
    if (s.size() < 10) return false;
    auto isDigit = [](char c) { return c >= '0' && c <= '9'; };
    if (!isDigit(s[0]) || !isDigit(s[1]) || !isDigit(s[2]) || !isDigit(s[3]) || s[4] != ':' ||
        !isDigit(s[5]) || !isDigit(s[6]) || s[7] != ':' || !isDigit(s[8]) || !isDigit(s[9])) {
        return false;
    }
    const int month = (s[5] - '0') * 10 + (s[6] - '0');
    const int day   = (s[8] - '0') * 10 + (s[9] - '0');
    return month >= 1 && month <= 12 && day >= 1 && day <= 31;
}

void DatePicker::setDateString(std::string s) {
    date_str_ = std::move(s);
    if (exif_mode_ && !validateExifDate(date_str_)) {
        setValidation(ValidationState::Error, "Formato EXIF inválido (esperado YYYY:MM:DD)");
    } else {
        setValidation(ValidationState::Valid, "");
    }
    onValueCommitted.emit(date_str_);
}

void DatePicker::onRender(DrawList& dl, const ThemeTokens& theme) {
    const bool err = (validation_state_ == ValidationState::Error);
    dl.drawRoundedRect(bounds_, theme.radius.sm, theme.color.bg.input,
                       err ? theme.color.status.danger : theme.color.border.def, err ? 1.5f : 1.0f);
    dl.drawText({bounds_.x + 10.0f, bounds_.y, bounds_.w - 20.0f, bounds_.h}, date_str_,
                theme.color.text.primary, theme.typography.size_sm, FontFamilyKind::DisplayMono);
}

// 71-73: CalendarPicker (Interactive 7x6 Monthly Grid), WheelPicker, WheelDatePicker
CalendarPicker::CalendarPicker(ApplicationContext* ctx) : Picker(ctx) {
    style().width = 276.0f;
    style().height = 258.0f;
}

int CalendarPicker::daysInMonth(int year, int month) noexcept {
    static constexpr int kDays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (month < 1 || month > 12) return 30;
    if (month == 2) {
        const bool leap = (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0);
        return leap ? 29 : 28;
    }
    return kDays[month - 1];
}

int CalendarPicker::weekdayOf(int year, int month, int day) noexcept {
    // Sakamoto's algorithm: 0=Sunday .. 6=Saturday
    static constexpr int kT[12] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
    int y = year;
    if (month < 3) --y;
    return (y + y / 4 - y / 100 + y / 400 + kT[std::clamp(month, 1, 12) - 1] + day) % 7;
}

void CalendarPicker::setYearMonthDay(int y, int m, int d, bool emit_signal) {
    m = std::clamp(m, 1, 12);
    d = std::clamp(d, 1, daysInMonth(y, m));
    sel_year_ = y;
    sel_month_ = m;
    sel_day_ = d;
    view_year_ = y;
    view_month_ = m;
    markVisualDirty();
    if (emit_signal) onDateSelected.emit(sel_year_, sel_month_, sel_day_);
}

void CalendarPicker::setViewMonth(int y, int m) {
    view_year_ = y;
    view_month_ = std::clamp(m, 1, 12);
    markVisualDirty();
    onMonthNavigated.emit(view_year_, view_month_);
}

void CalendarPicker::prevMonth() {
    if (view_month_ == 1) { --view_year_; view_month_ = 12; }
    else --view_month_;
    markVisualDirty();
    onMonthNavigated.emit(view_year_, view_month_);
}

void CalendarPicker::nextMonth() {
    if (view_month_ == 12) { ++view_year_; view_month_ = 1; }
    else ++view_month_;
    markVisualDirty();
    onMonthNavigated.emit(view_year_, view_month_);
}

void CalendarPicker::selectToday(bool emit_signal) {
    const auto now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm tm_val{};
#if defined(_WIN32)
    localtime_s(&tm_val, &now);
#else
    localtime_r(&now, &tm_val);
#endif
    setYearMonthDay(tm_val.tm_year + 1900, tm_val.tm_mon + 1, tm_val.tm_mday, emit_signal);
}

std::vector<CalendarPicker::CellDate> CalendarPicker::buildCells() const {
    std::vector<CellDate> cells;
    cells.reserve(42);
    const int first_wd = weekdayOf(view_year_, view_month_, 1);
    const int dim = daysInMonth(view_year_, view_month_);
    int prev_y = view_year_, prev_m = view_month_ - 1;
    if (prev_m < 1) { prev_m = 12; --prev_y; }
    const int prev_dim = daysInMonth(prev_y, prev_m);
    int next_y = view_year_, next_m = view_month_ + 1;
    if (next_m > 12) { next_m = 1; ++next_y; }

    for (int i = 0; i < 42; ++i) {
        const int day_num = i - first_wd + 1;
        if (day_num < 1) {
            cells.push_back({prev_y, prev_m, prev_dim + day_num, false});
        } else if (day_num > dim) {
            cells.push_back({next_y, next_m, day_num - dim, false});
        } else {
            cells.push_back({view_year_, view_month_, day_num, true});
        }
    }
    return cells;
}

void CalendarPicker::onPointerEvent(PointerEvent& ev) {
    Picker::onPointerEvent(ev);
    if (!enabled_) return;

    const RectF prev_r{bounds_.x + 8.0f, bounds_.y + 8.0f, 26.0f, 24.0f};
    const RectF next_r{bounds_.right() - 34.0f, bounds_.y + 8.0f, 26.0f, 24.0f};
    const RectF today_r{bounds_.x + 10.0f, bounds_.bottom() - 30.0f, bounds_.w - 20.0f, 22.0f};
    const float grid_x = bounds_.x + 10.0f;
    const float grid_y = bounds_.y + 56.0f;
    const float cell_w = std::max(16.0f, (bounds_.w - 20.0f) / 7.0f);
    const float cell_h = std::max(18.0f, (bounds_.h - 92.0f) / 6.0f);

    auto hitCell = [&](Vec2F p) -> int {
        if (p.x < grid_x || p.y < grid_y || p.x >= grid_x + cell_w * 7.0f || p.y >= grid_y + cell_h * 6.0f) {
            return -1;
        }
        const int c = static_cast<int>((p.x - grid_x) / cell_w);
        const int r = static_cast<int>((p.y - grid_y) / cell_h);
        return r * 7 + c;
    };

    if (ev.kind == PointerEventKind::Move) {
        int nav = -1;
        if (prev_r.contains(ev.pos)) nav = 0;
        else if (next_r.contains(ev.pos)) nav = 1;
        else if (today_r.contains(ev.pos)) nav = 2;
        const int cell = hitCell(ev.pos);
        if (hovered_nav_ != nav || hovered_cell_ != cell) {
            hovered_nav_ = nav;
            hovered_cell_ = cell;
            markVisualDirty();
        }
    } else if (ev.kind == PointerEventKind::Leave) {
        if (hovered_nav_ != -1 || hovered_cell_ != -1) {
            hovered_nav_ = -1;
            hovered_cell_ = -1;
            markVisualDirty();
        }
    } else if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        if (prev_r.contains(ev.pos)) { prevMonth(); ev.consume(); return; }
        if (next_r.contains(ev.pos)) { nextMonth(); ev.consume(); return; }
        if (today_r.contains(ev.pos)) { selectToday(true); ev.consume(); return; }
        const int idx = hitCell(ev.pos);
        if (idx >= 0 && idx < 42) {
            const auto cells = buildCells();
            const auto& cd = cells[static_cast<size_t>(idx)];
            setYearMonthDay(cd.y, cd.m, cd.d, true);
            ev.consume();
        }
    }
}

void CalendarPicker::onRender(DrawList& dl, const ThemeTokens& theme) {
    static constexpr const char* kMonthsEn[12] = {
        "Jan", "Feb", "Mar", "Apr", "May", "Jun",
        "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"
    };
    static constexpr const char* kMonthsPt[12] = {
        "Jan", "Fev", "Mar", "Abr", "Mai", "Jun",
        "Jul", "Ago", "Set", "Out", "Nov", "Dez"
    };
    static constexpr const char* kDaysEn[7] = {"S", "M", "T", "W", "T", "F", "S"};
    static constexpr const char* kDaysPt[7] = {"D", "S", "T", "Q", "Q", "S", "S"};

    const bool is_pt = (ctx_ && ctx_->i18n().locale().rfind("pt", 0) == 0);
    const char* const* kMonths = is_pt ? kMonthsPt : kMonthsEn;
    const char* const* kDays = is_pt ? kDaysPt : kDaysEn;
    const char* today_lbl = is_pt ? "Hoje" : "Today";

    dl.drawRoundedRect(bounds_, theme.radius.md, theme.color.bg.surface_elevated, theme.color.border.def, 1.0f);

    const RectF prev_r{bounds_.x + 8.0f, bounds_.y + 8.0f, 26.0f, 24.0f};
    const RectF next_r{bounds_.right() - 34.0f, bounds_.y + 8.0f, 26.0f, 24.0f};
    if (hovered_nav_ == 0) dl.drawRoundedRect(prev_r, theme.radius.xs, theme.color.bg.surface_hover);
    if (hovered_nav_ == 1) dl.drawRoundedRect(next_r, theme.radius.xs, theme.color.bg.surface_hover);
    dl.drawSvgIcon(prev_r.inset(Insets::all(6.0f)), "chevron_left", theme.color.text.primary);
    dl.drawSvgIcon(next_r.inset(Insets::all(6.0f)), "chevron_right", theme.color.text.primary);

    const std::string title = std::string(kMonths[std::clamp(view_month_, 1, 12) - 1]) + " " + std::to_string(view_year_);
    dl.drawText({bounds_.x + 36.0f, bounds_.y + 8.0f, bounds_.w - 72.0f, 24.0f}, title,
                theme.color.text.primary, theme.typography.size_sm, FontFamilyKind::UiSans,
                theme.typography.weight_semibold, TextAlignH::Center, TextAlignV::Middle);

    const float grid_x = bounds_.x + 10.0f;
    const float cell_w = std::max(16.0f, (bounds_.w - 20.0f) / 7.0f);
    for (int d = 0; d < 7; ++d) {
        dl.drawText({grid_x + d * cell_w, bounds_.y + 36.0f, cell_w, 18.0f}, kDays[d],
                    theme.color.text.muted, 10.0f, FontFamilyKind::UiSans, 600,
                    TextAlignH::Center, TextAlignV::Middle);
    }

    const float grid_y = bounds_.y + 56.0f;
    const float cell_h = std::max(18.0f, (bounds_.h - 92.0f) / 6.0f);
    const auto cells = buildCells();
    for (int i = 0; i < 42; ++i) {
        const auto& cd = cells[static_cast<size_t>(i)];
        const int r = i / 7;
        const int c = i % 7;
        const RectF cr{grid_x + c * cell_w, grid_y + r * cell_h, cell_w, cell_h};
        const bool sel = (cd.y == sel_year_ && cd.m == sel_month_ && cd.d == sel_day_);
        const bool hov = (!sel && i == hovered_cell_);
        const float rad = std::min(cr.w, cr.h) * 0.44f;
        if (sel) {
            dl.drawCircle(cr.center(), rad, theme.color.accent.primary);
        } else if (hov) {
            dl.drawCircle(cr.center(), rad, theme.color.bg.surface_hover);
        }
        const Color col = sel ? theme.color.accent.on_primary
                              : (cd.in_month ? theme.color.text.primary : theme.color.text.muted.withAlpha(0.45f));
        dl.drawText(cr, std::to_string(cd.d), col, theme.typography.size_xs, FontFamilyKind::DisplayMono,
                    sel ? 700 : 400, TextAlignH::Center, TextAlignV::Middle);
    }

    const RectF today_r{bounds_.x + 10.0f, bounds_.bottom() - 30.0f, bounds_.w - 20.0f, 22.0f};
    dl.drawRoundedRect(today_r, theme.radius.xs,
                       hovered_nav_ == 2 ? theme.color.bg.surface_hover : theme.color.bg.surface_subtle,
                       theme.color.border.subtle, 1.0f);
    dl.drawText(today_r, today_lbl, theme.color.text.primary, theme.typography.size_xs,
                FontFamilyKind::UiSans, 500, TextAlignH::Center, TextAlignV::Middle);
}

void WheelPicker::onRender(DrawList& dl, const ThemeTokens& theme) {
    dl.drawRoundedRect(bounds_, theme.radius.sm, theme.color.bg.input, theme.color.border.subtle, 1.0f);
    if (selected_ < items_.size()) {
        dl.drawText(bounds_, items_[selected_], theme.color.text.primary, theme.typography.size_sm,
                    FontFamilyKind::UiSans, 600, TextAlignH::Center, TextAlignV::Middle);
    }
}

// 74. TagInput (Chips)
TagInput::TagInput(ApplicationContext* ctx) : InputControl(ctx) { style().height = 36.0f; }

void TagInput::addTag(std::string tag) {
    if (tag.empty()) return;
    tags_.push_back(std::move(tag));
    markVisualDirty();
    onTagsChanged.emit(tags_);
}

void TagInput::removeTag(size_t idx) {
    if (idx >= tags_.size()) return;
    tags_.erase(tags_.begin() + static_cast<ptrdiff_t>(idx));
    markVisualDirty();
    onTagsChanged.emit(tags_);
}

void TagInput::onPointerEvent(PointerEvent& ev) {
    InputControl::onPointerEvent(ev);
    if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        float x = bounds_.x + 6.0f;
        for (size_t i = 0; i < tags_.size(); ++i) {
            const float cw = static_cast<float>(tags_[i].size()) * 7.2f + 28.0f;
            if (ev.pos.x >= x + cw - 18.0f && ev.pos.x <= x + cw) {
                removeTag(i);
                ev.consume();
                return;
            }
            x += cw + 6.0f;
        }
    }
}

void TagInput::onRender(DrawList& dl, const ThemeTokens& theme) {
    dl.drawRoundedRect(bounds_, theme.radius.sm, theme.color.bg.input,
                       hovered_ ? theme.color.border.strong : theme.color.border.def, 1.0f);
    float x = bounds_.x + 6.0f;
    for (const auto& tag : tags_) {
        const float cw = static_cast<float>(tag.size()) * 7.2f + 28.0f;
        if (x + cw > bounds_.right() - 8.0f) break;
        const RectF chip{x, bounds_.y + 6.0f, cw, bounds_.h - 12.0f};
        dl.drawRoundedRect(chip, chip.h * 0.5f, theme.color.bg.surface_selected, theme.color.accent.primary, 1.0f);
        dl.drawText({chip.x + 10.0f, chip.y, cw - 22.0f, chip.h}, tag, theme.color.text.primary, 11.5f);
        dl.drawSvgIcon({chip.right() - 15.0f, chip.center().y - 4.0f, 8.0f, 8.0f}, "close", theme.color.text.secondary);
        x += cw + 6.0f;
    }
    if (x + 80.0f < bounds_.right()) {
        dl.drawText({x + 6.0f, bounds_.y, bounds_.right() - x - 12.0f, bounds_.h}, placeholder_,
                    theme.color.text.muted, 11.5f);
    }
}

// 75. PathPicker & 76. RenamePatternEditor
PathPicker::PathPicker(std::string path, ApplicationContext* ctx)
    : InputControl(ctx), path_(std::move(path)) {
    style().height = 32.0f;
}

void PathPicker::setPath(std::string p, bool emit_signal) {
    if (path_ == p) return;
    path_ = std::move(p);
    markVisualDirty();
    if (emit_signal) onPathChanged.emit(path_);
}

void PathPicker::onPointerEvent(PointerEvent& ev) {
    InputControl::onPointerEvent(ev);
    if (!enabled_) return;
    const RectF btn{bounds_.right() - 80.0f, bounds_.y + 3.0f, 77.0f, bounds_.h - 6.0f};
    if (ev.kind == PointerEventKind::Move) {
        const bool h = btn.contains(ev.pos);
        if (browse_hovered_ != h) { browse_hovered_ = h; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Leave) {
        if (browse_hovered_) { browse_hovered_ = false; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        if (btn.contains(ev.pos)) {
            onBrowseRequested.emit();
            ev.consume();
        }
    }
}

void PathPicker::onRender(DrawList& dl, const ThemeTokens& theme) {
    dl.drawRoundedRect(bounds_, theme.radius.sm, theme.color.bg.input,
                       hovered_ ? theme.color.border.strong : theme.color.border.def, 1.0f);
    const RectF txt_r{bounds_.x + 10.0f, bounds_.y, std::max(10.0f, bounds_.w - 94.0f), bounds_.h};
    dl.pushClip(txt_r);
    const bool empty = path_.empty();
    dl.drawText(txt_r, empty ? placeholder_ : path_,
                empty ? theme.color.text.muted : theme.color.text.primary,
                11.5f, FontFamilyKind::DisplayMono);
    dl.popClip();
    const RectF btn{bounds_.right() - 80.0f, bounds_.y + 3.0f, 77.0f, bounds_.h - 6.0f};
    dl.drawRoundedRect(btn, theme.radius.xs,
                       browse_hovered_ ? theme.color.bg.surface_hover : theme.color.bg.surface_elevated,
                       theme.color.border.subtle, 1.0f);
    dl.drawText(btn, button_label_, theme.color.text.primary, 11.5f, FontFamilyKind::UiSans, 500, TextAlignH::Center);
}

RenamePatternEditor::RenamePatternEditor(std::string pattern, ApplicationContext* ctx)
    : InputControl(ctx), pattern_(std::move(pattern)) {
    style().height = 52.0f;
}

std::string RenamePatternEditor::previewExample() const {
    return "20261120_0001.CR3";
}

void RenamePatternEditor::onRender(DrawList& dl, const ThemeTokens& theme) {
    dl.drawRoundedRect({bounds_.x, bounds_.y, bounds_.w, 30.0f}, theme.radius.sm,
                       theme.color.bg.input, theme.color.border.def, 1.0f);
    dl.drawText({bounds_.x + 10.0f, bounds_.y, bounds_.w - 20.0f, 30.0f}, pattern_,
                theme.color.accent.primary, 11.5f, FontFamilyKind::DisplayMono);
    dl.drawText({bounds_.x + 4.0f, bounds_.y + 32.0f, bounds_.w - 8.0f, 18.0f},
                "Preview: " + previewExample(), theme.color.text.muted, 10.5f, FontFamilyKind::DisplayMono);
}

} // namespace gauderio::ui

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
    const float text_w = measureLayoutTextWidth(ctx_, label_, FontFamilyKind::UiSans, typ.size_sm, weight);
    const float icon_w = leading_icon_.empty() ? 0.0f : 20.0f;
    const float desired_w = std::ceil(text_w + icon_w + 22.0f);
    const bool inRow = parent_ && (parent_->style().direction == FlexDirection::Row ||
                                  parent_->style().direction == FlexDirection::RowReverse);
    const bool nonStretchCol = parent_ &&
        (parent_->style().direction == FlexDirection::Column ||
         parent_->style().direction == FlexDirection::ColumnReverse) &&
        parent_->style().align_items != AlignItems::Stretch;
    if (inRow) {
        YGNodeStyleSetFlexBasis(yg_node_, std::max(style_.min_width, desired_w));
    } else if (nonStretchCol) {
        YGNodeStyleSetWidth(yg_node_, std::max(style_.min_width, desired_w));
    }
    YGNodeStyleSetMinWidth(yg_node_, std::min(std::max(style_.min_width, desired_w), 96.0f));
}

void Button::onPointerEvent(PointerEvent& ev) {
    const bool was_hovered = hovered_;
    Control::onPointerEvent(ev);
    if (hovered_ != was_hovered) {
        const float target = hovered_ ? 1.0f : 0.0f;
        if (ctx_) {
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

void Button::resolveButtonColors(const ThemeTokens& theme, Color& bg, Color& fg,
                                 Color& bdr, float& bw) const noexcept {
    bg = theme.color.bg.surface_elevated;
    fg = theme.color.text.primary;
    bdr = theme.color.border.def;
    bw = 1.0f;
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
}

void Button::drawButtonFrame(DrawList& dl, const ThemeTokens& theme, RectF rect, CornerRadii radii) const {
    Color bg{}, fg{}, bdr{};
    float bw = 1.0f;
    resolveButtonColors(theme, bg, fg, bdr, bw);
    if (focus_visible_) {
        dl.drawRoundedRect(rect.expanded(3.0f), theme.radius.sm + 2.0f, Color::transparent(),
                           theme.color.border.focus, 2.0f);
    }
    dl.drawRoundedRect(rect, radii, bg, bdr, bw);
}

void Button::onRender(DrawList& dl, const ThemeTokens& theme) {
    Color bg{}, fg{}, bdr{};
    float bw = 1.0f;
    resolveButtonColors(theme, bg, fg, bdr, bw);
    drawButtonFrame(dl, theme, bounds_, CornerRadii::all(theme.radius.sm));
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
            const std::string elided = elideLayoutTextTail(ctx_, label_, max_text_w,
                                                          FontFamilyKind::UiSans, theme.typography.size_sm, weight);
            const float text_w = std::min(max_text_w,
                                          measureLayoutTextWidth(ctx_, elided, FontFamilyKind::UiSans,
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
        const std::string elided = elideLayoutTextTail(ctx_, label_, std::max(0.0f, bounds_.w - 12.0f),
                                                      FontFamilyKind::UiSans, theme.typography.size_sm, weight);
        dl.drawText(bounds_, elided, fg, theme.typography.size_sm, FontFamilyKind::UiSans, weight,
                    TextAlignH::Center, TextAlignV::Middle);
    }
}

} // namespace gauderio::ui

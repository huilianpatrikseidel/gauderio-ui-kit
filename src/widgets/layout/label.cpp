#include "guik/widgets/layout/layout_widgets.hpp"
#include "guik/core/application.hpp"
#include "guik/core/slot_strip.hpp"
#include "guik/core/text_layout.hpp"
#include "guik/render/offscreen_renderer.hpp"
#include "layout_internal.hpp"

#include <SDL3/SDL_clipboard.h>
#include <SDL3/SDL_scancode.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <iomanip>
#include <nlohmann/json.hpp>
#include <sstream>

namespace gauderio::ui {

using namespace detail;

// 2. Label / RichText
Label::Label(std::string text, ApplicationContext* ctx) : Widget(ctx), text_(std::move(text)) {
    style().height = 20.0f;
}

void Label::setWordWrap(bool wrap) {
    word_wrap_ = wrap;
    if (wrap && std::abs(style_.height - 20.0f) < 1e-4f) {
        style_.height = -1.0f;
    } else if (!wrap && style_.height < 0.0f) {
        style_.height = 20.0f;
    }
    markLayoutDirty();
    markVisualDirty();
}

void Label::resolveTypography(float& eff_size, int& eff_weight, FontFamilyKind& eff_fam,
                              Color* role_col, const ThemeTokens* theme) const noexcept {
    if (!role_.has_value()) return;
    const TypographyTokens& typ = theme ? theme->typography
                                        : (ctx_ ? ctx_->tokens().typography : TypographyTokens{});
    switch (*role_) {
        case TextRole::Body:
            if (!custom_font_size_) eff_size = typ.size_sm;
            if (!custom_font_weight_) eff_weight = typ.weight_regular;
            if (!custom_family_) eff_fam = FontFamilyKind::UiSans;
            if (role_col && theme) *role_col = muted_ ? theme->color.text.muted : theme->color.text.primary;
            break;
        case TextRole::Title:
            if (!custom_font_size_) eff_size = typ.size_lg;
            if (!custom_font_weight_) eff_weight = typ.weight_semibold;
            if (!custom_family_) eff_fam = FontFamilyKind::UiSans;
            if (role_col && theme) *role_col = theme->color.text.primary;
            break;
        case TextRole::SectionTitle:
            if (!custom_font_size_) eff_size = typ.size_md;
            if (!custom_font_weight_) eff_weight = typ.weight_semibold;
            if (!custom_family_) eff_fam = FontFamilyKind::UiSans;
            if (role_col && theme) *role_col = theme->color.text.primary;
            break;
        case TextRole::FieldLabel:
            if (!custom_font_size_) eff_size = typ.size_sm;
            if (!custom_font_weight_) eff_weight = typ.weight_medium;
            if (!custom_family_) eff_fam = FontFamilyKind::UiSans;
            if (role_col && theme) *role_col = theme->color.text.secondary;
            break;
        case TextRole::Caption:
            if (!custom_font_size_) eff_size = typ.size_xs;
            if (!custom_font_weight_) eff_weight = typ.weight_regular;
            if (!custom_family_) eff_fam = FontFamilyKind::UiSans;
            if (role_col && theme) *role_col = theme->color.text.muted;
            break;
        case TextRole::MonoValue:
            if (!custom_font_size_) eff_size = typ.size_xs;
            if (!custom_font_weight_) eff_weight = typ.weight_medium;
            if (!custom_family_) eff_fam = FontFamilyKind::DisplayMono;
            if (role_col && theme) *role_col = muted_ ? theme->color.text.muted : theme->color.text.primary;
            break;
    }
}

YGSize Label::yogaMeasure(YGNodeConstRef node, float width, YGMeasureMode widthMode,
                          float height, YGMeasureMode heightMode) {
    const auto* self = static_cast<const Label*>(YGNodeGetContext(node));
    if (!self) return {0.0f, 0.0f};
    float eff_size = self->font_size_;
    int eff_weight = self->font_weight_;
    FontFamilyKind eff_fam = self->family_;
    self->resolveTypography(eff_size, eff_weight, eff_fam, nullptr, nullptr);

    const float avail_w = (widthMode == YGMeasureModeUndefined || !std::isfinite(width))
        ? 100000.0f
        : std::max(20.0f, width);
    const auto lines = wrapTextLines(self->ctx_, self->text_, avail_w,
                                     self->word_wrap_, eff_fam, eff_size, eff_weight);
    const size_t nlines = std::max<size_t>(1, lines.size());
    float max_line_w = 0.0f;
    for (const auto& ln : lines) {
        max_line_w = std::max(max_line_w, measureLayoutTextWidth(self->ctx_, ln, eff_fam, eff_size, eff_weight));
    }
    float out_w = std::ceil(max_line_w) + 2.0f;
    if (widthMode == YGMeasureModeExactly) out_w = width;
    else if (widthMode == YGMeasureModeAtMost) out_w = std::min(out_w, width);

    const float line_h = eff_size * 1.38f;
    float out_h = std::ceil(static_cast<float>(nlines) * line_h + 2.0f);
    if (heightMode == YGMeasureModeExactly) out_h = height;
    else if (heightMode == YGMeasureModeAtMost) out_h = std::min(out_h, height);
    return {out_w, out_h};
}

void Label::applyStyleToYoga() {
    Widget::applyStyleToYoga();
    if (!yg_node_) return;

    const bool has_nl = text_.find('\n') != std::string::npos;
    if ((word_wrap_ || has_nl) && spans_.empty() && style_.height < 0.0f) {
        YGNodeSetContext(yg_node_, this);
        YGNodeSetMeasureFunc(yg_node_, &Label::yogaMeasure);
        YGNodeMarkDirty(yg_node_);
        return;
    }

    if (YGNodeHasMeasureFunc(yg_node_)) {
        YGNodeSetMeasureFunc(yg_node_, nullptr);
    }
    if (word_wrap_ || !spans_.empty() || text_.empty()) return;
    if (style_.width >= 0.0f || style_.min_width >= 0.0f || style_.flex_grow > 0.0f) return;

    float eff_size = font_size_;
    int eff_weight = font_weight_;
    FontFamilyKind eff_fam = family_;
    resolveTypography(eff_size, eff_weight, eff_fam, nullptr, nullptr);

    const float w = std::ceil(measureLayoutTextWidth(ctx_, text_, eff_fam, eff_size, eff_weight)) + 4.0f;
    const bool default_single_line_h = std::abs(style_.height - 20.0f) < 1e-4f;
    if ((style_.height < 0.0f || default_single_line_h) && eff_size > 14.5f) {
        YGNodeStyleSetHeight(yg_node_, std::ceil(eff_size * 1.4f));
    }
    const bool inRow = parent_ && (parent_->style().direction == FlexDirection::Row ||
                                  parent_->style().direction == FlexDirection::RowReverse);
    const bool nonStretchCol = parent_ &&
        (parent_->style().direction == FlexDirection::Column ||
         parent_->style().direction == FlexDirection::ColumnReverse) &&
        parent_->style().align_items != AlignItems::Stretch;
    if (inRow) {
        YGNodeStyleSetFlexBasis(yg_node_, w);
    } else if (nonStretchCol) {
        YGNodeStyleSetWidth(yg_node_, w);
    }
}

void Label::onRender(DrawList& dl, const ThemeTokens& theme) {
    float eff_size = font_size_;
    int eff_weight = font_weight_;
    FontFamilyKind eff_fam = family_;
    Color role_col = muted_ ? theme.color.text.muted : theme.color.text.primary;
    resolveTypography(eff_size, eff_weight, eff_fam, &role_col, &theme);

    if (!spans_.empty()) {
        float x = bounds_.x;
        for (const auto& sp : spans_) {
            const Color c = sp.color.value_or(color_.value_or(role_col));
            dl.drawText({x, bounds_.y, std::max(0.0f, bounds_.right() - x), bounds_.h}, sp.text, c,
                        eff_size, sp.family, sp.weight, TextAlignH::Left, align_v_);
            x += static_cast<float>(sp.text.size()) * (eff_size * 0.56f) + 4.0f;
        }
        return;
    }
    const Color col = color_.value_or(role_col);
    const bool has_nl = text_.find('\n') != std::string::npos;
    if (!word_wrap_ && !has_nl) {
        dl.drawText(bounds_, text_, col, eff_size, eff_fam, eff_weight, align_h_, align_v_);
        return;
    }

    const auto lines = wrapTextLines(ctx_, text_, bounds_.w, word_wrap_, eff_fam, eff_size, eff_weight);
    const float line_h = eff_size * 1.38f;
    const float total_h = static_cast<float>(lines.size()) * line_h;
    float y = bounds_.y;
    if (align_v_ == TextAlignV::Middle && bounds_.h > total_h) {
        y = bounds_.y + (bounds_.h - total_h) * 0.5f;
    } else if (align_v_ == TextAlignV::Bottom && bounds_.h > total_h) {
        y = bounds_.bottom() - total_h;
    }
    for (const auto& ln : lines) {
        if (y > bounds_.bottom() + line_h) break;
        dl.drawText({bounds_.x, y, bounds_.w, line_h}, ln, col, eff_size, eff_fam, eff_weight,
                    align_h_, TextAlignV::Top);
        y += line_h;
    }
}

} // namespace gauderio::ui

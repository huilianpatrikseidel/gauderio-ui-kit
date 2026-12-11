#include "guik/widgets/layout/layout_widgets.hpp"
#include "guik/core/application.hpp"
#include "guik/render/offscreen_renderer.hpp"

#include <SDL3/SDL_clipboard.h>
#include <SDL3/SDL_scancode.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <iomanip>
#include <nlohmann/json.hpp>
#include <sstream>

namespace gauderio::ui {

namespace {

float measureLayoutTextWidth(ApplicationContext* ctx, std::string_view text, FontFamilyKind fam,
                             float size_px, int weight) {
    if (text.empty()) return 0.0f;
    if (ctx && ctx->renderer()) {
        const auto m = ctx->renderer()->measureText(text, fam, size_px, weight);
        if (m.x > 0.5f) return m.x;
    }
    return static_cast<float>(text.size()) * (size_px * (fam == FontFamilyKind::DisplayMono ? 0.60f : 0.54f));
}

size_t utf8PrevCharBoundary(std::string_view s, size_t pos) noexcept {
    if (pos == 0) return 0;
    size_t p = std::min(pos, s.size());
    --p;
    while (p > 0 && (static_cast<uint8_t>(s[p]) & 0xC0u) == 0x80u) {
        --p;
    }
    return p;
}

size_t utf8NextCharBoundary(std::string_view s, size_t pos) noexcept {
    if (pos >= s.size()) return s.size();
    size_t p = pos + 1;
    while (p < s.size() && (static_cast<uint8_t>(s[p]) & 0xC0u) == 0x80u) {
        ++p;
    }
    return p;
}

std::string elideLayoutTextTail(ApplicationContext* ctx, std::string_view text, float max_w,
                                FontFamilyKind fam, float size_px, int weight = 400) {
    if (text.empty() || max_w <= 4.0f) return {};
    if (measureLayoutTextWidth(ctx, text, fam, size_px, weight) <= max_w) {
        return std::string(text);
    }
    const float dots_w = measureLayoutTextWidth(ctx, "...", fam, size_px, weight);
    const float target_w = std::max(0.0f, max_w - dots_w);
    size_t cut = text.size();
    while (cut > 0) {
        cut = utf8PrevCharBoundary(text, cut);
        if (measureLayoutTextWidth(ctx, text.substr(0, cut), fam, size_px, weight) <= target_w) {
            break;
        }
    }
    return std::string(text.substr(0, cut)) + "...";
}

std::string elideLayoutTextMiddle(ApplicationContext* ctx, std::string_view text, float max_w,
                                  FontFamilyKind fam, float size_px, int weight = 400) {
    if (text.empty() || max_w <= 4.0f) return {};
    if (measureLayoutTextWidth(ctx, text, fam, size_px, weight) <= max_w) {
        return std::string(text);
    }
    const float dots_w = measureLayoutTextWidth(ctx, "...", fam, size_px, weight);
    if (max_w <= dots_w + 8.0f) {
        return elideLayoutTextTail(ctx, text, max_w, fam, size_px, weight);
    }
    const float budget = max_w - dots_w;
    // Keep roughly 45% at the end (so extension like ".jpg" + suffix is preserved) and 55% at the start
    const float right_budget = budget * 0.45f;
    size_t right_start = text.size();
    while (right_start > 0) {
        const size_t prev = utf8PrevCharBoundary(text, right_start);
        if (measureLayoutTextWidth(ctx, text.substr(prev), fam, size_px, weight) > right_budget) {
            break;
        }
        right_start = prev;
    }
    const float right_w = measureLayoutTextWidth(ctx, text.substr(right_start), fam, size_px, weight);
    const float left_budget = std::max(0.0f, budget - right_w);
    size_t left_end = 0;
    while (left_end < right_start) {
        const size_t next = utf8NextCharBoundary(text, left_end);
        if (next > right_start ||
            measureLayoutTextWidth(ctx, text.substr(0, next), fam, size_px, weight) > left_budget) {
            break;
        }
        left_end = next;
    }
    if (left_end == 0 && right_start == text.size()) {
        return elideLayoutTextTail(ctx, text, max_w, fam, size_px, weight);
    }
    return std::string(text.substr(0, left_end)) + "..." + std::string(text.substr(right_start));
}

} // namespace

// 1. Container
void Container::onRender(DrawList& dl, const ThemeTokens& theme) {
    const float rad = radius_override_.value_or(0.0f);
    Color variant_fill = Color::transparent();
    Color variant_bdr = Color::transparent();
    switch (variant_) {
        case ContainerVariant::Transparent:
            break;
        case ContainerVariant::Surface:
            variant_fill = theme.color.bg.surface;
            variant_bdr = theme.color.border.subtle;
            break;
        case ContainerVariant::Elevated:
            variant_fill = theme.color.bg.surface_elevated;
            variant_bdr = theme.color.border.def;
            break;
        case ContainerVariant::Subtle:
            variant_fill = theme.color.bg.surface_subtle;
            variant_bdr = theme.color.border.subtle;
            break;
    }
    const Color fill = bg_.value_or(variant_fill);
    const Color bdr = border_.value_or(variant_bdr);
    if (fill.a > 0.0f || bdr.a > 0.0f) {
        dl.drawRoundedRect(bounds_, rad, fill, bdr, bdr.a > 0.0f ? border_w_ : 0.0f);
    }
}

// 2. Label / RichText
Label::Label(std::string text, ApplicationContext* ctx) : Widget(ctx), text_(std::move(text)) {
    style().height = 20.0f;
}

void Label::applyStyleToYoga() {
    Widget::applyStyleToYoga();
    if (!yg_node_ || word_wrap_ || !spans_.empty() || text_.empty()) return;
    if (style_.width >= 0.0f || style_.min_width >= 0.0f || style_.flex_grow > 0.0f) return;

    float eff_size = font_size_;
    int eff_weight = font_weight_;
    FontFamilyKind eff_fam = family_;
    if (role_.has_value()) {
        const auto& typ = ctx_ ? ctx_->tokens().typography : TypographyTokens{};
        switch (*role_) {
            case TextRole::Body:
                if (!custom_font_size_) eff_size = typ.size_sm;
                if (!custom_font_weight_) eff_weight = typ.weight_regular;
                if (!custom_family_) eff_fam = FontFamilyKind::UiSans;
                break;
            case TextRole::Title:
                if (!custom_font_size_) eff_size = typ.size_lg;
                if (!custom_font_weight_) eff_weight = typ.weight_semibold;
                if (!custom_family_) eff_fam = FontFamilyKind::UiSans;
                break;
            case TextRole::SectionTitle:
                if (!custom_font_size_) eff_size = typ.size_md;
                if (!custom_font_weight_) eff_weight = typ.weight_semibold;
                if (!custom_family_) eff_fam = FontFamilyKind::UiSans;
                break;
            case TextRole::FieldLabel:
                if (!custom_font_size_) eff_size = typ.size_sm;
                if (!custom_font_weight_) eff_weight = typ.weight_medium;
                if (!custom_family_) eff_fam = FontFamilyKind::UiSans;
                break;
            case TextRole::Caption:
                if (!custom_font_size_) eff_size = typ.size_xs;
                if (!custom_font_weight_) eff_weight = typ.weight_regular;
                if (!custom_family_) eff_fam = FontFamilyKind::UiSans;
                break;
            case TextRole::MonoValue:
                if (!custom_font_size_) eff_size = typ.size_xs;
                if (!custom_font_weight_) eff_weight = typ.weight_medium;
                if (!custom_family_) eff_fam = FontFamilyKind::DisplayMono;
                break;
        }
    }
    const float w = std::ceil(measureLayoutTextWidth(ctx_, text_, eff_fam, eff_size, eff_weight)) + 4.0f;
    if (style_.height < 0.0f && eff_size > 15.0f) {
        YGNodeStyleSetHeight(yg_node_, std::ceil(eff_size * 1.4f));
    }
    const bool inRow = parent_ && (parent_->style().direction == FlexDirection::Row ||
                                  parent_->style().direction == FlexDirection::RowReverse);
    if (inRow) {
        YGNodeStyleSetFlexBasis(yg_node_, w);
    }
}

void Label::onRender(DrawList& dl, const ThemeTokens& theme) {
    float eff_size = font_size_;
    int eff_weight = font_weight_;
    FontFamilyKind eff_fam = family_;
    Color role_col = muted_ ? theme.color.text.muted : theme.color.text.primary;

    if (role_.has_value()) {
        switch (*role_) {
            case TextRole::Body:
                if (!custom_font_size_) eff_size = theme.typography.size_sm;
                if (!custom_font_weight_) eff_weight = theme.typography.weight_regular;
                if (!custom_family_) eff_fam = FontFamilyKind::UiSans;
                role_col = muted_ ? theme.color.text.muted : theme.color.text.primary;
                break;
            case TextRole::Title:
                if (!custom_font_size_) eff_size = theme.typography.size_lg;
                if (!custom_font_weight_) eff_weight = theme.typography.weight_semibold;
                if (!custom_family_) eff_fam = FontFamilyKind::UiSans;
                role_col = theme.color.text.primary;
                break;
            case TextRole::SectionTitle:
                if (!custom_font_size_) eff_size = theme.typography.size_md;
                if (!custom_font_weight_) eff_weight = theme.typography.weight_semibold;
                if (!custom_family_) eff_fam = FontFamilyKind::UiSans;
                role_col = theme.color.text.primary;
                break;
            case TextRole::FieldLabel:
                if (!custom_font_size_) eff_size = theme.typography.size_sm;
                if (!custom_font_weight_) eff_weight = theme.typography.weight_medium;
                if (!custom_family_) eff_fam = FontFamilyKind::UiSans;
                role_col = theme.color.text.secondary;
                break;
            case TextRole::Caption:
                if (!custom_font_size_) eff_size = theme.typography.size_xs;
                if (!custom_font_weight_) eff_weight = theme.typography.weight_regular;
                if (!custom_family_) eff_fam = FontFamilyKind::UiSans;
                role_col = theme.color.text.muted;
                break;
            case TextRole::MonoValue:
                if (!custom_font_size_) eff_size = theme.typography.size_xs;
                if (!custom_font_weight_) eff_weight = theme.typography.weight_medium;
                if (!custom_family_) eff_fam = FontFamilyKind::DisplayMono;
                role_col = muted_ ? theme.color.text.muted : theme.color.text.primary;
                break;
        }
    }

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

    // Split paragraphs on '\n', and optionally word-wrap each paragraph to bounds_.w
    std::vector<std::string> lines;
    auto measureW = [&](std::string_view sv) -> float {
        if (ctx_ && ctx_->renderer() && !sv.empty()) {
            const auto m = ctx_->renderer()->measureText(sv, eff_fam, eff_size, eff_weight);
            if (m.x > 0.5f) return m.x;
        }
        return static_cast<float>(sv.size()) * (eff_size * 0.54f);
    };

    size_t start = 0;
    while (start <= text_.size()) {
        size_t nl = text_.find('\n', start);
        std::string para = (nl == std::string::npos) ? text_.substr(start) : text_.substr(start, nl - start);
        if (!word_wrap_ || bounds_.w <= 20.0f || measureW(para) <= bounds_.w) {
            lines.push_back(std::move(para));
        } else {
            std::istringstream iss(para);
            std::string word, cur;
            while (iss >> word) {
                std::string candidate = cur.empty() ? word : (cur + " " + word);
                if (!cur.empty() && measureW(candidate) > bounds_.w) {
                    lines.push_back(cur);
                    cur = word;
                } else {
                    cur = std::move(candidate);
                }
            }
            if (!cur.empty() || para.empty()) lines.push_back(std::move(cur));
        }
        if (nl == std::string::npos) break;
        start = nl + 1;
    }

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

// 2b. FormField
FormField::FormField(std::string label, FormFieldLayout layout, ApplicationContext* ctx)
    : Widget(ctx), layout_(layout) {
    if (layout_ == FormFieldLayout::Row) {
        style().direction = FlexDirection::Row;
        style().align_items = AlignItems::Center;
        setGap(SpacingToken::Sm);
    } else {
        style().direction = FlexDirection::Column;
        style().align_items = AlignItems::Stretch;
        setGap(SpacingToken::Xs);
    }

    label_ = emplaceChild<Label>(std::move(label), ctx);
    label_->setRole(TextRole::FieldLabel);
    if (layout_ == FormFieldLayout::Row) {
        label_->style().width = 112.0f;
        label_->style().flex_shrink = 0.0f;
    }

    control_host_ = emplaceChild<Widget>(ctx);
    control_host_->style().direction = FlexDirection::Row;
    control_host_->style().align_items = AlignItems::Center;
    control_host_->setGap(SpacingToken::Xs);
    if (layout_ == FormFieldLayout::Row) {
        control_host_->style().flex_grow = 1.0f;
    }
}

void FormField::setLabel(std::string label) {
    if (label_) label_->setText(std::move(label));
}

void FormField::setLabelWidth(float w_dp) {
    if (label_ && layout_ == FormFieldLayout::Row) {
        label_->style().width = std::max(32.0f, w_dp);
    }
}

// 3. Divider
Divider::Divider(bool vertical, ApplicationContext* ctx) : Widget(ctx), vertical_(vertical) {
    if (vertical_) style().width = 1.0f;
    else style().height = 1.0f;
}

void Divider::onRender(DrawList& dl, const ThemeTokens& theme) {
    if (vertical_) {
        dl.drawLine({bounds_.center().x, bounds_.y}, {bounds_.center().x, bounds_.bottom()},
                    1.0f, theme.color.border.subtle);
    } else {
        dl.drawLine({bounds_.x, bounds_.center().y}, {bounds_.right(), bounds_.center().y},
                    1.0f, theme.color.border.subtle);
        if (!label_.empty()) {
            dl.drawText(bounds_, label_, theme.color.text.muted, theme.typography.size_xs,
                        FontFamilyKind::UiSans, theme.typography.weight_medium,
                        TextAlignH::Center, TextAlignV::Middle);
        }
    }
}

// 4. Image
void Image::onRender(DrawList& dl, const ThemeTokens& theme) {
    if (texture_ != 0) {
        dl.drawImage(bounds_, texture_, radius_);
    } else {
        dl.drawRoundedRect(bounds_, radius_, theme.color.bg.surface_subtle, theme.color.border.subtle, 1.0f);
    }
}

// 5. Card (Respects global theme.effect.card_border_style — AccentSubtle by default!)
Card::Card(std::string title, ApplicationContext* ctx) : Container(ctx), title_(std::move(title)) {
    style().direction = FlexDirection::Column;
    style().padding = Insets{title_.empty() ? 12.0f : 32.0f, 14.0f, 14.0f, 14.0f};
    style().gap = 8.0f;
}

void Card::applyStyleToYoga() {
    Container::applyStyleToYoga();
    if (yg_node_ && !title_.empty()) {
        YGNodeStyleSetPadding(yg_node_, YGEdgeTop, std::max(style_.padding.top, 32.0f));
    }
}

void Card::onRender(DrawList& dl, const ThemeTokens& theme) {
    const CardBorderStyle bs = border_override_.value_or(theme.effect.card_border_style);
    Color bdr = theme.color.border.subtle;
    if (bs == CardBorderStyle::AccentSubtle) bdr = theme.color.border.accent_subtle;
    else if (bs == CardBorderStyle::AccentSolid) bdr = theme.color.border.accent;

    const Color fill = bg_.value_or(theme.color.bg.surface);
    const float rad = radius_override_.value_or(theme.radius.card);
    dl.drawRoundedRect(bounds_, rad, fill, bdr, 1.0f);

    if (!title_.empty()) {
        dl.drawText({bounds_.x + 14.0f, bounds_.y + 6.0f, bounds_.w - 28.0f, 20.0f}, title_,
                    theme.color.text.muted, theme.typography.size_xs, FontFamilyKind::UiSans,
                    theme.typography.weight_semibold, TextAlignH::Left, TextAlignV::Middle);
    }
}

// 6. Accordion
void Accordion::toggleSection(size_t idx) {
    if (idx >= sections_.size()) return;
    sections_[idx].expanded = !sections_[idx].expanded;
    markVisualDirty();
    onSectionToggled.emit(idx, sections_[idx].expanded);
}

void Accordion::onPointerEvent(PointerEvent& ev) {
    Control::onPointerEvent(ev);
    auto findIdx = [&](float py) -> int32_t {
        float y = bounds_.y;
        for (size_t i = 0; i < sections_.size(); ++i) {
            const float h = 30.0f;
            if (py >= y && py < y + h) return static_cast<int32_t>(i);
            y += h + (sections_[i].expanded ? 34.0f : 0.0f) + 4.0f;
        }
        return -1;
    };
    if (ev.kind == PointerEventKind::Move) {
        const int32_t nxt = findIdx(ev.pos.y);
        if (hovered_idx_ != nxt) { hovered_idx_ = nxt; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Leave) {
        if (hovered_idx_ != -1) { hovered_idx_ = -1; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        const int32_t idx = findIdx(ev.pos.y);
        if (idx >= 0) {
            toggleSection(static_cast<size_t>(idx));
            ev.consume();
        }
    }
}

void Accordion::onRender(DrawList& dl, const ThemeTokens& theme) {
    float y = bounds_.y;
    for (size_t i = 0; i < sections_.size(); ++i) {
        const auto& s = sections_[i];
        const RectF hdr{bounds_.x, y, bounds_.w, 30.0f};
        const bool hov = (static_cast<int32_t>(i) == hovered_idx_);
        dl.drawRoundedRect(hdr, theme.radius.sm,
                           hov ? theme.color.bg.surface_hover : theme.color.bg.surface_elevated,
                           hov ? theme.color.border.strong : theme.color.border.subtle, 1.0f);
        dl.drawText({hdr.x + 12.0f, hdr.y, hdr.w - 36.0f, hdr.h}, s.title,
                    theme.color.text.primary, theme.typography.size_sm, FontFamilyKind::UiSans,
                    theme.typography.weight_medium);
        dl.drawSvgIcon({hdr.right() - 24.0f, hdr.y + 7.0f, 16.0f, 16.0f},
                       s.expanded ? "chevron_up" : "chevron_down", theme.color.text.muted);
        y += 30.0f;
        if (s.expanded) {
            dl.drawRoundedRect({bounds_.x, y, bounds_.w, 34.0f}, theme.radius.xs, theme.color.bg.surface_subtle);
            dl.drawText({bounds_.x + 12.0f, y, bounds_.w - 24.0f, 34.0f}, s.summary_text,
                        theme.color.text.secondary, theme.typography.size_xs);
            y += 34.0f;
        }
        y += 4.0f;
    }
}

// 6b. CollapsibleSection
CollapsibleSection::CollapsibleSection(std::string title, std::string subtitle, bool expanded, ApplicationContext* ctx)
    : Widget(ctx), title_(std::move(title)), subtitle_(std::move(subtitle)), expanded_(expanded) {
    style().direction = FlexDirection::Column;
    style().padding = Insets{header_height_, 0.0f, 0.0f, 0.0f};
    style().flex_shrink = 0.0f;
    accessible_label_ = title_;

    content_ = emplaceChild<Container>(ctx);
    content_->style().direction = FlexDirection::Column;
    content_->style().padding = Insets{8.0f, 12.0f, 12.0f, 12.0f};
    content_->style().gap = 6.0f;
    content_->setVisible(expanded_);
}

RectF CollapsibleSection::headerRect() const noexcept {
    return {bounds_.x, bounds_.y, bounds_.w, header_height_};
}

void CollapsibleSection::setExpanded(bool expanded, bool emit_signal) {
    if (expanded_ == expanded) return;
    expanded_ = expanded;
    if (content_) content_->setVisible(expanded_);
    markLayoutDirty();
    markVisualDirty();
    if (emit_signal) onExpandedChanged.emit(expanded_);
}

void CollapsibleSection::onPointerEvent(PointerEvent& ev) {
    const RectF hdr = headerRect();
    if (ev.kind == PointerEventKind::Move) {
        const bool hov = hdr.contains(ev.pos);
        if (header_hovered_ != hov) {
            header_hovered_ = hov;
            markVisualDirty();
        }
    } else if (ev.kind == PointerEventKind::Leave) {
        if (header_hovered_) {
            header_hovered_ = false;
            markVisualDirty();
        }
    } else if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left && hdr.contains(ev.pos)) {
        toggle();
        ev.consume();
    }
}

void CollapsibleSection::onRender(DrawList& dl, const ThemeTokens& theme) {
    const RectF hdr = headerRect();
    const Color outer_bg = theme.color.bg.surface;
    const Color outer_bdr = expanded_ ? theme.color.border.accent_subtle : theme.color.border.subtle;
    dl.drawRoundedRect(bounds_, theme.radius.sm, outer_bg, outer_bdr, 1.0f);

    if (header_hovered_) {
        const CornerRadii hdr_rad = expanded_ ? CornerRadii::top(theme.radius.sm)
                                              : CornerRadii::all(theme.radius.sm);
        dl.drawRoundedRect(hdr, hdr_rad, theme.color.bg.surface_hover);
    }

    dl.drawSvgIcon({hdr.x + 10.0f, hdr.center().y - 6.0f, 12.0f, 12.0f},
                   expanded_ ? "chevron_down" : "chevron_right",
                   expanded_ ? theme.color.accent.primary : theme.color.text.muted);

    if (subtitle_.empty()) {
        dl.drawText({hdr.x + 28.0f, hdr.y, hdr.w - 38.0f, hdr.h}, title_,
                    theme.color.text.primary, theme.typography.size_sm, FontFamilyKind::UiSans,
                    theme.typography.weight_semibold, TextAlignH::Left, TextAlignV::Middle);
    } else {
        dl.drawText({hdr.x + 28.0f, hdr.y + 6.0f, hdr.w - 38.0f, 18.0f}, title_,
                    theme.color.text.primary, theme.typography.size_sm, FontFamilyKind::UiSans,
                    theme.typography.weight_semibold, TextAlignH::Left, TextAlignV::Middle);
        dl.drawText({hdr.x + 28.0f, hdr.y + 24.0f, hdr.w - 38.0f, 16.0f}, subtitle_,
                    theme.color.text.muted, theme.typography.size_xs, FontFamilyKind::UiSans,
                    theme.typography.weight_regular, TextAlignH::Left, TextAlignV::Middle);
    }

    if (expanded_) {
        dl.drawLine({hdr.x + 1.0f, hdr.bottom()}, {hdr.right() - 1.0f, hdr.bottom()},
                    1.0f, theme.color.border.subtle);
    }
}

// 7. Splitter
Splitter::Splitter(bool vertical, ApplicationContext* ctx) : Control(ctx), vertical_(vertical) {
    if (vertical_) style().height = 6.0f;
    else style().width = 6.0f;
}

void Splitter::onPointerEvent(PointerEvent& ev) {
    Control::onPointerEvent(ev);
    if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        dragging_ = true;
        ev.consume();
    } else if (ev.kind == PointerEventKind::Move && dragging_ && parent_) {
        const RectF pb = parent_->bounds();
        if (vertical_ && pb.h > 10.0f) {
            setRatio((ev.pos.y - pb.y) / pb.h);
        } else if (!vertical_ && pb.w > 10.0f) {
            setRatio((ev.pos.x - pb.x) / pb.w);
        }
        ev.consume();
    } else if (ev.kind == PointerEventKind::Up && dragging_) {
        dragging_ = false;
        markVisualDirty();
        ev.consume();
    }
}

void Splitter::onRender(DrawList& dl, const ThemeTokens& theme) {
    const Color col = (hovered_ || dragging_) ? theme.color.accent.primary : theme.color.border.subtle;
    if (vertical_) {
        dl.drawLine({bounds_.x, bounds_.center().y}, {bounds_.right(), bounds_.center().y},
                    (hovered_ || dragging_) ? 2.0f : 1.0f, col);
        const float gw = 38.0f;
        const RectF grip{bounds_.center().x - gw * 0.5f, bounds_.center().y - 1.5f, gw, 3.0f};
        dl.drawRoundedRect(grip, 1.5f, (hovered_ || dragging_) ? theme.color.accent.primary : theme.color.border.def);
    } else {
        dl.drawLine({bounds_.center().x, bounds_.y}, {bounds_.center().x, bounds_.bottom()},
                    (hovered_ || dragging_) ? 2.0f : 1.0f, col);
        const float gh = 38.0f;
        const RectF grip{bounds_.center().x - 1.5f, bounds_.center().y - gh * 0.5f, 3.0f, gh};
        dl.drawRoundedRect(grip, 1.5f, (hovered_ || dragging_) ? theme.color.accent.primary : theme.color.border.def);
    }
}

// 8. DockManager
std::string DockManager::serializeLayoutJson() const {
    nlohmann::json arr = nlohmann::json::array();
    for (const auto& p : panels_) {
        arr.push_back({{"id", p.id}, {"title", p.title}, {"zone", p.dock_zone}, {"visible", p.visible}});
    }
    return arr.dump(2);
}

void DockManager::onRender(DrawList& dl, const ThemeTokens& theme) {
    dl.drawRoundedRect(bounds_, theme.radius.sm, theme.color.bg.surface_subtle, theme.color.border.subtle, 1.0f);
    float x = bounds_.x + 6.0f;
    for (const auto& p : panels_) {
        if (!p.visible) continue;
        const float w = std::max(90.0f, (bounds_.w - 12.0f) / std::max<size_t>(1, panels_.size()) - 6.0f);
        const RectF r{x, bounds_.y + 6.0f, w, bounds_.h - 12.0f};
        dl.drawRoundedRect(r, theme.radius.sm, theme.color.bg.surface, theme.color.border.subtle, 1.0f);
        dl.drawText({r.x + 10.0f, r.y + 4.0f, r.w - 20.0f, 22.0f}, p.title,
                    theme.color.text.primary, theme.typography.size_xs, FontFamilyKind::UiSans,
                    theme.typography.weight_semibold);
        dl.drawLine({r.x, r.y + 26.0f}, {r.right(), r.y + 26.0f}, 1.0f, theme.color.border.subtle);
        x += w + 6.0f;
    }
}

// 9. Scrollbar
Scrollbar::Scrollbar(bool vertical, ApplicationContext* ctx) : RangeControl(ctx), vertical_(vertical) {
    if (vertical_) style().width = 10.0f;
    else style().height = 10.0f;
}

void Scrollbar::onRender(DrawList& dl, const ThemeTokens& theme) {
    dl.drawRoundedRect(bounds_, 4.0f, theme.color.bg.surface_subtle);
    const float n = static_cast<float>(normalized());
    if (vertical_) {
        const float th = std::max(20.0f, bounds_.h * thumb_frac_);
        const float ty = bounds_.y + n * (bounds_.h - th);
        dl.drawRoundedRect({bounds_.x + 2.0f, ty, bounds_.w - 4.0f, th}, 3.0f, theme.color.border.def);
    } else {
        const float tw = std::max(20.0f, bounds_.w * thumb_frac_);
        const float tx = bounds_.x + n * (bounds_.w - tw);
        dl.drawRoundedRect({tx, bounds_.y + 2.0f, tw, bounds_.h - 4.0f}, 3.0f, theme.color.border.def);
    }
}

// 10. StatusBar
StatusBar::StatusBar(ApplicationContext* ctx) : Widget(ctx) {
    style().height = 26.0f;
}

void StatusBar::onRender(DrawList& dl, const ThemeTokens& theme) {
    dl.drawRoundedRect(bounds_, 0.0f, theme.color.window.titlebar_bg);
    dl.drawLine({bounds_.x, bounds_.y}, {bounds_.right(), bounds_.y}, 1.0f, theme.color.border.subtle);
    dl.drawCircle({bounds_.x + 14.0f, bounds_.center().y}, 3.2f,
                  indicator_color_.value_or(theme.color.status.success));
    dl.drawText({bounds_.x + 24.0f, bounds_.y, bounds_.w * 0.55f, bounds_.h}, left_text_,
                theme.color.text.secondary, theme.typography.size_xs);
    dl.drawText({bounds_.x + bounds_.w * 0.45f, bounds_.y, bounds_.w * 0.55f - 14.0f, bounds_.h},
                right_text_, theme.color.text.muted, theme.typography.size_xs,
                FontFamilyKind::DisplayMono, 400, TextAlignH::Right, TextAlignV::Middle);
}

// 11. Toolbar
Toolbar::Toolbar(ApplicationContext* ctx) : Widget(ctx) {
    style().direction = FlexDirection::Row;
    style().align_items = AlignItems::Center;
    style().height = 38.0f;
    style().padding = Insets::symmetric(4.0f, 10.0f);
    style().gap = 8.0f;
}

void Toolbar::onRender(DrawList& dl, const ThemeTokens& theme) {
    dl.drawRoundedRect(bounds_, 0.0f, theme.color.bg.surface);
    dl.drawLine({bounds_.x, bounds_.bottom() - 1.0f}, {bounds_.right(), bounds_.bottom() - 1.0f},
                1.0f, theme.color.border.subtle);
}

// 12. TabBar (Transparent + 2dp Accent Line ONLY!)
TabBar::TabBar(ApplicationContext* ctx) : Control(ctx) {
    style().height = 34.0f;
}

void TabBar::setTabs(std::vector<std::string> labels) {
    tabs_ = std::move(labels);
    if (active_idx_ >= tabs_.size()) active_idx_ = 0;
    indicator_idx_ = static_cast<float>(active_idx_);
    markVisualDirty();
}

void TabBar::setActiveIndex(size_t idx, bool emit_signal) {
    if (idx >= tabs_.size() || idx == active_idx_) return;
    active_idx_ = idx;
    const float target = static_cast<float>(active_idx_);
    if (emit_signal && ctx_) {
        if (indicator_anim_id_ != 0) ctx_->animations().cancel(indicator_anim_id_);
        auto weak = weakSelf();
        indicator_anim_id_ = ctx_->animations().startSpring(
            indicator_idx_, target, ctx_->tokens().motion.spring_snappy,
            [weak](float v) {
                if (auto* self = static_cast<TabBar*>(weak.get())) {
                    self->indicator_idx_ = v;
                    self->markVisualDirty();
                }
            });
    } else {
        indicator_idx_ = target;
    }
    markVisualDirty();
    if (emit_signal) onSelectionChanged.emit(active_idx_);
}

void TabBar::onPointerEvent(PointerEvent& ev) {
    Control::onPointerEvent(ev);
    if (tabs_.empty() || bounds_.w <= 0.0f) return;
    const float w = bounds_.w / static_cast<float>(tabs_.size());
    const int32_t idx = static_cast<int32_t>((ev.pos.x - bounds_.x) / w);
    if (ev.kind == PointerEventKind::Move) hovered_idx_ = idx;
    else if (ev.kind == PointerEventKind::Leave) hovered_idx_ = -1;
    else if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        if (idx >= 0 && idx < static_cast<int32_t>(tabs_.size())) {
            setActiveIndex(static_cast<size_t>(idx), true);
            ev.consume();
        }
    }
}

void TabBar::onRender(DrawList& dl, const ThemeTokens& theme) {
    if (tabs_.empty()) return;
    dl.drawLine({bounds_.x, bounds_.bottom() - 1.0f}, {bounds_.right(), bounds_.bottom() - 1.0f},
                1.0f, theme.color.border.subtle);
    const float w = bounds_.w / static_cast<float>(tabs_.size());
    for (size_t i = 0; i < tabs_.size(); ++i) {
        const RectF r{bounds_.x + static_cast<float>(i) * w, bounds_.y, w, bounds_.h};
        const bool active = (i == active_idx_);
        const bool hov = (!active && static_cast<int32_t>(i) == hovered_idx_);
        dl.drawText(r, tabs_[i],
                    active ? theme.color.text.primary
                           : (hov ? theme.color.text.secondary : theme.color.text.muted),
                    theme.typography.size_sm, FontFamilyKind::UiSans,
                    active ? theme.typography.weight_semibold : theme.typography.weight_regular,
                    TextAlignH::Center, TextAlignV::Middle);
        if (!active && hov) {
            const float ly = (tab_style_ == TabStyle::TopLine) ? r.y : (r.bottom() - 2.0f);
            dl.drawRoundedRect({r.x + 12.0f, ly, std::max(8.0f, r.w - 24.0f), 2.0f}, 1.0f,
                               theme.color.border.strong.withAlpha(0.5f));
        }
    }
    // Smoothly gliding critically-damped spring 2dp Accent underline!
    const float ly = (tab_style_ == TabStyle::TopLine) ? bounds_.y : (bounds_.bottom() - 2.0f);
    const float lx = bounds_.x + indicator_idx_ * w + 8.0f;
    dl.drawRoundedRect({lx, ly, std::max(8.0f, w - 16.0f), 2.0f}, 1.0f, theme.color.accent.primary);
}

// 13. MenuBar
MenuBar::MenuBar(ApplicationContext* ctx) : Control(ctx) { style().height = 28.0f; }

void MenuBar::onPointerEvent(PointerEvent& ev) {
    Control::onPointerEvent(ev);
    if (titles_.empty()) return;
    const int32_t idx = static_cast<int32_t>((ev.pos.x - bounds_.x) / 64.0f);
    if (ev.kind == PointerEventKind::Move) hovered_ = idx;
    else if (ev.kind == PointerEventKind::Leave) hovered_ = -1;
    else if (ev.kind == PointerEventKind::Down && idx >= 0 && idx < static_cast<int32_t>(titles_.size())) {
        onMenuSelected.emit(static_cast<size_t>(idx), titles_[idx]);
        ev.consume();
    }
}

void MenuBar::onRender(DrawList& dl, const ThemeTokens& theme) {
    for (size_t i = 0; i < titles_.size(); ++i) {
        const RectF r{bounds_.x + static_cast<float>(i) * 64.0f, bounds_.y, 60.0f, bounds_.h};
        if (static_cast<int32_t>(i) == hovered_) dl.drawRoundedRect(r, theme.radius.xs, theme.color.bg.surface_hover);
        dl.drawText(r, titles_[i], theme.color.text.secondary, theme.typography.size_sm,
                    FontFamilyKind::UiSans, 400, TextAlignH::Center, TextAlignV::Middle);
    }
}

// 15. NavigationMenu
void NavigationMenu::setSelectedIndex(size_t idx, bool emit_signal) {
    if (idx >= items_.size()) return;
    selected_ = idx;
    markVisualDirty();
    if (emit_signal) onSelectionChanged.emit(selected_);
}

void NavigationMenu::onPointerEvent(PointerEvent& ev) {
    Control::onPointerEvent(ev);
    const int32_t idx = static_cast<int32_t>((ev.pos.y - bounds_.y) / 30.0f);
    if (ev.kind == PointerEventKind::Move) {
        const int32_t nxt = (idx >= 0 && idx < static_cast<int32_t>(items_.size())) ? idx : -1;
        if (hovered_idx_ != nxt) { hovered_idx_ = nxt; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Leave) {
        if (hovered_idx_ != -1) { hovered_idx_ = -1; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        if (idx >= 0 && idx < static_cast<int32_t>(items_.size())) {
            setSelectedIndex(static_cast<size_t>(idx), true);
            ev.consume();
        }
    }
}

void NavigationMenu::onRender(DrawList& dl, const ThemeTokens& theme) {
    for (size_t i = 0; i < items_.size(); ++i) {
        const RectF r{bounds_.x, bounds_.y + static_cast<float>(i) * 30.0f, bounds_.w, 28.0f};
        const bool sel = (i == selected_);
        const bool hov = (!sel && static_cast<int32_t>(i) == hovered_idx_);
        if (sel) {
            dl.drawRoundedRectWithAccentBar(r, CornerRadii::all(theme.radius.sm),
                                            theme.color.bg.surface_selected, theme.color.accent.primary, 2.0f);
        } else if (hov) {
            dl.drawRoundedRect(r, theme.radius.sm, theme.color.bg.surface_hover);
        }
        dl.drawText({r.x + 12.0f, r.y, r.w - 20.0f, r.h}, items_[i],
                    (sel || hov) ? theme.color.text.primary : theme.color.text.secondary,
                    theme.typography.size_sm, FontFamilyKind::UiSans,
                    sel ? theme.typography.weight_semibold : theme.typography.weight_regular);
    }
}

// 16. DrawerMenu & 17. Ribbon
void DrawerMenu::onRender(DrawList& dl, const ThemeTokens& theme) {
    if (!open_) return;
    dl.drawRoundedRect({bounds_.x, bounds_.y, 260.0f, bounds_.h}, 0.0f,
                       theme.color.bg.surface_elevated, theme.color.border.subtle, 1.0f);
    dl.drawText({bounds_.x + 16.0f, bounds_.y + 12.0f, 228.0f, 24.0f}, title_,
                theme.color.text.primary, theme.typography.size_md, FontFamilyKind::UiSans, 600);
}

void Ribbon::onRender(DrawList& dl, const ThemeTokens& theme) {
    dl.drawRoundedRect(bounds_, theme.radius.sm, theme.color.bg.surface, theme.color.border.subtle, 1.0f);
    float x = bounds_.x + 12.0f;
    for (const auto& t : tabs_) {
        dl.drawText({x, bounds_.y + 4.0f, 70.0f, 22.0f}, t, theme.color.text.secondary, theme.typography.size_xs);
        x += 76.0f;
    }
}

// 18-22: Breadcrumbs, Link, BackToTopButton, Carousel
void Breadcrumbs::onRender(DrawList& dl, const ThemeTokens& theme) {
    float x = bounds_.x;
    for (size_t i = 0; i < segments_.size(); ++i) {
        const bool last = (i + 1 == segments_.size());
        const float w = static_cast<float>(segments_[i].size()) * 7.2f + 10.0f;
        dl.drawText({x, bounds_.y, w, bounds_.h}, segments_[i],
                    last ? theme.color.text.primary : theme.color.text.muted,
                    theme.typography.size_sm, FontFamilyKind::UiSans, last ? 600 : 400);
        x += w;
        if (!last) {
            dl.drawText({x, bounds_.y, 14.0f, bounds_.h}, "/", theme.color.text.muted,
                        theme.typography.size_sm, FontFamilyKind::UiSans, 400, TextAlignH::Center);
            x += 14.0f;
        }
    }
}

Link::Link(std::string label, std::string href, ApplicationContext* ctx)
    : Control(ctx), label_(std::move(label)), href_(std::move(href)) {
    style().height = 22.0f;
}

void Link::onPointerEvent(PointerEvent& ev) {
    Control::onPointerEvent(ev);
    if (ev.kind == PointerEventKind::Up && ev.button == PointerButton::Left && enabled_) {
        onActivated.emit(href_);
        ev.consume();
    }
}

void Link::onRender(DrawList& dl, const ThemeTokens& theme) {
    dl.drawText(bounds_, label_, theme.color.accent.primary, theme.typography.size_sm);
    if (hovered_) {
        dl.drawLine({bounds_.x, bounds_.bottom() - 2.0f}, {bounds_.right(), bounds_.bottom() - 2.0f},
                    1.0f, theme.color.accent.primary);
    }
}

void BackToTopButton::onPointerEvent(PointerEvent& ev) {
    Control::onPointerEvent(ev);
    if (ev.kind == PointerEventKind::Up && ev.button == PointerButton::Left) { onClick.emit(); ev.consume(); }
}

void BackToTopButton::onRender(DrawList& dl, const ThemeTokens& theme) {
    dl.drawCircle(bounds_.center(), std::min(bounds_.w, bounds_.h) * 0.5f,
                  hovered_ ? theme.color.bg.surface_hover : theme.color.bg.surface_elevated,
                  hovered_ ? theme.color.accent.primary : theme.color.border.accent_subtle, 1.0f);
    dl.drawSvgIcon(bounds_.inset(Insets::all(8.0f)), "chevron_up", theme.color.text.primary);
}

void Carousel::onRender(DrawList& dl, const ThemeTokens& theme) {
    dl.drawRoundedRect(bounds_, theme.radius.md, theme.color.bg.surface_subtle, theme.color.border.subtle, 1.0f);
    if (!slides_.empty()) {
        dl.drawText(bounds_, slides_[current_], theme.color.text.primary, theme.typography.size_md,
                    FontFamilyKind::UiSans, 500, TextAlignH::Center, TextAlignV::Middle);
    }
}

// 23. DataTable / PropertyGrid (100k+ Virtualized Rows!)
DataTable::DataTable(ApplicationContext* ctx) : VirtualScrollView(ctx) {
    clip_children_ = true;
}

void DataTable::setRows(std::vector<TableRow> rows) {
    rows_ = std::move(rows);
    virtual_provider_ = nullptr;
    setUniformItemCount(rows_.size(), row_height_, 1);
    markVisualDirty();
}

void DataTable::setVirtualRowProvider(size_t total_rows, std::function<TableRow(size_t)> provider) {
    rows_.clear();
    virtual_provider_ = std::move(provider);
    setUniformItemCount(total_rows, row_height_, 1);
    markVisualDirty();
}

void DataTable::onPointerEvent(PointerEvent& ev) {
    if (ev.kind == PointerEventKind::Move) {
        const float rel_y = ev.pos.y - (bounds_.y + header_height_) + scroll_offset_.y;
        int64_t nxt = -1;
        if (ev.pos.y >= bounds_.y + header_height_ && rel_y >= 0.0f) {
            const size_t idx = static_cast<size_t>(rel_y / row_height_);
            if (idx < item_count_) nxt = static_cast<int64_t>(idx);
        }
        if (hovered_row_idx_ != nxt) { hovered_row_idx_ = nxt; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Leave) {
        if (hovered_row_idx_ != -1) { hovered_row_idx_ = -1; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        const float rel_y = ev.pos.y - (bounds_.y + header_height_) + scroll_offset_.y;
        if (rel_y >= 0.0f) {
            const size_t idx = static_cast<size_t>(rel_y / row_height_);
            if (idx < item_count_) {
                const RowId rid = virtual_provider_ ? virtual_provider_(idx).id : rows_[idx].id;
                setSelectedRow(rid);
                ev.consume();
            }
        }
    }
}

void DataTable::onRender(DrawList& dl, const ThemeTokens& theme) {
    dl.drawRoundedRect(bounds_, theme.radius.sm, theme.color.bg.surface_subtle, theme.color.border.subtle, 1.0f);
    dl.pushClip(bounds_);

    // Compute responsive column widths so all columns fit cleanly inside bounds_.w without horizontal overflow
    float total_req_w = 0.0f;
    for (const auto& col : columns_) total_req_w += std::max(40.0f, col.width);
    const float avail_table_w = std::max(120.0f, bounds_.w - 20.0f);
    const float col_scale = (total_req_w > 1.0f) ? (avail_table_w / total_req_w) : 1.0f;

    std::vector<float> eff_widths;
    eff_widths.reserve(columns_.size());
    for (const auto& col : columns_) {
        eff_widths.push_back(std::max(36.0f, col.width * col_scale));
    }

    // Header bar
    const RectF hdr{bounds_.x, bounds_.y, bounds_.w, header_height_};
    dl.drawRoundedRect(hdr, CornerRadii::top(theme.radius.sm), theme.color.bg.surface_elevated);
    dl.drawLine({hdr.x, hdr.bottom()}, {hdr.right(), hdr.bottom()}, 1.0f, theme.color.border.subtle);

    float cx = bounds_.x + 10.0f;
    for (size_t c = 0; c < columns_.size(); ++c) {
        const float cw = eff_widths[c];
        const RectF hcell{cx, hdr.y, std::max(4.0f, cw - 10.0f), hdr.h};
        const std::string htxt = elideLayoutTextTail(ctx_, columns_[c].title, hcell.w,
                                                     FontFamilyKind::UiSans, theme.typography.size_xs,
                                                     theme.typography.weight_semibold);
        dl.pushClip(hcell);
        dl.drawText(hcell, htxt, theme.color.text.muted,
                    theme.typography.size_xs, FontFamilyKind::UiSans, theme.typography.weight_semibold);
        dl.popClip();
        cx += cw;
    }

    // Virtualized visible rows only — O(visible_rows) even for 100,000+ rows!
    const RectF body{bounds_.x, bounds_.y + header_height_, bounds_.w, std::max(0.0f, bounds_.h - header_height_)};
    dl.pushClip(body);
    const auto vis = visibleRange(1);
    for (size_t i = vis.first_index; i < vis.last_index; ++i) {
        const TableRow row = virtual_provider_ ? virtual_provider_(i) : rows_[i];
        const float y = body.y + itemOffsetY(i) - scroll_offset_.y;
        const RectF rr{body.x, y, body.w, row_height_};
        const bool sel = (row.id == selected_row_);
        const bool hov = (!sel && static_cast<int64_t>(i) == hovered_row_idx_);
        if (sel) {
            dl.drawRoundedRect(rr, 0.0f, theme.color.bg.surface_selected);
            dl.drawRoundedRect({rr.x, rr.bottom() - 2.0f, rr.w, 2.0f}, 0.0f, theme.color.accent.primary);
        } else if (hov) {
            dl.drawRoundedRect(rr, 0.0f, theme.color.bg.surface_hover);
        } else if (i % 2 == 1) {
            dl.drawRoundedRect(rr, 0.0f, theme.color.bg.surface.withAlpha(0.35f));
        }

        float rx = bounds_.x + 10.0f;
        for (size_t c = 0; c < columns_.size() && c < row.cells.size(); ++c) {
            const float cw = eff_widths[c];
            const RectF cell_r{rx, rr.y, std::max(4.0f, cw - 12.0f), rr.h};
            const FontFamilyKind fam = columns_[c].monospace ? FontFamilyKind::DisplayMono : FontFamilyKind::UiSans;
            const int weight = sel ? 600 : 400;
            const bool is_filename_col = (c == 0 || c == 1) && row.cells[c].find('.') != std::string::npos;
            const std::string ctxt = is_filename_col
                ? elideLayoutTextMiddle(ctx_, row.cells[c], cell_r.w, fam, theme.typography.size_xs, weight)
                : elideLayoutTextTail(ctx_, row.cells[c], cell_r.w, fam, theme.typography.size_xs, weight);
            dl.pushClip(cell_r);
            dl.drawText(cell_r, ctxt,
                        sel ? theme.color.text.primary : theme.color.text.secondary,
                        theme.typography.size_xs, fam, weight);
            dl.popClip();
            rx += cw;
        }
    }
    dl.popClip();
    ScrollView::onRender(dl, theme);
    dl.popClip();
}

// 24. TreeView
TreeView::TreeView(ApplicationContext* ctx) : VirtualScrollView(ctx) { clip_children_ = true; }

void TreeView::setNodes(std::vector<TreeNode> nodes) {
    nodes_ = std::move(nodes);
    setUniformItemCount(nodes_.size(), 26.0f, 1);
    markVisualDirty();
}

void TreeView::onPointerEvent(PointerEvent& ev) {
    if (ev.kind == PointerEventKind::Move) {
        const int32_t idx = static_cast<int32_t>((ev.pos.y - bounds_.y + scroll_offset_.y) / 26.0f);
        const int32_t nxt = (idx >= 0 && idx < static_cast<int32_t>(nodes_.size())) ? idx : -1;
        if (hovered_idx_ != nxt) { hovered_idx_ = nxt; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Leave) {
        if (hovered_idx_ != -1) { hovered_idx_ = -1; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        const size_t idx = static_cast<size_t>(std::max(0.0f, ev.pos.y - bounds_.y + scroll_offset_.y) / 26.0f);
        if (idx < nodes_.size()) {
            selected_id_ = nodes_[idx].id;
            onSelectionChanged.emit(selected_id_);
            markVisualDirty();
            ev.consume();
        }
    }
}

void TreeView::onRender(DrawList& dl, const ThemeTokens& theme) {
    dl.drawRoundedRect(bounds_, theme.radius.sm, theme.color.bg.surface_subtle, theme.color.border.subtle, 1.0f);
    dl.pushClip(bounds_);
    const auto vis = visibleRange(1);
    for (size_t i = vis.first_index; i < vis.last_index; ++i) {
        const auto& n = nodes_[i];
        const float y = bounds_.y + itemOffsetY(i) - scroll_offset_.y;
        const RectF r{bounds_.x, y, bounds_.w, 26.0f};
        const bool sel = (n.id == selected_id_);
        const bool hov = (!sel && static_cast<int32_t>(i) == hovered_idx_);
        if (sel) {
            dl.drawRoundedRect(r, 0.0f, theme.color.bg.surface_selected);
            dl.drawRoundedRect({r.x, r.bottom() - 2.0f, r.w, 2.0f}, 0.0f, theme.color.accent.primary);
        } else if (hov) {
            dl.drawRoundedRect(r, 0.0f, theme.color.bg.surface_hover);
        }
        const float indent = 10.0f + static_cast<float>(n.depth) * 16.0f;
        dl.drawText({r.x + indent, r.y, r.w - indent - 10.0f, r.h},
                    (n.expandable ? (n.expanded ? "▾ " : "▸ ") : "  ") + n.label,
                    (sel || hov) ? theme.color.text.primary : theme.color.text.secondary, theme.typography.size_sm);
    }
    dl.popClip();
}

// 25. ThumbnailGrid (2D O(visible) Virtualized Grid!)
ThumbnailGrid::ThumbnailGrid(ApplicationContext* ctx) : VirtualScrollView(ctx) {
    clip_children_ = true;
    auto_content_size_ = false;
}

size_t ThumbnailGrid::computeColumns() const noexcept {
    const float avail = std::max(cell_w_, bounds_.w - 16.0f);
    return std::max<size_t>(1, static_cast<size_t>((avail + cell_gap_) / (cell_w_ + cell_gap_)));
}

void ThumbnailGrid::recomputeGridMetrics() {
    const size_t cols = computeColumns();
    setUniformItemCount(items_.size(), cell_h_ + cell_gap_, cols);
}

void ThumbnailGrid::setItems(std::vector<ThumbnailItem> items) {
    items_ = std::move(items);
    last_vis_first_ = 0;
    last_vis_last_ = 0;
    recomputeGridMetrics();
    markVisualDirty();
}

void ThumbnailGrid::setItemTexture(uint64_t id, TextureHandle tex, Vec2I pixel_size) {
    for (auto& it : items_) {
        if (it.id == id) {
            it.texture = tex;
            it.texture_size = pixel_size;
            markVisualDirty();
            return;
        }
    }
}

void ThumbnailGrid::setTileSize(float sz) {
    const float s = std::max(64.0f, sz);
    cell_w_ = s;
    cell_h_ = s + 22.0f;
    recomputeGridMetrics();
    markVisualDirty();
}

void ThumbnailGrid::setCellSize(float cell_w, float cell_h) {
    cell_w_ = std::max(72.0f, cell_w);
    cell_h_ = std::max(84.0f, cell_h);
    recomputeGridMetrics();
    markVisualDirty();
}

void ThumbnailGrid::setSelectedId(uint64_t id, bool emit_signal) {
    if (selected_id_ == id) return;
    selected_id_ = id;
    markVisualDirty();
    if (emit_signal) onSelectionChanged.emit(selected_id_);
}

void ThumbnailGrid::syncBoundsFromYoga(Vec2F parent_origin) {
    VirtualScrollView::syncBoundsFromYoga(parent_origin);
    recomputeGridMetrics();
}

void ThumbnailGrid::onPointerEvent(PointerEvent& ev) {
    VirtualScrollView::onPointerEvent(ev);
    if (ev.handled) return;

    auto hitTile = [&](Vec2F pos) -> int32_t {
        if (items_.empty() || !bounds_.contains(pos)) return -1;
        const size_t cols = computeColumns();
        const float step_x = cell_w_ + cell_gap_;
        const float step_y = cell_h_ + cell_gap_;
        const float rx = pos.x - (bounds_.x + 8.0f);
        const float ry = pos.y - (bounds_.y + 8.0f) + scroll_offset_.y;
        if (rx < 0.0f || ry < 0.0f) return -1;
        const size_t c = static_cast<size_t>(rx / step_x);
        const size_t r = static_cast<size_t>(ry / step_y);
        if (c >= cols) return -1;
        const float lx = rx - static_cast<float>(c) * step_x;
        const float ly = ry - static_cast<float>(r) * step_y;
        if (lx > cell_w_ || ly > cell_h_) return -1;
        const size_t idx = r * cols + c;
        return (idx < items_.size()) ? static_cast<int32_t>(idx) : -1;
    };

    if (ev.kind == PointerEventKind::Move) {
        last_pointer_ = ev.pos;
        const int32_t nxt = hitTile(ev.pos);
        if (hovered_idx_ != nxt) { hovered_idx_ = nxt; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Leave) {
        if (hovered_idx_ != -1) { hovered_idx_ = -1; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        const int32_t idx = hitTile(ev.pos);
        if (idx >= 0) {
            selected_id_ = items_[static_cast<size_t>(idx)].id;
            onSelectionChanged.emit(selected_id_);
            markVisualDirty();
            ev.consume();
        }
    }
}

void ThumbnailGrid::onRender(DrawList& dl, const ThemeTokens& theme) {
    dl.drawRoundedRect(bounds_, theme.radius.sm, theme.color.bg.surface_subtle, theme.color.border.subtle, 1.0f);
    dl.pushClip(bounds_);

    const size_t cols = computeColumns();
    const float step_x = cell_w_ + cell_gap_;
    const float step_y = cell_h_ + cell_gap_;
    const auto vis = visibleRange(1);

    if (vis.first_index != last_vis_first_ || vis.last_index != last_vis_last_) {
        last_vis_first_ = vis.first_index;
        last_vis_last_ = vis.last_index;
        onVisibleRangeChanged.emit(vis.first_index, vis.last_index);
    }

    const float text_area_h = (cell_h_ >= 165.0f) ? 56.0f : 26.0f;
    const float art_h = std::max(44.0f, cell_h_ - text_area_h - 12.0f);

    for (size_t i = vis.first_index; i < vis.last_index; ++i) {
        const auto& item = items_[i];
        const size_t r = i / cols;
        const size_t c = i % cols;
        const float tx = bounds_.x + 8.0f + static_cast<float>(c) * step_x;
        const float ty = bounds_.y + 8.0f + static_cast<float>(r) * step_y - scroll_offset_.y;
        if (ty + cell_h_ < bounds_.y || ty > bounds_.bottom()) continue;

        const bool sel = (item.id == selected_id_);
        const bool hov = (!sel && static_cast<int32_t>(i) == hovered_idx_);
        const RectF tile{tx, ty, cell_w_, cell_h_};
        dl.drawRoundedRect(tile, theme.radius.sm,
                           sel ? theme.color.bg.surface_selected
                               : (hov ? theme.color.bg.surface_hover : theme.color.bg.surface),
                           sel ? theme.color.accent.primary
                               : (hov ? theme.color.border.strong : theme.color.border.subtle),
                           sel ? 1.5f : 1.0f);

        const RectF art{tx + 6.0f, ty + 6.0f, cell_w_ - 12.0f, art_h};
        const Color art_bg = theme.is_dark
            ? item.placeholder_tint.value_or(theme.color.bg.surface_elevated)
            : theme.color.bg.surface_subtle;
        if (item.texture != 0) {
            RectF draw_r = art;
            if (item.texture_size.x > 0 && item.texture_size.y > 0) {
                const float aspect = static_cast<float>(item.texture_size.x) / static_cast<float>(item.texture_size.y);
                const float box_aspect = art.w / std::max(1.0f, art.h);
                if (aspect > box_aspect) {
                    const float h = art.w / aspect;
                    draw_r = {art.x, art.y + (art.h - h) * 0.5f, art.w, h};
                } else {
                    const float w = art.h * aspect;
                    draw_r = {art.x + (art.w - w) * 0.5f, art.y, w, art.h};
                }
            }
            dl.drawRoundedRect(art, theme.radius.xs, theme.is_dark ? art_bg.withAlpha(0.45f) : art_bg);
            dl.drawImage(draw_r, item.texture, theme.radius.xs);
        } else {
            dl.drawRoundedRect(art, theme.radius.xs, art_bg);
            if (item.is_video) {
                dl.drawSvgIcon({art.center().x - 12.0f, art.center().y - 16.0f, 24.0f, 24.0f},
                               "video", theme.color.text.muted);
                if (!item.placeholder_ext.empty()) {
                    dl.drawText({art.x, art.center().y + 10.0f, art.w, 16.0f}, item.placeholder_ext,
                                theme.color.text.muted, theme.typography.size_xs, FontFamilyKind::DisplayMono,
                                600, TextAlignH::Center, TextAlignV::Middle);
                }
            } else if (!item.placeholder_ext.empty()) {
                dl.drawText(art, item.placeholder_ext, theme.color.text.muted,
                            theme.typography.size_xs, FontFamilyKind::DisplayMono, 600,
                            TextAlignH::Center, TextAlignV::Middle);
            }
        }

        // Play overlay on video thumbnails
        if (item.show_play_indicator && item.texture != 0) {
            const RectF play_bg{art.x + 6.0f, art.bottom() - 26.0f, 20.0f, 20.0f};
            dl.drawCircle(play_bg.center(), 10.0f, Color::fromRgba8(0, 0, 0, 170));
            dl.drawSvgIcon(play_bg.inset(Insets::all(5.0f)), "play", Color::white());
        }

        // Pending GPS indicator dot
        if (item.show_geo_dot) {
            const float gx = (item.show_play_indicator && item.texture != 0) ? (art.x + 32.0f) : (art.x + 14.0f);
            dl.drawCircle({gx, art.bottom() - 14.0f}, 8.0f, theme.color.status.info);
            dl.drawCircle({gx, art.bottom() - 14.0f}, 3.0f, theme.color.status.on_info);
        }

        // Top-left sidecar badge (e.g. XMP)
        if (!item.left_badge_text.empty()) {
            const float lw = std::max(28.0f, static_cast<float>(item.left_badge_text.size()) * 6.5f + 8.0f);
            const RectF lb{art.x + 4.0f, art.y + 4.0f, lw, 16.0f};
            dl.drawRoundedRect(lb, theme.radius.xs, Color::fromRgba8(0, 0, 0, 175),
                               Color::fromRgba8(255, 255, 255, 90), 1.0f);
            dl.drawText(lb, item.left_badge_text, Color::white(), 8.5f, FontFamilyKind::DisplayMono, 700,
                        TextAlignH::Center, TextAlignV::Middle);
        }

        // Top-right kind/status badge (VIDEO, READ-ONLY, BLOCKED, !, RAW...)
        if (!item.badge_text.empty()) {
            const float bw = std::max(24.0f, static_cast<float>(item.badge_text.size()) * 6.4f + 10.0f);
            const RectF rb{art.right() - bw - 4.0f, art.y + 4.0f, bw, 16.0f};
            dl.drawRoundedRect(rb, theme.radius.xs, item.badge_bg.value_or(theme.color.accent.primary));
            dl.drawText(rb, item.badge_text, item.badge_fg.value_or(theme.color.accent.on_primary),
                        8.5f, FontFamilyKind::DisplayMono, 700, TextAlignH::Center, TextAlignV::Middle);
        }

        // Text lines underneath artwork (clipped and elided cleanly to tile width)
        const float text_y = art.bottom() + 4.0f;
        const float text_w = std::max(10.0f, cell_w_ - 12.0f);
        const RectF name_r{tx + 6.0f, text_y, text_w, 18.0f};
        dl.pushClip(tile.inset(Insets::all(2.0f)));
        if (text_area_h >= 50.0f) {
            const std::string elided_name = elideLayoutTextMiddle(
                ctx_, item.filename, text_w, FontFamilyKind::UiSans,
                theme.typography.size_xs + 1.0f, theme.typography.weight_medium);
            dl.drawText(name_r, elided_name, theme.color.text.primary, theme.typography.size_xs + 1.0f,
                        FontFamilyKind::UiSans, theme.typography.weight_medium, TextAlignH::Left, TextAlignV::Middle);
            if (!item.secondary_text.empty()) {
                const bool sec_is_fname = item.secondary_text.find('.') != std::string::npos &&
                                          item.secondary_text.find("unchanged") == std::string::npos &&
                                          item.secondary_text.find("inalterado") == std::string::npos;
                const std::string elided_sec = sec_is_fname
                    ? elideLayoutTextMiddle(ctx_, item.secondary_text, text_w, FontFamilyKind::UiSans, theme.typography.size_xs, 400)
                    : elideLayoutTextTail(ctx_, item.secondary_text, text_w, FontFamilyKind::UiSans, theme.typography.size_xs, 400);
                dl.drawText({tx + 6.0f, text_y + 18.0f, text_w, 16.0f}, elided_sec,
                            item.secondary_color.value_or(theme.color.text.secondary),
                            theme.typography.size_xs, FontFamilyKind::UiSans, 400, TextAlignH::Left, TextAlignV::Middle);
            }
            if (!item.tertiary_text.empty()) {
                const std::string elided_ter = elideLayoutTextTail(
                    ctx_, item.tertiary_text, text_w, FontFamilyKind::UiSans, theme.typography.size_xs - 0.5f, 400);
                dl.drawText({tx + 6.0f, text_y + 34.0f, text_w, 15.0f}, elided_ter,
                            theme.color.text.muted, theme.typography.size_xs - 0.5f,
                            FontFamilyKind::UiSans, 400, TextAlignH::Left, TextAlignV::Middle);
            }
        } else {
            const std::string elided_name = elideLayoutTextMiddle(
                ctx_, item.filename, text_w, FontFamilyKind::DisplayMono, 10.0f, 400);
            dl.drawText(name_r, elided_name, theme.color.text.secondary, 10.0f,
                        FontFamilyKind::DisplayMono, 400, TextAlignH::Center, TextAlignV::Middle);
        }
        dl.popClip();
    }

    dl.popClip();
}

void ThumbnailGrid::onRenderOverlay(DrawList& dl, const ThemeTokens& theme) {
    VirtualScrollView::onRenderOverlay(dl, theme);
    if (hovered_idx_ >= 0 && static_cast<size_t>(hovered_idx_) < items_.size()) {
        const auto& tip = items_[static_cast<size_t>(hovered_idx_)].tooltip_text;
        if (!tip.empty()) {
            // Split tooltip into lines and render floating card near pointer inside bounds
            std::vector<std::string> lines;
            size_t pos = 0;
            float max_line_w = 140.0f;
            while (pos <= tip.size()) {
                size_t nl = tip.find('\n', pos);
                std::string ln = (nl == std::string::npos) ? tip.substr(pos) : tip.substr(pos, nl - pos);
                max_line_w = std::max(max_line_w,
                                      measureLayoutTextWidth(ctx_, ln, FontFamilyKind::UiSans, theme.typography.size_xs, 400));
                lines.push_back(std::move(ln));
                if (nl == std::string::npos) break;
                pos = nl + 1;
            }
            const float tw = std::min(std::max(160.0f, bounds_.w - 16.0f),
                                      std::clamp(max_line_w + 24.0f, 160.0f, 520.0f));
            const float th = static_cast<float>(lines.size()) * 16.0f + 12.0f;
            float tx = std::clamp(last_pointer_.x + 14.0f, bounds_.x + 8.0f, std::max(bounds_.x + 8.0f, bounds_.right() - tw - 12.0f));
            float ty = last_pointer_.y + 18.0f;
            if (ty + th > bounds_.bottom() - 8.0f) ty = std::max(bounds_.y + 8.0f, last_pointer_.y - th - 10.0f);
            const RectF box{tx, ty, tw, th};
            dl.drawShadow(box, CornerRadii::all(theme.radius.sm), theme.elevation.md_blur, {0.0f, 4.0f}, theme.elevation.shadow_color);
            dl.drawRoundedRect(box, theme.radius.sm, theme.color.bg.tooltip, theme.color.border.strong, 1.0f);
            dl.pushClip(box);
            float ly = box.y + 6.0f;
            const float line_avail_w = std::max(20.0f, box.w - 20.0f);
            for (const auto& ln : lines) {
                const bool is_path = (ln.find('/') != std::string::npos || ln.find('\\') != std::string::npos);
                const std::string elided_ln = is_path
                    ? elideLayoutTextMiddle(ctx_, ln, line_avail_w, FontFamilyKind::UiSans, theme.typography.size_xs, 400)
                    : elideLayoutTextTail(ctx_, ln, line_avail_w, FontFamilyKind::UiSans, theme.typography.size_xs, 400);
                dl.drawText({box.x + 10.0f, ly, line_avail_w, 16.0f}, elided_ln, Color::white(),
                            theme.typography.size_xs, FontFamilyKind::UiSans, 400, TextAlignH::Left, TextAlignV::Middle);
                ly += 16.0f;
            }
            dl.popClip();
        }
    }
}

// 25b. Filmstrip (Horizontal Virtualized Media Strip)
Filmstrip::Filmstrip(ApplicationContext* ctx) : Control(ctx) {
    clip_children_ = true;
    style().height = 104.0f;
}

void Filmstrip::setItems(std::vector<ThumbnailItem> items) {
    items_ = std::move(items);
    last_vis_first_ = 0;
    last_vis_last_ = 0;
    clampScroll();
    markVisualDirty();
}

void Filmstrip::setItemTexture(uint64_t id, TextureHandle tex, Vec2I pixel_size) {
    for (auto& it : items_) {
        if (it.id == id) {
            it.texture = tex;
            if (pixel_size.x > 0 && pixel_size.y > 0) it.texture_size = pixel_size;
            markVisualDirty();
            return;
        }
    }
}

void Filmstrip::setItemSize(float item_w, float item_h) {
    item_w_ = std::max(56.0f, item_w);
    item_h_ = std::max(52.0f, item_h);
    clampScroll();
    markVisualDirty();
}

void Filmstrip::setSelectedId(uint64_t id, bool emit_signal) {
    if (selected_id_ == id) return;
    selected_id_ = id;
    markVisualDirty();
    if (emit_signal) onSelectionChanged.emit(selected_id_);
}

int32_t Filmstrip::selectedIndex() const noexcept {
    for (size_t i = 0; i < items_.size(); ++i) {
        if (items_[i].id == selected_id_) return static_cast<int32_t>(i);
    }
    return -1;
}

void Filmstrip::scrollToId(uint64_t id) {
    for (size_t i = 0; i < items_.size(); ++i) {
        if (items_[i].id == id) {
            const float step = item_w_ + gap_;
            const float x0 = 8.0f + static_cast<float>(i) * step;
            const float x1 = x0 + item_w_;
            if (x0 < scroll_x_) setScrollX(x0 - 8.0f);
            else if (bounds_.w > 0.0f && x1 > scroll_x_ + bounds_.w - 8.0f) {
                setScrollX(x1 - bounds_.w + 16.0f);
            }
            return;
        }
    }
}

void Filmstrip::setScrollX(float x) noexcept {
    scroll_x_ = x;
    clampScroll();
    markVisualDirty();
}

void Filmstrip::clampScroll() noexcept {
    const float content_w = items_.empty()
        ? 0.0f
        : (16.0f + static_cast<float>(items_.size()) * item_w_ + static_cast<float>(items_.size() - 1) * gap_);
    const float max_scroll = std::max(0.0f, content_w - bounds_.w);
    scroll_x_ = std::clamp(scroll_x_, 0.0f, max_scroll);
}

RectF Filmstrip::horizontalScrollbarThumbRect() const noexcept {
    const float content_w = items_.empty()
        ? 0.0f
        : (16.0f + static_cast<float>(items_.size()) * item_w_ + static_cast<float>(items_.size() - 1) * gap_);
    if (content_w <= bounds_.w + 1.0f || bounds_.w <= 24.0f) return {};
    const float track_h = 5.0f;
    const float track_y = bounds_.bottom() - track_h - 3.0f;
    const float ratio = bounds_.w / content_w;
    const float thumb_w = std::max(28.0f, bounds_.w * ratio);
    const float max_scroll = std::max(1.0f, content_w - bounds_.w);
    const float thumb_x = bounds_.x + (scroll_x_ / max_scroll) * (bounds_.w - thumb_w);
    return {thumb_x, track_y, thumb_w, track_h};
}

int32_t Filmstrip::hitItem(Vec2F pos) const noexcept {
    if (items_.empty() || !bounds_.contains(pos)) return -1;
    const float step = item_w_ + gap_;
    const float rx = pos.x - (bounds_.x + 8.0f) + scroll_x_;
    const float ry = pos.y - (bounds_.y + 6.0f);
    if (rx < 0.0f || ry < 0.0f || ry > item_h_) return -1;
    const size_t idx = static_cast<size_t>(rx / step);
    if (idx >= items_.size()) return -1;
    if ((rx - static_cast<float>(idx) * step) > item_w_) return -1;
    return static_cast<int32_t>(idx);
}

void Filmstrip::syncBoundsFromYoga(Vec2F parent_origin) {
    Control::syncBoundsFromYoga(parent_origin);
    clampScroll();
}

void Filmstrip::onPointerEvent(PointerEvent& ev) {
    Control::onPointerEvent(ev);
    const RectF thumb = horizontalScrollbarThumbRect();
    if (!thumb.empty()) {
        const RectF hit_strip{bounds_.x, bounds_.bottom() - 12.0f, bounds_.w, 12.0f};
        if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left && hit_strip.contains(ev.pos)) {
            dragging_hbar_ = true;
            drag_hbar_start_x_ = ev.pos.x;
            drag_hbar_start_scroll_ = scroll_x_;
            ev.consume();
            return;
        }
        if (dragging_hbar_) {
            if (ev.kind == PointerEventKind::Move) {
                const float content_w = 16.0f + static_cast<float>(items_.size()) * item_w_ +
                                        static_cast<float>(items_.size() - 1) * gap_;
                const float avail = std::max(1.0f, bounds_.w - thumb.w);
                const float max_scroll = std::max(1.0f, content_w - bounds_.w);
                setScrollX(drag_hbar_start_scroll_ + ((ev.pos.x - drag_hbar_start_x_) / avail) * max_scroll);
                ev.consume();
                return;
            }
            if (ev.kind == PointerEventKind::Up) {
                dragging_hbar_ = false;
                ev.consume();
                return;
            }
        }
    }

    if (ev.kind == PointerEventKind::Move) {
        const int32_t nxt = hitItem(ev.pos);
        if (hovered_idx_ != nxt) { hovered_idx_ = nxt; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Leave) {
        if (hovered_idx_ != -1) { hovered_idx_ = -1; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        const int32_t idx = hitItem(ev.pos);
        if (idx >= 0) {
            selected_id_ = items_[static_cast<size_t>(idx)].id;
            onSelectionChanged.emit(selected_id_);
            markVisualDirty();
            ev.consume();
        }
    }
}

void Filmstrip::onWheelEvent(WheelEvent& ev) {
    const float delta = (std::abs(ev.scroll_delta.x) > 0.01f) ? ev.scroll_delta.x : ev.scroll_delta.y;
    setScrollX(scroll_x_ - delta * 64.0f);
    ev.consume();
}

void Filmstrip::onRender(DrawList& dl, const ThemeTokens& theme) {
    dl.drawRoundedRect(bounds_, 0.0f, theme.color.bg.surface_subtle, theme.color.border.subtle, 1.0f);
    dl.pushClip(bounds_);

    if (!items_.empty()) {
        const float step = item_w_ + gap_;
        const size_t first = static_cast<size_t>(std::max(0.0f, std::floor((scroll_x_ - 8.0f) / step)));
        const size_t last = std::min(items_.size(),
                                     static_cast<size_t>(std::ceil((scroll_x_ + bounds_.w) / step)) + 1);
        if (first != last_vis_first_ || last != last_vis_last_) {
            last_vis_first_ = first;
            last_vis_last_ = last;
            onVisibleRangeChanged.emit(first, last);
        }

        const float tile_h = std::min(item_h_, std::max(44.0f, bounds_.h - 16.0f));
        const float art_h = std::max(28.0f, tile_h - 22.0f);

        for (size_t i = first; i < last; ++i) {
            const auto& item = items_[i];
            const float tx = bounds_.x + 8.0f + static_cast<float>(i) * step - scroll_x_;
            const float ty = bounds_.y + 6.0f;
            if (tx + item_w_ < bounds_.x || tx > bounds_.right()) continue;

            const bool sel = (item.id == selected_id_);
            const bool hov = (!sel && static_cast<int32_t>(i) == hovered_idx_);
            const RectF tile{tx, ty, item_w_, tile_h};
            dl.drawRoundedRect(tile, theme.radius.xs,
                               sel ? theme.color.bg.surface_selected
                                   : (hov ? theme.color.bg.surface_hover : theme.color.bg.surface),
                               sel ? theme.color.accent.primary
                                   : (hov ? theme.color.border.strong : theme.color.border.subtle),
                               sel ? 1.5f : 1.0f);

            const RectF art{tx + 4.0f, ty + 4.0f, item_w_ - 8.0f, art_h};
            const Color art_bg = theme.is_dark
                ? item.placeholder_tint.value_or(theme.color.bg.surface_elevated)
                : theme.color.bg.surface_subtle;
            if (item.texture != 0) {
                RectF draw_r = art;
                if (item.texture_size.x > 0 && item.texture_size.y > 0) {
                    const float aspect = static_cast<float>(item.texture_size.x) / static_cast<float>(item.texture_size.y);
                    const float box_aspect = art.w / std::max(1.0f, art.h);
                    if (aspect > box_aspect) {
                        const float h = art.w / aspect;
                        draw_r = {art.x, art.y + (art.h - h) * 0.5f, art.w, h};
                    } else {
                        const float w = art.h * aspect;
                        draw_r = {art.x + (art.w - w) * 0.5f, art.y, w, art.h};
                    }
                }
                dl.drawRoundedRect(art, theme.radius.xs, theme.is_dark ? art_bg.withAlpha(0.45f) : art_bg);
                dl.drawImage(draw_r, item.texture, theme.radius.xs);
            } else {
                dl.drawRoundedRect(art, theme.radius.xs, art_bg);
                if (!item.placeholder_ext.empty()) {
                    dl.drawText(art, item.placeholder_ext, theme.color.text.muted, 9.5f,
                                FontFamilyKind::DisplayMono, 600, TextAlignH::Center, TextAlignV::Middle);
                }
            }

            if (item.show_geo_dot) {
                dl.drawCircle({art.x + 9.0f, art.bottom() - 9.0f}, 5.5f, theme.color.status.info);
                dl.drawCircle({art.x + 9.0f, art.bottom() - 9.0f}, 2.0f, theme.color.status.on_info);
            }
            if (!item.badge_text.empty()) {
                const float bw = std::max(20.0f, static_cast<float>(item.badge_text.size()) * 5.6f + 6.0f);
                const RectF rb{art.right() - bw - 2.0f, art.y + 2.0f, bw, 13.0f};
                dl.drawRoundedRect(rb, 2.0f, item.badge_bg.value_or(theme.color.accent.primary));
                dl.drawText(rb, item.badge_text, item.badge_fg.value_or(theme.color.accent.on_primary),
                            7.5f, FontFamilyKind::DisplayMono, 700, TextAlignH::Center, TextAlignV::Middle);
            }

            const float fn_avail_w = std::max(8.0f, item_w_ - 8.0f);
            const std::string elided_fn = elideLayoutTextMiddle(
                ctx_, item.filename, fn_avail_w, FontFamilyKind::UiSans, 9.5f, sel ? 600 : 400);
            dl.pushClip(tile.inset(Insets::all(2.0f)));
            dl.drawText({tx + 4.0f, art.bottom() + 2.0f, fn_avail_w, 15.0f}, elided_fn,
                        sel ? theme.color.text.primary : theme.color.text.secondary,
                        9.5f, FontFamilyKind::UiSans, sel ? 600 : 400, TextAlignH::Center, TextAlignV::Middle);
            dl.popClip();
        }
    }

    const RectF thumb = horizontalScrollbarThumbRect();
    if (!thumb.empty()) {
        dl.drawRoundedRect(thumb, thumb.h * 0.5f,
                           dragging_hbar_ ? theme.color.accent.primary
                                          : theme.color.border.def.withAlpha(0.65f));
    }
    dl.popClip();
}

// 26. ImageViewport (Aspect-Preserving Fit + Smooth Zoom/Pan + Rule-of-Thirds + HUD)
ImageViewport::ImageViewport(ApplicationContext* ctx) : InteractivePlotCanvas(ctx) {
    show_grid_ = false;
    clip_children_ = true;
}

void ImageViewport::setImageTexture(TextureHandle tex, Vec2I image_px, std::string icc_profile) {
    texture_ = tex;
    image_size_ = image_px;
    icc_profile_ = std::move(icc_profile);
    markVisualDirty();
}

RectF ImageViewport::fittedImageRect() const noexcept {
    const RectF avail = bounds_.inset(Insets::all(18.0f));
    if (avail.w <= 4.0f || avail.h <= 4.0f) return avail;
    float w = avail.w;
    float h = avail.h;
    if (image_size_.x > 0 && image_size_.y > 0) {
        const float aspect = static_cast<float>(image_size_.x) / static_cast<float>(image_size_.y);
        const float box_aspect = avail.w / avail.h;
        if (aspect > box_aspect) {
            w = avail.w;
            h = avail.w / aspect;
        } else {
            h = avail.h;
            w = avail.h * aspect;
        }
    }
    w *= zoom_;
    h *= zoom_;
    const Vec2F ctr = avail.center();
    return {ctr.x - w * 0.5f + pan_offset_.x, ctr.y - h * 0.5f + pan_offset_.y, w, h};
}

void ImageViewport::onWheelEvent(WheelEvent& ev) {
    setZoom(zoom_ * (ev.scroll_delta.y > 0.0f ? 1.15f : 0.87f));
    if (zoom_ <= 1.01f) pan_offset_ = {0.0f, 0.0f};
    ev.consume();
}

void ImageViewport::onPointerEvent(PointerEvent& ev) {
    InteractivePlotCanvas::onPointerEvent(ev);
    if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        if (ev.click_count >= 2) {
            resetView();
            ev.consume();
            return;
        }
        if (zoom_ > 1.01f) {
            dragging_ = true;
            drag_last_pos_ = ev.pos;
            ev.consume();
        }
    } else if (ev.kind == PointerEventKind::Move) {
        if (dragging_) {
            pan_offset_.x += (ev.pos.x - drag_last_pos_.x);
            pan_offset_.y += (ev.pos.y - drag_last_pos_.y);
            drag_last_pos_ = ev.pos;
            markVisualDirty();
            ev.consume();
        } else if (bounds_.contains(ev.pos) && image_size_.x > 0 && image_size_.y > 0) {
            const RectF r = fittedImageRect();
            const float u = std::clamp((ev.pos.x - r.x) / std::max(1.0f, r.w), 0.0f, 1.0f);
            const float v = std::clamp((ev.pos.y - r.y) / std::max(1.0f, r.h), 0.0f, 1.0f);
            onPixelHover.emit({static_cast<int32_t>(u * image_size_.x), static_cast<int32_t>(v * image_size_.y)});
        }
    } else if (ev.kind == PointerEventKind::Up && dragging_) {
        dragging_ = false;
        ev.consume();
    }
}

void ImageViewport::onRender(DrawList& dl, const ThemeTokens& theme) {
    dl.drawRoundedRect(bounds_, theme.radius.sm, theme.color.bg.canvas, theme.color.border.subtle, 1.0f);
    dl.pushClip(bounds_);
    const RectF img_r = fittedImageRect();
    if (texture_ != 0) {
        dl.drawShadow(img_r, CornerRadii::all(theme.radius.xs), theme.elevation.md_blur, {0.0f, 6.0f},
                      theme.elevation.shadow_color);
        dl.drawImage(img_r, texture_, theme.radius.xs);
        dl.drawRoundedRect(img_r, theme.radius.xs, Color::transparent(), theme.color.border.subtle, 1.0f);
    } else {
        const RectF box = bounds_.inset(Insets::all(24.0f));
        dl.drawRoundedRect(box, theme.radius.sm, theme.color.bg.surface_subtle, theme.color.border.subtle, 1.0f);
        if (!empty_message_.empty()) {
            dl.drawText(box.inset(Insets::all(16.0f)), empty_message_, theme.color.text.muted,
                        theme.typography.size_sm, FontFamilyKind::UiSans, 400,
                        TextAlignH::Center, TextAlignV::Middle);
        } else {
            dl.drawCircle({box.x + box.w * 0.72f, box.y + box.h * 0.30f}, 24.0f,
                          theme.color.accent.primary.withAlpha(0.28f));
            dl.drawLine({box.x, box.bottom() - 28.0f}, {box.x + box.w * 0.38f, box.y + box.h * 0.45f},
                        2.0f, theme.color.border.def);
            dl.drawLine({box.x + box.w * 0.38f, box.y + box.h * 0.45f}, {box.right(), box.bottom() - 28.0f},
                        2.0f, theme.color.border.def);
        }
    }
    if (show_rule_of_thirds_ && texture_ != 0) {
        for (int i = 1; i <= 2; ++i) {
            const float fx = img_r.x + img_r.w * (i / 3.0f);
            const float fy = img_r.y + img_r.h * (i / 3.0f);
            dl.drawLine({fx, img_r.y}, {fx, img_r.bottom()}, 1.0f, Color::white(0.22f));
            dl.drawLine({img_r.x, fy}, {img_r.right(), fy}, 1.0f, Color::white(0.22f));
        }
    }
    if (show_hud_ && (texture_ != 0 || !hud_override_.empty())) {
        std::string hud_str = hud_override_;
        if (hud_str.empty()) {
            std::ostringstream hud;
            hud << image_size_.x << "x" << image_size_.y << " • " << icc_profile_
                << " • " << static_cast<int>(std::round(zoom_ * 100.0f)) << "%";
            hud_str = hud.str();
        }
        const float pw = std::min(bounds_.w - 24.0f, std::max(220.0f, static_cast<float>(hud_str.size()) * 6.8f + 24.0f));
        const RectF pill{bounds_.x + 12.0f, bounds_.bottom() - 32.0f, pw, 22.0f};
        dl.drawRoundedRect(pill, theme.radius.xs, theme.color.bg.canvas.withAlpha(0.86f), theme.color.border.subtle, 1.0f);
        dl.drawText(pill, hud_str, theme.color.text.secondary, 10.5f, FontFamilyKind::DisplayMono,
                    400, TextAlignH::Center, TextAlignV::Middle);
    }
    dl.popClip();
}

// 27. MapView (Interactive GPU Web Mercator Slippy Map)
namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kMaxMercatorLat = 85.05112878;
} // namespace

MapView::MapView(ApplicationContext* ctx) : Control(ctx) {
    clip_children_ = true;
}

Vec2D MapView::latLonToWorldPx(double lat, double lon, double zoom) noexcept {
    const double clamped_lat = std::clamp(lat, -kMaxMercatorLat, kMaxMercatorLat);
    const double world_size = 256.0 * std::pow(2.0, zoom);
    const double x = (lon + 180.0) / 360.0 * world_size;
    const double lat_rad = clamped_lat * kPi / 180.0;
    const double y = (1.0 - std::log(std::tan(lat_rad) + 1.0 / std::cos(lat_rad)) / kPi) * 0.5 * world_size;
    return {x, y};
}

Vec2D MapView::worldPxToLatLon(double wx, double wy, double zoom) noexcept {
    const double world_size = 256.0 * std::pow(2.0, zoom);
    const double lon = (wx / world_size) * 360.0 - 180.0;
    const double n = kPi - 2.0 * kPi * (wy / world_size);
    const double lat = 180.0 / kPi * std::atan(0.5 * (std::exp(n) - std::exp(-n)));
    return {std::clamp(lat, -kMaxMercatorLat, kMaxMercatorLat), std::clamp(lon, -180.0, 180.0)};
}

Vec2F MapView::latLonToScreen(double lat, double lon) const noexcept {
    const Vec2D c_world = latLonToWorldPx(lat_, lon_, zoom_);
    const Vec2D p_world = latLonToWorldPx(lat, lon, zoom_);
    const Vec2F ctr = bounds_.center();
    return {ctr.x + static_cast<float>(p_world.x - c_world.x),
            ctr.y + static_cast<float>(p_world.y - c_world.y)};
}

Vec2D MapView::screenToLatLon(Vec2F screen) const noexcept {
    const Vec2D c_world = latLonToWorldPx(lat_, lon_, zoom_);
    const Vec2F ctr = bounds_.center();
    const double wx = c_world.x + static_cast<double>(screen.x - ctr.x);
    const double wy = c_world.y + static_cast<double>(screen.y - ctr.y);
    return worldPxToLatLon(wx, wy, zoom_);
}

void MapView::setCenter(double lat, double lon, double zoom) {
    lat_ = std::clamp(lat, -kMaxMercatorLat, kMaxMercatorLat);
    lon_ = std::clamp(lon, -180.0, 180.0);
    zoom_ = std::clamp(zoom, 2.0, 19.0);
    markVisualDirty();
    onViewportChanged.emit(lat_, lon_, zoom_);
}

void MapView::setZoom(double zoom) {
    const double next = std::clamp(zoom, 2.0, 19.0);
    if (std::abs(next - zoom_) < 1e-4) return;
    zoom_ = next;
    markVisualDirty();
    onViewportChanged.emit(lat_, lon_, zoom_);
}

void MapView::fitToMarkers() {
    if (markers_.empty()) {
        if (drop_pin_) setCenter(drop_pin_->lat, drop_pin_->lon, 13.0);
        return;
    }
    if (markers_.size() == 1) {
        setCenter(markers_[0].lat, markers_[0].lon, 13.0);
        return;
    }
    double min_lat = 90.0, max_lat = -90.0, min_lon = 180.0, max_lon = -180.0;
    for (const auto& m : markers_) {
        min_lat = std::min(min_lat, m.lat);
        max_lat = std::max(max_lat, m.lat);
        min_lon = std::min(min_lon, m.lon);
        max_lon = std::max(max_lon, m.lon);
    }
    const double c_lat = (min_lat + max_lat) * 0.5;
    const double c_lon = (min_lon + max_lon) * 0.5;
    double best_z = 13.0;
    const double vw = std::max(120.0, static_cast<double>(bounds_.w) - 80.0);
    const double vh = std::max(100.0, static_cast<double>(bounds_.h) - 80.0);
    for (double z = 16.0; z >= 2.0; z -= 0.5) {
        const Vec2D p1 = latLonToWorldPx(max_lat, min_lon, z);
        const Vec2D p2 = latLonToWorldPx(min_lat, max_lon, z);
        if (std::abs(p2.x - p1.x) <= vw && std::abs(p2.y - p1.y) <= vh) {
            best_z = z;
            break;
        }
    }
    setCenter(c_lat, c_lon, best_z);
}

RectF MapView::zoomInButtonRect() const noexcept {
    if (bounds_.w < 80.0f || bounds_.h < 80.0f) return {};
    return {bounds_.right() - 38.0f, bounds_.y + 10.0f, 28.0f, 28.0f};
}

RectF MapView::zoomOutButtonRect() const noexcept {
    if (bounds_.w < 80.0f || bounds_.h < 80.0f) return {};
    return {bounds_.right() - 38.0f, bounds_.y + 42.0f, 28.0f, 28.0f};
}

void MapView::onPointerEvent(PointerEvent& ev) {
    Control::onPointerEvent(ev);
    if (!enabled_) return;

    const RectF zin_r = zoomInButtonRect();
    const RectF zout_r = zoomOutButtonRect();

    if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        if (!zin_r.empty() && zin_r.contains(ev.pos)) {
            zoomIn();
            ev.consume();
            return;
        }
        if (!zout_r.empty() && zout_r.contains(ev.pos)) {
            zoomOut();
            ev.consume();
            return;
        }
        dragging_ = true;
        moved_during_drag_ = false;
        drag_start_pos_ = ev.pos;
        drag_start_world_ = latLonToWorldPx(lat_, lon_, zoom_);
        ev.consume();
        return;
    }
    if (ev.kind == PointerEventKind::Move) {
        int32_t next_zbtn = -1;
        if (!zin_r.empty() && zin_r.contains(ev.pos)) next_zbtn = 0;
        else if (!zout_r.empty() && zout_r.contains(ev.pos)) next_zbtn = 1;
        if (hovered_zoom_btn_ != next_zbtn) {
            hovered_zoom_btn_ = next_zbtn;
            markVisualDirty();
        }
        if (dragging_) {
            const float dx = ev.pos.x - drag_start_pos_.x;
            const float dy = ev.pos.y - drag_start_pos_.y;
            if (dx * dx + dy * dy > 16.0f) moved_during_drag_ = true;
            const double world_size = 256.0 * std::pow(2.0, zoom_);
            double nwx = std::fmod(drag_start_world_.x - static_cast<double>(dx), world_size);
            if (nwx < 0.0) nwx += world_size;
            const double nwy = std::clamp(drag_start_world_.y - static_cast<double>(dy), 0.0, world_size);
            const Vec2D ll = worldPxToLatLon(nwx, nwy, zoom_);
            lat_ = ll.x;
            lon_ = ll.y;
            markVisualDirty();
            onViewportChanged.emit(lat_, lon_, zoom_);
            ev.consume();
            return;
        }
        int32_t hov = -1;
        for (size_t i = 0; i < markers_.size(); ++i) {
            const Vec2F sp = latLonToScreen(markers_[i].lat, markers_[i].lon);
            const float dx = ev.pos.x - sp.x, dy = ev.pos.y - sp.y;
            if (dx * dx + dy * dy <= 144.0f) { hov = static_cast<int32_t>(i); break; }
        }
        if (hovered_marker_ != hov) { hovered_marker_ = hov; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Leave) {
        if (hovered_marker_ != -1 || hovered_zoom_btn_ != -1) {
            hovered_marker_ = -1;
            hovered_zoom_btn_ = -1;
            markVisualDirty();
        }
    } else if (ev.kind == PointerEventKind::Up && ev.button == PointerButton::Left) {
        if (dragging_) {
            const bool was_tap = !moved_during_drag_;
            dragging_ = false;
            moved_during_drag_ = false;
            if (was_tap && bounds_.contains(ev.pos) && !zin_r.contains(ev.pos) && !zout_r.contains(ev.pos)) {
                const Vec2D ll = screenToLatLon(ev.pos);
                onMapClicked.emit(ll.x, ll.y);
            }
            ev.consume();
        }
    }
}

void MapView::onWheelEvent(WheelEvent& ev) {
    if (!enabled_ || !bounds_.contains(ev.pos)) return;
    const Vec2D anchor_ll = screenToLatLon(ev.pos);
    const double delta_z = (ev.scroll_delta.y > 0.0f) ? 0.5 : -0.5;
    const double next_z = std::clamp(zoom_ + delta_z, 2.0, 19.0);
    if (std::abs(next_z - zoom_) < 1e-4) { ev.consume(); return; }
    zoom_ = next_z;
    // Keep anchor_ll stationary under cursor
    const Vec2D anchor_world = latLonToWorldPx(anchor_ll.x, anchor_ll.y, zoom_);
    const Vec2F ctr = bounds_.center();
    const double cwx = anchor_world.x - static_cast<double>(ev.pos.x - ctr.x);
    const double cwy = anchor_world.y - static_cast<double>(ev.pos.y - ctr.y);
    const Vec2D new_ctr = worldPxToLatLon(cwx, cwy, zoom_);
    lat_ = new_ctr.x;
    lon_ = new_ctr.y;
    markVisualDirty();
    onViewportChanged.emit(lat_, lon_, zoom_);
    ev.consume();
}

void MapView::onRender(DrawList& dl, const ThemeTokens& theme) {
    dl.drawRoundedRect(bounds_, theme.radius.sm, theme.color.bg.surface_subtle, theme.color.border.subtle, 1.0f);
    dl.pushClip(bounds_);

    // 1. Offline subtle graticule backdrop (always visible beneath or when offline)
    for (int i = 1; i < 6; ++i) {
        const float gx = bounds_.x + bounds_.w * (i / 6.0f);
        const float gy = bounds_.y + bounds_.h * (i / 6.0f);
        dl.drawLine({gx, bounds_.y}, {gx, bounds_.bottom()}, 1.0f, theme.color.border.subtle.withAlpha(0.35f));
        dl.drawLine({bounds_.x, gy}, {bounds_.right(), gy}, 1.0f, theme.color.border.subtle.withAlpha(0.35f));
    }

    // 2. Render visible 256x256 slippy-map raster tiles via pluggable IMapTileProvider
    if (provider_ && bounds_.w > 4.0f && bounds_.h > 4.0f) {
        const int z_int = std::clamp(static_cast<int>(std::floor(zoom_)), 2, 19);
        const double tile_scale = std::pow(2.0, zoom_ - static_cast<double>(z_int));
        const float tile_px = static_cast<float>(256.0 * tile_scale);
        const int max_tile = 1 << z_int;

        const Vec2D c_world = latLonToWorldPx(lat_, lon_, zoom_);
        const Vec2F ctr = bounds_.center();
        const double left_w = c_world.x - static_cast<double>(bounds_.w) * 0.5;
        const double top_w  = c_world.y - static_cast<double>(bounds_.h) * 0.5;
        const double right_w = left_w + static_cast<double>(bounds_.w);
        const double bot_w   = top_w + static_cast<double>(bounds_.h);

        const int tx_min = static_cast<int>(std::floor(left_w / tile_px));
        const int tx_max = static_cast<int>(std::floor(right_w / tile_px));
        const int ty_min = std::max(0, static_cast<int>(std::floor(top_w / tile_px)));
        const int ty_max = std::min(max_tile - 1, static_cast<int>(std::floor(bot_w / tile_px)));

        for (int ty = ty_min; ty <= ty_max; ++ty) {
            for (int tx = tx_min; tx <= tx_max; ++tx) {
                const int wrapped_x = ((tx % max_tile) + max_tile) % max_tile;
                const float sx = ctr.x + static_cast<float>(static_cast<double>(tx) * tile_px - c_world.x);
                const float sy = ctr.y + static_cast<float>(static_cast<double>(ty) * tile_px - c_world.y);
                const RectF tr{std::floor(sx), std::floor(sy), std::ceil(tile_px) + 0.5f, std::ceil(tile_px) + 0.5f};

                const TextureHandle tex = provider_->getTileTexture(z_int, wrapped_x, ty);
                if (tex != 0) {
                    dl.drawImage(tr, tex, 0.0f);
                } else {
                    provider_->requestTile(z_int, wrapped_x, ty);
                }
            }
        }
    }

    // 3. Clustered file markers (SDF circles)
    for (size_t i = 0; i < markers_.size(); ++i) {
        const auto& m = markers_[i];
        const Vec2F sp = latLonToScreen(m.lat, m.lon);
        if (sp.x < bounds_.x - 16.0f || sp.x > bounds_.right() + 16.0f ||
            sp.y < bounds_.y - 16.0f || sp.y > bounds_.bottom() + 16.0f) {
            continue;
        }
        const bool hov = (static_cast<int32_t>(i) == hovered_marker_);
        const Color fill = m.pending ? theme.color.accent.primary : theme.color.status.info;
        const Color rim  = m.pending ? theme.color.accent.on_primary : theme.color.status.on_info;
        dl.drawCircle(sp, hov ? 9.5f : 7.5f, fill, rim, 2.0f);
    }

    // Legacy GeoPin list compatibility
    for (const auto& p : pins_) {
        const Vec2F sp = latLonToScreen(p.lat, p.lon);
        dl.drawCircle(sp, 6.5f, theme.color.accent.primary, Color::white(), 1.5f);
    }

    // 4. Interactive drop pin drawn above markers
    if (drop_pin_) {
        const Vec2F sp = latLonToScreen(drop_pin_->lat, drop_pin_->lon);
        dl.drawLine({sp.x, sp.y - 12.0f}, {sp.x, sp.y}, 3.0f, theme.color.status.danger);
        dl.drawCircle({sp.x, sp.y - 20.0f}, 9.5f, theme.color.status.danger, Color::white(), 2.5f);
    }

    // 5. Hovered marker tooltip
    if (hovered_marker_ >= 0 && static_cast<size_t>(hovered_marker_) < markers_.size()) {
        const auto& m = markers_[static_cast<size_t>(hovered_marker_)];
        const Vec2F sp = latLonToScreen(m.lat, m.lon);
        const bool is_pt = (ctx_ && ctx_->i18n().locale().rfind("pt", 0) == 0);
        const std::string unit_lbl = is_pt ? (m.count == 1 ? " arquivo" : " arquivos")
                                           : (m.count == 1 ? " file" : " files");
        std::string text = m.label.empty()
            ? (std::to_string(m.count) + unit_lbl)
            : (m.label + " — " + std::to_string(m.count) + unit_lbl);
        const float tw = std::clamp(static_cast<float>(text.size()) * 6.8f + 18.0f, 96.0f, 260.0f);
        const RectF tip{std::clamp(sp.x - tw * 0.5f, bounds_.x + 6.0f, bounds_.right() - tw - 6.0f),
                        std::max(bounds_.y + 6.0f, sp.y - 34.0f), tw, 24.0f};
        dl.drawRoundedRect(tip, theme.radius.xs, theme.color.bg.tooltip, theme.color.border.subtle, 1.0f);
        dl.drawText(tip, text, Color::white(), theme.typography.size_xs, FontFamilyKind::UiSans, 500,
                    TextAlignH::Center, TextAlignV::Middle);
    }

    // 5b. Floating visual zoom controls ([+] / [-]) in top-right corner
    const RectF zin_r = zoomInButtonRect();
    const RectF zout_r = zoomOutButtonRect();
    if (!zin_r.empty() && !zout_r.empty()) {
        dl.drawShadow(zin_r, CornerRadii::all(theme.radius.xs), theme.elevation.sm_blur, {0.0f, 2.0f}, theme.elevation.shadow_color);
        dl.drawRoundedRect(zin_r, theme.radius.xs,
                           hovered_zoom_btn_ == 0 ? theme.color.bg.surface_hover : theme.color.bg.surface_elevated,
                           hovered_zoom_btn_ == 0 ? theme.color.accent.primary : theme.color.border.def, 1.0f);
        dl.drawSvgIcon(zin_r.inset(Insets::all(7.0f)), "plus",
                       hovered_zoom_btn_ == 0 ? theme.color.accent.primary : theme.color.text.primary);

        dl.drawShadow(zout_r, CornerRadii::all(theme.radius.xs), theme.elevation.sm_blur, {0.0f, 2.0f}, theme.elevation.shadow_color);
        dl.drawRoundedRect(zout_r, theme.radius.xs,
                           hovered_zoom_btn_ == 1 ? theme.color.bg.surface_hover : theme.color.bg.surface_elevated,
                           hovered_zoom_btn_ == 1 ? theme.color.accent.primary : theme.color.border.def, 1.0f);
        dl.drawSvgIcon(zout_r.inset(Insets::all(7.0f)), "minus",
                       hovered_zoom_btn_ == 1 ? theme.color.accent.primary : theme.color.text.primary);
    }

    // 6. Coordinates + attribution bar
    std::ostringstream gps;
    gps << std::fixed << std::setprecision(4) << lat_ << ", " << lon_ << "  (z" << std::setprecision(1) << zoom_ << ")";
    const RectF coord_pill{bounds_.x + 8.0f, bounds_.bottom() - 26.0f, 196.0f, 20.0f};
    dl.drawRoundedRect(coord_pill, theme.radius.xs, theme.color.bg.canvas.withAlpha(0.82f), theme.color.border.subtle, 1.0f);
    dl.drawText(coord_pill, gps.str(), theme.color.text.secondary, 10.0f, FontFamilyKind::DisplayMono,
                400, TextAlignH::Center, TextAlignV::Middle);

    if (!attribution_.empty()) {
        const float aw = std::min(bounds_.w - 220.0f, static_cast<float>(attribution_.size()) * 6.0f + 16.0f);
        if (aw > 60.0f) {
            const RectF attr_pill{bounds_.right() - aw - 8.0f, bounds_.bottom() - 26.0f, aw, 20.0f};
            dl.drawRoundedRect(attr_pill, theme.radius.xs, theme.color.bg.canvas.withAlpha(0.82f),
                               theme.color.border.subtle, 1.0f);
            dl.drawText(attr_pill, attribution_, theme.color.text.muted, 9.5f, FontFamilyKind::UiSans,
                        400, TextAlignH::Center, TextAlignV::Middle);
        }
    }

    dl.popClip();
}

// 28. TaskQueuePanel
TaskQueuePanel::TaskQueuePanel(ApplicationContext* ctx) : Container(ctx) {}

void TaskQueuePanel::onRender(DrawList& dl, const ThemeTokens& theme) {
    dl.drawRoundedRect(bounds_, theme.radius.sm, theme.color.bg.surface_subtle, theme.color.border.subtle, 1.0f);
    float y = bounds_.y + 8.0f;
    for (const auto& t : tasks_) {
        if (y + 34.0f > bounds_.bottom()) break;
        dl.drawText({bounds_.x + 10.0f, y, bounds_.w - 70.0f, 16.0f}, t.name,
                    theme.color.text.primary, 11.5f, FontFamilyKind::UiSans, 500);
        dl.drawText({bounds_.right() - 60.0f, y, 50.0f, 16.0f},
                    std::to_string(static_cast<int>(std::round(t.progress * 100.0f))) + "%",
                    theme.color.accent.primary, 10.5f, FontFamilyKind::DisplayMono, 700, TextAlignH::Right);
        dl.drawRoundedRect({bounds_.x + 10.0f, y + 20.0f, bounds_.w - 20.0f, 4.0f}, 2.0f, theme.color.border.subtle);
        dl.drawRoundedRect({bounds_.x + 10.0f, y + 20.0f, (bounds_.w - 20.0f) * t.progress, 4.0f}, 2.0f,
                           t.completed ? theme.color.status.success : theme.color.accent.primary);
        y += 34.0f;
    }
}

// 29. CodeEditor (XML / JSON Syntax Coloring + Virtualized Scroll + Search + Clipboard)
CodeEditor::CodeEditor(ApplicationContext* ctx) : InputControl(ctx) { clip_children_ = true; }

void CodeEditor::setSourceCode(std::string code) {
    source_ = std::move(code);
    lines_.clear();
    std::istringstream iss(source_);
    std::string line;
    while (std::getline(iss, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        lines_.push_back(std::move(line));
    }
    scroll_line_ = std::clamp(scroll_line_, 0.0f, static_cast<float>(lines_.empty() ? 0 : lines_.size() - 1));
    recomputeSearchMatches();
    markVisualDirty();
}

void CodeEditor::setSearchQuery(std::string query) {
    search_query_ = std::move(query);
    recomputeSearchMatches();
    markVisualDirty();
}

void CodeEditor::recomputeSearchMatches() {
    search_match_count_ = 0;
    if (search_query_.empty()) return;
    std::string needle = search_query_;
    std::transform(needle.begin(), needle.end(), needle.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    for (const auto& ln : lines_) {
        std::string lower = ln;
        std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        size_t pos = 0;
        while ((pos = lower.find(needle, pos)) != std::string::npos) {
            ++search_match_count_;
            pos += needle.size();
        }
    }
}

void CodeEditor::setScrollLine(float line_offset) noexcept {
    const float max_line = static_cast<float>(lines_.empty() ? 0 : lines_.size() - 1);
    scroll_line_ = std::clamp(line_offset, 0.0f, max_line);
    markVisualDirty();
}

void CodeEditor::onWheelEvent(WheelEvent& ev) {
    if (!bounds_.contains(ev.pos)) return;
    if (hasMod(ev.mods, KeyMod::Shift)) {
        scroll_x_ = std::max(0.0f, scroll_x_ - ev.scroll_delta.y * 36.0f);
    } else {
        setScrollLine(scroll_line_ - ev.scroll_delta.y * 3.0f);
    }
    ev.consume();
}

void CodeEditor::onKeyEvent(KeyEvent& ev) {
    if (!ev.pressed) return;
    if (hasMod(ev.mods, KeyMod::Ctrl) && ev.scancode == SDL_SCANCODE_C) {
        if (!source_.empty()) {
            SDL_SetClipboardText(source_.c_str());
        }
        ev.consume();
        return;
    }
    if (ev.scancode == SDL_SCANCODE_PAGEDOWN) {
        setScrollLine(scroll_line_ + std::max(1.0f, bounds_.h / 18.0f - 2.0f));
        ev.consume();
    } else if (ev.scancode == SDL_SCANCODE_PAGEUP) {
        setScrollLine(scroll_line_ - std::max(1.0f, bounds_.h / 18.0f - 2.0f));
        ev.consume();
    }
}

void CodeEditor::onRender(DrawList& dl, const ThemeTokens& theme) {
    dl.drawRoundedRect(bounds_, theme.radius.sm, theme.color.bg.input,
                       focused_ ? theme.color.border.focus : theme.color.border.subtle, 1.0f);
    dl.pushClip(bounds_);

    const size_t digits = std::max<size_t>(3, std::to_string(std::max<size_t>(1, lines_.size())).size());
    const float gutter_w = static_cast<float>(digits) * 7.5f + 16.0f;
    const float line_h = 18.0f;
    const float font_sz = theme.typography.size_xs + 0.5f;
    const float char_w = font_sz * 0.60f;

    dl.drawRoundedRect({bounds_.x, bounds_.y, gutter_w, bounds_.h}, 0.0f, theme.color.bg.surface_subtle);
    dl.drawLine({bounds_.x + gutter_w, bounds_.y}, {bounds_.x + gutter_w, bounds_.bottom()},
                1.0f, theme.color.border.subtle);

    const size_t first_line = static_cast<size_t>(std::max(0.0f, std::floor(scroll_line_)));
    const size_t vis_lines = static_cast<size_t>(std::ceil(bounds_.h / line_h)) + 2;
    const size_t last_line = std::min(lines_.size(), first_line + vis_lines);

    std::string lower_query = search_query_;
    std::transform(lower_query.begin(), lower_query.end(), lower_query.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

    float y = bounds_.y + 6.0f - (scroll_line_ - static_cast<float>(first_line)) * line_h;
    const float code_x0 = bounds_.x + gutter_w + 8.0f - scroll_x_;

    for (size_t i = first_line; i < last_line; ++i) {
        if (y > bounds_.bottom()) break;

        // Diagnostic highlight if present on this line
        for (const auto& d : diagnostics_) {
            if (d.line == static_cast<int>(i + 1)) {
                const Color dc = d.is_error ? theme.color.status.danger : theme.color.status.warning;
                dl.drawRoundedRect({bounds_.x + gutter_w + 1.0f, y, bounds_.w - gutter_w - 2.0f, line_h},
                                   0.0f, dc.withAlpha(0.14f));
                break;
            }
        }

        // Line number
        dl.drawText({bounds_.x + 2.0f, y, gutter_w - 8.0f, line_h}, std::to_string(i + 1),
                    theme.color.text.muted, font_sz - 0.5f, FontFamilyKind::DisplayMono, 400, TextAlignH::Right);

        const std::string& ln = lines_[i];
        dl.pushClip({bounds_.x + gutter_w + 2.0f, bounds_.y, std::max(0.0f, bounds_.w - gutter_w - 10.0f), bounds_.h});

        // Search highlight spans
        if (!lower_query.empty()) {
            std::string lower_ln = ln;
            std::transform(lower_ln.begin(), lower_ln.end(), lower_ln.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            size_t spos = 0;
            while ((spos = lower_ln.find(lower_query, spos)) != std::string::npos) {
                const float hx = code_x0 + static_cast<float>(spos) * char_w;
                const float hw = static_cast<float>(lower_query.size()) * char_w;
                dl.drawRoundedRect({hx, y + 1.0f, hw, line_h - 2.0f}, 2.0f,
                                   theme.color.accent.primary.withAlpha(0.32f));
                spos += lower_query.size();
            }
        }

        // Lightweight XML lexical coloring using ThemeTokens only (zero hardcoded hex!)
        size_t pos = 0;
        float pen_x = code_x0;
        auto emitTok = [&](std::string_view sv, Color col) {
            if (sv.empty()) return;
            const float w = measureLayoutTextWidth(ctx_, sv, FontFamilyKind::DisplayMono, font_sz, 400);
            if (pen_x + w >= bounds_.x + gutter_w && pen_x <= bounds_.right()) {
                dl.drawText({pen_x, y, w + 4.0f, line_h}, std::string(sv), col,
                            font_sz, FontFamilyKind::DisplayMono);
            }
            pen_x += w;
        };

        while (pos < ln.size()) {
            if (ln.compare(pos, 4, "<!--") == 0) {
                const size_t end = ln.find("-->", pos + 4);
                const size_t len = (end == std::string::npos) ? (ln.size() - pos) : (end + 3 - pos);
                emitTok(std::string_view(ln).substr(pos, len), theme.color.text.muted);
                pos += len;
            } else if (ln[pos] == '<') {
                size_t p = pos + 1;
                if (p < ln.size() && (ln[p] == '/' || ln[p] == '?' || ln[p] == '!')) ++p;
                while (p < ln.size() && !std::isspace(static_cast<unsigned char>(ln[p])) &&
                       ln[p] != '>' && ln[p] != '/') {
                    ++p;
                }
                emitTok(std::string_view(ln).substr(pos, p - pos), theme.color.accent.secondary);
                pos = p;
                // Parse attributes until '>'
                while (pos < ln.size() && ln[pos] != '>') {
                    if (std::isspace(static_cast<unsigned char>(ln[pos]))) {
                        size_t sp_end = pos + 1;
                        while (sp_end < ln.size() && std::isspace(static_cast<unsigned char>(ln[sp_end]))) ++sp_end;
                        emitTok(std::string_view(ln).substr(pos, sp_end - pos), theme.color.text.primary);
                        pos = sp_end;
                    } else if (ln[pos] == '"' || ln[pos] == '\'') {
                        const char q = ln[pos];
                        size_t q_end = ln.find(q, pos + 1);
                        const size_t len = (q_end == std::string::npos) ? (ln.size() - pos) : (q_end + 1 - pos);
                        emitTok(std::string_view(ln).substr(pos, len), theme.color.accent.primary);
                        pos += len;
                    } else if (ln[pos] == '/' || ln[pos] == '?' || ln[pos] == '=') {
                        emitTok(std::string_view(ln).substr(pos, 1), theme.color.text.muted);
                        ++pos;
                    } else {
                        size_t a_end = pos + 1;
                        while (a_end < ln.size() && !std::isspace(static_cast<unsigned char>(ln[a_end])) &&
                               ln[a_end] != '=' && ln[a_end] != '>' && ln[a_end] != '/' &&
                               ln[a_end] != '"' && ln[a_end] != '\'') {
                            ++a_end;
                        }
                        emitTok(std::string_view(ln).substr(pos, a_end - pos), theme.color.status.info);
                        pos = a_end;
                    }
                }
                if (pos < ln.size() && ln[pos] == '>') {
                    emitTok(std::string_view(ln).substr(pos, 1), theme.color.accent.secondary);
                    ++pos;
                }
            } else {
                const size_t next_lt = ln.find('<', pos);
                const size_t len = (next_lt == std::string::npos) ? (ln.size() - pos) : (next_lt - pos);
                emitTok(std::string_view(ln).substr(pos, len), theme.color.text.primary);
                pos += len;
            }
        }
        dl.popClip();
        y += line_h;
    }

    // Scrollbar thumb
    if (lines_.size() > vis_lines && bounds_.h > 24.0f) {
        const float frac = std::clamp(static_cast<float>(vis_lines) / static_cast<float>(lines_.size()), 0.08f, 1.0f);
        const float thumb_h = std::max(20.0f, (bounds_.h - 8.0f) * frac);
        const float max_scroll = std::max(1.0f, static_cast<float>(lines_.size() - 1));
        const float thumb_y = bounds_.y + 4.0f + (scroll_line_ / max_scroll) * (bounds_.h - 8.0f - thumb_h);
        dl.drawRoundedRect({bounds_.right() - 7.0f, thumb_y, 4.0f, thumb_h}, 2.0f, theme.color.border.def);
    }

    dl.popClip();
}

// 30. DesignerCanvas (WYSIWYG Drag + 8 Resize Handles + Smart Snap Guides + Offscreen PNG!)
DesignerCanvas::DesignerCanvas(ApplicationContext* ctx) : InteractivePlotCanvas(ctx) {
    grid_divisions_ = 8;
    clip_children_ = true;
}

void DesignerCanvas::setSelectedId(uint64_t id, bool emit_signal) {
    for (auto& it : items_) {
        it.selected = (id != 0 && it.id == id);
    }
    markVisualDirty();
    if (emit_signal) onSelectionChanged.emit(id);
}

uint64_t DesignerCanvas::selectedId() const noexcept {
    for (const auto& it : items_) {
        if (it.selected) return it.id;
    }
    return 0;
}

RectF DesignerCanvas::canvasViewportRect() const noexcept {
    const float w = canvas_size_.x * zoom_;
    const float h = canvas_size_.y * zoom_;
    // Center the logical instrument viewport when smaller than bounds, otherwise inset from top-left
    const float ox = (bounds_.w >= w + 16.0f) ? (bounds_.x + (bounds_.w - w) * 0.5f) : (bounds_.x + 8.0f);
    const float oy = (bounds_.h >= h + 16.0f) ? (bounds_.y + (bounds_.h - h) * 0.5f) : (bounds_.y + 8.0f);
    return {ox, oy, w, h};
}

Vec2F DesignerCanvas::screenToCanvas(Vec2F p) const noexcept {
    const RectF vp = canvasViewportRect();
    const float inv_z = (zoom_ > 1e-4f) ? (1.0f / zoom_) : 1.0f;
    return {(p.x - vp.x) * inv_z, (p.y - vp.y) * inv_z};
}

RectF DesignerCanvas::itemScreenRect(const DesignerItem& it) const noexcept {
    const RectF vp = canvasViewportRect();
    return {vp.x + it.rect.x * zoom_, vp.y + it.rect.y * zoom_, it.rect.w * zoom_, it.rect.h * zoom_};
}

DesignerCanvas::DragMode DesignerCanvas::hitResizeHandle(const RectF& r, Vec2F p) const noexcept {
    const float hr = 6.0f;
    auto hit = [&](float hx, float hy) {
        return std::abs(p.x - hx) <= hr && std::abs(p.y - hy) <= hr;
    };
    if (hit(r.x, r.y)) return DragMode::ResizeTL;
    if (hit(r.right(), r.y)) return DragMode::ResizeTR;
    if (hit(r.x, r.bottom())) return DragMode::ResizeBL;
    if (hit(r.right(), r.bottom())) return DragMode::ResizeBR;
    if (hit(r.center().x, r.y)) return DragMode::ResizeT;
    if (hit(r.center().x, r.bottom())) return DragMode::ResizeB;
    if (hit(r.x, r.center().y)) return DragMode::ResizeL;
    if (hit(r.right(), r.center().y)) return DragMode::ResizeR;
    return DragMode::None;
}

void DesignerCanvas::onWheelEvent(WheelEvent& ev) {
    if (!bounds_.contains(ev.pos)) return;
    if (hasMod(ev.mods, KeyMod::Ctrl)) {
        setZoom(zoom_ * (ev.scroll_delta.y > 0.0f ? 1.12f : 0.89f));
        ev.consume();
    }
}

void DesignerCanvas::onPointerEvent(PointerEvent& ev) {
    InteractivePlotCanvas::onPointerEvent(ev);
    if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Right) {
        uint64_t hit_id = 0;
        for (auto it = items_.rbegin(); it != items_.rend(); ++it) {
            if (!it->visible) continue;
            if (itemScreenRect(*it).contains(ev.pos)) {
                hit_id = it->id;
                break;
            }
        }
        onContextMenuRequested.emit(hit_id, screenToCanvas(ev.pos));
        ev.consume();
        return;
    }

    if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        dragging_id_ = 0;
        drag_mode_ = DragMode::None;
        snap_guide_x_.reset();
        snap_guide_y_.reset();

        // Check resize handles on currently selected item first
        for (auto it = items_.rbegin(); it != items_.rend(); ++it) {
            if (!it->visible || !it->selected || it->locked) continue;
            const DragMode mode = hitResizeHandle(itemScreenRect(*it), ev.pos);
            if (mode != DragMode::None) {
                dragging_id_ = it->id;
                drag_mode_ = mode;
                drag_start_canvas_ = screenToCanvas(ev.pos);
                drag_start_rect_ = it->rect;
                ev.consume();
                return;
            }
        }

        // Hit-test item bodies top-to-bottom
        for (auto it = items_.rbegin(); it != items_.rend(); ++it) {
            if (!it->visible) continue;
            const RectF screen_r = itemScreenRect(*it);
            if (screen_r.contains(ev.pos)) {
                for (auto& o : items_) o.selected = false;
                it->selected = true;
                if (!it->locked) {
                    dragging_id_ = it->id;
                    drag_mode_ = DragMode::Move;
                    const Vec2F cp = screenToCanvas(ev.pos);
                    drag_offset_ = {cp.x - it->rect.x, cp.y - it->rect.y};
                    drag_start_canvas_ = cp;
                    drag_start_rect_ = it->rect;
                }
                onSelectionChanged.emit(it->id);
                markVisualDirty();
                ev.consume();
                return;
            }
        }

        // Clicked empty canvas -> clear selection
        bool had_sel = false;
        for (auto& o : items_) {
            if (o.selected) { o.selected = false; had_sel = true; }
        }
        if (had_sel) {
            onSelectionChanged.emit(0);
            markVisualDirty();
        }
    } else if (ev.kind == PointerEventKind::Move && dragging_id_ != 0 && drag_mode_ != DragMode::None) {
        const Vec2F cp = screenToCanvas(ev.pos);
        auto snapVal = [&](float v) { return std::round(v / snap_grid_) * snap_grid_; };
        snap_guide_x_.reset();
        snap_guide_y_.reset();

        for (auto& it : items_) {
            if (it.id != dragging_id_) continue;
            if (drag_mode_ == DragMode::Move) {
                float nx = snapVal(cp.x - drag_offset_.x);
                float ny = snapVal(cp.y - drag_offset_.y);

                // Smart alignment snap to sibling edges & centers (within 5dp tolerance)
                constexpr float kSnapTol = 5.0f;
                for (const auto& other : items_) {
                    if (other.id == it.id || !other.visible) continue;
                    if (std::abs(nx - other.rect.x) <= kSnapTol) { nx = other.rect.x; snap_guide_x_ = other.rect.x; }
                    else if (std::abs((nx + it.rect.w * 0.5f) - other.rect.center().x) <= kSnapTol) {
                        nx = other.rect.center().x - it.rect.w * 0.5f;
                        snap_guide_x_ = other.rect.center().x;
                    }
                    if (std::abs(ny - other.rect.y) <= kSnapTol) { ny = other.rect.y; snap_guide_y_ = other.rect.y; }
                    else if (std::abs((ny + it.rect.h * 0.5f) - other.rect.center().y) <= kSnapTol) {
                        ny = other.rect.center().y - it.rect.h * 0.5f;
                        snap_guide_y_ = other.rect.center().y;
                    }
                }
                it.rect.x = std::clamp(nx, 0.0f, std::max(0.0f, canvas_size_.x - it.rect.w));
                it.rect.y = std::clamp(ny, 0.0f, std::max(0.0f, canvas_size_.y - it.rect.h));
                onItemMoved.emit(it.id, it.rect);
            } else {
                const float dx = snapVal(cp.x - drag_start_canvas_.x);
                const float dy = snapVal(cp.y - drag_start_canvas_.y);
                RectF nr = drag_start_rect_;
                constexpr float kMinSz = 16.0f;
                const bool left   = (drag_mode_ == DragMode::ResizeTL || drag_mode_ == DragMode::ResizeL || drag_mode_ == DragMode::ResizeBL);
                const bool right  = (drag_mode_ == DragMode::ResizeTR || drag_mode_ == DragMode::ResizeR || drag_mode_ == DragMode::ResizeBR);
                const bool top    = (drag_mode_ == DragMode::ResizeTL || drag_mode_ == DragMode::ResizeT || drag_mode_ == DragMode::ResizeTR);
                const bool bottom = (drag_mode_ == DragMode::ResizeBL || drag_mode_ == DragMode::ResizeB || drag_mode_ == DragMode::ResizeBR);

                if (left) {
                    const float new_x = std::clamp(drag_start_rect_.x + dx, 0.0f, drag_start_rect_.right() - kMinSz);
                    nr.w = drag_start_rect_.right() - new_x;
                    nr.x = new_x;
                }
                if (right) {
                    nr.w = std::clamp(drag_start_rect_.w + dx, kMinSz, canvas_size_.x - nr.x);
                }
                if (top) {
                    const float new_y = std::clamp(drag_start_rect_.y + dy, 0.0f, drag_start_rect_.bottom() - kMinSz);
                    nr.h = drag_start_rect_.bottom() - new_y;
                    nr.y = new_y;
                }
                if (bottom) {
                    nr.h = std::clamp(drag_start_rect_.h + dy, kMinSz, canvas_size_.y - nr.y);
                }
                it.rect = nr;
                onItemResized.emit(it.id, it.rect);
            }
            markVisualDirty();
            ev.consume();
            break;
        }
    } else if (ev.kind == PointerEventKind::Up && dragging_id_ != 0) {
        for (const auto& it : items_) {
            if (it.id == dragging_id_) {
                if (it.rect.x != drag_start_rect_.x || it.rect.y != drag_start_rect_.y ||
                    it.rect.w != drag_start_rect_.w || it.rect.h != drag_start_rect_.h) {
                    onItemCommitted.emit(it.id, drag_start_rect_, it.rect);
                }
                break;
            }
        }
        dragging_id_ = 0;
        drag_mode_ = DragMode::None;
        snap_guide_x_.reset();
        snap_guide_y_.reset();
        markVisualDirty();
    }
}

void DesignerCanvas::renderItemVisual(DrawList& dl, const DesignerItem& it, const RectF& r, float scale,
                                      const ThemeTokens& theme, bool show_editor_chrome) const {
    if (!it.visible) return;
    const Color bdr = (show_editor_chrome && it.selected) ? theme.color.accent.primary : theme.color.border.def;
    const float bdr_w = (show_editor_chrome && it.selected) ? 1.5f : 1.0f;

    switch (it.kind) {
        case DesignerItemKind::ShapeRect: {
            dl.drawRoundedRect(r, theme.radius.xs * scale,
                               it.fill_color.value_or(theme.color.bg.surface_elevated),
                               show_editor_chrome && it.selected ? theme.color.accent.primary : Color::transparent(),
                               show_editor_chrome && it.selected ? 1.5f : 0.0f);
            break;
        }
        case DesignerItemKind::Label: {
            if (show_editor_chrome && it.selected) {
                dl.drawRoundedRect(r, theme.radius.xs, Color::transparent(), theme.color.accent.primary, 1.0f);
            }
            dl.drawText(r, it.text.empty() ? it.name : it.text,
                        it.text_color.value_or(theme.color.text.primary),
                        std::max(8.0f, it.font_size * scale), FontFamilyKind::UiSans, 500,
                        TextAlignH::Center, TextAlignV::Middle);
            break;
        }
        case DesignerItemKind::Image:
        case DesignerItemKind::MultiFrameImage: {
            if (it.texture != 0) {
                RectF uv{0.0f, 0.0f, 1.0f, 1.0f};
                if (it.filmstrip_frames > 1) {
                    const int32_t frame = std::clamp(static_cast<int32_t>(std::round(it.value_norm * (it.filmstrip_frames - 1))),
                                                     0, it.filmstrip_frames - 1);
                    if (it.filmstrip_horizontal) {
                        uv.w = 1.0f / static_cast<float>(it.filmstrip_frames);
                        uv.x = static_cast<float>(frame) * uv.w;
                    } else {
                        uv.h = 1.0f / static_cast<float>(it.filmstrip_frames);
                        uv.y = static_cast<float>(frame) * uv.h;
                    }
                }
                dl.drawImage(r, it.texture, 0.0f, uv);
                if (show_editor_chrome && it.selected) {
                    dl.drawRoundedRect(r, 0.0f, Color::transparent(), theme.color.accent.primary, 1.5f);
                }
            } else {
                dl.drawRoundedRect(r, theme.radius.xs, theme.color.bg.surface_subtle, bdr, bdr_w);
                dl.drawText(r, it.name, theme.color.text.muted, 10.0f * scale, FontFamilyKind::DisplayMono,
                            400, TextAlignH::Center, TextAlignV::Middle);
            }
            break;
        }
        case DesignerItemKind::Knob: {
            if (it.texture != 0 && it.filmstrip_frames > 1) {
                RectF uv{0.0f, 0.0f, 1.0f, 1.0f};
                const int32_t frame = std::clamp(static_cast<int32_t>(std::round(it.value_norm * (it.filmstrip_frames - 1))),
                                                 0, it.filmstrip_frames - 1);
                if (it.filmstrip_horizontal) {
                    uv.w = 1.0f / static_cast<float>(it.filmstrip_frames);
                    uv.x = static_cast<float>(frame) * uv.w;
                } else {
                    uv.h = 1.0f / static_cast<float>(it.filmstrip_frames);
                    uv.y = static_cast<float>(frame) * uv.h;
                }
                dl.drawImage(r, it.texture, 0.0f, uv);
            } else {
                const float rad = std::max(8.0f, std::min(r.w, r.h) * 0.36f);
                const Vec2F ctr{r.center().x, r.y + rad + 4.0f * scale};
                dl.drawArc(ctr, rad, 2.8f * scale, 135.0f, 270.0f, theme.color.music.knob_arc_track);
                dl.drawArc(ctr, rad, 2.8f * scale, 135.0f, 270.0f * std::clamp(it.value_norm, 0.0f, 1.0f),
                           theme.color.music.knob_arc_fill);
                dl.drawCircle(ctr, rad * 0.72f, theme.color.bg.surface_elevated, bdr, bdr_w);
                dl.drawText({r.x, r.bottom() - 16.0f * scale, r.w, 16.0f * scale},
                            it.text.empty() ? it.name : it.text,
                            it.text_color.value_or(theme.color.text.primary),
                            10.0f * scale, FontFamilyKind::UiSans, 500, TextAlignH::Center, TextAlignV::Middle);
            }
            if (show_editor_chrome && it.selected) {
                dl.drawRoundedRect(r, theme.radius.xs, Color::transparent(), theme.color.accent.primary, 1.2f);
            }
            break;
        }
        case DesignerItemKind::Slider: {
            dl.drawRoundedRect(r, theme.radius.xs, theme.color.bg.surface_subtle, bdr, bdr_w);
            const bool vertical = (r.h >= r.w);
            const float norm = std::clamp(it.value_norm, 0.0f, 1.0f);
            if (vertical) {
                const float fh = r.h * norm;
                dl.drawRoundedRect({r.center().x - 2.5f * scale, r.bottom() - fh, 5.0f * scale, fh},
                                   2.0f, theme.color.accent.primary);
            } else {
                const float fw = r.w * norm;
                dl.drawRoundedRect({r.x, r.center().y - 2.5f * scale, fw, 5.0f * scale},
                                   2.0f, theme.color.accent.primary);
            }
            break;
        }
        case DesignerItemKind::Button:
        case DesignerItemKind::Menu: {
            dl.drawRoundedRect(r, theme.radius.sm * scale,
                               it.fill_color.value_or(theme.color.bg.surface_elevated), bdr, bdr_w);
            dl.drawText(r, it.text.empty() ? it.name : it.text,
                        it.text_color.value_or(theme.color.text.primary),
                        11.0f * scale, FontFamilyKind::UiSans, 500, TextAlignH::Center, TextAlignV::Middle);
            break;
        }
        case DesignerItemKind::XYPad: {
            dl.drawRoundedRect(r, theme.radius.sm * scale, theme.color.bg.canvas, bdr, bdr_w);
            dl.drawLine({r.center().x, r.y}, {r.center().x, r.bottom()}, 1.0f, theme.color.border.subtle);
            dl.drawLine({r.x, r.center().y}, {r.right(), r.center().y}, 1.0f, theme.color.border.subtle);
            dl.drawCircle(r.center(), 5.0f * scale, theme.color.accent.primary, Color::white(), 1.2f);
            break;
        }
        case DesignerItemKind::Keyboard: {
            dl.drawRoundedRect(r, theme.radius.xs, theme.color.bg.canvas, bdr, bdr_w);
            constexpr int kWhite = 28;
            const float kw = r.w / static_cast<float>(kWhite);
            for (int k = 0; k < kWhite; ++k) {
                dl.drawRoundedRect({r.x + k * kw + 0.5f, r.y + 1.0f, std::max(1.0f, kw - 1.0f), r.h - 2.0f},
                                   1.0f, theme.color.music.key_white);
            }
            for (int k = 0; k < kWhite; ++k) {
                const int m = k % 7;
                if (m == 2 || m == 6) continue;
                dl.drawRoundedRect({r.x + (k + 0.7f) * kw, r.y + 1.0f, kw * 0.6f, r.h * 0.58f},
                                   1.0f, theme.color.music.key_black);
            }
            break;
        }
        case DesignerItemKind::Custom:
        default: {
            dl.drawRoundedRect(r, theme.radius.sm * scale, theme.color.bg.surface_elevated, bdr, bdr_w);
            dl.drawText(r, it.name, theme.color.text.primary, 11.0f * scale, FontFamilyKind::DisplayMono,
                        it.selected ? 600 : 400, TextAlignH::Center, TextAlignV::Middle);
            break;
        }
    }
}

void DesignerCanvas::onRender(DrawList& dl, const ThemeTokens& theme) {
    InteractivePlotCanvas::onRender(dl, theme);
    dl.pushClip(bounds_);

    const RectF vp = canvasViewportRect();
    // Instrument artboard backdrop
    dl.drawShadow(vp, CornerRadii::all(theme.radius.sm), theme.elevation.md_blur, {0.0f, 4.0f},
                  theme.elevation.shadow_color);
    dl.drawRoundedRect(vp, 0.0f, canvas_bg_color_.value_or(theme.color.bg.surface),
                       theme.color.border.strong, 1.0f);
    if (canvas_bg_tex_ != 0) {
        dl.drawImage(vp, canvas_bg_tex_, 0.0f);
    }

    dl.pushClip(vp);
    for (const auto& it : items_) {
        const RectF r = itemScreenRect(it);
        renderItemVisual(dl, it, r, zoom_, theme, true);
    }

    // Smart alignment snap guides
    if (snap_guide_x_.has_value()) {
        const float gx = vp.x + (*snap_guide_x_) * zoom_;
        dl.drawLine({gx, vp.y}, {gx, vp.bottom()}, 1.0f, theme.color.accent.primary);
    }
    if (snap_guide_y_.has_value()) {
        const float gy = vp.y + (*snap_guide_y_) * zoom_;
        dl.drawLine({vp.x, gy}, {vp.right(), gy}, 1.0f, theme.color.accent.primary);
    }
    dl.popClip();

    // Draw 8 resize handles above clipped artboard for selected item
    for (const auto& it : items_) {
        if (!it.visible || !it.selected) continue;
        const RectF r = itemScreenRect(it);
        const float hs = 6.0f;
        const Vec2F pts[8] = {
            {r.x, r.y}, {r.center().x, r.y}, {r.right(), r.y}, {r.right(), r.center().y},
            {r.right(), r.bottom()}, {r.center().x, r.bottom()}, {r.x, r.bottom()}, {r.x, r.center().y}
        };
        for (const auto& pt : pts) {
            dl.drawRoundedRect({pt.x - hs * 0.5f, pt.y - hs * 0.5f, hs, hs}, 1.0f,
                               theme.color.accent.primary, theme.color.accent.on_primary, 1.0f);
        }
    }

    dl.popClip();
}

std::vector<uint8_t> DesignerCanvas::renderToOffscreenPng(OffscreenSdfRenderer& renderer,
                                                          const ThemeTokens& theme,
                                                          bool exclude_interactive_controls) const {
    const int32_t w = std::max(1, static_cast<int32_t>(std::round(canvas_size_.x)));
    const int32_t h = std::max(1, static_cast<int32_t>(std::round(canvas_size_.y)));
    const SurfaceHandle surf = renderer.createSurface(nullptr, w, h, false);
    if (surf == 0) return {};

    DrawList dl;
    const RectF vp{0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h)};
    const Color bg = canvas_bg_color_.value_or(theme.color.bg.surface);
    dl.drawRoundedRect(vp, 0.0f, bg);
    if (canvas_bg_tex_ != 0) {
        dl.drawImage(vp, canvas_bg_tex_, 0.0f);
    }
    for (const auto& it : items_) {
        if (!it.visible) continue;
        if (exclude_interactive_controls &&
            (it.kind == DesignerItemKind::Knob || it.kind == DesignerItemKind::Slider ||
             it.kind == DesignerItemKind::Button || it.kind == DesignerItemKind::Menu ||
             it.kind == DesignerItemKind::XYPad || it.kind == DesignerItemKind::Keyboard)) {
            continue;
        }
        renderItemVisual(dl, it, it.rect, 1.0f, theme, false);
    }
    renderer.renderFrame(surf, dl, bg, 1.0f);
    auto png = renderer.encodeSurfacePng(surf);
    renderer.destroySurface(surf);
    return png;
}

} // namespace gauderio::ui

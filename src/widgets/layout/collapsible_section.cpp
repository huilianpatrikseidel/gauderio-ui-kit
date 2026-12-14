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

} // namespace gauderio::ui

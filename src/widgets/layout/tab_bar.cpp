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

// 12. TabBar (Transparent + 2dp Accent Line ONLY!)
TabBar::TabBar(ApplicationContext* ctx) : Control(ctx) {
    style().height = 34.0f;
    style().flex_shrink = 0.0f;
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
    slot_strip::animateIndicator(this, ctx_, indicator_anim_id_, indicator_idx_,
                                 static_cast<float>(active_idx_), emit_signal);
    markVisualDirty();
    if (emit_signal) onSelectionChanged.emit(active_idx_);
}

void TabBar::onPointerEvent(PointerEvent& ev) {
    Control::onPointerEvent(ev);
    if (tabs_.empty() || bounds_.w <= 0.0f) return;
    const int32_t idx = slot_strip::hitSlotIndex(bounds_, tabs_.size(), ev.pos.x);
    if (ev.kind == PointerEventKind::Move) {
        if (hovered_idx_ != idx) { hovered_idx_ = idx; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Leave) {
        if (hovered_idx_ != -1) { hovered_idx_ = -1; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left && idx >= 0) {
        setActiveIndex(static_cast<size_t>(idx), true);
        ev.consume();
    }
}

void TabBar::onRender(DrawList& dl, const ThemeTokens& theme) {
    if (tabs_.empty()) return;
    dl.drawLine({bounds_.x, bounds_.bottom() - 1.0f}, {bounds_.right(), bounds_.bottom() - 1.0f},
                1.0f, theme.color.border.subtle);
    const float w = bounds_.w / static_cast<float>(tabs_.size());
    const bool top_edge = (tab_style_ == TabStyle::TopLine);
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
            slot_strip::drawHoverUnderline(dl, theme, r, top_edge, 12.0f);
        }
    }
    slot_strip::drawGlidingAccentIndicator(dl, theme, bounds_, tabs_.size(),
                                           indicator_idx_, top_edge, 8.0f);
}

} // namespace gauderio::ui

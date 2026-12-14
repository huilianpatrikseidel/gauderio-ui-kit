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

// 64. Listbox
Listbox::Listbox(ApplicationContext* ctx) : SelectableListBase(ctx) {}

void Listbox::setItems(std::vector<std::string> items) {
    items_ = std::move(items);
    if (item_tooltips_.size() != items_.size()) item_tooltips_.clear();
    configureListMetrics(0.0f, 28.0f, items_.size());
    pruneSelectionToCurrentItems();
    markVisualDirty();
}

size_t Listbox::selectedIndex() const noexcept {
    if (selected_id_ == 0 || selected_id_ > items_.size()) return 0;
    return static_cast<size_t>(selected_id_ - 1);
}

std::string Listbox::tooltipForPoint(Vec2F pos) const {
    const int64_t idx = rowIndexAtPoint(pos);
    if (idx < 0 || static_cast<size_t>(idx) >= items_.size()) return tooltipText();
    const size_t uidx = static_cast<size_t>(idx);
    if (uidx < item_tooltips_.size() && !item_tooltips_[uidx].empty()) {
        return item_tooltips_[uidx];
    }
    return items_[uidx];
}

void Listbox::onPrimaryRowChanged(RowId /*id*/, int64_t idx) {
    if (idx >= 0) {
        onSelectionChanged.emit(static_cast<size_t>(idx));
    }
}

void Listbox::setSelectedIndex(size_t idx, bool emit_signal) {
    if (idx >= items_.size()) return;
    const RowId rid = static_cast<RowId>(idx + 1);
    anchor_id_ = rid;
    applyRowSelection({rid}, rid, emit_signal);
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
        const RowId rid = static_cast<RowId>(i + 1);
        const bool sel = isRowSelected(rid);
        const bool primary = (rid == selected_id_);
        const bool hov = (!sel && static_cast<int64_t>(i) == hovered_row_idx_);
        drawRowHighlight(dl, theme, r, sel, primary, hov, false, true);
        const std::string elided = elideLayoutTextTail(ctx_, items_[i], std::max(10.0f, r.w - 16.0f),
                                                      FontFamilyKind::UiSans, theme.typography.size_sm, 400);
        dl.drawText({r.x + 8.0f, r.y, r.w - 16.0f, r.h}, elided,
                    (sel || hov) ? theme.color.text.primary : theme.color.text.secondary, theme.typography.size_sm);
    }
    dl.popClip();
}

} // namespace gauderio::ui

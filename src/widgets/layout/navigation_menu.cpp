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

} // namespace gauderio::ui

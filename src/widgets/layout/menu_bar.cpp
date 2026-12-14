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

// 13. MenuBar
MenuBar::MenuBar(ApplicationContext* ctx) : Control(ctx) { style().height = 28.0f; }

void MenuBar::onPointerEvent(PointerEvent& ev) {
    Control::onPointerEvent(ev);
    if (titles_.empty()) return;
    const auto rects = slot_strip::computeMenuItemRects(
        ctx_, titles_, bounds_.x, bounds_.y, bounds_.h, 60.0f);
    int32_t idx = -1;
    for (size_t i = 0; i < rects.size(); ++i) {
        if (rects[i].contains(ev.pos)) { idx = static_cast<int32_t>(i); break; }
    }
    if (ev.kind == PointerEventKind::Move) {
        if (hovered_ != idx) { hovered_ = idx; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Leave) {
        if (hovered_ != -1) { hovered_ = -1; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Down && idx >= 0) {
        onMenuSelected.emit(static_cast<size_t>(idx), titles_[static_cast<size_t>(idx)]);
        ev.consume();
    }
}

void MenuBar::onRender(DrawList& dl, const ThemeTokens& theme) {
    const auto rects = slot_strip::computeMenuItemRects(
        ctx_, titles_, bounds_.x, bounds_.y, bounds_.h, 60.0f);
    slot_strip::drawMenuItemRects(dl, theme, titles_, rects, hovered_, -1);
}

} // namespace gauderio::ui

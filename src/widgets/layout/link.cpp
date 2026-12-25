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

Link::Link(std::string label, std::string href, ApplicationContext* ctx)
    : Control(ctx), label_(std::move(label)), href_(std::move(href)) {
    style().height = 22.0f;
}

void Link::onPointerEvent(PointerEvent& ev) {
    Control::onPointerEvent(ev);
    if (ev.kind == PointerEventKind::Up && ev.button == PointerButton::Left &&
        enabled_ && bounds_.contains(ev.pos)) {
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

} // namespace gauderio::ui

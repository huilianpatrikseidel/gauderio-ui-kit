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
    const float grip_r = std::min(1.5f, theme.radius.xs);
    if (vertical_) {
        dl.drawLine({bounds_.x, bounds_.center().y}, {bounds_.right(), bounds_.center().y},
                    (hovered_ || dragging_) ? 2.0f : 1.0f, col);
        const float gw = 38.0f;
        const RectF grip{bounds_.center().x - gw * 0.5f, bounds_.center().y - 1.5f, gw, 3.0f};
        dl.drawRoundedRect(grip, grip_r, (hovered_ || dragging_) ? theme.color.accent.primary : theme.color.border.def);
    } else {
        dl.drawLine({bounds_.center().x, bounds_.y}, {bounds_.center().x, bounds_.bottom()},
                    (hovered_ || dragging_) ? 2.0f : 1.0f, col);
        const float gh = 38.0f;
        const RectF grip{bounds_.center().x - 1.5f, bounds_.center().y - gh * 0.5f, 3.0f, gh};
        dl.drawRoundedRect(grip, grip_r, (hovered_ || dragging_) ? theme.color.accent.primary : theme.color.border.def);
    }
}

} // namespace gauderio::ui

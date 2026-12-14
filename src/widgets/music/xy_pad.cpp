#include "guik/widgets/music/music_widgets.hpp"
#include "guik/core/application.hpp"
#include "guik/core/text_layout.hpp"
#include "music_internal.hpp"

#include <SDL3/SDL_scancode.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iomanip>
#include <sstream>

namespace gauderio::ui {

using namespace detail;

// ============================================================================
// 81. XYPad
// ============================================================================
XYPad::XYPad(ApplicationContext* ctx) : InteractivePlotCanvas(ctx) {
    style().height = 200.0f;
    trail_ = {{0.24, 0.25}, {0.36, 0.42}, {0.50, 0.48}, {0.68, 0.67}};
}

void XYPad::setXY(double x_norm, double y_norm, bool emit_signal) {
    xy_ = {std::clamp(x_norm, 0.0, 1.0), std::clamp(y_norm, 0.0, 1.0)};
    trail_.push_back(xy_);
    if (trail_.size() > 16) trail_.erase(trail_.begin());
    markVisualDirty();
    if (emit_signal) onValueChanged.emit(xy_.x, xy_.y);
}

void XYPad::onPointerEvent(PointerEvent& ev) {
    InteractivePlotCanvas::onPointerEvent(ev);
    if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        dragging_ = true;
        auto d = screenToData(ev.pos);
        setXY(d.x, d.y, true);
        ev.consume();
    } else if (ev.kind == PointerEventKind::Move && dragging_) {
        auto d = screenToData(ev.pos);
        setXY(d.x, d.y, true);
        ev.consume();
    } else if (ev.kind == PointerEventKind::Up) {
        dragging_ = false;
    }
}

void XYPad::onRender(DrawList& dl, const ThemeTokens& theme) {
    InteractivePlotCanvas::onRender(dl, theme);
    for (size_t i = 0; i + 1 < trail_.size(); ++i) {
        const float frac = static_cast<float>(i + 1) / static_cast<float>(trail_.size());
        dl.drawLine(dataToScreen(trail_[i]), dataToScreen(trail_[i + 1]), 2.2f,
                    theme.color.accent.primary.withAlpha(frac * 0.9f));
    }
    const Vec2F cur = dataToScreen(xy_);
    dl.drawLine({cur.x, bounds_.y}, {cur.x, bounds_.bottom()}, 1.0f, theme.color.accent.primary.withAlpha(0.38f));
    dl.drawLine({bounds_.x, cur.y}, {bounds_.right(), cur.y}, 1.0f, theme.color.accent.primary.withAlpha(0.38f));
    dl.drawCircle(cur, 12.0f, theme.color.accent.primary.withAlpha(0.18f));
    dl.drawCircle(cur, 5.5f, theme.color.accent.primary, Color::white(), 1.5f);
}

} // namespace gauderio::ui

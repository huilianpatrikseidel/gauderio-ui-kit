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

RoutingMatrix::RoutingMatrix(size_t s, size_t d, ApplicationContext* ctx)
    : Control(ctx), sources_(s), dests_(d), matrix_(s * d, 0.0f) {
    style().height = 112.0f;
}

void RoutingMatrix::setConnection(size_t s, size_t d, float amount) {
    if (s < sources_ && d < dests_) { matrix_[s * dests_ + d] = std::clamp(amount, -1.0f, 1.0f); markVisualDirty(); }
}

void RoutingMatrix::onPointerEvent(PointerEvent& ev) {
    Control::onPointerEvent(ev);
    if (sources_ == 0 || dests_ == 0 || bounds_.w <= 0.0f || bounds_.h <= 0.0f) return;
    if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        const size_t c = std::min(dests_ - 1, static_cast<size_t>(std::max(0.0f, ev.pos.x - bounds_.x) / (bounds_.w / dests_)));
        const size_t r = std::min(sources_ - 1, static_cast<size_t>(std::max(0.0f, ev.pos.y - bounds_.y) / (bounds_.h / sources_)));
        float& cell = matrix_[r * dests_ + c];
        cell = (std::abs(cell) > 0.1f) ? 0.0f : 1.0f;
        onConnectionChanged.emit(r, c, cell);
        markVisualDirty();
        ev.consume();
    }
}

void RoutingMatrix::onRender(DrawList& dl, const ThemeTokens& theme) {
    if (sources_ == 0 || dests_ == 0) return;
    const float cw = bounds_.w / static_cast<float>(dests_);
    const float ch = bounds_.h / static_cast<float>(sources_);
    for (size_t r = 0; r < sources_; ++r) {
        for (size_t c = 0; c < dests_; ++c) {
            const float amt = matrix_[r * dests_ + c];
            const RectF cell{bounds_.x + c * cw + 2.0f, bounds_.y + r * ch + 2.0f, cw - 4.0f, ch - 4.0f};
            dl.drawRoundedRect(cell, theme.radius.xs, theme.color.bg.surface_elevated, theme.color.border.subtle, 1.0f);
            if (std::abs(amt) > 0.05f) {
                dl.drawCircle(cell.center(), std::min(cell.w, cell.h) * 0.28f, theme.color.accent.primary);
            }
        }
    }
}

} // namespace gauderio::ui

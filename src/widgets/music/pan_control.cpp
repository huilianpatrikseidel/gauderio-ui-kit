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
// 79. PanControl
// ============================================================================
PanControl::PanControl(ApplicationContext* ctx) : RangeControl(ctx) {
    setRange(-100.0, 100.0);
    setDefaultValue(0.0);
    setValue(0.0, false);
    style().height = 18.0f;
}

void PanControl::onPointerEvent(PointerEvent& ev) {
    RangeControl::onPointerEvent(ev);
    if (!enabled_ || read_only_) return;
    if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        if (ev.click_count >= 2) { resetToDefault(true); ev.consume(); return; }
        dragging_ = true;
        const float u = std::clamp((ev.pos.x - bounds_.x) / std::max(1.0f, bounds_.w), 0.0f, 1.0f);
        setNormalized(u, true);
        ev.consume();
    } else if (ev.kind == PointerEventKind::Move && dragging_) {
        const float u = std::clamp((ev.pos.x - bounds_.x) / std::max(1.0f, bounds_.w), 0.0f, 1.0f);
        setNormalized(u, true);
        ev.consume();
    } else if (ev.kind == PointerEventKind::Up && dragging_) {
        dragging_ = false;
        onValueCommitted.emit(value_);
        ev.consume();
    }
}

void PanControl::onRender(DrawList& dl, const ThemeTokens& theme) {
    const Color acc = accent_override_.value_or(theme.color.accent.primary);
    dl.drawRoundedRect(bounds_, theme.radius.xs,
                       hovered_ ? theme.color.bg.surface_hover : theme.color.bg.input,
                       (hovered_ || dragging_) ? acc : theme.color.border.subtle, 1.0f);
    const float mid_x = bounds_.center().x;
    const float val_x = bounds_.x + static_cast<float>(normalized()) * bounds_.w;
    const float bx = std::min(mid_x, val_x);
    const float bw = std::max(4.0f, std::abs(val_x - mid_x));
    dl.drawRoundedRect({bx, bounds_.y + 2.0f, bw, bounds_.h - 4.0f}, 2.0f, acc);
    dl.drawLine({mid_x, bounds_.y + 1.0f}, {mid_x, bounds_.bottom() - 1.0f}, 1.0f, theme.color.text.muted);
    const int iv = static_cast<int>(std::round(value_));
    const std::string lbl = (iv == 0) ? "C" : (iv < 0 ? (std::to_string(-iv) + "L") : (std::to_string(iv) + "R"));
    dl.drawText({bounds_.x + 4.0f, bounds_.y, 32.0f, bounds_.h}, lbl,
                theme.color.text.secondary, 8.5f, FontFamilyKind::DisplayMono);
}

} // namespace gauderio::ui

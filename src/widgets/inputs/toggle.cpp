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

// 57. Toggle (Inherits StateSwitchControl — critically-damped spring thumb slide & OKLab morph!)
void Toggle::onRender(DrawList& dl, const ThemeTokens& theme) {
    const float p = std::clamp(check_progress_, 0.0f, 1.0f);
    const RectF track{bounds_.x, bounds_.center().y - 11.0f, 42.0f, 22.0f};
    const Color off_bg = hovered_ ? theme.color.bg.surface_hover : theme.color.bg.surface_subtle;
    const Color on_bg = hovered_ ? theme.color.accent.primary_hover : theme.color.accent.primary;
    const Color track_bg = Color::lerpOklab(off_bg, on_bg, p);
    const Color off_bdr = hovered_ ? theme.color.border.strong : theme.color.border.def;
    const Color track_bdr = off_bdr.withAlpha(off_bdr.a * (1.0f - p));
    dl.drawRoundedRect(track, 11.0f, track_bg, track_bdr, 1.0f);
    const float cx = (track.x + 11.0f) + (track.w - 22.0f) * p;
    const Color thumb_off = hovered_ ? theme.color.text.primary : theme.color.text.muted;
    const Color thumb_col = Color::lerpOklab(thumb_off, theme.color.accent.on_primary, p);
    dl.drawCircle({cx, track.center().y}, hovered_ ? 8.5f : 8.0f, thumb_col);
    if (!label_.empty()) {
        dl.drawText({track.right() + 10.0f, bounds_.y, std::max(0.0f, bounds_.w - 52.0f), bounds_.h},
                    label_, theme.color.text.primary, theme.typography.size_sm);
    }
}

} // namespace gauderio::ui

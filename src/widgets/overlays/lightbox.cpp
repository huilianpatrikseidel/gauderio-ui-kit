#include "guik/widgets/overlays/overlay_widgets.hpp"
#include "guik/core/application.hpp"
#include "guik/core/slot_strip.hpp"
#include "guik/core/splash_card.hpp"
#include "guik/core/text_layout.hpp"
#include "guik/core/window/window_components.hpp"
#include "overlays_internal.hpp"

#include <SDL3/SDL_scancode.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <sstream>

namespace gauderio::ui {

using namespace detail;

// 33. Lightbox
void Lightbox::onPointerEvent(PointerEvent& ev) {
    if (!open_) return;
    const RectF frame = bounds_.inset(Insets::all(40.0f));
    if (ev.kind == PointerEventKind::Down && frame.contains(ev.pos)) {
        ev.consume();
        return;
    }
    Overlay::onPointerEvent(ev);
}

void Lightbox::onRender(DrawList& dl, const ThemeTokens& theme) {
    if (!open_) return;
    Overlay::onRender(dl, theme);
    const RectF frame = bounds_.inset(Insets::all(40.0f));
    if (texture_ != 0) dl.drawImage(frame, texture_, theme.radius.md);
    else dl.drawRoundedRect(frame, theme.radius.md, theme.color.bg.surface, theme.color.border.subtle, 1.0f);
    if (!caption_.empty()) {
        dl.drawText({frame.x, frame.bottom() + 8.0f, frame.w, 22.0f}, caption_,
                    theme.color.text.primary, theme.typography.size_sm, FontFamilyKind::UiSans, 500, TextAlignH::Center);
    }
}

} // namespace gauderio::ui

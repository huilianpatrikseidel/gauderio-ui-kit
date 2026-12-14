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

// 34-36: Popup, PopupTip, Tooltip
void Popup::onRender(DrawList& dl, const ThemeTokens& theme) {
    if (!open_) return;
    dl.drawShadow(bounds_, CornerRadii::all(theme.radius.md), theme.elevation.md_blur, {0.0f, 6.0f},
                  theme.elevation.shadow_color);
    dl.drawRoundedRect(bounds_, theme.radius.md, theme.color.bg.surface_elevated, theme.color.border.def, 1.0f);
}

} // namespace gauderio::ui

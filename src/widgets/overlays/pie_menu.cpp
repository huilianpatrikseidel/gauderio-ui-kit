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

void PieMenu::onRender(DrawList& dl, const ThemeTokens& theme) {
    if (!open_) return;
    const float rad = std::min(bounds_.w, bounds_.h) * 0.45f;
    dl.drawCircle(bounds_.center(), rad, theme.color.bg.surface_elevated, theme.color.border.accent_subtle, 1.2f);
}

} // namespace gauderio::ui

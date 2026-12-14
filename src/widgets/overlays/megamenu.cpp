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

void Megamenu::onRender(DrawList& dl, const ThemeTokens& theme) {
    if (!open_) return;
    dl.drawRoundedRect(bounds_, theme.radius.md, theme.color.bg.surface_elevated, theme.color.border.def, 1.0f);
    const float cw = bounds_.w / std::max<size_t>(1, headers_.size());
    for (size_t i = 0; i < headers_.size(); ++i) {
        dl.drawText({bounds_.x + i * cw + 12.0f, bounds_.y + 10.0f, cw - 20.0f, 20.0f},
                    headers_[i], theme.color.accent.text_on_surface, theme.typography.size_xs, FontFamilyKind::UiSans, 600);
    }
}

} // namespace gauderio::ui

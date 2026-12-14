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

// 51. SkeletonScreen
SkeletonScreen::SkeletonScreen(ApplicationContext* ctx) : Widget(ctx) { style().height = 64.0f; }

void SkeletonScreen::onRender(DrawList& dl, const ThemeTokens& theme) {
    float y = bounds_.y;
    for (int i = 0; i < lines_; ++i) {
        const float w = (i + 1 == lines_) ? bounds_.w * 0.65f : bounds_.w;
        dl.drawRoundedRect({bounds_.x, y, w, 12.0f}, theme.radius.sm, theme.color.bg.surface_elevated);
        y += 20.0f;
    }
}

} // namespace gauderio::ui

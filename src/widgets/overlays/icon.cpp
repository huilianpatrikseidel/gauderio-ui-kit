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

// 47. Icon
Icon::Icon(std::string name, float size_dp, ApplicationContext* ctx) : Widget(ctx), name_(std::move(name)) {
    style().width = size_dp;
    style().height = size_dp;
}

void Icon::onRender(DrawList& dl, const ThemeTokens& theme) {
    dl.drawSvgIcon(bounds_, name_, tint_.value_or(theme.color.text.primary));
}

} // namespace gauderio::ui

#include "guik/widgets/layout/layout_widgets.hpp"
#include "guik/core/application.hpp"
#include "guik/core/slot_strip.hpp"
#include "guik/core/text_layout.hpp"
#include "guik/render/offscreen_renderer.hpp"
#include "layout_internal.hpp"

#include <SDL3/SDL_clipboard.h>
#include <SDL3/SDL_scancode.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <iomanip>
#include <nlohmann/json.hpp>
#include <sstream>

namespace gauderio::ui {

using namespace detail;

void Ribbon::onRender(DrawList& dl, const ThemeTokens& theme) {
    dl.drawRoundedRect(bounds_, theme.radius.sm, theme.color.bg.surface, theme.color.border.subtle, 1.0f);
    float x = bounds_.x + 12.0f;
    for (const auto& t : tabs_) {
        dl.drawText({x, bounds_.y + 4.0f, 70.0f, 22.0f}, t, theme.color.text.secondary, theme.typography.size_xs);
        x += 76.0f;
    }
}

} // namespace gauderio::ui

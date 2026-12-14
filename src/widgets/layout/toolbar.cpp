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

// 11. Toolbar
Toolbar::Toolbar(ApplicationContext* ctx) : Widget(ctx) {
    style().direction = FlexDirection::Row;
    style().align_items = AlignItems::Center;
    style().height = 38.0f;
    style().flex_shrink = 0.0f;
    style().padding = Insets::symmetric(4.0f, 10.0f);
    style().gap = 8.0f;
}

void Toolbar::onRender(DrawList& dl, const ThemeTokens& theme) {
    dl.drawRoundedRect(bounds_, 0.0f, theme.color.bg.surface);
    dl.drawLine({bounds_.x, bounds_.bottom() - 1.0f}, {bounds_.right(), bounds_.bottom() - 1.0f},
                1.0f, theme.color.border.subtle);
}

} // namespace gauderio::ui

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

// 10. StatusBar
StatusBar::StatusBar(ApplicationContext* ctx) : Widget(ctx) {
    style().height = 26.0f;
    style().flex_shrink = 0.0f;
}

void StatusBar::onRender(DrawList& dl, const ThemeTokens& theme) {
    dl.drawRoundedRect(bounds_, 0.0f, theme.color.window.titlebar_bg);
    dl.drawLine({bounds_.x, bounds_.y}, {bounds_.right(), bounds_.y}, 1.0f, theme.color.border.subtle);
    dl.drawCircle({bounds_.x + 14.0f, bounds_.center().y}, 3.2f,
                  indicator_color_.value_or(theme.color.status.success));
    dl.drawText({bounds_.x + 24.0f, bounds_.y, bounds_.w * 0.55f, bounds_.h}, left_text_,
                theme.color.text.secondary, theme.typography.size_xs);
    dl.drawText({bounds_.x + bounds_.w * 0.45f, bounds_.y, bounds_.w * 0.55f - 14.0f, bounds_.h},
                right_text_, theme.color.text.muted, theme.typography.size_xs,
                FontFamilyKind::DisplayMono, 400, TextAlignH::Right, TextAlignV::Middle);
}

} // namespace gauderio::ui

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

BackToTopButton::BackToTopButton(ApplicationContext* ctx)
    : Button({}, ButtonVariant::Secondary, ctx) {
    setIconOnly("chevron_up", {});
    style().width = 36.0f;
    style().height = 36.0f;
}

void BackToTopButton::onRender(DrawList& dl, const ThemeTokens& theme) {
    Color bg{}, fg{}, bdr{};
    float bw = 1.0f;
    resolveButtonColors(theme, bg, fg, bdr, bw);
    const float r = std::min(bounds_.w, bounds_.h) * 0.5f;
    if (focus_visible_) {
        dl.drawCircle(bounds_.center(), r + 3.0f, Color::transparent(), theme.color.border.focus, 2.0f);
    }
    dl.drawCircle(bounds_.center(), r, bg, hovered_ ? theme.color.accent.primary : bdr, std::max(1.0f, bw));
    dl.drawSvgIcon(bounds_.inset(Insets::all(8.0f)), leading_icon_, fg);
}

} // namespace gauderio::ui

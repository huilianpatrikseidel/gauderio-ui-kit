#include "guik/widgets/inputs/input_widgets.hpp"
#include "guik/core/application.hpp"
#include "guik/core/slot_strip.hpp"
#include "guik/core/text_layout.hpp"

#include <SDL3/SDL_clipboard.h>
#include <SDL3/SDL_scancode.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>
#include <iomanip>
#include <sstream>

namespace gauderio::ui {

// 55. FloatingButton
FloatingButton::FloatingButton(std::string label, ApplicationContext* ctx)
    : Button(std::move(label), ButtonVariant::Primary, ctx) {
    style().width = 48.0f;
    style().height = 48.0f;
}

void FloatingButton::onRender(DrawList& dl, const ThemeTokens& theme) {
    Color bg{}, fg{}, bdr{};
    float bw = 0.0f;
    resolveButtonColors(theme, bg, fg, bdr, bw);
    const float r = std::min(bounds_.w, bounds_.h) * 0.5f;
    dl.drawShadow(bounds_, CornerRadii::all(r), theme.elevation.md_blur, {0.0f, 4.0f}, theme.elevation.shadow_color);
    if (focus_visible_) {
        dl.drawCircle(bounds_.center(), r + 3.0f, Color::transparent(), theme.color.border.focus, 2.0f);
    }
    dl.drawCircle(bounds_.center(), r, bg, bdr, bw);
    if (!leading_icon_.empty()) {
        dl.drawSvgIcon({bounds_.center().x - 9.0f, bounds_.center().y - 9.0f, 18.0f, 18.0f}, leading_icon_, fg);
    } else {
        dl.drawText(bounds_, label_, fg, 18.0f, FontFamilyKind::UiSans, 700, TextAlignH::Center, TextAlignV::Middle);
    }
}

} // namespace gauderio::ui

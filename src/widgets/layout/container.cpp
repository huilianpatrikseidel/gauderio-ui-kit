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

// 1. Container
void Container::onRender(DrawList& dl, const ThemeTokens& theme) {
    const float rad = resolveShapeRadiusPx(shape_radius_, theme, theme.radius.none,
                                           std::min(bounds_.w, bounds_.h) * 0.5f);
    Color variant_fill = Color::transparent();
    Color variant_bdr = Color::transparent();
    switch (variant_) {
        case ContainerVariant::Transparent:
            break;
        case ContainerVariant::Surface:
            variant_fill = theme.color.bg.surface;
            variant_bdr = theme.color.border.subtle;
            break;
        case ContainerVariant::Elevated:
            variant_fill = theme.color.bg.surface_elevated;
            variant_bdr = theme.color.border.def;
            break;
        case ContainerVariant::Subtle:
            variant_fill = theme.color.bg.surface_subtle;
            variant_bdr = theme.color.border.subtle;
            break;
    }
    const Color fill = bg_.value_or(variant_fill);
    const Color bdr = border_.value_or(variant_bdr);
    if (fill.a > 0.0f || bdr.a > 0.0f) {
        dl.drawRoundedRect(bounds_, rad, fill, bdr, bdr.a > 0.0f ? border_w_ : 0.0f);
    }
}

} // namespace gauderio::ui

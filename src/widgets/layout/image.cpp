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

// 4. Image
void Image::onRender(DrawList& dl, const ThemeTokens& theme) {
    const float rad = resolveShapeRadiusPx(shape_radius_, theme, theme.radius.none,
                                           std::min(bounds_.w, bounds_.h) * 0.5f);
    if (texture_ != 0) {
        dl.drawImage(bounds_, texture_, rad);
    } else {
        dl.drawRoundedRect(bounds_, rad, theme.color.bg.surface_subtle, theme.color.border.subtle, 1.0f);
    }
}

} // namespace gauderio::ui

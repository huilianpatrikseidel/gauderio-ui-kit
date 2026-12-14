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

// 9. Scrollbar
Scrollbar::Scrollbar(bool vertical, ApplicationContext* ctx) : RangeControl(ctx), vertical_(vertical) {
    if (vertical_) style().width = 10.0f;
    else style().height = 10.0f;
}

void Scrollbar::onRender(DrawList& dl, const ThemeTokens& theme) {
    dl.drawRoundedRect(bounds_, 4.0f, theme.color.bg.surface_subtle);
    const float n = static_cast<float>(normalized());
    if (vertical_) {
        const float th = std::max(20.0f, bounds_.h * thumb_frac_);
        const float ty = bounds_.y + n * (bounds_.h - th);
        dl.drawRoundedRect({bounds_.x + 2.0f, ty, bounds_.w - 4.0f, th}, 3.0f, theme.color.border.def);
    } else {
        const float tw = std::max(20.0f, bounds_.w * thumb_frac_);
        const float tx = bounds_.x + n * (bounds_.w - tw);
        dl.drawRoundedRect({tx, bounds_.y + 2.0f, tw, bounds_.h - 4.0f}, 3.0f, theme.color.border.def);
    }
}

} // namespace gauderio::ui

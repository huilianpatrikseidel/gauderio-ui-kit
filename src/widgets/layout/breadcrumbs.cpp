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

// 18-22: Breadcrumbs, Link, BackToTopButton, Carousel
void Breadcrumbs::onRender(DrawList& dl, const ThemeTokens& theme) {
    float x = bounds_.x;
    for (size_t i = 0; i < segments_.size(); ++i) {
        const bool last = (i + 1 == segments_.size());
        const float w = static_cast<float>(segments_[i].size()) * 7.2f + 10.0f;
        dl.drawText({x, bounds_.y, w, bounds_.h}, segments_[i],
                    last ? theme.color.text.primary : theme.color.text.muted,
                    theme.typography.size_sm, FontFamilyKind::UiSans, last ? 600 : 400);
        x += w;
        if (!last) {
            dl.drawText({x, bounds_.y, 14.0f, bounds_.h}, "/", theme.color.text.muted,
                        theme.typography.size_sm, FontFamilyKind::UiSans, 400, TextAlignH::Center);
            x += 14.0f;
        }
    }
}

} // namespace gauderio::ui

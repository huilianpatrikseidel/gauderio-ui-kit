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

// 3. Divider
Divider::Divider(bool vertical, ApplicationContext* ctx) : Widget(ctx), vertical_(vertical) {
    if (vertical_) style().width = 1.0f;
    else style().height = 1.0f;
}

void Divider::onRender(DrawList& dl, const ThemeTokens& theme) {
    if (vertical_) {
        dl.drawLine({bounds_.center().x, bounds_.y}, {bounds_.center().x, bounds_.bottom()},
                    1.0f, theme.color.border.subtle);
    } else {
        dl.drawLine({bounds_.x, bounds_.center().y}, {bounds_.right(), bounds_.center().y},
                    1.0f, theme.color.border.subtle);
        if (!label_.empty()) {
            dl.drawText(bounds_, label_, theme.color.text.muted, theme.typography.size_xs,
                        FontFamilyKind::UiSans, theme.typography.weight_medium,
                        TextAlignH::Center, TextAlignV::Middle);
        }
    }
}

} // namespace gauderio::ui

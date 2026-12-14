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

void Carousel::onRender(DrawList& dl, const ThemeTokens& theme) {
    dl.drawRoundedRect(bounds_, theme.radius.md, theme.color.bg.surface_subtle, theme.color.border.subtle, 1.0f);
    if (!slides_.empty()) {
        dl.drawText(bounds_, slides_[current_], theme.color.text.primary, theme.typography.size_md,
                    FontFamilyKind::UiSans, 500, TextAlignH::Center, TextAlignV::Middle);
    }
}

} // namespace gauderio::ui

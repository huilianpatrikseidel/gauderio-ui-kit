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

// 16. DrawerMenu & 17. Ribbon
void DrawerMenu::onRender(DrawList& dl, const ThemeTokens& theme) {
    if (!open_) return;
    dl.drawRoundedRect({bounds_.x, bounds_.y, 260.0f, bounds_.h}, 0.0f,
                       theme.color.bg.surface_elevated, theme.color.border.subtle, 1.0f);
    dl.drawText({bounds_.x + 16.0f, bounds_.y + 12.0f, 228.0f, 24.0f}, title_,
                theme.color.text.primary, theme.typography.size_md, FontFamilyKind::UiSans, 600);
}

} // namespace gauderio::ui

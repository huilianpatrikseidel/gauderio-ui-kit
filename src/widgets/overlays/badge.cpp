#include "guik/widgets/overlays/overlay_widgets.hpp"
#include "guik/core/application.hpp"
#include "guik/core/slot_strip.hpp"
#include "guik/core/splash_card.hpp"
#include "guik/core/text_layout.hpp"
#include "guik/core/window/window_components.hpp"
#include "overlays_internal.hpp"

#include <SDL3/SDL_scancode.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <sstream>

namespace gauderio::ui {

using namespace detail;

// 46. Badge (WCAG paired on_*!)
Badge::Badge(std::string text, BadgeVariant variant, ApplicationContext* ctx)
    : Widget(ctx), text_(std::move(text)), variant_(variant) {
    style().height = 24.0f;
    style().min_width = 64.0f;
}

void Badge::onRender(DrawList& dl, const ThemeTokens& theme) {
    Color bg = theme.color.accent.primary;
    Color fg = theme.color.accent.on_primary;
    switch (variant_) {
        case BadgeVariant::Primary: bg = theme.color.accent.primary; fg = theme.color.accent.on_primary; break;
        case BadgeVariant::Success: bg = theme.color.status.success; fg = theme.color.status.on_success; break;
        case BadgeVariant::Warning: bg = theme.color.status.warning; fg = theme.color.status.on_warning; break;
        case BadgeVariant::Danger:  bg = theme.color.status.danger;  fg = theme.color.status.on_danger;  break;
        case BadgeVariant::Info:    bg = theme.color.status.info;    fg = theme.color.status.on_info;    break;
        case BadgeVariant::Neutral: bg = theme.color.bg.surface_elevated; fg = theme.color.text.primary; break;
    }
    dl.drawRoundedRect(bounds_, bounds_.h * 0.5f, bg);
    dl.drawText(bounds_, text_, fg, theme.typography.size_xs, FontFamilyKind::UiSans, 600,
                TextAlignH::Center, TextAlignV::Middle);
}

} // namespace gauderio::ui

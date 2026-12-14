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

Tooltip::Tooltip(std::string text, ApplicationContext* ctx) : OverlayBase(ctx), text_(std::move(text)) {}

void Tooltip::onRender(DrawList& dl, const ThemeTokens& theme) {
    if (!open_) return;
    dl.drawRoundedRect(bounds_, theme.radius.sm, theme.color.bg.tooltip, theme.color.border.subtle, 1.0f);
    dl.drawText(bounds_, text_, Color::white(), theme.typography.size_xs, FontFamilyKind::UiSans,
                500, TextAlignH::Center, TextAlignV::Middle);
}

} // namespace gauderio::ui

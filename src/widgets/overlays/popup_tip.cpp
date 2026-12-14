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

PopupTip::PopupTip(std::string title, std::string body, ApplicationContext* ctx)
    : Popup(ctx), title_(std::move(title)), body_(std::move(body)) {}

void PopupTip::onRender(DrawList& dl, const ThemeTokens& theme) {
    if (!open_) return;
    Popup::onRender(dl, theme);
    dl.drawText({bounds_.x + 12.0f, bounds_.y + 8.0f, bounds_.w - 24.0f, 20.0f}, title_,
                theme.color.text.primary, theme.typography.size_sm, FontFamilyKind::UiSans, 600);
    dl.drawText({bounds_.x + 12.0f, bounds_.y + 30.0f, bounds_.w - 24.0f, bounds_.h - 38.0f}, body_,
                theme.color.text.secondary, theme.typography.size_xs);
}

} // namespace gauderio::ui

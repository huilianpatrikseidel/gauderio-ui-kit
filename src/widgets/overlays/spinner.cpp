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

// 50. Spinner (30 FPS Decorative Cap)
Spinner::Spinner(float size_dp, ApplicationContext* ctx) : Widget(ctx) {
    style().width = size_dp;
    style().height = size_dp;
}

void Spinner::advanceAngle(float dt_sec) noexcept {
    angle_deg_ = std::fmod(angle_deg_ + dt_sec * 240.0f, 360.0f);
    markVisualDirty();
}

void Spinner::onRender(DrawList& dl, const ThemeTokens& theme) {
    const float rad = std::min(bounds_.w, bounds_.h) * 0.5f - 2.5f;
    dl.drawArc(bounds_.center(), rad, 2.5f, 0.0f, 360.0f, theme.color.border.subtle);
    dl.drawArc(bounds_.center(), rad, 2.5f, angle_deg_, 110.0f, theme.color.accent.primary);
}

} // namespace gauderio::ui

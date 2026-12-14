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

// 48. ProgressIndicator (Circular Base — NO downward delegation!)
ProgressIndicator::ProgressIndicator(ApplicationContext* ctx) : Widget(ctx) {
    style().width = 48.0f;
    style().height = 48.0f;
}

void ProgressIndicator::onRender(DrawList& dl, const ThemeTokens& theme) {
    const float rad = std::min(bounds_.w, bounds_.h) * 0.5f - 4.0f;
    dl.drawArc(bounds_.center(), rad, 4.0f, 0.0f, 360.0f, theme.color.border.subtle);
    dl.drawArc(bounds_.center(), rad, 4.0f, -90.0f, 360.0f * progress_, theme.color.accent.primary);
    if (show_pct_) {
        dl.drawText(bounds_, std::to_string(static_cast<int>(std::round(progress_ * 100.0f))) + "%",
                    theme.color.text.primary, 10.5f, FontFamilyKind::DisplayMono, 600,
                    TextAlignH::Center, TextAlignV::Middle);
    }
}

} // namespace gauderio::ui

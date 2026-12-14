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

// 49. ProgressBar (Linear Horizontal Progress — derives cleanly from ProgressIndicator!)
ProgressBar::ProgressBar(ApplicationContext* ctx) : ProgressIndicator(ctx) {
    style().width = -1.0f;
    style().height = 24.0f;
}

void ProgressBar::onRender(DrawList& dl, const ThemeTokens& theme) {
    const float bar_y = label_.empty() ? (bounds_.center().y - 3.0f) : (bounds_.bottom() - 7.0f);
    if (!label_.empty()) {
        dl.drawText({bounds_.x, bounds_.y, bounds_.w - 48.0f, 16.0f}, label_,
                    theme.color.text.secondary, theme.typography.size_xs);
    }
    if (show_pct_ && !label_.empty()) {
        dl.drawText({bounds_.right() - 48.0f, bounds_.y, 48.0f, 16.0f},
                    std::to_string(static_cast<int>(std::round(progress_ * 100.0f))) + "%",
                    theme.color.accent.primary, theme.typography.size_xs, FontFamilyKind::DisplayMono,
                    700, TextAlignH::Right);
    }
    dl.drawRoundedRect({bounds_.x, bar_y, bounds_.w, 6.0f}, 3.0f, theme.color.bg.surface_subtle);
    if (indeterminate_) {
        const float seg_w = std::max(28.0f, bounds_.w * 0.30f);
        const float seg_x = bounds_.x + (bounds_.w - seg_w) * 0.5f;
        dl.drawRoundedRect({seg_x, bar_y, seg_w, 6.0f}, 3.0f, theme.color.accent.primary);
    } else {
        const float bar_r = std::min(3.0f, theme.radius.xs);
        dl.drawRoundedRect({bounds_.x, bar_y, bounds_.w * progress_, 6.0f}, bar_r, theme.color.accent.primary);
    }
}

} // namespace gauderio::ui

#include "guik/widgets/music/music_widgets.hpp"
#include "guik/core/application.hpp"
#include "guik/core/text_layout.hpp"
#include "music_internal.hpp"

#include <SDL3/SDL_scancode.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iomanip>
#include <sstream>

namespace gauderio::ui {

using namespace detail;

OscilloscopePhaseMeter::OscilloscopePhaseMeter(ApplicationContext* ctx) : InteractivePlotCanvas(ctx) {
    style().height = 120.0f;
}

void OscilloscopePhaseMeter::onRender(DrawList& dl, const ThemeTokens& theme) {
    InteractivePlotCanvas::onRender(dl, theme);
    if (!mailbox_) return;
    (void)mailbox_->acquireLatest();
    const auto& fr = mailbox_->readBuffer();
    const uint32_t n = std::min<uint32_t>(fr.sample_count, 128);
    if (n < 2) return;
    Vec2F prev{};
    for (uint32_t i = 0; i < n; ++i) {
        const float u = static_cast<float>(i) / static_cast<float>(n - 1);
        const Vec2F cur{bounds_.x + u * bounds_.w,
                        bounds_.center().y - fr.left[i] * (bounds_.h * 0.42f)};
        if (i > 0) dl.drawLine(prev, cur, 1.8f, theme.color.accent.secondary);
        prev = cur;
    }
    // Phase correlation bar [-1 .. +1] at bottom
    const float corr_u = (std::clamp(fr.phase_correlation, -1.0f, 1.0f) + 1.0f) * 0.5f;
    dl.drawRoundedRect({bounds_.x + 8.0f, bounds_.bottom() - 10.0f, bounds_.w - 16.0f, 4.0f}, 2.0f,
                       theme.color.border.subtle);
    dl.drawCircle({bounds_.x + 8.0f + corr_u * (bounds_.w - 16.0f), bounds_.bottom() - 8.0f}, 3.5f,
                  theme.color.status.success);
}

} // namespace gauderio::ui

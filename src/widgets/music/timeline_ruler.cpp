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

TimelineRuler::TimelineRuler(ApplicationContext* ctx) : Control(ctx) { style().height = 24.0f; }

void TimelineRuler::onRender(DrawList& dl, const ThemeTokens& theme) {
    dl.drawRoundedRect(bounds_, 0.0f, theme.color.bg.surface_subtle);
    dl.drawLine({bounds_.x, bounds_.bottom() - 1.0f}, {bounds_.right(), bounds_.bottom() - 1.0f},
                1.0f, theme.color.border.subtle);
    const int64_t bar_ticks = kDefaultPpq * 4;
    const int64_t span = std::max<int64_t>(1, end_ppq_ - start_ppq_);
    for (int64_t t = (start_ppq_ / bar_ticks) * bar_ticks; t <= end_ppq_; t += bar_ticks) {
        const float x = bounds_.x + (static_cast<float>(t - start_ppq_) / static_cast<float>(span)) * bounds_.w;
        dl.drawLine({x, bounds_.y + 10.0f}, {x, bounds_.bottom()}, 1.0f, theme.color.border.def);
        dl.drawText({x + 3.0f, bounds_.y + 2.0f, 30.0f, 14.0f}, std::to_string((t / bar_ticks) + 1),
                    theme.color.text.muted, 9.5f, FontFamilyKind::DisplayMono);
    }
}

} // namespace gauderio::ui

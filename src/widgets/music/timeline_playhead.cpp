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

// ============================================================================
// 87-88. TimelinePlayhead & TimelineRuler
// ============================================================================
TimelinePlayhead::TimelinePlayhead(ApplicationContext* ctx) : Widget(ctx) {}

void TimelinePlayhead::onRender(DrawList& dl, const ThemeTokens& theme) {
    const int64_t ppq = source_ ? source_->interpolatedPpq() : 0;
    const float u = static_cast<float>(ppq - start_ppq_) / static_cast<float>(std::max<int64_t>(1, end_ppq_ - start_ppq_));
    if (u < 0.0f || u > 1.0f) return;
    const float x = bounds_.x + u * bounds_.w;
    dl.drawLine({x, bounds_.y}, {x, bounds_.bottom()}, 1.5f, theme.color.accent.primary);
}

} // namespace gauderio::ui

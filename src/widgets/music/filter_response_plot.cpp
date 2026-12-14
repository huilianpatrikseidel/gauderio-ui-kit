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

FilterResponsePlot::FilterResponsePlot(ApplicationContext* ctx) : InteractivePlotCanvas(ctx) {
    style().height = 84.0f;
}

void FilterResponsePlot::onRender(DrawList& dl, const ThemeTokens& theme) {
    InteractivePlotCanvas::onRender(dl, theme);
    const Color col = accent_override_.value_or(theme.color.accent.primary);
    const float cutU = std::log10(std::clamp(cutoff_hz_, 20.0f, 20000.0f) / 20.0f) / 3.0f;
    const float cutX = bounds_.x + cutU * bounds_.w;
    dl.drawLine({cutX, bounds_.y + 4.0f}, {cutX, bounds_.bottom() - 4.0f}, 1.2f, theme.color.border.strong);

    constexpr int kN = 56;
    Vec2F prev{};
    for (int i = 0; i <= kN; ++i) {
        const float u = static_cast<float>(i) / static_cast<float>(kN);
        const float hz = 20.0f * std::pow(1000.0f, u);
        float db = 0.0f;
        if (evaluator_) {
            db = evaluator_(hz);
        } else {
            const float ratio = hz / std::max(20.0f, cutoff_hz_);
            db = (ratio > 1.0f) ? (-18.0f * std::log2(ratio)) : 0.0f;
        }
        const float yNorm = std::clamp(0.5f + (db / 24.0f) * 0.42f, 0.06f, 0.94f);
        const Vec2F cur = dataToScreen({u, yNorm});
        if (i > 0) dl.drawLine(prev, cur, 2.0f, col);
        prev = cur;
    }
}

} // namespace gauderio::ui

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

Spectrogram::Spectrogram(ApplicationContext* ctx) : InteractivePlotCanvas(ctx) { style().height = 120.0f; }

void Spectrogram::pushVisualSlice(std::vector<float> normalized_bins) {
    history_.push_back(std::move(normalized_bins));
    if (history_.size() > max_slices_) history_.erase(history_.begin());
    markVisualDirty();
}

void Spectrogram::onRender(DrawList& dl, const ThemeTokens& theme) {
    InteractivePlotCanvas::onRender(dl, theme);
    if (history_.empty()) return;
    const float sw = bounds_.w / static_cast<float>(max_slices_);
    for (size_t s = 0; s < history_.size(); ++s) {
        const auto& col = history_[s];
        const size_t bins = std::min<size_t>(col.size(), 24);
        const float bh = bounds_.h / static_cast<float>(std::max<size_t>(1, bins));
        for (size_t b = 0; b < bins; ++b) {
            const float v = std::clamp(col[b], 0.0f, 1.0f);
            if (v < 0.05f) continue;
            dl.drawRoundedRect({bounds_.x + s * sw, bounds_.bottom() - (b + 1) * bh, sw + 0.5f, bh + 0.5f},
                               0.0f, theme.color.accent.primary.withAlpha(v * 0.85f));
        }
    }
}

} // namespace gauderio::ui

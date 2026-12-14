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
// 98-100: SpectrumAnalyzer, Spectrogram, OscilloscopePhaseMeter (100% UI — ZERO FFT!)
// ============================================================================
SpectrumAnalyzer::SpectrumAnalyzer(ApplicationContext* ctx) : InteractivePlotCanvas(ctx) { style().height = 128.0f; }

void SpectrumAnalyzer::onRender(DrawList& dl, const ThemeTokens& theme) {
    InteractivePlotCanvas::onRender(dl, theme);
    if (!mailbox_) return;
    (void)mailbox_->acquireLatest();
    const auto& fr = mailbox_->readBuffer();
    const uint32_t bins = std::min<uint32_t>(fr.bin_count, 64);
    if (bins == 0) return;
    const float bw = bounds_.w / static_cast<float>(bins);
    for (uint32_t i = 0; i < bins; ++i) {
        const float norm = std::clamp((fr.magnitudes_db[i] + 90.0f) / 90.0f, 0.0f, 1.0f);
        const float h = norm * (bounds_.h - 8.0f);
        dl.drawRoundedRect({bounds_.x + i * bw + 1.0f, bounds_.bottom() - h, std::max(1.5f, bw - 2.0f), h},
                           1.0f, theme.color.accent.primary.withAlpha(0.75f));
    }
}

} // namespace gauderio::ui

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

WaveformPlot::WaveformPlot(ApplicationContext* ctx) : InteractivePlotCanvas(ctx) {
    style().height = 84.0f;
}

void WaveformPlot::onRender(DrawList& dl, const ThemeTokens& theme) {
    InteractivePlotCanvas::onRender(dl, theme);
    const Color col = accent_override_.value_or(theme.color.accent.primary);
    const float midY = bounds_.center().y;
    dl.drawLine({bounds_.x + 4.0f, midY}, {bounds_.right() - 4.0f, midY}, 1.0f, theme.color.border.subtle);

    constexpr int kN = 72;
    const float stepW = bounds_.w / static_cast<float>(kN);
    Vec2F prev{};
    for (int i = 0; i <= kN; ++i) {
        const float u = static_cast<float>(i) / static_cast<float>(kN);
        float y = 0.0f;
        if (!custom_samples_.empty()) {
            const size_t idx = std::min(custom_samples_.size() - 1,
                                        static_cast<size_t>(u * static_cast<float>(custom_samples_.size() - 1)));
            y = std::clamp(custom_samples_[idx], -1.0f, 1.0f);
        } else {
            const float ph = std::fmod(u * 2.0f, 1.0f);
            switch (wave_) {
                case OscVisualWave::Sine:      y = std::sin(ph * 6.2831853f); break;
                case OscVisualWave::Saw:       y = 1.0f - 2.0f * ph; break;
                case OscVisualWave::Square:    y = (ph < 0.5f) ? 0.92f : -0.92f; break;
                case OscVisualWave::Triangle:  y = 1.0f - 4.0f * std::abs(ph - 0.5f); break;
                case OscVisualWave::Noise: {
                    const uint32_t h = static_cast<uint32_t>(i * 2654435761u) ^ (static_cast<uint32_t>(i) * 2246822519u);
                    y = (static_cast<float>(h & 0xFFFFu) / 32767.5f) - 1.0f;
                    break;
                }
                case OscVisualWave::Pluck:     y = std::sin(u * 28.0f) * std::exp(-u * 3.2f); break;
                case OscVisualWave::Wavetable: y = std::sin(ph * 6.2831853f) * 0.65f + std::sin(ph * 18.8495f) * 0.35f; break;
                case OscVisualWave::Harmonic:  y = 0.55f * std::sin(ph * 6.2831853f) + 0.30f * std::sin(ph * 12.5663f) + 0.15f * std::sin(ph * 18.8495f); break;
                case OscVisualWave::Fm6Op:     y = std::sin(ph * 6.2831853f + 1.4f * std::sin(ph * 12.5663f)); break;
            }
        }
        const Vec2F cur = dataToScreen({u, 0.5 + y * 0.38});
        if (i < kN) {
            const float top = std::min(cur.y, midY);
            const float h = std::abs(cur.y - midY);
            if (h > 0.5f) dl.drawRoundedRect({cur.x, top, stepW + 0.5f, h}, 0.0f, col.withAlpha(0.14f));
        }
        if (i > 0) dl.drawLine(prev, cur, 2.0f, col);
        prev = cur;
    }
}

} // namespace gauderio::ui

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

LfoEditor::LfoEditor(ApplicationContext* ctx) : InteractivePlotCanvas(ctx) { style().height = 96.0f; }

void LfoEditor::onRender(DrawList& dl, const ThemeTokens& theme) {
    InteractivePlotCanvas::onRender(dl, theme);
    constexpr int kN = 48;
    const float midY = dataToScreen({0.0, 0.5}).y;
    const float stepW = bounds_.w / static_cast<float>(kN);
    Vec2F prev{};
    for (int i = 0; i <= kN; ++i) {
        const float u = static_cast<float>(i) / kN;
        const float ph = std::fmod(u * 2.0f + phase_, 1.0f);
        float y = 0.0f;
        switch (shape_) {
            case LfoVisualShape::Sine:     y = std::sin(ph * 6.2831853f); break;
            case LfoVisualShape::Triangle: y = 1.0f - 4.0f * std::abs(ph - 0.5f); break;
            case LfoVisualShape::Saw:      y = 2.0f * ph - 1.0f; break;
            case LfoVisualShape::Square:   y = (ph < 0.5f) ? 1.0f : -1.0f; break;
        }
        const Vec2F cur = dataToScreen({u, 0.5 + y * 0.42});
        const float top = std::min(cur.y, midY);
        const float h = std::abs(cur.y - midY);
        if (h > 0.5f && i < kN) {
            dl.drawRoundedRect({cur.x, top, stepW + 0.5f, h}, 0.0f, theme.color.accent.secondary.withAlpha(0.16f));
        }
        if (i > 0) dl.drawLine(prev, cur, 2.0f, theme.color.accent.secondary);
        prev = cur;
    }
}

} // namespace gauderio::ui

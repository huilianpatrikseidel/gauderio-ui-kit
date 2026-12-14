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
// 90-92: PianoRoll, StepSequencer, AutomationLane
// ============================================================================
PianoRoll::PianoRoll(ApplicationContext* ctx) : InteractivePlotCanvas(ctx) { style().height = 140.0f; }

void PianoRoll::onRender(DrawList& dl, const ThemeTokens& theme) {
    InteractivePlotCanvas::onRender(dl, theme);
    for (const auto& n : notes_) {
        const float x = bounds_.x + (static_cast<float>(n.start_ppq) / (kDefaultPpq * 4.0f)) * bounds_.w;
        const float w = std::max(8.0f, (static_cast<float>(n.length_ppq) / (kDefaultPpq * 4.0f)) * bounds_.w);
        const float y = bounds_.bottom() - ((n.note - 48) / 24.0f) * bounds_.h;
        dl.drawRoundedRect({x, y - 8.0f, w, 10.0f}, 2.0f,
                           n.selected ? theme.color.accent.primary : theme.color.accent.secondary);
    }
}

} // namespace gauderio::ui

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

AutomationLane::AutomationLane(std::string param_name, ApplicationContext* ctx)
    : CurveEditor(ctx), param_name_(std::move(param_name)) {
    style().height = 96.0f;
}

void AutomationLane::onRender(DrawList& dl, const ThemeTokens& theme) {
    CurveEditor::onRender(dl, theme);
    dl.drawText({bounds_.x + 8.0f, bounds_.y + 4.0f, 120.0f, 16.0f}, param_name_,
                theme.color.text.muted, 10.0f, FontFamilyKind::DisplayMono);
}

} // namespace gauderio::ui

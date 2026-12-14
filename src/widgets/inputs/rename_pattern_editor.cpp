#include "guik/widgets/inputs/input_widgets.hpp"
#include "guik/core/application.hpp"
#include "guik/core/slot_strip.hpp"
#include "guik/core/text_layout.hpp"

#include <SDL3/SDL_clipboard.h>
#include <SDL3/SDL_scancode.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>
#include <iomanip>
#include <sstream>

namespace gauderio::ui {

RenamePatternEditor::RenamePatternEditor(std::string pattern, ApplicationContext* ctx)
    : InputControl(ctx), pattern_(std::move(pattern)) {
    style().height = 52.0f;
}

std::string RenamePatternEditor::previewExample() const {
    return "20261120_0001.CR3";
}

void RenamePatternEditor::onRender(DrawList& dl, const ThemeTokens& theme) {
    dl.drawRoundedRect({bounds_.x, bounds_.y, bounds_.w, 30.0f}, theme.radius.sm,
                       theme.color.bg.input, theme.color.border.def, 1.0f);
    dl.drawText({bounds_.x + 10.0f, bounds_.y, bounds_.w - 20.0f, 30.0f}, pattern_,
                theme.color.accent.primary, 11.5f, FontFamilyKind::DisplayMono);
    dl.drawText({bounds_.x + 4.0f, bounds_.y + 32.0f, bounds_.w - 8.0f, 18.0f},
                "Preview: " + previewExample(), theme.color.text.muted, 10.5f, FontFamilyKind::DisplayMono);
}

} // namespace gauderio::ui

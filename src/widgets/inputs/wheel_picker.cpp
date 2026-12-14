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

void WheelPicker::onRender(DrawList& dl, const ThemeTokens& theme) {
    dl.drawRoundedRect(bounds_, theme.radius.sm, theme.color.bg.input, theme.color.border.subtle, 1.0f);
    if (selected_ < items_.size()) {
        dl.drawText(bounds_, items_[selected_], theme.color.text.primary, theme.typography.size_sm,
                    FontFamilyKind::UiSans, 600, TextAlignH::Center, TextAlignV::Middle);
    }
}

} // namespace gauderio::ui

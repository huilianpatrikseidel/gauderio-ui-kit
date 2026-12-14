#include "guik/widgets/layout/layout_widgets.hpp"
#include "guik/core/application.hpp"
#include "guik/core/slot_strip.hpp"
#include "guik/core/text_layout.hpp"
#include "guik/render/offscreen_renderer.hpp"
#include "layout_internal.hpp"

#include <SDL3/SDL_clipboard.h>
#include <SDL3/SDL_scancode.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <iomanip>
#include <nlohmann/json.hpp>
#include <sstream>

namespace gauderio::ui {

using namespace detail;

// 28. TaskQueuePanel
TaskQueuePanel::TaskQueuePanel(ApplicationContext* ctx) : Container(ctx) {}

void TaskQueuePanel::onRender(DrawList& dl, const ThemeTokens& theme) {
    dl.drawRoundedRect(bounds_, theme.radius.sm, theme.color.bg.surface_subtle, theme.color.border.subtle, 1.0f);
    float y = bounds_.y + 8.0f;
    for (const auto& t : tasks_) {
        if (y + 34.0f > bounds_.bottom()) break;
        dl.drawText({bounds_.x + 10.0f, y, bounds_.w - 70.0f, 16.0f}, t.name,
                    theme.color.text.primary, 11.5f, FontFamilyKind::UiSans, 500);
        dl.drawText({bounds_.right() - 60.0f, y, 50.0f, 16.0f},
                    std::to_string(static_cast<int>(std::round(t.progress * 100.0f))) + "%",
                    theme.color.accent.primary, 10.5f, FontFamilyKind::DisplayMono, 700, TextAlignH::Right);
        dl.drawRoundedRect({bounds_.x + 10.0f, y + 20.0f, bounds_.w - 20.0f, 4.0f}, 2.0f, theme.color.border.subtle);
        dl.drawRoundedRect({bounds_.x + 10.0f, y + 20.0f, (bounds_.w - 20.0f) * t.progress, 4.0f}, 2.0f,
                           t.completed ? theme.color.status.success : theme.color.accent.primary);
        y += 34.0f;
    }
}

} // namespace gauderio::ui

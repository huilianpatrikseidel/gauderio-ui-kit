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

// 8. DockManager
std::string DockManager::serializeLayoutJson() const {
    nlohmann::json arr = nlohmann::json::array();
    for (const auto& p : panels_) {
        arr.push_back({{"id", p.id}, {"title", p.title}, {"zone", p.dock_zone}, {"visible", p.visible}});
    }
    return arr.dump(2);
}

void DockManager::onRender(DrawList& dl, const ThemeTokens& theme) {
    dl.drawRoundedRect(bounds_, theme.radius.sm, theme.color.bg.surface_subtle, theme.color.border.subtle, 1.0f);
    float x = bounds_.x + 6.0f;
    for (const auto& p : panels_) {
        if (!p.visible) continue;
        const float w = std::max(90.0f, (bounds_.w - 12.0f) / std::max<size_t>(1, panels_.size()) - 6.0f);
        const RectF r{x, bounds_.y + 6.0f, w, bounds_.h - 12.0f};
        dl.drawRoundedRect(r, theme.radius.sm, theme.color.bg.surface, theme.color.border.subtle, 1.0f);
        dl.drawText({r.x + 10.0f, r.y + 4.0f, r.w - 20.0f, 22.0f}, p.title,
                    theme.color.text.primary, theme.typography.size_xs, FontFamilyKind::UiSans,
                    theme.typography.weight_semibold);
        dl.drawLine({r.x, r.y + 26.0f}, {r.right(), r.y + 26.0f}, 1.0f, theme.color.border.subtle);
        x += w + 6.0f;
    }
}

} // namespace gauderio::ui

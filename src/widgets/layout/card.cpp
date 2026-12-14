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

// 5. Card (Respects global theme.effect.card_border_style — AccentSubtle by default!)
Card::Card(std::string title, ApplicationContext* ctx) : Container(ctx), title_(std::move(title)) {
    style().direction = FlexDirection::Column;
    style().padding = Insets{title_.empty() ? 12.0f : 32.0f, 14.0f, 14.0f, 14.0f};
    style().gap = 8.0f;
}

void Card::applyStyleToYoga() {
    Container::applyStyleToYoga();
    if (yg_node_ && !title_.empty()) {
        YGNodeStyleSetPadding(yg_node_, YGEdgeTop, std::max(style_.padding.top, 32.0f));
    }
}

void Card::onRender(DrawList& dl, const ThemeTokens& theme) {
    const CardBorderStyle bs = border_override_.value_or(theme.effect.card_border_style);
    Color bdr = theme.color.border.subtle;
    if (bs == CardBorderStyle::AccentSubtle) bdr = theme.color.border.accent_subtle;
    else if (bs == CardBorderStyle::AccentSolid) bdr = theme.color.border.accent;

    const Color fill = bg_.value_or(theme.color.bg.surface);
    const float rad = resolveShapeRadiusPx(shape_radius_, theme, theme.radius.card,
                                           std::min(bounds_.w, bounds_.h) * 0.5f);
    dl.drawRoundedRect(bounds_, rad, fill, bdr, 1.0f);

    if (!title_.empty()) {
        dl.drawText({bounds_.x + 14.0f, bounds_.y + 6.0f, bounds_.w - 28.0f, 20.0f}, title_,
                    theme.color.text.muted, theme.typography.size_xs, FontFamilyKind::UiSans,
                    theme.typography.weight_semibold, TextAlignH::Left, TextAlignV::Middle);
    }
}

} // namespace gauderio::ui

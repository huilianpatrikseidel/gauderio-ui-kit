#include "guik/widgets/overlays/overlay_widgets.hpp"
#include "guik/core/application.hpp"
#include "guik/core/slot_strip.hpp"
#include "guik/core/splash_card.hpp"
#include "guik/core/text_layout.hpp"
#include "guik/core/window/window_components.hpp"
#include "overlays_internal.hpp"

#include <SDL3/SDL_scancode.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <sstream>

namespace gauderio::ui {

using namespace detail;

// 43-44: SideSheet & BottomSheet
SideSheet::SideSheet(std::string title, ApplicationContext* ctx) : Overlay(ctx), title_(std::move(title)) {}

void SideSheet::onPointerEvent(PointerEvent& ev) {
    if (!open_) return;
    const RectF s{bounds_.right() - sheet_w_, bounds_.y, sheet_w_, bounds_.h};
    if (ev.kind == PointerEventKind::Down && s.contains(ev.pos)) {
        ev.consume();
        return;
    }
    Overlay::onPointerEvent(ev);
}

void SideSheet::onRender(DrawList& dl, const ThemeTokens& theme) {
    if (!open_) return;
    Overlay::onRender(dl, theme);
    const RectF s{bounds_.right() - sheet_w_, bounds_.y, sheet_w_, bounds_.h};
    dl.drawRoundedRect(s, 0.0f, theme.color.bg.surface_elevated, theme.color.border.subtle, 1.0f);
    dl.drawText({s.x + 18.0f, s.y + 16.0f, s.w - 36.0f, 24.0f}, title_,
                theme.color.text.primary, theme.typography.size_md, FontFamilyKind::UiSans, 600);
}

} // namespace gauderio::ui

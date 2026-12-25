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

// 45. Snackbar
Snackbar::Snackbar(std::string message, std::string action_label, ApplicationContext* ctx)
    : OverlayBase(ctx), message_(std::move(message)), action_label_(std::move(action_label)) {
    open_ = true;
    style().height = 44.0f;
}

void Snackbar::setMessage(std::string msg, std::string action) {
    message_ = std::move(msg);
    action_label_ = std::move(action);
    markVisualDirty();
}

void Snackbar::onPointerEvent(PointerEvent& ev) {
    const RectF btn{bounds_.right() - 92.0f, bounds_.y + 8.0f, 82.0f, bounds_.h - 16.0f};
    if (ev.kind == PointerEventKind::Move) {
        const bool h = !action_label_.empty() && btn.contains(ev.pos);
        if (action_hovered_ != h) { action_hovered_ = h; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Leave) {
        if (action_hovered_) { action_hovered_ = false; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left && !action_label_.empty()) {
        if (btn.contains(ev.pos)) { onActionClick.emit(); ev.consume(); }
    }
}

void Snackbar::onRender(DrawList& dl, const ThemeTokens& theme) {
    if (!open_) return;
    dl.drawRoundedRect(bounds_, theme.radius.md, theme.color.bg.surface_elevated, theme.color.border.def, 1.0f);
    dl.drawCircle({bounds_.x + 18.0f, bounds_.center().y}, 4.5f, theme.color.status.success);
    dl.drawText({bounds_.x + 32.0f, bounds_.y, bounds_.w - 134.0f, bounds_.h}, message_,
                theme.color.text.primary, theme.typography.size_sm);
    if (!action_label_.empty()) {
        const RectF btn{bounds_.right() - 92.0f, bounds_.y + 8.0f, 82.0f, bounds_.h - 16.0f};
        dl.drawRoundedRect(btn, theme.radius.sm,
                           action_hovered_ ? theme.color.accent.primary_hover : theme.color.accent.primary);
        dl.drawText(btn, action_label_, theme.color.accent.on_primary, theme.typography.size_sm,
                    FontFamilyKind::UiSans, 600, TextAlignH::Center, TextAlignV::Middle);
    }
}

} // namespace gauderio::ui

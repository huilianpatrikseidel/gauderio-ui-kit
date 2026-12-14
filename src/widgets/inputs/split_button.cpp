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

// 53. SplitButton
void SplitButton::onPointerEvent(PointerEvent& ev) {
    if (ev.kind == PointerEventKind::Move) {
        const int part = (ev.pos.x >= bounds_.right() - 28.0f) ? 1 : 0;
        if (hovered_part_ != part) { hovered_part_ = part; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Leave) {
        hovered_part_ = -1;
        markVisualDirty();
    } else if (enabled_ && ev.kind == PointerEventKind::Up && ev.button == PointerButton::Left) {
        if (ev.pos.x >= bounds_.right() - 28.0f) {
            onOpenChanged.emit(true);
            ev.consume();
            return;
        }
    }
    Button::onPointerEvent(ev);
}

void SplitButton::onRender(DrawList& dl, const ThemeTokens& theme) {
    const float rad = theme.radius.sm;
    Color bg{}, fg{}, bdr{};
    float bw = 1.0f;
    resolveButtonColors(theme, bg, fg, bdr, bw);
    drawButtonFrame(dl, theme, bounds_, CornerRadii::all(rad));
    if (enabled_ && hovered_part_ == 0) {
        dl.drawRoundedRect({bounds_.x + 1.0f, bounds_.y + 1.0f, std::max(2.0f, bounds_.w - 29.0f), bounds_.h - 2.0f},
                           CornerRadii::left(std::max(0.0f, rad - 1.0f)), theme.color.bg.surface_hover);
    } else if (enabled_ && hovered_part_ == 1) {
        dl.drawRoundedRect({bounds_.right() - 27.0f, bounds_.y + 1.0f, 26.0f, bounds_.h - 2.0f},
                           CornerRadii::right(std::max(0.0f, rad - 1.0f)), theme.color.bg.surface_hover);
    }
    dl.drawLine({bounds_.right() - 28.0f, bounds_.y + 1.0f}, {bounds_.right() - 28.0f, bounds_.bottom() - 1.0f},
                1.0f, bdr.a > 0.0f ? bdr : theme.color.border.subtle);
    const std::string elided = elideLayoutTextTail(ctx_, label_, std::max(8.0f, bounds_.w - 40.0f),
                                                   FontFamilyKind::UiSans, theme.typography.size_sm, 500);
    dl.drawText({bounds_.x + 8.0f, bounds_.y, std::max(8.0f, bounds_.w - 36.0f), bounds_.h}, elided,
                fg, theme.typography.size_sm, FontFamilyKind::UiSans, 500, TextAlignH::Center, TextAlignV::Middle);
    dl.drawSvgIcon({bounds_.right() - 21.0f, bounds_.center().y - 6.0f, 12.0f, 12.0f},
                   "chevron_down", hovered_part_ == 1 ? fg : fg.withAlpha(fg.a * 0.78f));
}

} // namespace gauderio::ui

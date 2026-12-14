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

// 75. PathPicker & 76. RenamePatternEditor
PathPicker::PathPicker(std::string path, ApplicationContext* ctx)
    : InputControl(ctx), path_(std::move(path)) {
    style().height = 32.0f;
}

void PathPicker::setPath(std::string p, bool emit_signal) {
    if (path_ == p) return;
    path_ = std::move(p);
    markVisualDirty();
    if (emit_signal) onPathChanged.emit(path_);
}

void PathPicker::onPointerEvent(PointerEvent& ev) {
    InputControl::onPointerEvent(ev);
    if (!enabled_) return;
    const RectF btn{bounds_.right() - 80.0f, bounds_.y + 3.0f, 77.0f, bounds_.h - 6.0f};
    if (ev.kind == PointerEventKind::Move) {
        const bool h = btn.contains(ev.pos);
        if (browse_hovered_ != h) { browse_hovered_ = h; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Leave) {
        if (browse_hovered_) { browse_hovered_ = false; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        if (btn.contains(ev.pos)) {
            onBrowseRequested.emit();
            ev.consume();
        }
    }
}

void PathPicker::onRender(DrawList& dl, const ThemeTokens& theme) {
    dl.drawRoundedRect(bounds_, theme.radius.sm, theme.color.bg.input,
                       hovered_ ? theme.color.border.strong : theme.color.border.def, 1.0f);
    const RectF txt_r{bounds_.x + 10.0f, bounds_.y, std::max(10.0f, bounds_.w - 94.0f), bounds_.h};
    dl.pushClip(txt_r);
    const bool empty = path_.empty();
    dl.drawText(txt_r, empty ? placeholder_ : path_,
                empty ? theme.color.text.muted : theme.color.text.primary,
                11.5f, FontFamilyKind::DisplayMono);
    dl.popClip();
    const RectF btn{bounds_.right() - 80.0f, bounds_.y + 3.0f, 77.0f, bounds_.h - 6.0f};
    dl.drawRoundedRect(btn, theme.radius.xs,
                       browse_hovered_ ? theme.color.bg.surface_hover : theme.color.bg.surface_elevated,
                       theme.color.border.subtle, 1.0f);
    dl.drawText(btn, button_label_, theme.color.text.primary, 11.5f, FontFamilyKind::UiSans, 500, TextAlignH::Center);
}

} // namespace gauderio::ui

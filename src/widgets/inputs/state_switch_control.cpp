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

// 56. StateSwitchControl (Base)
StateSwitchControl::StateSwitchControl(std::string label, ApplicationContext* ctx)
    : InputControl(ctx), label_(std::move(label)) {
    style().height = 28.0f;
}

void StateSwitchControl::setChecked(bool v, bool emit_signal) {
    if (checked_ == v) return;
    checked_ = v;
    const float target = checked_ ? 1.0f : 0.0f;
    if (emit_signal && ctx_) {
        if (check_anim_id_ != 0) ctx_->animations().cancel(check_anim_id_);
        auto weak = weakSelf();
        check_anim_id_ = ctx_->animations().startSpring(
            check_progress_, target, ctx_->tokens().motion.spring_snappy,
            [weak](float val) {
                if (auto* self = static_cast<StateSwitchControl*>(weak.get())) {
                    self->check_progress_ = val;
                    self->markVisualDirty();
                }
            });
    } else {
        if (check_anim_id_ != 0 && ctx_) {
            ctx_->animations().cancel(check_anim_id_);
            check_anim_id_ = 0;
        }
        check_progress_ = target;
    }
    markVisualDirty();
    if (emit_signal) {
        onValueChanged.emit(checked_);
        onValueCommitted.emit(checked_);
    }
}

void StateSwitchControl::onPointerEvent(PointerEvent& ev) {
    InputControl::onPointerEvent(ev);
    if (enabled_ && !read_only_ && ev.kind == PointerEventKind::Up &&
        ev.button == PointerButton::Left && bounds_.contains(ev.pos)) {
        setChecked(!checked_, true);
        ev.consume();
    }
}

void StateSwitchControl::onKeyEvent(KeyEvent& ev) {
    if (enabled_ && !read_only_ && ev.pressed &&
        (ev.scancode == SDL_SCANCODE_SPACE || ev.scancode == SDL_SCANCODE_RETURN)) {
        setChecked(!checked_, true);
        ev.consume();
    }
}

ControlState StateSwitchControl::controlState() const noexcept {
    ControlState st = InputControl::controlState();
    if (checked_) st = st | ControlState::Checked;
    return st;
}

void StateSwitchControl::onRender(DrawList& dl, const ThemeTokens& theme) {
    const float p = std::clamp(check_progress_, 0.0f, 1.0f);
    const Color off_bg = hovered_ ? theme.color.bg.surface_hover : theme.color.bg.surface_elevated;
    const Color on_bg = hovered_ ? theme.color.accent.primary_hover : theme.color.accent.primary;
    const Color bg = Color::lerpOklab(off_bg, on_bg, p);
    const Color off_bdr = hovered_ ? theme.color.border.strong : theme.color.border.def;
    const Color bdr = off_bdr.withAlpha(off_bdr.a * (1.0f - p));
    const Color fg = Color::lerpOklab(theme.color.text.primary, theme.color.accent.on_primary, p);
    dl.drawRoundedRect(bounds_, theme.radius.sm, bg, bdr, 1.0f);
    dl.drawText(bounds_, label_, fg,
                theme.typography.size_sm, FontFamilyKind::UiSans, 500, TextAlignH::Center, TextAlignV::Middle);
}

} // namespace gauderio::ui

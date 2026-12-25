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

// 58. Checkbox
Checkbox::Checkbox(std::string label, ApplicationContext* ctx) : InputControl(ctx), label_(std::move(label)) {
    style().height = 24.0f;
}

void Checkbox::setCheckState(CheckState s, bool emit_signal) {
    if (state_ == s) return;
    state_ = s;
    const float target = (state_ != CheckState::Unchecked) ? 1.0f : 0.0f;
    if (emit_signal && ctx_) {
        if (check_anim_id_ != 0) ctx_->animations().cancel(check_anim_id_);
        auto weak = weakSelf();
        check_anim_id_ = ctx_->animations().startTween(
            check_progress_, target, 135.0f, Easing::EaseOutCubic,
            [weak](float val) {
                if (auto* self = static_cast<Checkbox*>(weak.get())) {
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
    if (emit_signal) onValueChanged.emit(state_);
}

void Checkbox::onPointerEvent(PointerEvent& ev) {
    InputControl::onPointerEvent(ev);
    if (enabled_ && !read_only_ && ev.kind == PointerEventKind::Up &&
        ev.button == PointerButton::Left && bounds_.contains(ev.pos)) {
        setCheckState(state_ == CheckState::Checked ? CheckState::Unchecked : CheckState::Checked, true);
        ev.consume();
    }
}

ControlState Checkbox::controlState() const noexcept {
    ControlState st = InputControl::controlState();
    if (state_ == CheckState::Checked) st = st | ControlState::Checked;
    else if (state_ == CheckState::Indeterminate) st = st | ControlState::Indeterminate;
    return st;
}

void Checkbox::onRender(DrawList& dl, const ThemeTokens& theme) {
    const float p = std::clamp(check_progress_, 0.0f, 1.0f);
    const RectF box{bounds_.x, bounds_.center().y - 9.0f, 18.0f, 18.0f};
    const Color off_fill = hovered_ ? theme.color.bg.surface_hover : theme.color.bg.input;
    const Color on_fill = hovered_ ? theme.color.accent.primary_hover : theme.color.accent.primary;
    const Color fill = Color::lerpOklab(off_fill, on_fill, p);
    const Color off_bdr = hovered_ ? theme.color.accent.primary : theme.color.border.def;
    const Color bdr = off_bdr.withAlpha(off_bdr.a * (1.0f - p));
    dl.drawRoundedRect(box, theme.radius.sm, fill, bdr, 1.2f);
    if (p > 0.05f) {
        const float inset = 2.0f + (1.0f - p) * 4.0f;
        const Color glyph_col = theme.color.accent.on_primary.withAlpha(theme.color.accent.on_primary.a * p);
        if (state_ == CheckState::Indeterminate) {
            dl.drawLine({box.x + 4.0f, box.center().y}, {box.right() - 4.0f, box.center().y},
                        2.0f, glyph_col);
        } else {
            dl.drawSvgIcon(box.inset(Insets::all(inset)), "check", glyph_col);
        }
    }
    const float avail_w = std::max(0.0f, bounds_.w - 26.0f);
    const RectF lbl_r{box.right() + 8.0f, bounds_.y, avail_w, bounds_.h};
    const std::string elided = elideLayoutTextTail(ctx_, label_, avail_w,
                                                  FontFamilyKind::UiSans, theme.typography.size_sm, 400);
    dl.pushClip(lbl_r);
    dl.drawText(lbl_r, elided,
                enabled_ ? theme.color.text.primary : theme.color.text.disabled,
                theme.typography.size_sm);
    dl.popClip();
}

} // namespace gauderio::ui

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

// 59. RadioButton
RadioButton::RadioButton(std::string label, ApplicationContext* ctx)
    : InputControl(ctx), label_(std::move(label)) {
    style().height = 24.0f;
}

void RadioButton::setSelected(bool s, bool emit_signal) {
    if (selected_ == s) return;
    selected_ = s;
    const float target = selected_ ? 1.0f : 0.0f;
    if (emit_signal && ctx_) {
        if (select_anim_id_ != 0) ctx_->animations().cancel(select_anim_id_);
        auto weak = weakSelf();
        select_anim_id_ = ctx_->animations().startSpring(
            select_progress_, target, ctx_->tokens().motion.spring_snappy,
            [weak](float val) {
                if (auto* self = static_cast<RadioButton*>(weak.get())) {
                    self->select_progress_ = val;
                    self->markVisualDirty();
                }
            });
    } else {
        if (select_anim_id_ != 0 && ctx_) {
            ctx_->animations().cancel(select_anim_id_);
            select_anim_id_ = 0;
        }
        select_progress_ = target;
    }
    markVisualDirty();
    if (emit_signal) onValueChanged.emit(selected_);
}

void RadioButton::onPointerEvent(PointerEvent& ev) {
    InputControl::onPointerEvent(ev);
    if (enabled_ && !read_only_ && ev.kind == PointerEventKind::Up &&
        ev.button == PointerButton::Left && bounds_.contains(ev.pos)) {
        setSelected(true, true);
        ev.consume();
    }
}

void RadioButton::onRender(DrawList& dl, const ThemeTokens& theme) {
    const float p = std::clamp(select_progress_, 0.0f, 1.0f);
    const Vec2F ctr{bounds_.x + 9.0f, bounds_.center().y};
    const Color off_bdr = hovered_ ? theme.color.accent.primary : theme.color.border.def;
    const Color on_bdr = hovered_ ? theme.color.accent.primary_hover : theme.color.accent.primary;
    const Color bdr = Color::lerpOklab(off_bdr, on_bdr, p);
    dl.drawCircle(ctr, 9.0f, hovered_ ? theme.color.bg.surface_hover : theme.color.bg.input,
                  bdr, 1.3f + 0.7f * p);
    if (p > 0.04f) {
        dl.drawCircle(ctr, 4.5f * p, on_bdr.withAlpha(on_bdr.a * p));
    }
    dl.drawText({bounds_.x + 26.0f, bounds_.y, std::max(0.0f, bounds_.w - 26.0f), bounds_.h},
                label_, theme.color.text.primary, theme.typography.size_sm);
}

} // namespace gauderio::ui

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

// 65. InputStepper
InputStepper::InputStepper(ApplicationContext* ctx) : RangeControl(ctx) {
    setRange(0.0, 100.0, 1.0);
    setValue(48.0, false);
    style().height = 32.0f;
    style().width = 128.0f;
}

void InputStepper::onPointerEvent(PointerEvent& ev) {
    RangeControl::onPointerEvent(ev);
    const float btn_w = (bounds_.w < 108.0f) ? 18.0f : 24.0f;
    if (ev.kind == PointerEventKind::Move) {
        if (dragging_ && enabled_ && !read_only_) {
            const float dy = drag_start_y_ - ev.pos.y;
            const double fine = hasMod(ev.mods, KeyMod::Shift) ? 0.2 : 1.0;
            double next = drag_start_val_;
            if (step_ > 0.0) {
                next += std::round((dy * fine) / 5.0) * step_;
            } else {
                const double span = std::max(1.0, max_value_ - min_value_);
                next += (static_cast<double>(dy) / 140.0) * span * fine;
            }
            setValue(next, true);
            ev.consume();
            return;
        }
        int next = -1;
        if (ev.pos.x < bounds_.x + btn_w + 2.0f) next = 0;
        else if (ev.pos.x > bounds_.right() - btn_w - 2.0f) next = 1;
        if (hovered_btn_ != next) { hovered_btn_ = next; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Leave) {
        if (hovered_btn_ != -1) { hovered_btn_ = -1; markVisualDirty(); }
    } else if (enabled_ && !read_only_ && ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        const double st = (step_ > 0.0) ? step_ : 1.0;
        const double mult = hasMod(ev.mods, KeyMod::Shift) ? 10.0 : 1.0;
        if (ev.pos.x < bounds_.x + btn_w + 2.0f) {
            setValue(value_ - st * mult, true);
            onValueCommitted.emit(value_);
            ev.consume();
        } else if (ev.pos.x > bounds_.right() - btn_w - 2.0f) {
            setValue(value_ + st * mult, true);
            onValueCommitted.emit(value_);
            ev.consume();
        } else {
            dragging_ = true;
            drag_start_y_ = ev.pos.y;
            drag_start_val_ = value_;
            ev.consume();
        }
    } else if (ev.kind == PointerEventKind::Up && dragging_) {
        dragging_ = false;
        onValueCommitted.emit(value_);
        ev.consume();
    }
}

void InputStepper::onWheelEvent(WheelEvent& ev) {
    if (!enabled_ || read_only_ || !bounds_.contains(ev.pos)) return;
    const double st = (step_ > 0.0) ? step_ : 1.0;
    const double mult = hasMod(ev.mods, KeyMod::Shift) ? 10.0 : 1.0;
    if (ev.scroll_delta.y > 0.0f) { setValue(value_ + st * mult, true); onValueCommitted.emit(value_); }
    else if (ev.scroll_delta.y < 0.0f) { setValue(value_ - st * mult, true); onValueCommitted.emit(value_); }
    ev.consume();
}

void InputStepper::onKeyEvent(KeyEvent& ev) {
    if (!enabled_ || read_only_ || !ev.pressed) return;
    const double st = ((step_ > 0.0) ? step_ : 1.0) * (hasMod(ev.mods, KeyMod::Shift) ? 10.0 : 1.0);
    if (ev.scancode == SDL_SCANCODE_UP || ev.scancode == SDL_SCANCODE_RIGHT) {
        setValue(value_ + st, true); onValueCommitted.emit(value_); ev.consume();
    } else if (ev.scancode == SDL_SCANCODE_DOWN || ev.scancode == SDL_SCANCODE_LEFT) {
        setValue(value_ - st, true); onValueCommitted.emit(value_); ev.consume();
    }
}

void InputStepper::onRender(DrawList& dl, const ThemeTokens& theme) {
    dl.drawRoundedRect(bounds_, theme.radius.sm, theme.color.bg.input,
                       (focused_ || dragging_) ? theme.color.border.focus
                                                : (hovered_ ? theme.color.border.strong : theme.color.border.def),
                       (focused_ || dragging_) ? 1.5f : 1.0f);
    const float btn_w = (bounds_.w < 108.0f) ? 18.0f : 24.0f;
    const float icon_pad = (btn_w <= 19.0f) ? 4.5f : 6.5f;
    const RectF minus_r{bounds_.x + 2.0f, bounds_.y + 2.0f, btn_w, std::max(8.0f, bounds_.h - 4.0f)};
    const RectF plus_r{bounds_.right() - btn_w - 2.0f, bounds_.y + 2.0f, btn_w, std::max(8.0f, bounds_.h - 4.0f)};
    dl.drawRoundedRect(minus_r, theme.radius.xs,
                       hovered_btn_ == 0 ? theme.color.bg.surface_hover : theme.color.bg.surface_elevated,
                       theme.color.border.subtle, 1.0f);
    dl.drawSvgIcon(minus_r.inset(Insets::all(icon_pad)), "minus",
                   hovered_btn_ == 0 ? theme.color.accent.primary : theme.color.text.primary);
    dl.drawRoundedRect(plus_r, theme.radius.xs,
                       hovered_btn_ == 1 ? theme.color.bg.surface_hover : theme.color.bg.surface_elevated,
                       theme.color.border.subtle, 1.0f);
    dl.drawSvgIcon(plus_r.inset(Insets::all(icon_pad)), "plus",
                   hovered_btn_ == 1 ? theme.color.accent.primary : theme.color.text.primary);

    const double shown = value_ * display_scale_;
    std::string val_str;
    if (decimals_ > 0) {
        char buf[48]{};
        std::snprintf(buf, sizeof(buf), "%.*f", decimals_, shown);
        val_str = buf;
    } else {
        val_str = std::to_string(static_cast<long long>(std::llround(shown)));
    }
    val_str += suffix_;

    const RectF center_r{minus_r.right() + 3.0f, bounds_.y,
                         std::max(8.0f, plus_r.x - minus_r.right() - 6.0f), bounds_.h};
    dl.pushClip(center_r);
    const float font_sz = (bounds_.w < 108.0f) ? theme.typography.size_xs : theme.typography.size_sm;
    if (!label_.empty() && center_r.w >= 34.0f) {
        const float lbl_w = std::min(center_r.w * 0.48f,
                                     measureLayoutTextWidth(ctx_, label_, FontFamilyKind::UiSans, 10.5f, 500) + 4.0f);
        dl.drawText({center_r.x + 2.0f, center_r.y, lbl_w, center_r.h}, label_,
                    theme.color.text.muted, 10.0f, FontFamilyKind::UiSans, 600,
                    TextAlignH::Left, TextAlignV::Middle);
        dl.drawText({center_r.x + lbl_w + 2.0f, center_r.y, std::max(8.0f, center_r.w - lbl_w - 4.0f), center_r.h},
                    val_str, theme.color.text.primary, font_sz, FontFamilyKind::DisplayMono, 600,
                    TextAlignH::Right, TextAlignV::Middle);
    } else {
        dl.drawText(center_r, val_str, theme.color.text.primary, font_sz,
                    FontFamilyKind::DisplayMono, 600, TextAlignH::Center, TextAlignV::Middle);
    }
    dl.popClip();
}

} // namespace gauderio::ui

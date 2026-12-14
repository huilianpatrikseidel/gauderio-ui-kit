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

// 66. Slider
Slider::Slider(ApplicationContext* ctx) : RangeControl(ctx) {
    setRange(0.0, 100.0);
    setValue(67.0, false);
    style().height = 28.0f;
}

RectF Slider::trackRect() const noexcept {
    float x0 = bounds_.x + 8.0f;
    float x1 = bounds_.right() - 8.0f;
    if (!label_.empty() && bounds_.w >= 170.0f) {
        x0 += 68.0f;
    }
    if (show_value_ && bounds_.w >= 110.0f) {
        x1 -= 58.0f;
    }
    const float w = std::max(16.0f, x1 - x0);
    return {x0, bounds_.y, w, bounds_.h};
}

void Slider::onPointerEvent(PointerEvent& ev) {
    RangeControl::onPointerEvent(ev);
    if (!enabled_ || read_only_) return;
    auto updateFromX = [&](float x) {
        const RectF tr = trackRect();
        const float u = std::clamp((x - tr.x) / std::max(1.0f, tr.w), 0.0f, 1.0f);
        setNormalized(u, true);
    };
    if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        if (ev.click_count >= 2) {
            resetToDefault(true);
            ev.consume();
            return;
        }
        dragging_ = true;
        onDragStart.emit(value_);
        updateFromX(ev.pos.x);
        ev.consume();
    } else if (ev.kind == PointerEventKind::Move && dragging_) {
        fine_adjusting_ = hasMod(ev.mods, KeyMod::Shift);
        updateFromX(ev.pos.x);
        ev.consume();
    } else if (ev.kind == PointerEventKind::Up && dragging_) {
        dragging_ = false;
        fine_adjusting_ = false;
        onDragEnd.emit(value_);
        onValueCommitted.emit(value_);
        ev.consume();
    }
}

void Slider::onRender(DrawList& dl, const ThemeTokens& theme) {
    const RectF tr = trackRect();
    const float ty = bounds_.center().y - 2.5f;
    const float norm = static_cast<float>(normalized());

    if (!label_.empty() && bounds_.w >= 170.0f) {
        const RectF lr{bounds_.x + 2.0f, bounds_.y, 64.0f, bounds_.h};
        const std::string el = elideLayoutTextTail(ctx_, label_, lr.w, FontFamilyKind::UiSans, theme.typography.size_xs, 500);
        dl.drawText(lr, el, theme.color.text.secondary, theme.typography.size_xs, FontFamilyKind::UiSans, 500,
                    TextAlignH::Left, TextAlignV::Middle);
    }

    const float track_r = std::min(2.5f, theme.radius.xs);
    dl.drawRoundedRect({tr.x, ty, tr.w, 5.0f}, track_r, theme.color.bg.surface_subtle);
    dl.drawRoundedRect({tr.x, ty, tr.w * norm, 5.0f}, track_r, theme.color.accent.primary);
    const Vec2F knob{tr.x + tr.w * norm, bounds_.center().y};
    if (hovered_ || dragging_) {
        dl.drawCircle(knob, 11.0f, theme.color.accent.primary.withAlpha(0.22f));
    }
    dl.drawCircle(knob, 6.0f, theme.color.accent.primary, Color::white(), 1.5f);

    if (show_value_ && bounds_.w >= 110.0f) {
        int dec = decimals_;
        if (dec < 0) {
            if (step_ >= 0.99) dec = 0;
            else if (step_ > 0.09 || (max_value_ - min_value_) >= 20.0) dec = 1;
            else dec = 2;
        }
        char buf[48]{};
        std::snprintf(buf, sizeof(buf), "%.*f", dec, value_);
        std::string readout = std::string(buf) + suffix_;
        const RectF vr{tr.right() + 6.0f, bounds_.y, std::max(10.0f, bounds_.right() - tr.right() - 6.0f), bounds_.h};
        dl.pushClip(vr);
        dl.drawText(vr, readout, theme.color.text.secondary, theme.typography.size_xs,
                    FontFamilyKind::DisplayMono, 500, TextAlignH::Right, TextAlignV::Middle);
        dl.popClip();
    }
}

} // namespace gauderio::ui

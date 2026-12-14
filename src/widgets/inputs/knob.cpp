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

// 67. Knob (Unified Flat Architectural Default — ZERO 3D Metallic Gradients or Drop Shadows!)
Knob::Knob(std::string label, KnobStyle style_k, ApplicationContext* ctx)
    : RangeControl(ctx), label_(std::move(label)), knob_style_(style_k) {
    setRange(0.0, 100.0);
    setDefaultValue(50.0);
    setValue(65.0, false);
    style().width = 96.0f;
    style().height = 118.0f;
    accessible_label_ = label_;
}

void Knob::bindParam(ParamSyncStore* store, ParamId id) {
    binding_ = ParamSyncBinding{store, id, 0};
    syncFromParamStore();
}

void Knob::syncFromParamStore() {
    if (!binding_ || !binding_->store) return;
    float ext_val = 0.0f;
    if (binding_->store->pollExternalUpdate(binding_->id, binding_->last_seen_external_rev, ext_val)) {
        // CRITICAL: emit_signal = false prevents UI <-> App feedback loop!
        setNormalized(ext_val, false);
    }
}

void Knob::onPointerEvent(PointerEvent& ev) {
    RangeControl::onPointerEvent(ev);
    if (!enabled_ || read_only_) return;
    if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Right) {
        onContextMenuRequested.emit(ev.pos);
        ev.consume();
        return;
    }
    if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        if (ev.click_count >= 2 && double_click_resets_) {
            resetToDefault(true);
            if (binding_ && binding_->store) binding_->store->setFromUI(binding_->id, static_cast<float>(normalized()));
            ev.consume();
            return;
        }
        dragging_ = true;
        drag_start_y_ = ev.pos.y;
        drag_start_norm_ = normalized();
        if (binding_ && binding_->store) binding_->store->beginGesture(binding_->id);
        onDragStart.emit(value_);
        ev.consume();
    } else if (ev.kind == PointerEventKind::Move && dragging_) {
        fine_adjusting_ = hasMod(ev.mods, KeyMod::Shift);
        const float sens = fine_adjusting_ ? (180.0f / fine_drag_multiplier_) : 180.0f;
        const double delta = static_cast<double>(drag_start_y_ - ev.pos.y) / sens;
        setNormalized(drag_start_norm_ + delta, true);
        if (binding_ && binding_->store) binding_->store->setFromUI(binding_->id, static_cast<float>(normalized()));
        ev.consume();
    } else if (ev.kind == PointerEventKind::Up && dragging_) {
        dragging_ = false;
        fine_adjusting_ = false;
        if (binding_ && binding_->store) binding_->store->endGesture(binding_->id);
        onDragEnd.emit(value_);
        onValueCommitted.emit(value_);
        ev.consume();
    }
}

void Knob::onRender(DrawList& dl, const ThemeTokens& theme) {
    dl.pushClip(bounds_);
    const bool has_label = !label_.empty();
    const bool draw_val = show_value_ && (bounds_.h >= 66.0f || !has_label);
    const float footer_h = (has_label ? 14.0f : 0.0f) + (draw_val ? 13.0f : 0.0f);
    const float dial_area_h = std::max(28.0f, bounds_.h - footer_h - 4.0f);
    const float max_r_w = std::max(12.0f, (bounds_.w - 10.0f) * 0.5f);
    const float max_r_h = std::max(12.0f, (dial_area_h - 6.0f) * 0.5f);
    const float outer_r = std::clamp(std::min(max_r_w, max_r_h), 12.0f, 34.0f);
    const float cap_r = std::max(8.0f, outer_r * 0.735f);
    const Vec2F ctr{bounds_.center().x, bounds_.y + 3.0f + dial_area_h * 0.5f};
    const float norm = static_cast<float>(normalized());

    if (knob_style_ == KnobStyle::ArcWithValue) {
        dl.drawCircle(ctr, outer_r, hovered_ || dragging_ ? theme.color.bg.surface_hover : theme.color.bg.surface_subtle);
        dl.drawArc(ctr, outer_r, 3.2f, 135.0f, 270.0f, theme.color.music.knob_arc_track);
        dl.drawArc(ctr, outer_r, 3.2f, 135.0f, 270.0f * norm,
                   hovered_ || dragging_ ? theme.color.accent.primary_hover : theme.color.music.knob_arc_fill);
        dl.drawText({ctr.x - outer_r, ctr.y - 10.0f, outer_r * 2.0f, 20.0f},
                    std::to_string(static_cast<int>(std::round(value_))),
                    theme.color.text.primary, std::clamp(outer_r * 0.48f, 10.0f, 16.0f),
                    FontFamilyKind::DisplayMono, 700, TextAlignH::Center, TextAlignV::Middle);
    } else {
        if (knob_style_ == KnobStyle::FlatTicks) {
            constexpr int kTicks = 13;
            for (int i = 0; i < kTicks; ++i) {
                const float frac = static_cast<float>(i) / (kTicks - 1);
                const float deg = 135.0f + frac * 270.0f;
                const float rad = deg * (3.14159265f / 180.0f);
                const bool lit = bipolar_ ? ((norm >= 0.5f) ? (frac >= 0.5f && frac <= norm)
                                                            : (frac <= 0.5f && frac >= norm))
                                          : (frac <= norm);
                const Color tc = (i == 6 && bipolar_) ? theme.color.text.primary
                                 : (lit ? theme.color.music.knob_arc_fill : theme.color.border.subtle);
                dl.drawLine({ctr.x + std::cos(rad) * (outer_r - 2.0f), ctr.y + std::sin(rad) * (outer_r - 2.0f)},
                            {ctr.x + std::cos(rad) * (outer_r + 3.0f), ctr.y + std::sin(rad) * (outer_r + 3.0f)},
                            1.5f, tc);
            }
        } else {
            dl.drawArc(ctr, outer_r, 2.8f, 135.0f, 270.0f, theme.color.music.knob_arc_track);
            if (bipolar_) {
                const float s = (norm >= 0.5f) ? 270.0f : (135.0f + 270.0f * norm);
                const float sw = std::abs(norm - 0.5f) * 270.0f;
                dl.drawArc(ctr, outer_r, 2.8f, s, sw, theme.color.music.knob_arc_fill);
            } else {
                dl.drawArc(ctr, outer_r, 2.8f, 135.0f, 270.0f * norm, theme.color.music.knob_arc_fill);
            }
            if (std::abs(modulation_offset_) > 0.005f) {
                const float ms = 135.0f + 270.0f * std::min(norm, std::clamp(norm + modulation_offset_, 0.0f, 1.0f));
                dl.drawArc(ctr, outer_r + 4.0f, 1.5f, ms, std::abs(modulation_offset_) * 270.0f,
                           theme.color.accent.secondary);
            }
        }

        // Pure flat architectural cap with responsive hover & drag states!
        const bool active = dragging_ || fine_adjusting_ || focus_visible_;
        const Color cap_bg = active ? theme.color.bg.surface_selected
                                    : (hovered_ ? theme.color.bg.surface_hover : theme.color.bg.surface_elevated);
        const Color cap_bdr = active ? theme.color.accent.primary
                                     : (hovered_ ? theme.color.border.strong : theme.color.border.def);
        dl.drawCircle(ctr, cap_r, cap_bg, cap_bdr, (active || hovered_) ? 1.3f : 1.0f);

        const float ang = (135.0f + 270.0f * norm) * (3.14159265f / 180.0f);
        const float ptr_in = std::max(3.0f, cap_r * 0.34f);
        const float ptr_out = std::max(ptr_in + 2.0f, cap_r - 3.0f);
        dl.drawLine({ctr.x + std::cos(ang) * ptr_in, ctr.y + std::sin(ang) * ptr_in},
                    {ctr.x + std::cos(ang) * ptr_out, ctr.y + std::sin(ang) * ptr_out},
                    1.8f, (bipolar_ || active) ? theme.color.accent.primary : theme.color.music.knob_pointer);
    }

    if (modulation_count_ > 0) {
        const Vec2F dot{ctr.x + outer_r - 3.0f, ctr.y - outer_r + 5.0f};
        dl.drawCircle(dot, 5.5f, theme.color.accent.secondary, theme.color.bg.surface, 1.2f);
        dl.drawText({dot.x - 5.5f, dot.y - 5.5f, 11.0f, 11.0f}, std::to_string(modulation_count_),
                    theme.color.accent.on_primary, 8.0f, FontFamilyKind::DisplayMono, 700,
                    TextAlignH::Center, TextAlignV::Middle);
    }

    float text_y = bounds_.y + dial_area_h + 2.0f;
    if (has_label) {
        const float lbl_sz = (bounds_.h < 84.0f) ? 10.0f : 11.5f;
        const std::string el = elideLayoutTextTail(ctx_, label_, std::max(8.0f, bounds_.w - 2.0f),
                                                  FontFamilyKind::UiSans, lbl_sz, 500);
        dl.drawText({bounds_.x, text_y, bounds_.w, 14.0f}, el,
                    theme.color.text.primary, lbl_sz, FontFamilyKind::UiSans, 500, TextAlignH::Center);
        text_y += 14.0f;
    }
    if (draw_val) {
        int dec = decimals_;
        if (dec < 0) {
            dec = (step_ >= 0.99 || std::abs(value_) >= 100.0) ? 0 : 1;
        }
        char buf[48]{};
        std::snprintf(buf, sizeof(buf), "%.*f", dec, value_);
        std::string vstr = buf;
        if (!unit_.empty()) {
            vstr.push_back(' ');
            vstr.append(unit_);
        }
        const float val_sz = (bounds_.h < 84.0f) ? 9.5f : 10.0f;
        dl.drawText({bounds_.x, text_y, bounds_.w, 13.0f}, vstr,
                    theme.color.text.muted, val_sz, FontFamilyKind::DisplayMono, 400, TextAlignH::Center);
    }
    dl.popClip();
}

} // namespace gauderio::ui

#include "guik/widgets/music/music_widgets.hpp"
#include "guik/core/application.hpp"
#include "guik/core/text_layout.hpp"
#include "music_internal.hpp"

#include <SDL3/SDL_scancode.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iomanip>
#include <sstream>

namespace gauderio::ui {

using namespace detail;

// ============================================================================
// 83. MixerStrip (Theme-Derived Accent + Interactive FX Insert Rack!)
// ============================================================================
MixerStrip::MixerStrip(std::string channel_name, std::optional<Color> strip_color, ApplicationContext* ctx)
    : Container(ctx), name_(std::move(channel_name)), strip_color_(strip_color) {
    style().direction = FlexDirection::Column;
    style().width = 160.0f;
    style().padding = Insets{28.0f, 10.0f, 10.0f, 10.0f};
    style().gap = 6.0f;

    pan_ = emplaceChild<PanControl>(ctx);
    if (strip_color_.has_value()) pan_->setAccentOverride(*strip_color_);
    msr_ = emplaceChild<ChannelStateControls>(ctx);

    auto* row = emplaceChild<Widget>(ctx);
    row->style().direction = FlexDirection::Row;
    row->style().flex_grow = 1.0f;
    row->style().gap = 8.0f;
    fader_ = row->emplaceChild<ChannelFader>(ctx);
    if (strip_color_.has_value()) fader_->setAccentOverride(*strip_color_);
    fader_->style().flex_grow = 1.0f;
    meter_ = row->emplaceChild<LevelMeter>(ctx);
    meter_->style().width = 44.0f;
    meter_->style().height = 172.0f;
}

void MixerStrip::setStripColor(std::optional<Color> col) {
    strip_color_ = col;
    if (pan_) pan_->setAccentOverride(col);
    if (fader_) fader_->setAccentOverride(col);
    markVisualDirty();
}

void MixerStrip::setFxSlots(std::vector<FxSlotInfo> slots) {
    fx_slots_ = std::move(slots);
    constexpr int32_t kMaxVisibleFx = 3;
    const int32_t max_off = std::max<int32_t>(0, static_cast<int32_t>(fx_slots_.size()) - kMaxVisibleFx);
    fx_scroll_offset_ = std::clamp(fx_scroll_offset_, 0, max_off);
    // Cap visible rack height to 3 slots + "+ FX" button so Pan/M/S/R/Fader never collide!
    const size_t shown = std::min<size_t>(fx_slots_.size(), kMaxVisibleFx);
    const float fx_h = fx_slots_.empty() ? 24.0f : (static_cast<float>(shown) * 21.0f + 24.0f);
    style().padding = Insets{28.0f + fx_h, 10.0f, 10.0f, 10.0f};
    markLayoutDirty();
    markVisualDirty();
}

RectF MixerStrip::fxRackRect() const noexcept {
    const size_t shown = std::min<size_t>(fx_slots_.size(), 3);
    const float fx_h = fx_slots_.empty() ? 20.0f : (static_cast<float>(shown) * 21.0f + 20.0f);
    return {bounds_.x + 8.0f, bounds_.y + 26.0f, std::max(20.0f, bounds_.w - 16.0f), fx_h};
}

RectF MixerStrip::fxSlotRect(size_t vis_idx) const noexcept {
    const RectF rr = fxRackRect();
    return {rr.x, rr.y + static_cast<float>(vis_idx) * 21.0f, rr.w, 18.0f};
}

RectF MixerStrip::addFxButtonRect() const noexcept {
    const RectF rr = fxRackRect();
    const size_t shown = std::min<size_t>(fx_slots_.size(), 3);
    return {rr.x, rr.y + static_cast<float>(shown) * 21.0f, rr.w, 18.0f};
}

void MixerStrip::onWheelEvent(WheelEvent& ev) {
    if (fx_slots_.size() > 3 && fxRackRect().contains(ev.pos)) {
        const int32_t max_off = static_cast<int32_t>(fx_slots_.size()) - 3;
        const int32_t delta = (ev.scroll_delta.y > 0.0f) ? -1 : ((ev.scroll_delta.y < 0.0f) ? 1 : 0);
        if (delta != 0) {
            fx_scroll_offset_ = std::clamp(fx_scroll_offset_ + delta, 0, max_off);
            markVisualDirty();
            ev.consume();
            return;
        }
    }
    Container::onWheelEvent(ev);
}

void MixerStrip::onPointerEvent(PointerEvent& ev) {
    Container::onPointerEvent(ev);
    const size_t shown = std::min<size_t>(fx_slots_.size(), 3);
    const size_t off = static_cast<size_t>(std::clamp<int32_t>(
        fx_scroll_offset_, 0, std::max<int32_t>(0, static_cast<int32_t>(fx_slots_.size()) - 3)));
    const RectF add_r = addFxButtonRect();

    if (ev.kind == PointerEventKind::Move) {
        int32_t next_fx = -1;
        for (size_t v = 0; v < shown; ++v) {
            if (fxSlotRect(v).contains(ev.pos)) { next_fx = static_cast<int32_t>(off + v); break; }
        }
        const bool next_add = add_r.contains(ev.pos);
        if (hovered_fx_idx_ != next_fx || add_fx_hovered_ != next_add) {
            hovered_fx_idx_ = next_fx;
            add_fx_hovered_ = next_add;
            markVisualDirty();
        }
        return;
    }
    if (ev.kind == PointerEventKind::Leave) {
        if (hovered_fx_idx_ != -1 || add_fx_hovered_) {
            hovered_fx_idx_ = -1;
            add_fx_hovered_ = false;
            markVisualDirty();
        }
        return;
    }
    if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        if (ev.pos.y <= bounds_.y + 26.0f) {
            onSelected.emit();
            ev.consume();
            return;
        }
        if (style_.padding.top < 46.0f) return;
        if (add_r.contains(ev.pos)) {
            onAddFxRequested.emit();
            ev.consume();
            return;
        }
        for (size_t v = 0; v < shown; ++v) {
            const size_t idx = off + v;
            const RectF sr = fxSlotRect(v);
            if (idx < fx_slots_.size() && sr.contains(ev.pos)) {
                if (ev.pos.x <= sr.x + 18.0f) {
                    fx_slots_[idx].bypassed = !fx_slots_[idx].bypassed;
                    onFxSlotBypassToggled.emit(fx_slots_[idx].id, fx_slots_[idx].bypassed);
                    markVisualDirty();
                } else {
                    dragging_fx_idx_ = static_cast<int32_t>(idx);
                }
                ev.consume();
                return;
            }
        }
    } else if (ev.kind == PointerEventKind::Up && dragging_fx_idx_ >= 0) {
        const size_t from_idx = static_cast<size_t>(dragging_fx_idx_);
        dragging_fx_idx_ = -1;
        int32_t target_idx = -1;
        for (size_t v = 0; v < shown; ++v) {
            if (fxSlotRect(v).contains(ev.pos)) { target_idx = static_cast<int32_t>(off + v); break; }
        }
        if (target_idx >= 0 && static_cast<size_t>(target_idx) < fx_slots_.size() &&
            static_cast<size_t>(target_idx) != from_idx) {
            const size_t to_idx = static_cast<size_t>(target_idx);
            auto moved = fx_slots_[from_idx];
            fx_slots_.erase(fx_slots_.begin() + static_cast<ptrdiff_t>(from_idx));
            fx_slots_.insert(fx_slots_.begin() + static_cast<ptrdiff_t>(to_idx), std::move(moved));
            onFxSlotReordered.emit(from_idx, to_idx);
            markVisualDirty();
        } else if (from_idx < fx_slots_.size()) {
            onFxSlotClicked.emit(fx_slots_[from_idx].id);
        }
        ev.consume();
    }
}

void MixerStrip::onRender(DrawList& dl, const ThemeTokens& theme) {
    const Color accent = strip_color_.value_or(theme.color.accent.primary);
    dl.drawRoundedRect(bounds_, theme.radius.sm, theme.color.bg.surface_subtle,
                       selected_ ? accent : theme.color.border.subtle, selected_ ? 1.5f : 1.0f);
    dl.drawRoundedRect({bounds_.x, bounds_.y, bounds_.w, 3.0f}, 1.0f, accent);
    const std::string title_el = elideLayoutTextTail(ctx_, name_, std::max(10.0f, bounds_.w - 20.0f),
                                                    FontFamilyKind::UiSans, 11.0f, 600);
    dl.drawText({bounds_.x + 10.0f, bounds_.y + 6.0f, bounds_.w - 20.0f, 18.0f}, title_el,
                theme.color.text.primary, 11.0f, FontFamilyKind::UiSans, 600);

    // FX insert rack slots (3 visible slots max + scroll indicator when >3)
    const size_t shown = std::min<size_t>(fx_slots_.size(), 3);
    const size_t off = static_cast<size_t>(std::clamp<int32_t>(
        fx_scroll_offset_, 0, std::max<int32_t>(0, static_cast<int32_t>(fx_slots_.size()) - 3)));
    if (style_.padding.top >= 46.0f) {
        for (size_t v = 0; v < shown; ++v) {
            const size_t idx = off + v;
            if (idx >= fx_slots_.size()) break;
            const auto& fx = fx_slots_[idx];
            const RectF sr = fxSlotRect(v);
            const bool hov = (static_cast<int32_t>(idx) == hovered_fx_idx_);
            const Color bg = fx.bypassed ? theme.color.bg.canvas
                                         : (hov ? theme.color.bg.surface_hover : theme.color.bg.surface_elevated);
            dl.drawRoundedRect(sr, theme.radius.xs, bg,
                               hov ? theme.color.border.strong : theme.color.border.subtle, 1.0f);
            dl.drawCircle({sr.x + 9.0f, sr.center().y}, 3.2f,
                          fx.bypassed ? theme.color.text.disabled : accent);
            const std::string fx_lbl = elideLayoutTextTail(ctx_, fx.name, std::max(10.0f, sr.w - 24.0f),
                                                          FontFamilyKind::UiSans, 9.5f, 500);
            dl.drawText({sr.x + 18.0f, sr.y, sr.w - 22.0f, sr.h}, fx_lbl,
                        fx.bypassed ? theme.color.text.muted : theme.color.text.primary,
                        9.5f, FontFamilyKind::UiSans, 500, TextAlignH::Left, TextAlignV::Middle);
        }
        const RectF add_r = addFxButtonRect();
        dl.drawRoundedRect(add_r, theme.radius.xs,
                           add_fx_hovered_ ? theme.color.bg.surface_hover : Color::transparent(),
                           theme.color.border.subtle, 1.0f);
        const std::string add_lbl = (fx_slots_.size() > 3)
            ? ("+ FX (" + std::to_string(off + 1) + "-" + std::to_string(off + shown) + "/" + std::to_string(fx_slots_.size()) + ")")
            : std::string("+ FX");
        dl.drawText(add_r, add_lbl, add_fx_hovered_ ? accent : theme.color.text.muted,
                    9.0f, FontFamilyKind::DisplayMono, 600, TextAlignH::Center, TextAlignV::Middle);
    }
}

} // namespace gauderio::ui

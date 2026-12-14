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

// 69. ColorPicker
static Color hsvToColor(float h_deg, float s, float v) noexcept {
    const float h = std::fmod(std::max(0.0f, h_deg), 360.0f) / 60.0f;
    const float c = v * s;
    const float x = c * (1.0f - std::abs(std::fmod(h, 2.0f) - 1.0f));
    const float m = v - c;
    float r = 0, g = 0, b = 0;
    if (h < 1) { r = c; g = x; }
    else if (h < 2) { r = x; g = c; }
    else if (h < 3) { g = c; b = x; }
    else if (h < 4) { g = x; b = c; }
    else if (h < 5) { r = x; b = c; }
    else { r = c; b = x; }
    return {r + m, g + m, b + m, 1.0f};
}

static void colorToHsv(Color col, float& h_deg, float& s, float& v) noexcept {
    const float mx = std::max({col.r, col.g, col.b});
    const float mn = std::min({col.r, col.g, col.b});
    const float d = mx - mn;
    v = mx;
    s = (mx > 1e-5f) ? (d / mx) : 0.0f;
    if (d < 1e-5f) return;
    if (mx == col.r) h_deg = 60.0f * std::fmod(((col.g - col.b) / d) + 6.0f, 6.0f);
    else if (mx == col.g) h_deg = 60.0f * (((col.b - col.r) / d) + 2.0f);
    else h_deg = 60.0f * (((col.r - col.g) / d) + 4.0f);
}

ColorPicker::ColorPicker(ApplicationContext* ctx) : Picker(ctx) {
    style().height = 176.0f;
    if (ctx) {
        const auto& t = ctx->tokens();
        color_ = t.color.accent.primary;
        colorToHsv(color_, hue_deg_, sat_, val_);
        swatches_.assign(t.color.music.curve_band_palette.begin(), t.color.music.curve_band_palette.end());
    } else {
        const auto t = ThemeManager::buildPreset(ThemePreset::DarkStudio);
        color_ = t.color.accent.primary;
        colorToHsv(color_, hue_deg_, sat_, val_);
        swatches_.assign(t.color.music.curve_band_palette.begin(), t.color.music.curve_band_palette.end());
    }
}

void ColorPicker::setColor(Color c, bool emit_signal) {
    color_ = c;
    has_explicit_color_ = true;
    colorToHsv(color_, hue_deg_, sat_, val_);
    markVisualDirty();
    if (emit_signal) onValueChanged.emit(color_);
}

void ColorPicker::onPointerEvent(PointerEvent& ev) {
    Picker::onPointerEvent(ev);
    const RectF sv{bounds_.x, bounds_.y, bounds_.w, std::max(40.0f, bounds_.h - 54.0f)};
    const RectF hue{bounds_.x, sv.bottom() + 8.0f, bounds_.w, 12.0f};
    const float sy = bounds_.bottom() - 26.0f;

    auto applySv = [&](Vec2F p) {
        sat_ = std::clamp((p.x - sv.x) / std::max(1.0f, sv.w), 0.0f, 1.0f);
        val_ = std::clamp(1.0f - (p.y - sv.y) / std::max(1.0f, sv.h), 0.0f, 1.0f);
        color_ = hsvToColor(hue_deg_, sat_, val_);
        markVisualDirty();
        onValueChanged.emit(color_);
    };
    auto applyHue = [&](Vec2F p) {
        hue_deg_ = std::clamp((p.x - hue.x) / std::max(1.0f, hue.w), 0.0f, 0.999f) * 360.0f;
        color_ = hsvToColor(hue_deg_, sat_, val_);
        markVisualDirty();
        onValueChanged.emit(color_);
    };

    if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        if (sv.contains(ev.pos)) { dragging_zone_ = 1; applySv(ev.pos); ev.consume(); return; }
        if (hue.expanded(4.0f).contains(ev.pos)) { dragging_zone_ = 2; applyHue(ev.pos); ev.consume(); return; }
        for (size_t i = 0; i < swatches_.size(); ++i) {
            const Vec2F sc{bounds_.x + 14.0f + static_cast<float>(i) * 28.0f, sy + 10.0f};
            const float dx = ev.pos.x - sc.x, dy = ev.pos.y - sc.y;
            if (dx * dx + dy * dy <= 144.0f) {
                setColor(swatches_[i], true);
                ev.consume();
                return;
            }
        }
    } else if (ev.kind == PointerEventKind::Move) {
        if (dragging_zone_ == 1) { applySv(ev.pos); ev.consume(); return; }
        if (dragging_zone_ == 2) { applyHue(ev.pos); ev.consume(); return; }
        int32_t hov = -1;
        for (size_t i = 0; i < swatches_.size(); ++i) {
            const Vec2F sc{bounds_.x + 14.0f + static_cast<float>(i) * 28.0f, sy + 10.0f};
            const float dx = ev.pos.x - sc.x, dy = ev.pos.y - sc.y;
            if (dx * dx + dy * dy <= 144.0f) { hov = static_cast<int32_t>(i); break; }
        }
        if (hovered_swatch_ != hov) { hovered_swatch_ = hov; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Leave) {
        if (hovered_swatch_ != -1) { hovered_swatch_ = -1; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Up) {
        dragging_zone_ = 0;
    }
}

void ColorPicker::onRender(DrawList& dl, const ThemeTokens& theme) {
    const RectF sv{bounds_.x, bounds_.y, bounds_.w, std::max(40.0f, bounds_.h - 54.0f)};
    const float rad = theme.radius.sm;
    dl.drawColorPickerPlane(sv, 0, hue_deg_, color_, rad);
    dl.drawRoundedRect(sv, rad, Color::transparent(), theme.color.border.subtle, 1.0f);
    // Clean SV indicator ring inside SV square
    const Vec2F sv_pt{sv.x + sat_ * sv.w, sv.y + (1.0f - val_) * sv.h};
    dl.drawCircle(sv_pt, 5.5f, color_, Color::white(), 1.5f);

    const RectF hue{bounds_.x, sv.bottom() + 8.0f, bounds_.w, 12.0f};
    dl.drawColorPickerPlane(hue, 1, hue_deg_, color_, 6.0f);
    const Vec2F hue_pt{hue.x + (hue_deg_ / 360.0f) * hue.w, hue.center().y};
    dl.drawCircle(hue_pt, 6.5f, hsvToColor(hue_deg_, 1.0f, 1.0f), Color::white(), 1.5f);

    const float sy = bounds_.bottom() - 26.0f;
    for (size_t i = 0; i < swatches_.size(); ++i) {
        const Vec2F sc{bounds_.x + 14.0f + static_cast<float>(i) * 28.0f, sy + 10.0f};
        const bool sel = (swatches_[i] == color_);
        const bool hov = (static_cast<int32_t>(i) == hovered_swatch_);
        dl.drawCircle(sc, hov ? 10.0f : 9.0f, swatches_[i]);
        if (sel) dl.drawCircle(sc, 12.5f, Color::transparent(), color_, 1.5f);
        else if (hov) dl.drawCircle(sc, 12.5f, Color::transparent(), theme.color.border.strong, 1.2f);
    }
    dl.drawText({bounds_.right() - 82.0f, sy, 80.0f, 20.0f}, color_.toHex(),
                theme.color.text.primary, 10.5f, FontFamilyKind::DisplayMono, 600, TextAlignH::Right);
}

} // namespace gauderio::ui

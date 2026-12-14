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
// 78. ChannelFader (Flat Architectural Rail + Active Level Fill + 28x16 Flat Cap!)
// ============================================================================
ChannelFader::ChannelFader(ApplicationContext* ctx) : RangeControl(ctx) {
    setRange(-72.0, 12.0);
    setDefaultValue(0.0);
    setValue(0.0, false);
    style().width = 64.0f;
    style().height = 172.0f;
}

void ChannelFader::onPointerEvent(PointerEvent& ev) {
    RangeControl::onPointerEvent(ev);
    if (!enabled_ || read_only_) return;
    auto setFromY = [&](float y) {
        const float norm = 1.0f - std::clamp((y - bounds_.y - 10.0f) / std::max(1.0f, bounds_.h - 20.0f), 0.0f, 1.0f);
        double db = min_value_ + norm * (max_value_ - min_value_);
        // Subtle magnetic detent at 0.0 dB unity gain!
        if (std::abs(db) < 1.2) db = 0.0;
        setValue(db, true);
    };
    if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        if (ev.click_count >= 2) { resetToDefault(true); ev.consume(); return; }
        dragging_ = true;
        setFromY(ev.pos.y);
        ev.consume();
    } else if (ev.kind == PointerEventKind::Move && dragging_) {
        setFromY(ev.pos.y);
        ev.consume();
    } else if (ev.kind == PointerEventKind::Up && dragging_) {
        dragging_ = false;
        onValueCommitted.emit(value_);
        ev.consume();
    }
}

void ChannelFader::onRender(DrawList& dl, const ThemeTokens& theme) {
    const Color acc = accent_override_.value_or(theme.color.accent.primary);
    const float rail_x = bounds_.x + bounds_.w * 0.64f;
    const float top_y = bounds_.y + 8.0f;
    const float readout_h = 18.0f;
    const float rail_h = std::max(24.0f, bounds_.h - 16.0f - readout_h);
    const float norm = static_cast<float>(normalized());
    const float thumb_y = top_y + (1.0f - norm) * rail_h;

    // 0 dB unity reference tick framing the rail (kept cleanly left of 28dp cap!)
    const float unity_norm = static_cast<float>((0.0 - min_value_) / (max_value_ - min_value_));
    const float unity_y = top_y + (1.0f - unity_norm) * rail_h;
    dl.drawLine({rail_x - 20.0f, unity_y}, {rail_x - 15.0f, unity_y}, 1.0f, acc);
    dl.drawLine({rail_x + 15.0f, unity_y}, {rail_x + 20.0f, unity_y}, 1.0f, acc);
    const float tick_w = std::max(8.0f, (rail_x - 22.0f) - bounds_.x);
    dl.drawText({bounds_.x, unity_y - 6.0f, tick_w, 12.0f}, "0", acc, 8.5f,
                FontFamilyKind::DisplayMono, 700, TextAlignH::Right);

    // Clean flat rail + active fill from bottom up to thumb
    dl.drawRoundedRect({rail_x - 2.0f, top_y, 4.0f, rail_h}, 2.0f, theme.color.music.fader_track);
    dl.drawRoundedRect({rail_x - 2.0f, thumb_y, 4.0f, std::max(0.0f, top_y + rail_h - thumb_y)}, 2.0f, acc);

    // Sleek flat architectural 28x16dp cap (ZERO 3D metallic gradients!)
    const RectF cap{rail_x - 14.0f, thumb_y - 8.0f, 28.0f, 16.0f};
    const bool active = dragging_ || hovered_ || std::abs(value_) < 0.05;
    dl.drawRoundedRect(cap, theme.radius.sm, theme.color.music.fader_cap,
                       active ? acc : theme.color.border.def, active ? 1.2f : 1.0f);
    dl.drawRoundedRect({cap.x + 5.0f, cap.center().y - 1.0f, cap.w - 10.0f, 2.0f}, 1.0f,
                       active ? acc : theme.color.text.primary);

    // Live fader gain dB readout at bottom of fader column
    char buf[32]{};
    if (value_ <= min_value_ + 0.05 && min_value_ <= -59.0) {
        std::snprintf(buf, sizeof(buf), "-inf dB");
    } else {
        std::snprintf(buf, sizeof(buf), "%.1f dB", value_);
    }
    dl.drawText({bounds_.x, bounds_.bottom() - readout_h + 2.0f, bounds_.w, readout_h - 2.0f},
                buf, active ? theme.color.text.primary : theme.color.text.secondary,
                8.5f, FontFamilyKind::DisplayMono, 600, TextAlignH::Center, TextAlignV::Middle);
}

} // namespace gauderio::ui

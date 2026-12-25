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
// 97. LevelMeter (Display-Only Ballistics over Pre-Computed AtomicMeterData!)
// ============================================================================
LevelMeter::LevelMeter(ApplicationContext* ctx) : Control(ctx) {
    style().width = 44.0f;
    style().height = 172.0f;
}

void LevelMeter::setSources(std::shared_ptr<const AtomicMeterData> left,
                            std::shared_ptr<const AtomicMeterData> right) {
    left_src_ = std::move(left);
    right_src_ = std::move(right);
    markVisualDirty();
}

void LevelMeter::tickDisplay(float dt_sec) {
    // Visual-only display falloff (IEC PPM ~11.8 dB/s; VU ~16 dB/s)
    const float fall_rate = (ballistics_ == MeterDisplayBallistics::IecPpm) ? 11.8f : 18.0f;
    auto updateCh = [&](const std::shared_ptr<const AtomicMeterData>& src,
                        float& disp, float& hold, float& timer) {
        float target = -96.0f;
        if (src) {
            const auto s = src->read();
            target = s.peak_db;
            if (s.clipped) clipped_ = true;
        }
        if (target >= disp) disp = target;
        else disp = std::max(target, disp - fall_rate * dt_sec);
        if (disp >= hold) { hold = disp; timer = 1.5f; }
        else {
            timer -= dt_sec;
            if (timer <= 0.0f) hold = std::max(disp, hold - 12.0f * dt_sec);
        }
    };
    updateCh(left_src_, disp_l_db_, hold_l_db_, hold_timer_l_);
    updateCh(right_src_ ? right_src_ : left_src_, disp_r_db_, hold_r_db_, hold_timer_r_);
    markVisualDirty();
}

void LevelMeter::onRender(DrawList& dl, const ThemeTokens& theme) {
    // Clip indicator at top
    const RectF clip_r{bounds_.x, bounds_.y, bounds_.w, 15.0f};
    dl.drawRoundedRect(clip_r, theme.radius.xs,
                       clipped_ ? theme.color.music.meter_clip : theme.color.bg.surface_elevated,
                       clipped_ ? Color::transparent() : theme.color.border.subtle, 1.0f);
    dl.drawText(clip_r, "CLIP", clipped_ ? Color::white() : theme.color.text.muted,
                8.5f, FontFamilyKind::DisplayMono, 700, TextAlignH::Center, TextAlignV::Middle);

    const float top = bounds_.y + 19.0f;
    const float body_h = std::max(40.0f, bounds_.h - 38.0f);
    constexpr int kSegs = 20;
    const float seg_step = body_h / static_cast<float>(kSegs);
    const float seg_h = std::max(2.0f, seg_step - 2.0f);
    const float col_w = (bounds_.w - 6.0f) * 0.5f;

    auto dbToNorm = [](float db) { return std::clamp((db + 60.0f) / 60.0f, 0.0f, 1.0f); };
    const float nl = dbToNorm(disp_l_db_);
    const float nr = dbToNorm(disp_r_db_);
    const float hl = dbToNorm(hold_l_db_);
    const float hr = dbToNorm(hold_r_db_);

    for (int i = 0; i < kSegs; ++i) {
        const float norm = static_cast<float>(i + 1) / kSegs;
        const float sy = top + body_h - static_cast<float>(i + 1) * seg_step;
        const Color active_c = (norm > 0.88f) ? theme.color.music.meter_clip
                               : ((norm > 0.70f) ? theme.color.music.meter_warning : theme.color.music.meter_low);
        const bool lit_l = (norm <= nl) || (std::abs(norm - hl) < (0.8f / kSegs) && hl > 0.02f);
        const bool lit_r = (norm <= nr) || (std::abs(norm - hr) < (0.8f / kSegs) && hr > 0.02f);
        dl.drawRoundedRect({bounds_.x + 1.0f, sy, col_w, seg_h}, 1.0f, lit_l ? active_c : theme.color.music.meter_off);
        dl.drawRoundedRect({bounds_.x + 5.0f + col_w, sy, col_w, seg_h}, 1.0f, lit_r ? active_c : theme.color.music.meter_off);
    }

    const float peakDb = std::max(disp_l_db_, disp_r_db_);
    std::string peakStr;
    if (peakDb <= -89.5f) {
        peakStr = "-inf dB";
    } else {
        std::ostringstream rd;
        rd << std::fixed << std::setprecision(1) << peakDb << " dB";
        peakStr = rd.str();
    }
    dl.drawText({bounds_.x, bounds_.bottom() - 16.0f, bounds_.w, 16.0f}, peakStr,
                theme.color.text.secondary, 8.5f, FontFamilyKind::DisplayMono, 400, TextAlignH::Center);
}

} // namespace gauderio::ui

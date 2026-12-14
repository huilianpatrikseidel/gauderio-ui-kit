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
// 85. TransportDisplay & 86. TransportControls (Flat Shadowless!)
// ============================================================================
TransportDisplay::TransportDisplay(ApplicationContext* ctx) : Control(ctx) {
    style().height = 54.0f;
    style().min_width = 320.0f;
}

void TransportDisplay::onRender(DrawList& dl, const ThemeTokens& theme) {
    dl.drawRoundedRect(bounds_, theme.radius.sm, theme.color.music.lcd_bg, theme.color.music.lcd_border, 1.0f);
    TransportState st{};
    int64_t ppq = 0;
    if (source_) {
        st = source_->read();
        ppq = source_->interpolatedPpq();
    }
    const MeterMap def_mm{};
    const auto bbt = (meter_map_ ? meter_map_->ticksToBarBeatTick(ppq) : def_mm.ticksToBarBeatTick(ppq));
    std::ostringstream pos;
    pos << std::setfill('0') << std::setw(3) << bbt.bar << "." << bbt.beat << "." << std::setw(3) << (bbt.tick / 4);
    dl.drawText({bounds_.x + 12.0f, bounds_.y + 4.0f, 140.0f, 14.0f}, "BAR . BEAT . TICK",
                theme.color.music.lcd_dim, 8.5f, FontFamilyKind::UiSans, 600);
    dl.drawText({bounds_.x + 12.0f, bounds_.y + 18.0f, 150.0f, 30.0f}, pos.str(),
                theme.color.music.lcd_fg, 20.0f, FontFamilyKind::DisplayMono, 700);
    dl.drawLine({bounds_.x + 166.0f, bounds_.y + 8.0f}, {bounds_.x + 166.0f, bounds_.bottom() - 8.0f},
                1.0f, theme.color.border.subtle);

    std::ostringstream bpm;
    bpm << std::fixed << std::setprecision(1) << st.bpm;
    dl.drawText({bounds_.x + 178.0f, bounds_.y + 4.0f, 60.0f, 14.0f}, "BPM",
                theme.color.music.lcd_dim, 8.5f, FontFamilyKind::UiSans, 600);
    dl.drawText({bounds_.x + 178.0f, bounds_.y + 18.0f, 68.0f, 28.0f}, bpm.str(),
                theme.color.accent.primary, 15.5f, FontFamilyKind::DisplayMono, 700);

    dl.drawText({bounds_.x + 252.0f, bounds_.y + 4.0f, 50.0f, 14.0f}, "SIG",
                theme.color.music.lcd_dim, 8.5f, FontFamilyKind::UiSans, 600);
    dl.drawText({bounds_.x + 252.0f, bounds_.y + 18.0f, 50.0f, 28.0f},
                std::to_string(st.time_sig_num) + "/" + std::to_string(st.time_sig_den),
                theme.color.text.secondary, 14.0f, FontFamilyKind::DisplayMono, 700);
}

} // namespace gauderio::ui

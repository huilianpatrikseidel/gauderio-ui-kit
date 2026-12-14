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

TransportControls::TransportControls(ApplicationContext* ctx) : Control(ctx) {
    style().height = 40.0f;
    style().width = 270.0f;
}

void TransportControls::onPointerEvent(PointerEvent& ev) {
    Control::onPointerEvent(ev);
    const float rel = ev.pos.x - bounds_.x;
    const int idx = (rel >= 0.0f && std::fmod(rel, 45.0f) <= 40.0f) ? static_cast<int>(rel / 45.0f) : -1;
    if (ev.kind == PointerEventKind::Move) {
        const int nxt = (idx >= 0 && idx < 6) ? idx : -1;
        if (hovered_idx_ != nxt) { hovered_idx_ = nxt; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Leave) {
        if (hovered_idx_ != -1) { hovered_idx_ = -1; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        if (idx == 0) onRewind.emit();
        else if (idx == 1) { playing_ = false; onStop.emit(); }
        else if (idx == 2) { playing_ = !playing_; onPlay.emit(); }
        else if (idx == 3) { recording_ = !recording_; onRecordChanged.emit(recording_); }
        else if (idx == 4) { looping_ = !looping_; onLoopChanged.emit(looping_); }
        else if (idx == 5) { metro_ = !metro_; onMetronomeChanged.emit(metro_); }
        markVisualDirty();
        ev.consume();
    }
}

void TransportControls::onRender(DrawList& dl, const ThemeTokens& theme) {
    // STRICT: 100% FLAT SHADOWLESS transport buttons with crisp hover states!
    const char* icons[6] = {"rewind", "stop", "play", "record", "loop", "metro"};
    for (int i = 0; i < 6; ++i) {
        const RectF r{bounds_.x + static_cast<float>(i) * 45.0f, bounds_.y, 40.0f, 40.0f};
        const bool hov = (i == hovered_idx_);
        Color bg = hov ? theme.color.bg.surface_hover : theme.color.bg.surface_elevated;
        Color bdr = hov ? theme.color.border.strong : theme.color.border.def;
        Color fg = hov ? theme.color.text.primary : theme.color.text.secondary;
        if (i == 2 && playing_)   { bg = theme.color.status.success.withAlpha(hov ? 0.24f : 0.16f); bdr = theme.color.music.transport_play; fg = theme.color.music.transport_play; }
        if (i == 3 && recording_) { bg = theme.color.status.danger.withAlpha(hov ? 0.28f : 0.18f);  bdr = theme.color.music.transport_record; fg = theme.color.music.transport_record; }
        if (i == 3 && !recording_){ fg = theme.color.music.transport_record; }
        if (i == 4 && looping_)   { bg = theme.color.bg.surface_selected; bdr = theme.color.accent.primary; fg = theme.color.accent.primary; }
        if (i == 5 && metro_)     { bg = theme.color.accent.secondary.withAlpha(hov ? 0.24f : 0.16f); bdr = theme.color.accent.secondary; fg = theme.color.accent.secondary; }

        dl.drawRoundedRect(r, theme.radius.sm, bg, bdr, (i == 2 && playing_) || (i == 4 && looping_) || hov ? 1.3f : 1.0f);
        dl.drawSvgIcon(r.inset(Insets::all(9.0f)), icons[i], fg);
    }
}

} // namespace gauderio::ui

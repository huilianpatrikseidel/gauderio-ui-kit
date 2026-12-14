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
// 82. ChannelStateControls (M / S / R with WCAG on_* + Diagonal Hatch MuteImplicit!)
// ============================================================================
ChannelStateControls::ChannelStateControls(ApplicationContext* ctx) : Control(ctx) { style().height = 22.0f; }

void ChannelStateControls::setStates(bool m, bool im, bool s, bool r) {
    muted_ = m; implicit_muted_ = im; soloed_ = s; rec_armed_ = r; markVisualDirty();
}

void ChannelStateControls::onPointerEvent(PointerEvent& ev) {
    Control::onPointerEvent(ev);
    const float bw = bounds_.w / 3.0f;
    const int idx = static_cast<int>((ev.pos.x - bounds_.x) / std::max(1.0f, bw));
    if (ev.kind == PointerEventKind::Move) {
        const int nxt = (idx >= 0 && idx <= 2) ? idx : -1;
        if (hovered_idx_ != nxt) { hovered_idx_ = nxt; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Leave) {
        if (hovered_idx_ != -1) { hovered_idx_ = -1; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        if (idx == 0) { muted_ = !muted_; onMuteChanged.emit(muted_); }
        else if (idx == 1) { soloed_ = !soloed_; onSoloChanged.emit(soloed_); }
        else if (idx == 2) { rec_armed_ = !rec_armed_; onRecArmChanged.emit(rec_armed_); }
        markVisualDirty();
        ev.consume();
    }
}

void ChannelStateControls::onRender(DrawList& dl, const ThemeTokens& theme) {
    const float gap = 4.0f;
    const float bw = (bounds_.w - gap * 2.0f) / 3.0f;
    const RectF rm{bounds_.x, bounds_.y, bw, bounds_.h};
    const RectF rs{bounds_.x + bw + gap, bounds_.y, bw, bounds_.h};
    const RectF rr{bounds_.x + (bw + gap) * 2.0f, bounds_.y, bw, bounds_.h};

    if (implicit_muted_ && !muted_) {
        dl.drawDiagonalHatch(rm, theme.radius.xs, theme.color.bg.surface_subtle,
                             theme.color.music.mute_implicit, theme.color.music.mute_implicit);
        dl.drawRoundedRect({rm.center().x - 8.0f, rm.center().y - 7.0f, 16.0f, 14.0f}, 2.0f,
                           hovered_idx_ == 0 ? theme.color.bg.surface_hover : theme.color.bg.surface_subtle);
        dl.drawText(rm, "M", theme.color.music.mute_implicit, 10.0f, FontFamilyKind::DisplayMono, 700, TextAlignH::Center);
    } else {
        const bool hm = (hovered_idx_ == 0);
        dl.drawRoundedRect(rm, theme.radius.xs,
                           muted_ ? theme.color.music.mute_active
                                  : (hm ? theme.color.bg.surface_hover : theme.color.bg.surface_elevated),
                           muted_ ? Color::transparent()
                                  : (hm ? theme.color.border.strong : theme.color.border.subtle), 1.0f);
        dl.drawText(rm, "M", muted_ ? theme.color.music.on_mute : (hm ? theme.color.text.primary : theme.color.text.muted),
                    10.0f, FontFamilyKind::DisplayMono, 700, TextAlignH::Center);
    }

    const bool hs = (hovered_idx_ == 1);
    dl.drawRoundedRect(rs, theme.radius.xs,
                       soloed_ ? theme.color.music.solo_active
                               : (hs ? theme.color.bg.surface_hover : theme.color.bg.surface_elevated),
                       soloed_ ? Color::transparent()
                               : (hs ? theme.color.border.strong : theme.color.border.subtle), 1.0f);
    dl.drawText(rs, "S", soloed_ ? theme.color.music.on_solo : (hs ? theme.color.text.primary : theme.color.text.muted),
                10.0f, FontFamilyKind::DisplayMono, 700, TextAlignH::Center);

    const bool hr = (hovered_idx_ == 2);
    dl.drawRoundedRect(rr, theme.radius.xs,
                       rec_armed_ ? theme.color.music.rec_arm_active
                                  : (hr ? theme.color.bg.surface_hover : theme.color.bg.surface_elevated),
                       rec_armed_ ? Color::transparent()
                                  : (hr ? theme.color.border.strong : theme.color.border.subtle), 1.0f);
    dl.drawText(rr, "R", rec_armed_ ? theme.color.music.on_rec_arm : (hr ? theme.color.text.primary : theme.color.text.muted),
                10.0f, FontFamilyKind::DisplayMono, 700, TextAlignH::Center);
}

} // namespace gauderio::ui

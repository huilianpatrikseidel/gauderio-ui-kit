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
// 80. DrumPadGrid (Sober Flat Hardware Pads)
// ============================================================================
DrumPadGrid::DrumPadGrid(size_t rows, size_t cols, ApplicationContext* ctx)
    : Control(ctx), rows_(rows), cols_(cols) {
    pads_.resize(rows * cols);
    style().height = 136.0f;
}

void DrumPadGrid::onPointerEvent(PointerEvent& ev) {
    Control::onPointerEvent(ev);
    if (pads_.empty() || rows_ == 0 || cols_ == 0 || bounds_.w <= 0.0f || bounds_.h <= 0.0f) return;
    const float cw = bounds_.w / static_cast<float>(cols_);
    const float ch = bounds_.h / static_cast<float>(rows_);
    const size_t c = std::min(cols_ - 1, static_cast<size_t>(std::max(0.0f, ev.pos.x - bounds_.x) / cw));
    const size_t r = std::min(rows_ - 1, static_cast<size_t>(std::max(0.0f, ev.pos.y - bounds_.y) / ch));
    const int32_t idx = static_cast<int32_t>(r * cols_ + c);
    if (ev.kind == PointerEventKind::Move) {
        if (hovered_idx_ != idx) { hovered_idx_ = idx; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Leave) {
        if (hovered_idx_ != -1) { hovered_idx_ = -1; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        if (idx >= 0 && static_cast<size_t>(idx) < pads_.size()) {
            for (auto& p : pads_) p.selected = false;
            pads_[static_cast<size_t>(idx)].selected = true;
            pads_[static_cast<size_t>(idx)].playing = true;
            pads_[static_cast<size_t>(idx)].velocity = 0.88f;
            onSelectionChanged.emit(static_cast<size_t>(idx));
            onPadTrigger.emit(static_cast<size_t>(idx), pads_[static_cast<size_t>(idx)].velocity);
            markVisualDirty();
            ev.consume();
        }
    } else if (ev.kind == PointerEventKind::Up && ev.button == PointerButton::Left) {
        bool any_changed = false;
        for (auto& p : pads_) {
            if (p.playing) {
                p.playing = false;
                any_changed = true;
            }
        }
        if (any_changed) {
            markVisualDirty();
            ev.consume();
        }
    }
}

void DrumPadGrid::onRender(DrawList& dl, const ThemeTokens& theme) {
    if (rows_ == 0 || cols_ == 0) return;
    const float gap = 8.0f;
    const float pw = (bounds_.w - gap * (cols_ - 1)) / static_cast<float>(cols_);
    const float ph = (bounds_.h - gap * (rows_ - 1)) / static_cast<float>(rows_);
    for (size_t i = 0; i < pads_.size(); ++i) {
        const auto& p = pads_[i];
        const size_t r = i / cols_, c = i % cols_;
        const RectF pr{bounds_.x + c * (pw + gap), bounds_.y + r * (ph + gap), pw, ph};
        const bool hov = (static_cast<int32_t>(i) == hovered_idx_);
        Color bg = p.empty ? theme.color.bg.surface_subtle
                           : (hov ? theme.color.bg.surface_hover : theme.color.bg.surface_elevated);
        Color bdr = hov ? theme.color.border.strong : theme.color.border.def;
        if (p.playing) { bg = theme.color.bg.surface_selected; bdr = theme.color.accent.primary; }
        else if (p.recording) { bdr = theme.color.status.danger; }
        else if (p.queued) { bdr = theme.color.status.warning; }
        else if (p.selected) { bdr = theme.color.text.primary; }

        dl.drawRoundedRect(pr, theme.radius.sm, bg, bdr, (p.playing || p.selected) ? 1.5f : 1.0f);
        if (p.playing) {
            dl.drawRoundedRect({pr.x, pr.y, pr.w, 3.0f}, 1.0f, theme.color.accent.primary);
            dl.drawRoundedRect({pr.x + 8.0f, pr.bottom() - 9.0f, (pr.w - 16.0f) * p.velocity, 3.5f}, 1.5f,
                               theme.color.accent.primary);
        }
        dl.drawText({pr.x + 8.0f, pr.y + 8.0f, pr.w - 36.0f, 18.0f}, p.name,
                    p.empty ? theme.color.text.muted : theme.color.text.primary, 11.5f, FontFamilyKind::UiSans, 500);
        if (!p.note_label.empty()) {
            dl.drawText({pr.right() - 32.0f, pr.y + 8.0f, 24.0f, 18.0f}, p.note_label,
                        p.playing ? theme.color.accent.primary : theme.color.text.muted,
                        9.5f, FontFamilyKind::DisplayMono, 600, TextAlignH::Right);
        }
    }
}

} // namespace gauderio::ui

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
// 89. WaveformDisplay (Interactive Trim/Loop/Crossfade + Playhead + Pan/Zoom!)
// ============================================================================
WaveformDisplay::WaveformDisplay(ApplicationContext* ctx) : InteractivePlotCanvas(ctx) {
    style().height = 148.0f;
    show_grid_ = true;
}

void WaveformDisplay::setPeakData(std::shared_ptr<const WaveformPeakData> data) {
    peaks_ = std::move(data);
    view_start_ = 0;
    view_end_ = peaks_ ? peaks_->totalSamples() : 0;
    sample_start_ = 0;
    sample_end_ = view_end_;
    markVisualDirty();
}

void WaveformDisplay::setSampleRange(size_t s, size_t e) {
    const size_t total = peaks_ ? peaks_->totalSamples() : std::max(s, e);
    sample_start_ = std::min(s, total);
    sample_end_ = std::clamp(e, sample_start_, total);
    markVisualDirty();
}

void WaveformDisplay::setLoopRegion(size_t s, size_t e, size_t xfade, bool enabled) {
    loop_start_ = s;
    loop_end_ = std::max(s, e);
    loop_xfade_ = xfade;
    loop_enabled_ = enabled && (loop_end_ > loop_start_);
    markVisualDirty();
}

void WaveformDisplay::setViewSamples(size_t s, size_t e) {
    view_start_ = s;
    view_end_ = std::max(s + 1, e);
    markVisualDirty();
}

float WaveformDisplay::sampleToScreenX(size_t s) const noexcept {
    if (view_end_ <= view_start_) return bounds_.x;
    const double u = (static_cast<double>(s) - static_cast<double>(view_start_)) /
                     static_cast<double>(view_end_ - view_start_);
    return bounds_.x + static_cast<float>(u) * bounds_.w;
}

size_t WaveformDisplay::screenXToSample(float x) const noexcept {
    if (view_end_ <= view_start_) return 0;
    const double u = std::clamp(static_cast<double>(x - bounds_.x) / std::max(1.0, static_cast<double>(bounds_.w)), 0.0, 1.0);
    const size_t total = peaks_ ? peaks_->totalSamples() : view_end_;
    return std::min(total, view_start_ + static_cast<size_t>(std::round(u * static_cast<double>(view_end_ - view_start_))));
}

void WaveformDisplay::onPointerEvent(PointerEvent& ev) {
    InteractivePlotCanvas::onPointerEvent(ev);
    if (!peaks_ || view_end_ <= view_start_) return;

    if (ev.kind == PointerEventKind::Down && (ev.button == PointerButton::Middle ||
        (ev.button == PointerButton::Left && hasMod(ev.mods, KeyMod::Shift)))) {
        drag_mode_ = MarkerDrag::Pan;
        pan_drag_start_x_ = ev.pos.x;
        pan_orig_start_ = view_start_;
        pan_orig_end_ = view_end_;
        ev.consume();
        return;
    }

    if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        drag_mode_ = MarkerDrag::None;
        constexpr float kTol = 7.0f;
        if (loop_enabled_ && loop_end_ > loop_start_) {
            if (std::abs(ev.pos.x - sampleToScreenX(loop_start_)) <= kTol) { drag_mode_ = MarkerDrag::LoopStart; ev.consume(); return; }
            if (std::abs(ev.pos.x - sampleToScreenX(loop_end_)) <= kTol)   { drag_mode_ = MarkerDrag::LoopEnd; ev.consume(); return; }
        }
        if (sample_end_ > sample_start_) {
            if (std::abs(ev.pos.x - sampleToScreenX(sample_start_)) <= kTol) { drag_mode_ = MarkerDrag::SampleStart; ev.consume(); return; }
            if (std::abs(ev.pos.x - sampleToScreenX(sample_end_)) <= kTol)   { drag_mode_ = MarkerDrag::SampleEnd; ev.consume(); return; }
        }
    } else if (ev.kind == PointerEventKind::Move && drag_mode_ != MarkerDrag::None) {
        const size_t total = peaks_->totalSamples();
        if (drag_mode_ == MarkerDrag::Pan) {
            const size_t span = pan_orig_end_ - pan_orig_start_;
            const double delta_samples = -static_cast<double>(ev.pos.x - pan_drag_start_x_) /
                                         std::max(1.0, static_cast<double>(bounds_.w)) * static_cast<double>(span);
            const int64_t ns = std::clamp<int64_t>(
                static_cast<int64_t>(pan_orig_start_) + static_cast<int64_t>(std::llround(delta_samples)),
                0, static_cast<int64_t>(total > span ? total - span : 0));
            view_start_ = static_cast<size_t>(ns);
            view_end_ = std::min(total, view_start_ + span);
            markVisualDirty();
            ev.consume();
            return;
        }
        const size_t s = screenXToSample(ev.pos.x);
        if (drag_mode_ == MarkerDrag::SampleStart) {
            sample_start_ = std::min(s, sample_end_ > 0 ? sample_end_ - 1 : 0);
            onSampleRangeChanged.emit(sample_start_, sample_end_);
        } else if (drag_mode_ == MarkerDrag::SampleEnd) {
            sample_end_ = std::clamp(s, sample_start_ + 1, total);
            onSampleRangeChanged.emit(sample_start_, sample_end_);
        } else if (drag_mode_ == MarkerDrag::LoopStart) {
            loop_start_ = std::min(s, loop_end_ > 0 ? loop_end_ - 1 : 0);
            onLoopRegionChanged.emit(loop_start_, loop_end_, loop_xfade_);
        } else if (drag_mode_ == MarkerDrag::LoopEnd) {
            loop_end_ = std::clamp(s, loop_start_ + 1, total);
            onLoopRegionChanged.emit(loop_start_, loop_end_, loop_xfade_);
        }
        markVisualDirty();
        ev.consume();
    } else if (ev.kind == PointerEventKind::Up && drag_mode_ != MarkerDrag::None) {
        drag_mode_ = MarkerDrag::None;
        ev.consume();
    }
}

void WaveformDisplay::onWheelEvent(WheelEvent& ev) {
    if (!peaks_ || view_end_ <= view_start_) return;
    const size_t total = peaks_->totalSamples();
    const size_t span = view_end_ - view_start_;
    const double cursor_u = std::clamp(static_cast<double>(ev.pos.x - bounds_.x) / std::max(1.0, static_cast<double>(bounds_.w)), 0.0, 1.0);
    const size_t anchor = view_start_ + static_cast<size_t>(cursor_u * static_cast<double>(span));
    const size_t next_span = std::clamp<size_t>(
        static_cast<size_t>(static_cast<double>(span) * (ev.scroll_delta.y > 0.0f ? 0.78 : 1.28)),
        std::min<size_t>(256, total), std::max<size_t>(1, total));
    const size_t left_part = static_cast<size_t>(cursor_u * static_cast<double>(next_span));
    view_start_ = (anchor > left_part) ? (anchor - left_part) : 0;
    view_end_ = std::min(total, view_start_ + next_span);
    if (view_end_ - view_start_ < next_span && view_end_ >= next_span) {
        view_start_ = view_end_ - next_span;
    }
    markVisualDirty();
    ev.consume();
}

void WaveformDisplay::onRender(DrawList& dl, const ThemeTokens& theme) {
    InteractivePlotCanvas::onRender(dl, theme);
    const float mid_y = bounds_.center().y;
    dl.drawLine({bounds_.x, mid_y}, {bounds_.right(), mid_y}, 1.0f, theme.color.border.subtle);

    if (!peaks_ || view_end_ <= view_start_ || bounds_.w < 8.0f) return;

    const double span = static_cast<double>(view_end_ - view_start_);
    // Dim trimmed-out regions outside [sample_start_, sample_end_]
    if (sample_end_ > sample_start_) {
        const float sx0 = std::clamp(sampleToScreenX(sample_start_), bounds_.x, bounds_.right());
        const float sx1 = std::clamp(sampleToScreenX(sample_end_), bounds_.x, bounds_.right());
        if (sx0 > bounds_.x) {
            dl.drawRoundedRect({bounds_.x, bounds_.y, sx0 - bounds_.x, bounds_.h}, 0.0f,
                               theme.color.bg.canvas.withAlpha(0.55f));
        }
        if (sx1 < bounds_.right()) {
            dl.drawRoundedRect({sx1, bounds_.y, bounds_.right() - sx1, bounds_.h}, 0.0f,
                               theme.color.bg.canvas.withAlpha(0.55f));
        }
    }

    // Optional loop & crossfade region highlight
    if (loop_enabled_ && loop_end_ > loop_start_) {
        const float lx0 = sampleToScreenX(loop_start_);
        const float lx1 = sampleToScreenX(loop_end_);
        dl.drawRoundedRect({lx0, bounds_.y, std::max(2.0f, lx1 - lx0), bounds_.h}, 0.0f,
                           theme.color.accent.primary.withAlpha(0.11f));
        if (loop_xfade_ > 0) {
            const float xw = static_cast<float>(static_cast<double>(loop_xfade_) / span) * bounds_.w;
            dl.drawRoundedRect({std::max(bounds_.x, lx0 - xw), bounds_.y, xw, bounds_.h}, 0.0f,
                               theme.color.accent.secondary.withAlpha(0.14f));
        }
        dl.drawLine({lx0, bounds_.y}, {lx0, bounds_.bottom()}, 1.5f, theme.color.accent.primary);
        dl.drawLine({lx1, bounds_.y}, {lx1, bounds_.bottom()}, 1.5f, theme.color.accent.primary);
    }

    const size_t cols = std::clamp<size_t>(static_cast<size_t>(bounds_.w * 0.5f), 32, 320);
    std::vector<WaveformPeakData::PeakBucket> buckets(cols);
    peaks_->queryRange(view_start_, view_end_, buckets);

    const float col_w = bounds_.w / static_cast<float>(cols);
    const float half_h = bounds_.h * 0.44f;
    for (size_t i = 0; i < cols; ++i) {
        const float x = bounds_.x + static_cast<float>(i) * col_w;
        const float y_top = mid_y - buckets[i].max_val * half_h;
        const float y_bot = mid_y - buckets[i].min_val * half_h;
        dl.drawRoundedRect({x, y_top, std::max(1.2f, col_w - 0.5f), std::max(1.5f, y_bot - y_top)}, 0.5f,
                           theme.color.accent.primary.withAlpha(0.55f));
        const float rms_h = buckets[i].rms_val * half_h;
        dl.drawRoundedRect({x, mid_y - rms_h, std::max(1.2f, col_w - 0.5f), std::max(1.5f, rms_h * 2.0f)}, 0.5f,
                           theme.color.accent.primary);
    }

    // Sample start / end handles
    if (sample_end_ > sample_start_) {
        const float sx0 = sampleToScreenX(sample_start_);
        const float sx1 = sampleToScreenX(sample_end_);
        if (sx0 >= bounds_.x && sx0 <= bounds_.right()) {
            dl.drawLine({sx0, bounds_.y}, {sx0, bounds_.bottom()}, 1.4f, theme.color.status.success);
            dl.drawRoundedRect({sx0 - 4.0f, bounds_.y, 8.0f, 10.0f}, 2.0f, theme.color.status.success);
        }
        if (sx1 >= bounds_.x && sx1 <= bounds_.right()) {
            dl.drawLine({sx1, bounds_.y}, {sx1, bounds_.bottom()}, 1.4f, theme.color.status.warning);
            dl.drawRoundedRect({sx1 - 4.0f, bounds_.y, 8.0f, 10.0f}, 2.0f, theme.color.status.warning);
        }
    }

    for (size_t sl : slices_) {
        if (sl >= view_start_ && sl <= view_end_) {
            const float sx = sampleToScreenX(sl);
            dl.drawLine({sx, bounds_.y}, {sx, bounds_.bottom()}, 1.0f, theme.color.accent.secondary);
        }
    }

    if (playhead_sample_.has_value() && *playhead_sample_ >= view_start_ && *playhead_sample_ <= view_end_) {
        const float px = sampleToScreenX(*playhead_sample_);
        dl.drawLine({px, bounds_.y}, {px, bounds_.bottom()}, 1.6f, theme.color.text.primary);
    }
}

} // namespace gauderio::ui

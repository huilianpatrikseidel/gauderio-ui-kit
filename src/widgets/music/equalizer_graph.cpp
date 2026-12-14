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
// 93. EqualizerGraph (100% UI — consumes app-provided curve_evaluator + optional SpectrumFrame!)
// ============================================================================
EqualizerGraph::EqualizerGraph(ApplicationContext* ctx) : InteractivePlotCanvas(ctx) {
    style().height = 160.0f;
    bands_ = {{85.0f, 2.5f, 0.8f, 12, true}, {640.0f, -3.2f, 1.4f, 12, true}, {3800.0f, 4.0f, 1.1f, 12, true}};
}

void EqualizerGraph::onPointerEvent(PointerEvent& ev) {
    InteractivePlotCanvas::onPointerEvent(ev);
    auto freqToX = [&](float f) {
        const float u = std::log10(std::clamp(f, 20.0f, 20000.0f) / 20.0f) / 3.0f;
        return bounds_.x + u * bounds_.w;
    };
    auto dbToY = [&](float db) {
        return bounds_.center().y - (std::clamp(db, -18.0f, 18.0f) / 18.0f) * (bounds_.h * 0.44f);
    };
    std::vector<Vec2F> pts;
    pts.reserve(bands_.size());
    for (const auto& b : bands_) pts.push_back({freqToX(b.freq_hz), dbToY(b.gain_db)});
    if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        dragging_band_ = hitHandlePoint(pts.data(), pts.size(), ev.pos, 169.0f);
        if (dragging_band_ >= 0) { ev.consume(); return; }
    } else if (ev.kind == PointerEventKind::Move) {
        if (dragging_band_ >= 0) {
            auto& b = bands_[static_cast<size_t>(dragging_band_)];
            const float u = std::clamp((ev.pos.x - bounds_.x) / std::max(1.0f, bounds_.w), 0.0f, 1.0f);
            b.freq_hz = 20.0f * std::pow(1000.0f, u);
            b.gain_db = std::clamp(((bounds_.center().y - ev.pos.y) / (bounds_.h * 0.44f)) * 18.0f, -18.0f, 18.0f);
            onBandChanged.emit(static_cast<size_t>(dragging_band_), b.freq_hz, b.gain_db);
            markVisualDirty();
            ev.consume();
        } else {
            const int32_t nxt = hitHandlePoint(pts.data(), pts.size(), ev.pos, 169.0f);
            if (hovered_band_ != nxt) { hovered_band_ = nxt; markVisualDirty(); }
        }
    } else if (ev.kind == PointerEventKind::Leave) {
        if (hovered_band_ != -1) { hovered_band_ = -1; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Up) {
        dragging_band_ = -1;
        markVisualDirty();
    }
}

void EqualizerGraph::onRender(DrawList& dl, const ThemeTokens& theme) {
    InteractivePlotCanvas::onRender(dl, theme);
    dl.drawLine({bounds_.x, bounds_.center().y}, {bounds_.right(), bounds_.center().y},
                1.0f, theme.color.border.def);

    // Optional pre-computed spectrum backdrop from app mailbox
    if (spectrum_) {
        (void)spectrum_->acquireLatest();
        const auto& fr = spectrum_->readBuffer();
        const uint32_t bins = std::min<uint32_t>(fr.bin_count, 96);
        if (bins > 2) {
            const float bw = bounds_.w / static_cast<float>(bins);
            for (uint32_t i = 0; i < bins; ++i) {
                const float norm = std::clamp((fr.magnitudes_db[i] + 90.0f) / 90.0f, 0.0f, 1.0f);
                const float h = norm * bounds_.h * 0.85f;
                dl.drawRoundedRect({bounds_.x + i * bw, bounds_.bottom() - h, std::max(1.0f, bw - 1.0f), h},
                                   0.0f, theme.color.accent.secondary.withAlpha(0.18f));
            }
        }
    }

    auto evalVisualDb = [&](float f) -> float {
        if (evaluator_) return evaluator_(f);
        // Pure visual bell summation from band handles for display preview when no custom evaluator set
        float sum = 0.0f;
        const float lf = std::log2(std::max(20.0f, f));
        for (const auto& b : bands_) {
            if (!b.enabled) continue;
            const float d = (lf - std::log2(std::max(20.0f, b.freq_hz))) * b.q;
            sum += b.gain_db * std::exp(-d * d * 1.4f);
        }
        return sum;
    };

    constexpr int kSteps = 96;
    Vec2F prev{};
    for (int i = 0; i <= kSteps; ++i) {
        const float u = static_cast<float>(i) / kSteps;
        const float freq = 20.0f * std::pow(1000.0f, u);
        const float db = std::clamp(evalVisualDb(freq), -18.0f, 18.0f);
        const Vec2F cur{bounds_.x + u * bounds_.w,
                        bounds_.center().y - (db / 18.0f) * (bounds_.h * 0.44f)};
        if (i > 0) dl.drawLine(prev, cur, 2.2f, theme.color.music.curve_primary);
        prev = cur;
    }

    for (size_t i = 0; i < bands_.size(); ++i) {
        const auto& b = bands_[i];
        const float u = std::log10(std::clamp(b.freq_hz, 20.0f, 20000.0f) / 20.0f) / 3.0f;
        const Vec2F pt{bounds_.x + u * bounds_.w,
                       bounds_.center().y - (std::clamp(b.gain_db, -18.0f, 18.0f) / 18.0f) * (bounds_.h * 0.44f)};
        const Color c = theme.color.music.curve_band_palette[i % theme.color.music.curve_band_palette.size()];
        const bool hi = (static_cast<int32_t>(i) == hovered_band_ || static_cast<int32_t>(i) == dragging_band_);
        drawHandlePoint(dl, pt, c, hi, 6.0f, 7.2f, 12.0f, 1.5f);
    }
}

} // namespace gauderio::ui

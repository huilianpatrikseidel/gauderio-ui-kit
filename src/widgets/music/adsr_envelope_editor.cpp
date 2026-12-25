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
// 94-96: ADSREnvelopeEditor, LfoEditor, RoutingMatrix
// ============================================================================
ADSREnvelopeEditor::ADSREnvelopeEditor(ApplicationContext* ctx) : InteractivePlotCanvas(ctx) {
    style().height = 136.0f;
}

namespace {
struct AdsrGeometry {
    Vec2F p0, p1, p2, p3, p4;
};

AdsrGeometry computeAdsrGeometry(const InteractivePlotCanvas& plot,
                                 float attack, float decay, float sustain, float release) {
    const float ax = 0.02f + attack;
    const float dx = std::min(0.68f, ax + decay);
    const float rx = std::min(0.98f, 0.70f + release);
    const float sy = sustain * 0.90f;
    return {
        plot.dataToScreen({0.02, 0.04}),
        plot.dataToScreen({ax, 0.90}),
        plot.dataToScreen({dx, sy}),
        plot.dataToScreen({0.70, sy}),
        plot.dataToScreen({rx, 0.04}),
    };
}
} // namespace

void ADSREnvelopeEditor::onPointerEvent(PointerEvent& ev) {
    InteractivePlotCanvas::onPointerEvent(ev);
    const AdsrGeometry geom = computeAdsrGeometry(*this, attack_, decay_, sustain_, release_);
    const Vec2F handles[3] = {geom.p1, geom.p2, geom.p4};

    if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        dragging_handle_ = hitHandlePoint(handles, 3, ev.pos, 196.0f);
        if (dragging_handle_ < 0) {
            // Clicking anywhere inside plot adjusts sustain quickly (preserves legacy test behavior!)
            const auto d = screenToData(ev.pos);
            sustain_ = static_cast<float>(std::clamp(d.y / 0.90, 0.0, 1.0));
            onEnvelopeChanged.emit(attack_, decay_, sustain_, release_);
            onEnvelopeCommitted.emit(attack_, decay_, sustain_, release_);
            markVisualDirty();
        }
        ev.consume();
    } else if (ev.kind == PointerEventKind::Move) {
        if (dragging_handle_ >= 0) {
            const auto d = screenToData(ev.pos);
            if (dragging_handle_ == 0) {
                attack_ = static_cast<float>(std::clamp(d.x - 0.02, 0.005, 0.34));
            } else if (dragging_handle_ == 1) {
                decay_ = static_cast<float>(std::clamp(d.x - (0.02 + attack_), 0.005, 0.66 - attack_));
                sustain_ = static_cast<float>(std::clamp(d.y / 0.90, 0.0, 1.0));
            } else if (dragging_handle_ == 2) {
                release_ = static_cast<float>(std::clamp(d.x - 0.70, 0.005, 0.28));
            }
            onEnvelopeChanged.emit(attack_, decay_, sustain_, release_);
            markVisualDirty();
            ev.consume();
            return;
        }
        const int32_t nxt = hitHandlePoint(handles, 3, ev.pos, 196.0f);
        if (hovered_handle_ != nxt) { hovered_handle_ = nxt; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Leave) {
        if (hovered_handle_ != -1) { hovered_handle_ = -1; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Up && ev.button == PointerButton::Left && dragging_handle_ >= 0) {
        dragging_handle_ = -1;
        onEnvelopeCommitted.emit(attack_, decay_, sustain_, release_);
        markVisualDirty();
        ev.consume();
    }
}

void ADSREnvelopeEditor::onRender(DrawList& dl, const ThemeTokens& theme) {
    InteractivePlotCanvas::onRender(dl, theme);
    dl.pushClip(bounds_);
    const AdsrGeometry geom = computeAdsrGeometry(*this, attack_, decay_, sustain_, release_);
    const Vec2F p0 = geom.p0;
    const Vec2F p1 = geom.p1;
    const Vec2F p2 = geom.p2;
    const Vec2F p3 = geom.p3;
    const Vec2F p4 = geom.p4;

    auto drawCurvedSeg = [&](Vec2F a, Vec2F b, float curve) {
        if (std::abs(curve) < 1.0f) {
            dl.drawLine(a, b, 2.2f, theme.color.music.curve_primary);
        } else {
            const float bend = std::clamp(curve / 100.0f, -1.0f, 1.0f) * 0.45f;
            const Vec2F c1{a.x + (b.x - a.x) * (0.35f - bend * 0.25f), a.y + (b.y - a.y) * (0.35f + bend * 0.45f)};
            const Vec2F c2{a.x + (b.x - a.x) * (0.65f - bend * 0.25f), a.y + (b.y - a.y) * (0.65f + bend * 0.45f)};
            dl.drawBezier(a, c1, c2, b, 2.2f, theme.color.music.curve_primary);
        }
    };

    drawCurvedSeg(p0, p1, attack_curve_);
    drawCurvedSeg(p1, p2, decay_curve_);
    dl.drawLine(p2, p3, 2.2f, theme.color.music.curve_primary);
    drawCurvedSeg(p3, p4, release_curve_);

    // Subtle translucent area fill under envelope segments
    const float baseY = dataToScreen({0.0, 0.04}).y;
    const Color fillCol = theme.color.music.curve_primary.withAlpha(0.14f);
    for (int i = 0; i < 16; ++i) {
        const float t = (static_cast<float>(i) + 0.5f) / 16.0f;
        const float x = p0.x + (p4.x - p0.x) * t;
        float topY = baseY;
        if (x <= p1.x) {
            const float u = (p1.x > p0.x) ? (x - p0.x) / (p1.x - p0.x) : 1.0f;
            topY = p0.y + (p1.y - p0.y) * u;
        } else if (x <= p2.x) {
            const float u = (p2.x > p1.x) ? (x - p1.x) / (p2.x - p1.x) : 1.0f;
            topY = p1.y + (p2.y - p1.y) * u;
        } else if (x <= p3.x) {
            topY = p2.y;
        } else {
            const float u = (p4.x > p3.x) ? (x - p3.x) / (p4.x - p3.x) : 1.0f;
            topY = p3.y + (p4.y - p3.y) * u;
        }
        const float segW = std::max(2.0f, (p4.x - p0.x) / 16.0f);
        if (baseY > topY + 1.0f) {
            dl.drawRoundedRect({x - segW * 0.5f, topY, segW, baseY - topY}, 0.0f, fillCol);
        }
    }

    const Vec2F pts[3] = {p1, p2, p4};
    for (int32_t i = 0; i < 3; ++i) {
        const bool hi = (i == hovered_handle_ || i == dragging_handle_);
        drawHandlePoint(dl, pts[i], theme.color.accent.primary, hi, 4.5f, 6.0f, 10.0f, 1.3f);
    }
    dl.drawCircle(p3, 3.5f, theme.color.accent.primary, Color::white(), 1.0f);

    if (hovered_ || dragging_handle_ >= 0 || bounds_.w >= 170.0f) {
        char buf[96]{};
        std::snprintf(buf, sizeof(buf), "A:%.2fs D:%.2fs S:%d%% R:%.2fs",
                      attack_, decay_, static_cast<int>(std::round(sustain_ * 100.0f)), release_);
        const RectF badge{bounds_.x + 6.0f, bounds_.y + 3.0f, std::max(40.0f, bounds_.w - 12.0f), 14.0f};
        dl.drawText(badge, buf,
                    (hovered_ || dragging_handle_ >= 0) ? theme.color.text.primary : theme.color.text.muted,
                    8.5f, FontFamilyKind::DisplayMono, 500, TextAlignH::Right, TextAlignV::Middle);
    }
    dl.popClip();
}

} // namespace gauderio::ui

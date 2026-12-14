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

// 68. CurveEditor (Renamed from Matrix2DControl)
CurveEditor::CurveEditor(ApplicationContext* ctx) : InteractivePlotCanvas(ctx) {}

void CurveEditor::onPointerEvent(PointerEvent& ev) {
    InteractivePlotCanvas::onPointerEvent(ev);
    std::vector<Vec2F> screen_pts;
    screen_pts.reserve(points_.size());
    for (const auto& pt : points_) screen_pts.push_back(dataToScreen({pt.x, pt.y}));

    if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        dragging_pt_ = hitHandlePoint(screen_pts.data(), screen_pts.size(), ev.pos, 144.0f);
        if (dragging_pt_ >= 0) { ev.consume(); return; }
    } else if (ev.kind == PointerEventKind::Move) {
        if (dragging_pt_ >= 0) {
            auto d = screenToData(ev.pos);
            auto& pt = points_[static_cast<size_t>(dragging_pt_)];
            pt.y = std::clamp(d.y, 0.0, 1.0);
            if (dragging_pt_ > 0 && static_cast<size_t>(dragging_pt_ + 1) < points_.size()) {
                pt.x = std::clamp(d.x, points_[dragging_pt_ - 1].x + 0.02, points_[dragging_pt_ + 1].x - 0.02);
            }
            onValueChanged.emit(points_);
            markVisualDirty();
            ev.consume();
        } else {
            const int32_t next_hov = hitHandlePoint(screen_pts.data(), screen_pts.size(), ev.pos, 144.0f);
            if (hovered_pt_ != next_hov) { hovered_pt_ = next_hov; markVisualDirty(); }
        }
    } else if (ev.kind == PointerEventKind::Leave) {
        if (hovered_pt_ != -1) { hovered_pt_ = -1; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Up) {
        dragging_pt_ = -1;
        markVisualDirty();
    }
}

void CurveEditor::onRender(DrawList& dl, const ThemeTokens& theme) {
    InteractivePlotCanvas::onRender(dl, theme);
    for (size_t i = 0; i + 1 < points_.size(); ++i) {
        const Vec2F p0 = dataToScreen({points_[i].x, points_[i].y});
        const Vec2F p3 = dataToScreen({points_[i + 1].x, points_[i + 1].y});
        const float mid_x = (p0.x + p3.x) * 0.5f;
        dl.drawBezier(p0, {mid_x, p0.y}, {mid_x, p3.y}, p3, 2.2f, theme.color.music.curve_primary);
    }
    for (size_t i = 0; i < points_.size(); ++i) {
        const Vec2F sp = dataToScreen({points_[i].x, points_[i].y});
        const bool hi = (static_cast<int32_t>(i) == hovered_pt_ || static_cast<int32_t>(i) == dragging_pt_);
        drawHandlePoint(dl, sp, theme.color.accent.primary, hi, 5.0f, 6.2f, 11.0f, 1.5f);
    }
}

} // namespace gauderio::ui

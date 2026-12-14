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
// 84. KeyZoneEditor (Interactive MIDI Note x Velocity Matrix + Drag/Resize + FileDrop!)
// ============================================================================
KeyZoneEditor::KeyZoneEditor(ApplicationContext* ctx) : InteractivePlotCanvas(ctx) {
    style().height = 180.0f;
    grid_divisions_ = 8;
}

void KeyZoneEditor::setNoteViewRange(uint8_t lo, uint8_t hi) {
    lo_view_note_ = std::min<uint8_t>(lo, 115);
    hi_view_note_ = std::clamp<uint8_t>(hi, static_cast<uint8_t>(lo_view_note_ + 12), 127);
    markVisualDirty();
}

std::string KeyZoneEditor::tooltipForPoint(Vec2F pos) const {
    if (!bounds_.contains(pos)) return tooltipText();
    for (int32_t i = static_cast<int32_t>(zones_.size()) - 1; i >= 0; --i) {
        const auto& z = zones_[static_cast<size_t>(i)];
        if (zoneRect(z).contains(pos)) {
            if (tooltip_formatter_) return tooltip_formatter_(z);
            std::ostringstream oss;
            oss << z.sample_name
                << "\nRoot: " << midiNoteToName(z.root_note) << " (" << static_cast<int>(z.root_note) << ")"
                << " | Keys: " << midiNoteToName(z.lo_note) << "-" << midiNoteToName(z.hi_note)
                << " | Vel: " << static_cast<int>(z.lo_vel) << "-" << static_cast<int>(z.hi_vel);
            if (z.rr_group > 1) oss << " | RR: " << static_cast<int>(z.rr_group);
            return oss.str();
        }
    }
    return tooltipText();
}

RectF KeyZoneEditor::zoneRect(const SampleZone& z) const noexcept {
    const float span = static_cast<float>(std::max(1, hi_view_note_ - lo_view_note_ + 1));
    const float x0 = bounds_.x + ((z.lo_note - lo_view_note_) / span) * bounds_.w;
    const float x1 = bounds_.x + ((z.hi_note - lo_view_note_ + 1) / span) * bounds_.w;
    const float y0 = bounds_.bottom() - (z.hi_vel / 127.0f) * bounds_.h;
    const float y1 = bounds_.bottom() - (z.lo_vel / 127.0f) * bounds_.h;
    return {x0, y0, std::max(6.0f, x1 - x0), std::max(8.0f, y1 - y0)};
}

uint8_t KeyZoneEditor::screenXToNote(float x) const noexcept {
    const float span = static_cast<float>(std::max(1, hi_view_note_ - lo_view_note_ + 1));
    const float u = std::clamp((x - bounds_.x) / std::max(1.0f, bounds_.w), 0.0f, 0.9999f);
    return static_cast<uint8_t>(std::clamp(static_cast<int>(lo_view_note_) + static_cast<int>(std::floor(u * span)), 0, 127));
}

uint8_t KeyZoneEditor::screenYToVel(float y) const noexcept {
    const float u = std::clamp((bounds_.bottom() - y) / std::max(1.0f, bounds_.h), 0.0f, 1.0f);
    return static_cast<uint8_t>(std::clamp(static_cast<int>(std::round(u * 127.0f)), 1, 127));
}

void KeyZoneEditor::onWheelEvent(WheelEvent& ev) {
    if (!bounds_.contains(ev.pos)) return;
    if (hasMod(ev.mods, KeyMod::Ctrl)) {
        const int cur_span = hi_view_note_ - lo_view_note_;
        const int next_span = std::clamp(cur_span + (ev.scroll_delta.y > 0.0f ? -12 : 12), 12, 127);
        const int center = (lo_view_note_ + hi_view_note_) / 2;
        const int lo = std::clamp(center - next_span / 2, 0, 127 - next_span);
        const int hi = std::clamp(lo + next_span, lo + 12, 127);
        setNoteViewRange(static_cast<uint8_t>(lo), static_cast<uint8_t>(hi));
        onViewRangeChanged.emit(lo_view_note_, hi_view_note_);
        ev.consume();
    } else {
        const float delta = (std::abs(ev.scroll_delta.x) > 0.05f) ? ev.scroll_delta.x : -ev.scroll_delta.y;
        const int shift = (delta > 0.0f) ? 6 : -6;
        const int span = hi_view_note_ - lo_view_note_;
        const int lo = std::clamp(static_cast<int>(lo_view_note_) + shift, 0, std::max(0, 127 - span));
        const int hi = std::clamp(lo + span, lo + 12, 127);
        if (lo != lo_view_note_ || hi != hi_view_note_) {
            setNoteViewRange(static_cast<uint8_t>(lo), static_cast<uint8_t>(hi));
            onViewRangeChanged.emit(lo_view_note_, hi_view_note_);
        }
        ev.consume();
    }
}

void KeyZoneEditor::onFileDrop(FileDropEvent& ev) {
    if (ev.paths.empty()) return;
    onFilesDroppedAt.emit(ev.paths, screenXToNote(ev.pos.x), screenYToVel(ev.pos.y));
    ev.consume();
}

void KeyZoneEditor::onPointerEvent(PointerEvent& ev) {
    InteractivePlotCanvas::onPointerEvent(ev);
    auto findZone = [&](Vec2F pos) -> int32_t {
        for (int32_t i = static_cast<int32_t>(zones_.size()) - 1; i >= 0; --i) {
            if (zoneRect(zones_[static_cast<size_t>(i)]).contains(pos)) return i;
        }
        return -1;
    };

    if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Right) {
        const int32_t idx = findZone(ev.pos);
        const uint64_t zid = (idx >= 0) ? zones_[static_cast<size_t>(idx)].id : 0;
        onContextMenuRequested.emit(zid, ev.pos);
        ev.consume();
        return;
    }

    if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        dragging_zone_idx_ = -1;
        drag_mode_ = ZoneDragMode::None;
        const int32_t idx = findZone(ev.pos);
        if (idx >= 0) {
            for (auto& o : zones_) o.selected = false;
            auto& z = zones_[static_cast<size_t>(idx)];
            z.selected = true;
            const RectF zr = zoneRect(z);
            dragging_zone_idx_ = idx;
            drag_orig_zone_ = z;
            drag_start_note_ = screenXToNote(ev.pos.x);
            drag_start_vel_ = screenYToVel(ev.pos.y);

            constexpr float kEdge = 6.0f;
            if (std::abs(ev.pos.x - zr.x) <= kEdge) drag_mode_ = ZoneDragMode::ResizeLeft;
            else if (std::abs(ev.pos.x - zr.right()) <= kEdge) drag_mode_ = ZoneDragMode::ResizeRight;
            else if (std::abs(ev.pos.y - zr.y) <= kEdge) drag_mode_ = ZoneDragMode::ResizeTop;
            else if (std::abs(ev.pos.y - zr.bottom()) <= kEdge) drag_mode_ = ZoneDragMode::ResizeBottom;
            else drag_mode_ = ZoneDragMode::Move;

            onSelectionChanged.emit(z.id);
            markVisualDirty();
            ev.consume();
        }
    } else if (ev.kind == PointerEventKind::Move) {
        if (dragging_zone_idx_ >= 0 && static_cast<size_t>(dragging_zone_idx_) < zones_.size()) {
            auto& z = zones_[static_cast<size_t>(dragging_zone_idx_)];
            const int cur_note = screenXToNote(ev.pos.x);
            const int cur_vel = screenYToVel(ev.pos.y);
            const int dn = cur_note - drag_start_note_;
            const int dv = cur_vel - drag_start_vel_;

            switch (drag_mode_) {
                case ZoneDragMode::Move: {
                    const int n_span = drag_orig_zone_.hi_note - drag_orig_zone_.lo_note;
                    const int new_lo_n = std::clamp(static_cast<int>(drag_orig_zone_.lo_note) + dn, 0, 127 - n_span);
                    const int actual_dn = new_lo_n - static_cast<int>(drag_orig_zone_.lo_note);
                    z.lo_note = static_cast<uint8_t>(new_lo_n);
                    z.hi_note = static_cast<uint8_t>(new_lo_n + n_span);
                    z.root_note = static_cast<uint8_t>(std::clamp(static_cast<int>(drag_orig_zone_.root_note) + actual_dn, 0, 127));

                    const int v_span = drag_orig_zone_.hi_vel - drag_orig_zone_.lo_vel;
                    const int new_lo_v = std::clamp(static_cast<int>(drag_orig_zone_.lo_vel) + dv, 1, 127 - v_span);
                    z.lo_vel = static_cast<uint8_t>(new_lo_v);
                    z.hi_vel = static_cast<uint8_t>(new_lo_v + v_span);
                    break;
                }
                case ZoneDragMode::ResizeLeft:
                    z.lo_note = static_cast<uint8_t>(std::clamp(cur_note, 0, static_cast<int>(z.hi_note)));
                    break;
                case ZoneDragMode::ResizeRight:
                    z.hi_note = static_cast<uint8_t>(std::clamp(cur_note, static_cast<int>(z.lo_note), 127));
                    break;
                case ZoneDragMode::ResizeTop:
                    z.hi_vel = static_cast<uint8_t>(std::clamp(cur_vel, static_cast<int>(z.lo_vel), 127));
                    break;
                case ZoneDragMode::ResizeBottom:
                    z.lo_vel = static_cast<uint8_t>(std::clamp(cur_vel, 1, static_cast<int>(z.hi_vel)));
                    break;
                default:
                    break;
            }
            onZoneChanged.emit(z);
            markVisualDirty();
            ev.consume();
            return;
        }
        const int32_t nxt = findZone(ev.pos);
        if (hovered_zone_idx_ != nxt) { hovered_zone_idx_ = nxt; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Leave) {
        if (hovered_zone_idx_ != -1) { hovered_zone_idx_ = -1; markVisualDirty(); }
    } else if (ev.kind == PointerEventKind::Up && dragging_zone_idx_ >= 0) {
        if (static_cast<size_t>(dragging_zone_idx_) < zones_.size()) {
            const auto& z = zones_[static_cast<size_t>(dragging_zone_idx_)];
            if (z.lo_note != drag_orig_zone_.lo_note || z.hi_note != drag_orig_zone_.hi_note ||
                z.root_note != drag_orig_zone_.root_note || z.lo_vel != drag_orig_zone_.lo_vel ||
                z.hi_vel != drag_orig_zone_.hi_vel) {
                onZoneCommitted.emit(drag_orig_zone_, z);
            }
        }
        dragging_zone_idx_ = -1;
        drag_mode_ = ZoneDragMode::None;
        ev.consume();
    }
}

void KeyZoneEditor::onRender(DrawList& dl, const ThemeTokens& theme) {
    InteractivePlotCanvas::onRender(dl, theme);
    dl.pushClip(bounds_);
    const float span = static_cast<float>(std::max(1, hi_view_note_ - lo_view_note_ + 1));

    // Subtle octave columns
    for (int n = lo_view_note_; n <= hi_view_note_; ++n) {
        if (n % 12 == 0) {
            const float x = bounds_.x + ((n - lo_view_note_) / span) * bounds_.w;
            dl.drawLine({x, bounds_.y}, {x, bounds_.bottom()}, 1.0f, theme.color.music.grid_bar);
        }
    }

    for (size_t i = 0; i < zones_.size(); ++i) {
        const auto& z = zones_[i];
        const RectF zr = zoneRect(z);
        if (zr.right() < bounds_.x || zr.x > bounds_.right() ||
            zr.bottom() < bounds_.y || zr.y > bounds_.bottom()) {
            continue;
        }
        const Color base = z.is_keyswitch
            ? theme.color.status.danger
            : theme.color.music.curve_band_palette[i % theme.color.music.curve_band_palette.size()];
        const bool hov = (static_cast<int32_t>(i) == hovered_zone_idx_);
        dl.drawRoundedRect(zr, theme.radius.xs, base.withAlpha(z.selected ? 0.42f : (hov ? 0.34f : 0.22f)),
                           z.selected ? theme.color.text.primary : (hov ? Color::white(0.75f) : base),
                           (z.selected || hov) ? 1.5f : 1.0f);

        // Root note marker on bottom edge of zone
        if (z.root_note >= lo_view_note_ && z.root_note <= hi_view_note_) {
            const float rx = bounds_.x + ((z.root_note - lo_view_note_ + 0.5f) / span) * bounds_.w;
            dl.drawCircle({rx, zr.bottom() - 5.0f}, 3.2f, theme.color.accent.primary, theme.color.bg.canvas, 1.0f);
        }

        const float vis_x0 = std::max(bounds_.x + 2.0f, zr.x + 4.0f);
        const float vis_x1 = std::min(bounds_.right() - 2.0f, zr.right() - 4.0f);
        const float vis_w = vis_x1 - vis_x0;
        if (vis_w >= 14.0f && zr.h >= 14.0f) {
            std::string label = z.sample_name;
            if (z.rr_group > 1) label += " [RR" + std::to_string(z.rr_group) + "]";
            const std::string elided = elideLayoutTextTail(ctx_, label, vis_w, FontFamilyKind::DisplayMono, 10.0f, 400);
            if (!elided.empty()) {
                const RectF clip_r{vis_x0, std::max(bounds_.y, zr.y + 1.0f), vis_w, std::min(16.0f, zr.h - 2.0f)};
                dl.pushClip(clip_r);
                dl.drawText(clip_r, elided, theme.color.text.primary, 10.0f, FontFamilyKind::DisplayMono);
                dl.popClip();
            }
        }
    }
    dl.popClip();
}

} // namespace gauderio::ui

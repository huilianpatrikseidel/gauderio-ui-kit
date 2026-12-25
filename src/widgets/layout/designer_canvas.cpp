#include "guik/widgets/layout/layout_widgets.hpp"
#include "guik/core/application.hpp"
#include "guik/core/slot_strip.hpp"
#include "guik/core/text_layout.hpp"
#include "guik/render/offscreen_renderer.hpp"
#include "layout_internal.hpp"

#include <SDL3/SDL_clipboard.h>
#include <SDL3/SDL_scancode.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <iomanip>
#include <nlohmann/json.hpp>
#include <sstream>

namespace gauderio::ui {

using namespace detail;

// 30. DesignerCanvas (WYSIWYG Drag + 8 Resize Handles + Smart Snap Guides + Offscreen PNG!)
DesignerCanvas::DesignerCanvas(ApplicationContext* ctx) : InteractivePlotCanvas(ctx) {
    grid_divisions_ = 8;
    clip_children_ = true;
}

void DesignerCanvas::setSelectedId(uint64_t id, bool emit_signal) {
    for (auto& it : items_) {
        it.selected = (id != 0 && it.id == id);
    }
    markVisualDirty();
    if (emit_signal) onSelectionChanged.emit(id);
}

uint64_t DesignerCanvas::selectedId() const noexcept {
    for (const auto& it : items_) {
        if (it.selected) return it.id;
    }
    return 0;
}

RectF DesignerCanvas::canvasViewportRect() const noexcept {
    const float w = canvas_size_.x * zoom_;
    const float h = canvas_size_.y * zoom_;
    // Center the logical instrument viewport when smaller than bounds, otherwise inset from top-left
    const float ox = (bounds_.w >= w + 16.0f) ? (bounds_.x + (bounds_.w - w) * 0.5f) : (bounds_.x + 8.0f);
    const float oy = (bounds_.h >= h + 16.0f) ? (bounds_.y + (bounds_.h - h) * 0.5f) : (bounds_.y + 8.0f);
    return {ox, oy, w, h};
}

Vec2F DesignerCanvas::screenToCanvas(Vec2F p) const noexcept {
    const RectF vp = canvasViewportRect();
    const float inv_z = (zoom_ > 1e-4f) ? (1.0f / zoom_) : 1.0f;
    return {(p.x - vp.x) * inv_z, (p.y - vp.y) * inv_z};
}

RectF DesignerCanvas::itemScreenRect(const DesignerItem& it) const noexcept {
    const RectF vp = canvasViewportRect();
    return {vp.x + it.rect.x * zoom_, vp.y + it.rect.y * zoom_, it.rect.w * zoom_, it.rect.h * zoom_};
}

DesignerCanvas::DragMode DesignerCanvas::hitResizeHandle(const RectF& r, Vec2F p) const noexcept {
    const float hr = 6.0f;
    auto hit = [&](float hx, float hy) {
        return std::abs(p.x - hx) <= hr && std::abs(p.y - hy) <= hr;
    };
    if (hit(r.x, r.y)) return DragMode::ResizeTL;
    if (hit(r.right(), r.y)) return DragMode::ResizeTR;
    if (hit(r.x, r.bottom())) return DragMode::ResizeBL;
    if (hit(r.right(), r.bottom())) return DragMode::ResizeBR;
    if (hit(r.center().x, r.y)) return DragMode::ResizeT;
    if (hit(r.center().x, r.bottom())) return DragMode::ResizeB;
    if (hit(r.x, r.center().y)) return DragMode::ResizeL;
    if (hit(r.right(), r.center().y)) return DragMode::ResizeR;
    return DragMode::None;
}

void DesignerCanvas::onWheelEvent(WheelEvent& ev) {
    if (!bounds_.contains(ev.pos)) return;
    if (hasMod(ev.mods, KeyMod::Primary) || hasMod(ev.mods, KeyMod::Ctrl)) {
        setZoom(zoom_ * (ev.scroll_delta.y > 0.0f ? 1.12f : 0.89f));
        ev.consume();
    }
}

void DesignerCanvas::onPointerEvent(PointerEvent& ev) {
    InteractivePlotCanvas::onPointerEvent(ev);
    if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Right) {
        uint64_t hit_id = 0;
        for (auto it = items_.rbegin(); it != items_.rend(); ++it) {
            if (!it->visible) continue;
            if (itemScreenRect(*it).contains(ev.pos)) {
                hit_id = it->id;
                break;
            }
        }
        onContextMenuRequested.emit(hit_id, screenToCanvas(ev.pos));
        ev.consume();
        return;
    }

    if (ev.kind == PointerEventKind::Down && ev.button == PointerButton::Left) {
        dragging_id_ = 0;
        drag_mode_ = DragMode::None;
        snap_guide_x_.reset();
        snap_guide_y_.reset();

        // Check resize handles on currently selected item first
        for (auto it = items_.rbegin(); it != items_.rend(); ++it) {
            if (!it->visible || !it->selected || it->locked) continue;
            const DragMode mode = hitResizeHandle(itemScreenRect(*it), ev.pos);
            if (mode != DragMode::None) {
                dragging_id_ = it->id;
                drag_mode_ = mode;
                drag_start_canvas_ = screenToCanvas(ev.pos);
                drag_start_rect_ = it->rect;
                ev.consume();
                return;
            }
        }

        // Hit-test item bodies top-to-bottom
        for (auto it = items_.rbegin(); it != items_.rend(); ++it) {
            if (!it->visible) continue;
            const RectF screen_r = itemScreenRect(*it);
            if (screen_r.contains(ev.pos)) {
                for (auto& o : items_) o.selected = false;
                it->selected = true;
                if (!it->locked) {
                    dragging_id_ = it->id;
                    drag_mode_ = DragMode::Move;
                    const Vec2F cp = screenToCanvas(ev.pos);
                    drag_offset_ = {cp.x - it->rect.x, cp.y - it->rect.y};
                    drag_start_canvas_ = cp;
                    drag_start_rect_ = it->rect;
                }
                onSelectionChanged.emit(it->id);
                markVisualDirty();
                ev.consume();
                return;
            }
        }

        // Clicked empty canvas -> clear selection
        bool had_sel = false;
        for (auto& o : items_) {
            if (o.selected) { o.selected = false; had_sel = true; }
        }
        if (had_sel) {
            onSelectionChanged.emit(0);
            markVisualDirty();
        }
    } else if (ev.kind == PointerEventKind::Move && dragging_id_ != 0 && drag_mode_ != DragMode::None) {
        const Vec2F cp = screenToCanvas(ev.pos);
        auto snapVal = [&](float v) { return std::round(v / snap_grid_) * snap_grid_; };
        snap_guide_x_.reset();
        snap_guide_y_.reset();

        for (auto& it : items_) {
            if (it.id != dragging_id_) continue;
            if (drag_mode_ == DragMode::Move) {
                float nx = snapVal(cp.x - drag_offset_.x);
                float ny = snapVal(cp.y - drag_offset_.y);

                // Smart alignment snap to sibling edges & centers (within 5dp tolerance)
                constexpr float kSnapTol = 5.0f;
                for (const auto& other : items_) {
                    if (other.id == it.id || !other.visible) continue;
                    if (std::abs(nx - other.rect.x) <= kSnapTol) { nx = other.rect.x; snap_guide_x_ = other.rect.x; }
                    else if (std::abs((nx + it.rect.w * 0.5f) - other.rect.center().x) <= kSnapTol) {
                        nx = other.rect.center().x - it.rect.w * 0.5f;
                        snap_guide_x_ = other.rect.center().x;
                    }
                    if (std::abs(ny - other.rect.y) <= kSnapTol) { ny = other.rect.y; snap_guide_y_ = other.rect.y; }
                    else if (std::abs((ny + it.rect.h * 0.5f) - other.rect.center().y) <= kSnapTol) {
                        ny = other.rect.center().y - it.rect.h * 0.5f;
                        snap_guide_y_ = other.rect.center().y;
                    }
                }
                it.rect.x = std::clamp(nx, 0.0f, std::max(0.0f, canvas_size_.x - it.rect.w));
                it.rect.y = std::clamp(ny, 0.0f, std::max(0.0f, canvas_size_.y - it.rect.h));
                onItemMoved.emit(it.id, it.rect);
            } else {
                const float dx = snapVal(cp.x - drag_start_canvas_.x);
                const float dy = snapVal(cp.y - drag_start_canvas_.y);
                RectF nr = drag_start_rect_;
                constexpr float kMinSz = 16.0f;
                const bool left   = (drag_mode_ == DragMode::ResizeTL || drag_mode_ == DragMode::ResizeL || drag_mode_ == DragMode::ResizeBL);
                const bool right  = (drag_mode_ == DragMode::ResizeTR || drag_mode_ == DragMode::ResizeR || drag_mode_ == DragMode::ResizeBR);
                const bool top    = (drag_mode_ == DragMode::ResizeTL || drag_mode_ == DragMode::ResizeT || drag_mode_ == DragMode::ResizeTR);
                const bool bottom = (drag_mode_ == DragMode::ResizeBL || drag_mode_ == DragMode::ResizeB || drag_mode_ == DragMode::ResizeBR);

                if (left) {
                    const float new_x = std::clamp(drag_start_rect_.x + dx, 0.0f, drag_start_rect_.right() - kMinSz);
                    nr.w = drag_start_rect_.right() - new_x;
                    nr.x = new_x;
                }
                if (right) {
                    nr.w = std::clamp(drag_start_rect_.w + dx, kMinSz, canvas_size_.x - nr.x);
                }
                if (top) {
                    const float new_y = std::clamp(drag_start_rect_.y + dy, 0.0f, drag_start_rect_.bottom() - kMinSz);
                    nr.h = drag_start_rect_.bottom() - new_y;
                    nr.y = new_y;
                }
                if (bottom) {
                    nr.h = std::clamp(drag_start_rect_.h + dy, kMinSz, canvas_size_.y - nr.y);
                }
                it.rect = nr;
                onItemResized.emit(it.id, it.rect);
            }
            markVisualDirty();
            ev.consume();
            break;
        }
    } else if (ev.kind == PointerEventKind::Up && ev.button == PointerButton::Left && dragging_id_ != 0) {
        for (const auto& it : items_) {
            if (it.id == dragging_id_) {
                if (it.rect.x != drag_start_rect_.x || it.rect.y != drag_start_rect_.y ||
                    it.rect.w != drag_start_rect_.w || it.rect.h != drag_start_rect_.h) {
                    onItemCommitted.emit(it.id, drag_start_rect_, it.rect);
                }
                break;
            }
        }
        dragging_id_ = 0;
        drag_mode_ = DragMode::None;
        snap_guide_x_.reset();
        snap_guide_y_.reset();
        markVisualDirty();
    }
}

void DesignerCanvas::renderItemVisual(DrawList& dl, const DesignerItem& it, const RectF& r, float scale,
                                      const ThemeTokens& theme, bool show_editor_chrome) const {
    if (!it.visible) return;
    const Color bdr = (show_editor_chrome && it.selected) ? theme.color.accent.primary : theme.color.border.def;
    const float bdr_w = (show_editor_chrome && it.selected) ? 1.5f : 1.0f;

    switch (it.kind) {
        case DesignerItemKind::ShapeRect: {
            dl.drawRoundedRect(r, theme.radius.xs * scale,
                               it.fill_color.value_or(theme.color.bg.surface_elevated),
                               show_editor_chrome && it.selected ? theme.color.accent.primary : Color::transparent(),
                               show_editor_chrome && it.selected ? 1.5f : 0.0f);
            break;
        }
        case DesignerItemKind::Label: {
            if (show_editor_chrome && it.selected) {
                dl.drawRoundedRect(r, theme.radius.xs, Color::transparent(), theme.color.accent.primary, 1.0f);
            }
            dl.drawText(r, it.text.empty() ? it.name : it.text,
                        it.text_color.value_or(theme.color.text.primary),
                        std::max(8.0f, it.font_size * scale), FontFamilyKind::UiSans, 500,
                        TextAlignH::Center, TextAlignV::Middle);
            break;
        }
        case DesignerItemKind::Image:
        case DesignerItemKind::MultiFrameImage: {
            if (it.texture != 0) {
                RectF uv{0.0f, 0.0f, 1.0f, 1.0f};
                if (it.filmstrip_frames > 1) {
                    const int32_t frame = std::clamp(static_cast<int32_t>(std::round(it.value_norm * (it.filmstrip_frames - 1))),
                                                     0, it.filmstrip_frames - 1);
                    if (it.filmstrip_horizontal) {
                        uv.w = 1.0f / static_cast<float>(it.filmstrip_frames);
                        uv.x = static_cast<float>(frame) * uv.w;
                    } else {
                        uv.h = 1.0f / static_cast<float>(it.filmstrip_frames);
                        uv.y = static_cast<float>(frame) * uv.h;
                    }
                }
                dl.drawImage(r, it.texture, 0.0f, uv);
                if (show_editor_chrome && it.selected) {
                    dl.drawRoundedRect(r, 0.0f, Color::transparent(), theme.color.accent.primary, 1.5f);
                }
            } else {
                dl.drawRoundedRect(r, theme.radius.xs, theme.color.bg.surface_subtle, bdr, bdr_w);
                dl.drawText(r, it.name, theme.color.text.muted, 10.0f * scale, FontFamilyKind::DisplayMono,
                            400, TextAlignH::Center, TextAlignV::Middle);
            }
            break;
        }
        case DesignerItemKind::Knob: {
            if (it.texture != 0 && it.filmstrip_frames > 1) {
                RectF uv{0.0f, 0.0f, 1.0f, 1.0f};
                const int32_t frame = std::clamp(static_cast<int32_t>(std::round(it.value_norm * (it.filmstrip_frames - 1))),
                                                 0, it.filmstrip_frames - 1);
                if (it.filmstrip_horizontal) {
                    uv.w = 1.0f / static_cast<float>(it.filmstrip_frames);
                    uv.x = static_cast<float>(frame) * uv.w;
                } else {
                    uv.h = 1.0f / static_cast<float>(it.filmstrip_frames);
                    uv.y = static_cast<float>(frame) * uv.h;
                }
                dl.drawImage(r, it.texture, 0.0f, uv);
            } else {
                const float rad = std::max(8.0f, std::min(r.w, r.h) * 0.36f);
                const Vec2F ctr{r.center().x, r.y + rad + 4.0f * scale};
                dl.drawArc(ctr, rad, 2.8f * scale, 135.0f, 270.0f, theme.color.music.knob_arc_track);
                dl.drawArc(ctr, rad, 2.8f * scale, 135.0f, 270.0f * std::clamp(it.value_norm, 0.0f, 1.0f),
                           theme.color.music.knob_arc_fill);
                dl.drawCircle(ctr, rad * 0.72f, theme.color.bg.surface_elevated, bdr, bdr_w);
                dl.drawText({r.x, r.bottom() - 16.0f * scale, r.w, 16.0f * scale},
                            it.text.empty() ? it.name : it.text,
                            it.text_color.value_or(theme.color.text.primary),
                            10.0f * scale, FontFamilyKind::UiSans, 500, TextAlignH::Center, TextAlignV::Middle);
            }
            if (show_editor_chrome && it.selected) {
                dl.drawRoundedRect(r, theme.radius.xs, Color::transparent(), theme.color.accent.primary, 1.2f);
            }
            break;
        }
        case DesignerItemKind::Slider: {
            dl.drawRoundedRect(r, theme.radius.xs, theme.color.bg.surface_subtle, bdr, bdr_w);
            const bool vertical = (r.h >= r.w);
            const float norm = std::clamp(it.value_norm, 0.0f, 1.0f);
            if (vertical) {
                const float fh = r.h * norm;
                dl.drawRoundedRect({r.center().x - 2.5f * scale, r.bottom() - fh, 5.0f * scale, fh},
                                   2.0f, theme.color.accent.primary);
            } else {
                const float fw = r.w * norm;
                dl.drawRoundedRect({r.x, r.center().y - 2.5f * scale, fw, 5.0f * scale},
                                   2.0f, theme.color.accent.primary);
            }
            break;
        }
        case DesignerItemKind::Button:
        case DesignerItemKind::Menu: {
            dl.drawRoundedRect(r, theme.radius.sm * scale,
                               it.fill_color.value_or(theme.color.bg.surface_elevated), bdr, bdr_w);
            dl.drawText(r, it.text.empty() ? it.name : it.text,
                        it.text_color.value_or(theme.color.text.primary),
                        11.0f * scale, FontFamilyKind::UiSans, 500, TextAlignH::Center, TextAlignV::Middle);
            break;
        }
        case DesignerItemKind::XYPad: {
            dl.drawRoundedRect(r, theme.radius.sm * scale, theme.color.bg.canvas, bdr, bdr_w);
            dl.drawLine({r.center().x, r.y}, {r.center().x, r.bottom()}, 1.0f, theme.color.border.subtle);
            dl.drawLine({r.x, r.center().y}, {r.right(), r.center().y}, 1.0f, theme.color.border.subtle);
            dl.drawCircle(r.center(), 5.0f * scale, theme.color.accent.primary, Color::white(), 1.2f);
            break;
        }
        case DesignerItemKind::Keyboard: {
            dl.drawRoundedRect(r, theme.radius.xs, theme.color.bg.canvas, bdr, bdr_w);
            constexpr int kWhite = 28;
            const float kw = r.w / static_cast<float>(kWhite);
            for (int k = 0; k < kWhite; ++k) {
                dl.drawRoundedRect({r.x + k * kw + 0.5f, r.y + 1.0f, std::max(1.0f, kw - 1.0f), r.h - 2.0f},
                                   1.0f, theme.color.music.key_white);
            }
            for (int k = 0; k < kWhite; ++k) {
                const int m = k % 7;
                if (m == 2 || m == 6) continue;
                dl.drawRoundedRect({r.x + (k + 0.7f) * kw, r.y + 1.0f, kw * 0.6f, r.h * 0.58f},
                                   1.0f, theme.color.music.key_black);
            }
            break;
        }
        case DesignerItemKind::Custom:
        default: {
            dl.drawRoundedRect(r, theme.radius.sm * scale, theme.color.bg.surface_elevated, bdr, bdr_w);
            dl.drawText(r, it.name, theme.color.text.primary, 11.0f * scale, FontFamilyKind::DisplayMono,
                        it.selected ? 600 : 400, TextAlignH::Center, TextAlignV::Middle);
            break;
        }
    }
}

void DesignerCanvas::onRender(DrawList& dl, const ThemeTokens& theme) {
    InteractivePlotCanvas::onRender(dl, theme);
    dl.pushClip(bounds_);

    const RectF vp = canvasViewportRect();
    // Instrument artboard backdrop
    dl.drawShadow(vp, CornerRadii::all(theme.radius.sm), theme.elevation.md_blur, {0.0f, 4.0f},
                  theme.elevation.shadow_color);
    dl.drawRoundedRect(vp, 0.0f, canvas_bg_color_.value_or(theme.color.bg.surface),
                       theme.color.border.strong, 1.0f);
    if (canvas_bg_tex_ != 0) {
        dl.drawImage(vp, canvas_bg_tex_, 0.0f);
    }

    dl.pushClip(vp);
    for (const auto& it : items_) {
        const RectF r = itemScreenRect(it);
        renderItemVisual(dl, it, r, zoom_, theme, true);
    }

    // Smart alignment snap guides
    if (snap_guide_x_.has_value()) {
        const float gx = vp.x + (*snap_guide_x_) * zoom_;
        dl.drawLine({gx, vp.y}, {gx, vp.bottom()}, 1.0f, theme.color.accent.primary);
    }
    if (snap_guide_y_.has_value()) {
        const float gy = vp.y + (*snap_guide_y_) * zoom_;
        dl.drawLine({vp.x, gy}, {vp.right(), gy}, 1.0f, theme.color.accent.primary);
    }
    dl.popClip();

    // Draw 8 resize handles above clipped artboard for selected item
    for (const auto& it : items_) {
        if (!it.visible || !it.selected) continue;
        const RectF r = itemScreenRect(it);
        const float hs = 6.0f;
        const Vec2F pts[8] = {
            {r.x, r.y}, {r.center().x, r.y}, {r.right(), r.y}, {r.right(), r.center().y},
            {r.right(), r.bottom()}, {r.center().x, r.bottom()}, {r.x, r.bottom()}, {r.x, r.center().y}
        };
        for (const auto& pt : pts) {
            dl.drawRoundedRect({pt.x - hs * 0.5f, pt.y - hs * 0.5f, hs, hs}, 1.0f,
                               theme.color.accent.primary, theme.color.accent.on_primary, 1.0f);
        }
    }

    dl.popClip();
}

std::vector<uint8_t> DesignerCanvas::renderToOffscreenPng(OffscreenSdfRenderer& renderer,
                                                          const ThemeTokens& theme,
                                                          bool exclude_interactive_controls) const {
    const int32_t w = std::max(1, static_cast<int32_t>(std::round(canvas_size_.x)));
    const int32_t h = std::max(1, static_cast<int32_t>(std::round(canvas_size_.y)));
    const SurfaceHandle surf = renderer.createSurface(nullptr, w, h, false);
    if (surf == 0) return {};

    DrawList dl;
    const RectF vp{0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h)};
    const Color bg = canvas_bg_color_.value_or(theme.color.bg.surface);
    dl.drawRoundedRect(vp, 0.0f, bg);
    if (canvas_bg_tex_ != 0) {
        dl.drawImage(vp, canvas_bg_tex_, 0.0f);
    }
    for (const auto& it : items_) {
        if (!it.visible) continue;
        if (exclude_interactive_controls &&
            (it.kind == DesignerItemKind::Knob || it.kind == DesignerItemKind::Slider ||
             it.kind == DesignerItemKind::Button || it.kind == DesignerItemKind::Menu ||
             it.kind == DesignerItemKind::XYPad || it.kind == DesignerItemKind::Keyboard)) {
            continue;
        }
        renderItemVisual(dl, it, it.rect, 1.0f, theme, false);
    }
    renderer.renderFrame(surf, dl, bg, 1.0f);
    auto png = renderer.encodeSurfacePng(surf);
    renderer.destroySurface(surf);
    return png;
}

} // namespace gauderio::ui
